#include "tank.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace player {
using namespace tank;
using std::max;
using std::min;
constexpr int SEARCH_WIDTH = 8;
constexpr int INF = 10000;
constexpr int DD[4] = {-STRIDE, STRIDE, -1, 1};
constexpr int side(int i) { return i / 3; }
constexpr int kind(int i) { return i % 3; }
constexpr int sign(int p) { return 1 - 2 * p; }
constexpr int speed(int i) { return kind(i) == FAST ? 2 : 1; }
constexpr int home(int p) { return p ? 0 : 14; }

static int X[CELLS], Y[CELLS];
static unsigned char md[CELLS][CELLS];
static signed char dir[CELLS][CELLS];
static int cells[225];
static const State* root;
// A clear shot every turn saturates the base damage cap, freeing the
// other vehicles to intercept. anchor[p] is the gun sustaining that rate.
static int anchor[2];
static bool returning[6];
static int oldTask[6], quiet[2], trace[6][16];
static int oldHP[2];
static int timeLeft, supplyIn;
using WallClock = std::chrono::steady_clock;
static WallClock::time_point replyDeadline;
static float point, loss[6], damage[6];

struct Field {
    int cost[CELLS];
    int list[CELLS];
    int n;
    void clear() {
        std::fill_n(cost, CELLS, INF);
        n = 0;
    }
    void seed(int c, int d) {
        if (d >= cost[c]) return;
        if (cost[c] == INF) list[n++] = c;
        cost[c] = d;
    }
    // Reverse shortest paths. Entry cost accounts for the turn spent opening a wall.
    void spread(const State& s, int v, bool steel, const int* crowd = nullptr) {
        bool queued[CELLS]{};
        for (int k = 0; k < n; ++k) queued[list[k]] = true;
        int head = 0, tail = n;
        while (head < tail) {
            int c = list[head++ % CELLS];
            queued[c] = false;
            int d = cost[c] + 10 + (s.grid[c] != EMPTY ? 12 * v : 0);
            if (crowd) d += crowd[c];
            for (int off : DD) {
                int z = c + off;
                if (cost[z] <= d || s.grid[z] > (steel ? STEEL : BRICK)) continue;
                cost[z] = d;
                if (!queued[z]) {
                    queued[z] = true;
                    list[tail++ % CELLS] = z;
                }
            }
        }
    }
};
struct Plan {
    int task;
    float value[CELLS];
    float breakValue[CELLS];
};
static Plan plan[6];
static Field approach[6][3], star[2][3], guard[6];
static int nearGoal[6];
static float threat[6];
static int repeats[6];

inline bool wall(uint8_t g) { return g == BRICK || g == STEEL; }
inline bool clear(const State& s, int a, int b) {
    int d = dir[a][b];
    if (d < 0) return false;
    for (int z = a + DD[d]; z != b; z += DD[d])
        if (s.grid[z] != EMPTY && s.grid[z] != WATER) return false;
    return true;
}
inline int lane(int c) { return X[c] < 7 ? 0 : X[c] > 7 ? 2 : 1; }
inline int firingDir(int p, int k) {
    return k == 1 ? p : (k == 0 ? RIGHT : LEFT);
}
void prepareFields(const State& s) {
    for (int q = 0; q < 2; ++q) {
        for (int k = 0; k < 3; ++k) {
            Field& f = star[q][k];
            f.clear();
            f.seed(s.supply[k], 0);
            f.spread(s, q + 1, false);
        }
    }
    anchor[0] = anchor[1] = -1;
    for (int i = 0; i < 6; ++i) {
        int p = side(i), b = s.base_pos[1-p], v = speed(i);
        const Tank& t = s.tank[i];
        bool steel = t.level >= 2;
        nearGoal[i] = INF;
        threat[i] = 0;
        if (!t.alive) continue;
        int crowd[CELLS]{};
        int distanceToBase = md[b][t.pos];
        bool unobstructed = true;
        for (int j = 0; j < 6; ++j) {
            if (i == j || !s.tank[j].alive) continue;
            int z = s.tank[j].pos;
            if (dir[t.pos][z] == dir[t.pos][b] && md[t.pos][z] < distanceToBase) unobstructed = false;
            if (side(j) != p && md[z][t.pos] < 6) {
                crowd[z] += 30;
                for (int off : DD) crowd[z+off] += 3;
            } else if (side(j) == p && md[z][t.pos] < 5) crowd[z] += 12;
        }
        bool sustained = (distanceToBase <= 2 && (t.level || kind(i) == FIRE)) ||
                         (distanceToBase <= 4 && kind(i) == FIRE && t.level);
        if (unobstructed && sustained && clear(s,t.pos,b) && can_fire(s,i)) {
            if (anchor[p]<0 || t.hp > s.tank[anchor[p]].hp) anchor[p] = i;
        }
        for (int k = 0; k < 3; ++k) {
            Field& f = approach[i][k];
            f.clear();
            int off = -DD[firingDir(p,k)], barriers = 0;
            // Seed squares from which each shot can land before the next reload.
            for (int z = b + off, r = 1; r <= 4; z += off, ++r) {
                int g = s.grid[z];
                if (g >= BASE0 || (g == STEEL && !steel)) break;
                if (g == WATER) continue;
                int extra = max(0, r - 2);
                int travel = extra * (kind(i) == FIRE && t.level ? 8 : 12);
                if (r <= 2 || (r <= 4 && kind(i) == FIRE && t.level))
                    f.seed(z, travel + 10 * barriers * v + min(23,crowd[z]));
                if (wall(g)) ++barriers;
            }
            f.spread(s, v, steel,crowd);
            nearGoal[i] = min(nearGoal[i], f.cost[t.pos] / v);
        }
        float danger = max(0.f, 7.8f - 0.11f * nearGoal[i]);
        if (clear(s,t.pos,b)) danger = max(danger, 10.f - 0.59f * distanceToBase);
        if (danger > 0) {
            danger += 0.9f * t.hp + (kind(i) == FIRE ? 1.2f : t.level ? 1.f : 0.f);
            if (distanceToBase <= 3) danger += 2;
        }
        threat[i] = danger;
        // Interception: aim for an orthogonal firing square, or a square on the
        // enemy's line to our base. Don't try to walk into the intruder itself.
        Field& g = guard[i];
        g.clear();
        for (int d = 0; d < 4; ++d) {
            int barriers = 0;
            for (int r = 1, z = t.pos + DD[d]; r <= 8; ++r, z += DD[d]) {
                int a = s.grid[z];
                if (a == STEEL || a >= BASE0) break;
                if (a == WATER) continue;
                if (a == BRICK) ++barriers;
                int extra = max(0, r - 2) * 8;
                int shield = dir[t.pos][b] == d ? -8 : 0;
                g.seed(z, 10 + extra + 15 * barriers + shield);
            }
        }
        g.spread(s, 1, false);
    }
}

// Price a star by the detour to the base and how soon a rival can claim it.
float supplyScore(const State& s, int i, int k) {
    int p = side(i), a = kind(i), v = speed(i), enemy = 3*(1-p);
    const Tank& t = s.tank[i];
    int c = t.pos, away = md[c][s.base_pos[p]];
    float eta = nearGoal[i] / 10.f;
    bool opening = s.turn <= 10;
    bool present = (s.star_mask >> k) & 1;
    float arrival = star[v-1][k].cost[c] / (10.f*v);
    float until = present ? 0.f : (float)supplyIn;
    float reward = -1000;
    if (t.level < 2 && arrival < 13 && timeLeft > 5 && until < 14 &&
        (opening || arrival > until - 6 || until <= 5)) {
        float rival = 30;
        for (int j = enemy; j < enemy+3; ++j) {
            if (!s.tank[j].alive || s.tank[j].level >= 2) continue;
            float enemyTime = star[speed(j)-1][k].cost[s.tank[j].pos] / (10.f*speed(j));
            rival = min(rival, enemyTime);
        }
        float delay = max(arrival,until);
        float late = max(0.f, arrival - max(until,rival));
        int starPos = s.supply[k];
        float detour = 0;
        if (eta < 20) {
            int onward = INF;
            for (auto& f : approach[i]) onward = min(onward,f.cost[starPos]);
            detour = max(0.f, onward / (10.f*v) + delay - eta);
        }
        reward = 25 - 1.05f * arrival - 1.95f * detour - 3.6f * late;
        reward += a == FAST ? 6 : (a == ARMOR ? 1 : 0);
        if (opening) reward += 13 - max(0.f,arrival-until)*1.7f;
        if (k+3 == oldTask[i]) reward += 3;
        if (eta <= 2.1f) reward -= 16;
        if (until > 8 && !opening) reward -= 11;
        if (delay > timeLeft-3) reward -= 35;
        if (c == starPos) reward += 5;
    }
    if (opening) {
        // Leave FIRE on its attack route. FAST probes first; only turn
        // back to a star if the initial push didn't reach the base.
        if (a == FIRE) return -500;
        if (a == FAST) {
            if (s.turn < 5 || (eta <= 2.9f && oldTask[i] < 3)) return -500;
            if (reward <= -500) return reward;
            if (arrival <= until && k == 1) reward += 5;
            if (k+3 == oldTask[i]) reward += 4;
        }
        if (a == ARMOR && arrival <= until+1) {
            if (reward > -500) reward += 9;
            if (k == 1) reward += 5;
        }
    } else {
        if (eta <= 3.6f) reward -= 30;
        if (t.level) reward -= 16;
        if (a == FAST && away > 8) reward -= 9;
        if (a == FIRE && away >= 8) reward -= 18;
        if (a == FIRE && away >= 6) reward -= 22;
    }
    return reward;
}

float coverScore(const State& s, int i, int k, int spear) {
    int p = side(i), a = kind(i), v = speed(i), enemy = 3*(1-p);
    const Tank& t = s.tank[i];
    int c = t.pos, away = md[c][s.base_pos[p]];
    float eta = nearGoal[i] / 10.f;
    int j = enemy + k;
    float defend = -1000;
    if (threat[j] > 1 && s.tank[j].alive) {
        float travelD = max(0,guard[j].cost[c]-10) / (10.f*v);
        float forward = max(0,away-4) / float(v);
        defend = 2.6f*threat[j] - 2.8f*travelD - 1.85f*forward - 8;
        if (eta <= 3.5f) defend -= 18;
        if (t.level) defend -= 4;
        if (a == FIRE) defend += 1;
        if (a == ARMOR && away <= 8 && eta > 5 && t.level && j == anchor[1-p]) defend += 16;
        if (oldTask[i] == k+6) defend += 2;
        if (s.base_hp[p] > s.base_hp[1-p] + 4) defend += 3;
        if (s.base_hp[p] < 5) defend += 4;
        if (s.turn < 11) defend -= 14;
    }
    if (nearGoal[i] < 44 || (s.turn < 11 && a == FIRE)) defend -= 20;
    // With a sustained attack, additional vehicles can mark intruders.
    // Don't pull support away from a contested firing lane too early.
    if (anchor[p] >= 0 && anchor[p] != i && (j == anchor[1-p] || threat[j] > 10)) {
        float steps = max(0,guard[j].cost[c]-10)/(10.f*v);
        defend = 3.f*threat[j] - 3.2f*steps;
        if (j == anchor[1-p]) defend += 17;
        if (a == FAST) defend += 2;
        if (t.level && a != FAST) defend += 2;
        if (s.tank[j].hp == 1) defend += 3;
        if (oldTask[i] == k+6) defend += 3;
        if (away <= 6) defend += 6;
        if (steps >= s.base_hp[p] - 1) defend -= 25;
        int core = anchor[p], enemyCore = anchor[1-p];
        if (md[c][s.base_pos[1-p]] <= 5) {
            bool contested = false;
            for (int e = enemy; e < enemy+3; ++e) {
                if (s.tank[e].alive && md[s.tank[e].pos][s.tank[core].pos] <= 4) contested = true;
            }
            if (contested && (enemyCore < 0 || kind(i) != FAST)) defend -= 45;
            if (contested && enemyCore >= 0 && s.tank[core].hp == 1) defend -= 18;
        }
    }
    if (anchor[p] < 0 && i == spear && away > 6 && eta < 8) defend -= 24;
    if (spear >= 0 && i != spear && md[c][s.base_pos[1-p]] <= 6 && nearGoal[spear] <= 30
        && s.base_hp[1-p] <= s.base_hp[p]+2)
        defend -= 34;
    if (threat[j] > 1 && j == anchor[1-p] && away < 9) defend += 10;
    if (threat[j] > 1 && s.tank[j].level == 0 && kind(j) != FIRE && away >= 7) defend -= 12;
    if (j == anchor[1-p] && a == ARMOR && t.level && away < 9) defend += 15;
    if (a == FIRE && away > 5 && s.turn < 18) defend -= 24;
    return defend;
}

// Tasks 0..2: the three lanes into the enemy base, 3..5: supplies,
// 6..8: cover a specific intruder. Solve the three-way assignment jointly.
void assign(const State& s, int p) {
    float util[3][9]{};
    int spear = anchor[p];
    int earliest = 100;
    // Until we establish sustained pressure, reserve our closest
    // continuous attacker instead of pulling it home for a single scout.
    for (int j = p*3; j < p*3+3; ++j) {
        if (!s.tank[j].alive || (kind(j)!=FIRE && !s.tank[j].level)) continue;
        int eta = nearGoal[j] - (kind(j)==FIRE ? 8 : 0);
        if (anchor[p] < 0 && eta < earliest) {
            spear = j;
            earliest = eta;
        }
    }
    int b = s.base_pos[p], enemy = 3 * (1-p);
    for (int a = 0; a < 3; ++a) {
        int i = 3*p + a, v = speed(i);
        const Tank& t = s.tank[i];
        if (!t.alive) continue;
        int c = t.pos;
        int away = md[c][b];
        float eta = nearGoal[i] / 10.f;
        bool locked = repeats[i] >= 4 && quiet[p] >= 4;
        if (locked && t.level == 0 && a == FAST && eta <= 1.5f) locked = false;
        for (int k = 0; k < 3; ++k) {
            float travel = approach[i][k].cost[c] / (10.f*v);
            float bias = k == 1 ? (a == FAST ? 0.1f : -0.35f) : 0.f;
            if (k == 1 && X[c] == 7 && eta < 2) bias += 2;
            // Don't queue behind a friendly gun or try to push down a guarded file.
            for (int j = 0; j < 6; ++j) {
                if (j == i || !s.tank[j].alive) continue;
                int z = s.tank[j].pos;
                int eb = s.base_pos[1-p];
                if (md[z][eb] > 3 || lane(z) != k) continue;
                if (side(j) == p && dir[z][eb] >= 0) {
                    if (md[c][eb] > 2 || dir[c][eb] < 0) bias -= 5;
                } else if (side(j) != p && eta > 1.6f) {
                    bias -= t.hp == 1 ? 2.f : 0.8f;
                }
            }
            if (locked && lane(c)==k && away >= 8) {
                bias -= k == 1 ? 7.f : (a == FAST ? 6.f : 5.f);
            }
            util[a][k] = (eta - travel + bias) * 3.f;
            if (k == oldTask[i] && !locked) util[a][k] += 1.4f;
            if (anchor[p] == i && k == lane(c)) util[a][k] += 30;
            util[a][k+3] = supplyScore(s,i,k);
            util[a][k+6] = coverScore(s,i,k,spear);
        }
    }
    int best[3]{};
    float bestScore = -1e9f;
    int count[3];
    for (int a = 0; a < 3; ++a) count[a] = s.tank[3*p+a].alive ? 9 : 1;
    // There are at most 9^3 combinations. A star or a marked intruder only
    // needs one vehicle; overlapping attack lanes are a soft penalty.
    for (int a = 0; a < count[0]; ++a)
    for (int b1 = 0; b1 < count[1]; ++b1)
    for (int c = 0; c < count[2]; ++c) {
        int jobs[] = {a,b1,c};
        float u = util[0][a] + util[1][b1] + util[2][c];
        for (int m = 0; m < 3; ++m)
            for (int n = 0; n < m; ++n)
                if (count[m] > 1 && count[n] > 1 && jobs[m] == jobs[n])
                    u -= jobs[m] >= 3 ? 100 : (jobs[m] == 1 ? 7 : 5);
        if (u > bestScore) {
            bestScore = u;
            std::copy_n(jobs,3,best);
        }
    }
    for (int a = 0; a < 3; ++a) {
        int i = 3*p+a, k = best[a], v = speed(i);
        auto& t = s.tank[i];
        Plan& f = plan[i];
        f.task = oldTask[i] = t.alive ? k : -1;
        returning[i] = t.alive && k >= 6 && anchor[p] >= 0 && i != anchor[p];
        if (!t.alive) continue;
        const Field& field = k < 3 ? approach[i][k] :
                             k < 6 ? star[v-1][k-3] : guard[enemy+k-6];
        float rate = (k < 3 && a == FAST) ? 22.f : 19.f;
        if (k >= 6) rate = returning[i] ? 29 : 17;
        int c = t.pos;
        for (int z : cells) {
            float progress = std::clamp((field.cost[c] - field.cost[z]) / (10.f*v), -6.f, 6.f);
            f.value[z] = rate * progress;
            if (returning[i]) {
                int target = s.tank[enemy+k-6].pos;
                if (clear(s,z,target) && md[z][target] <= 2) f.value[z] += 17;
                f.value[z] += (md[c][target]-md[z][target]) * (2.f/v);
            }
            if (k >= 3 && k < 6 && z == s.supply[k-3])
                f.value[z] += (s.star_mask & (1 << (k-3))) || supplyIn <= 3 ? 60 : 22;
            f.breakValue[z] = 0;
        }
        if (k < 3 && (quiet[p] >= 3 || md[c][s.base_pos[1-p]] > 2)) {
            for (int h = 1; h <= 10; ++h) {
                int z = trace[i][(s.turn+16-h)%16];
                if (z && z != s.base_pos[1-p]) f.value[z] -= (h < 5 ? 4.5f : 1.8f);
            }
        }
        if (k < 3 && quiet[p] >= 5 && repeats[i] >= 4 && md[c][s.base_pos[p]] > 8) {
            f.value[c] -= 38.f;
        }
        // Cover the lead attacker from a different lane. A nearby defender
        // is a more useful target than a redundant hit on the base.
        if (k < 3 && i != spear && spear >= 0 && nearGoal[spear] <= 25 && md[c][b] >= 8) {
            for (int j = enemy; j < enemy+3; ++j) {
                if (!s.tank[j].alive || md[s.tank[spear].pos][s.tank[j].pos] > 5) continue;
                int target = s.tank[j].pos;
                for (int z : cells) {
                    if (clear(s,z,target) && md[z][target] <= 2) f.value[z] += 16;
                    f.value[z] += 2.f*(md[c][target]-md[z][target]);
                }
            }
        }
        if (k < 3) {
            // Break ties between equally short routes in favour of getting behind the lines.
            int by = home(1-p);
            for (int z : cells) f.value[z] -= (a == FIRE ? 4.0f : 1.75f) * (std::abs(Y[z]-by) - std::abs(Y[c]-by));
        }
        for (int z : cells) {
            if (!wall(s.grid[z])) continue;
            int diff = field.cost[c] - field.cost[z];
            if (diff > 0) f.breakValue[z] = rate * min(1.25f, diff/(18.f*v));
        }
    }
}

// A base hit cannot be healed. Count pending rounds at a discount:
// a ready tank in their path can usually cancel them at the last moment.
static float walls[CELLS];
static int gate[10];
static int nGate;
static float readyPenalty[6];
static float laneValue[6][CELLS];
static float progressWeight;

void prepareEval(const State& s) {
    int low = min(s.base_hp[0], s.base_hp[1]);
    point = 100 + (low < 5 ? (5-low)*17 : 0) + max(0, 10-timeLeft)*18;
    progressWeight = min(1.f, (timeLeft-1) * 0.34f);
    nGate = 0;
    std::fill_n(walls, CELLS, 0.f);
    for (int p = 0; p < 2; ++p) {
        int b = s.base_pos[p];
        for (int d : {p,2,3}) {
            int z = b + DD[d];
            walls[z] = -sign(p) * (d >= 2 ? 39.f : 33.f);
            if (wall(s.grid[z])) gate[nGate++] = z;
        }
    }
    for (int i = 0; i < 6; ++i) {
        auto& t = s.tank[i];
        int p = side(i), b = s.base_pos[1-p];
        int a = kind(i);
        damage[i] = t.level ? 45 : 36;
        loss[i] = (a == FAST ? 60 : 69) + 25*t.level + (t.alive ? max(0, 34-nearGoal[i]/3) : 0);
        if (plan[i].task >= 6) loss[i] += 15;
        if (t.alive) {
            int distHome = md[t.pos][s.base_pos[p]];
            if (returning[i] && distHome > 8 && s.base_hp[p] > 4) {
                // A reserve caught deep in the other half can often re-enter
                // the defense faster on its next life than by driving home.
                loss[i] = t.level ? 45 : 8;
                damage[i] *= 0.72f;
            } else if (distHome <= 5 && anchor[1-p] != -1) {
                loss[i] += 38;
            } else if (anchor[p] == i) loss[i] += 43;
            else if (distHome >= 7 && kind(i)==FIRE) loss[i] += 16;
        }
        if (s.base_hp[0] == s.base_hp[1] && timeLeft < 18) loss[i] += 40;
        readyPenalty[i] = a == FIRE ? 4.f : 3.f;
        for (int z : cells) {
            int r = md[z][b];
            if (dir[z][b] < 0) continue;
            bool sustained = (a == FIRE || t.level) && (r <= 2 || (a == FIRE && t.level && r <= 4));
            float value = sustained ? 82 : r <= 2 ? 64 : r <= 4 ? 50 : r <= 6 ? 38 : 22;
            if (Y[z] == Y[b]) value += 6;
            if (r == 1) value += 13;
            if (r <= 2 && sustained) value += 24;
            if (r > 2) value *= r <= 4 ? 0.58f : r <= 6 ? 0.24f : 0.08f;
            laneValue[i][z] = value;
        }
    }
}

inline float lineScore(const State& s, int i, const bool* ready, bool pinned) {
    int p = side(i), b = s.base_pos[1-p], c = s.tank[i].pos;
    int d = dir[c][b];
    if (d < 0) return 0;
    int r = md[c][b];
    int off = DD[d], barrier = 0;
    for (int z = c+off; z != b; z += off) {
        if (s.grid[z] == BRICK || (s.grid[z] == STEEL && s.tank[i].level >= 2)) {
            if (++barrier > 1) return 0;
        } else if (s.grid[z] == STEEL) return 0;
    }
    float potential = laneValue[i][c];
    if (!ready[i]) potential *= r <= 2 ? 0.48f : 0.39f;
    if (barrier) potential *= 0.45f;
    if (pinned) potential *= 0.58f;
    for (int j = 0; j < 6; ++j) {
        if (j == i || !s.tank[j].alive) continue;
        int z = s.tank[j].pos;
        if (dir[c][z] == d && md[c][z] < r) {
            if (side(j) != p) return potential * (ready[j] ? 0.06f : 0.2f);
            potential *= 0.18f;
        }
    }
    return potential;
}
inline float wallReward(int i, int z) {
    float w = walls[z];
    if (w != 0) return w;
    return sign(side(i))*plan[i].breakValue[z];
}
inline float evaluate(const State& s) {
    if (s.done) return s.winner < 0 ? 0.f : sign(s.winner) * (3000.f + 4.f*(300-s.turn));
    // Use changes from the root throughout the tree, so that exchanging a
    // vehicle for damage compares consistently across different continuations.
    const State& r = *root;
    float v = point * ((s.base_hp[0]-s.base_hp[1]) - (r.base_hp[0]-r.base_hp[1]));
    bool ready[6], danger[6]{};
    // Incoming rounds and immediate lines from ready opponents are distinct:
    // the latter might also cancel one of our own shots.
    int front[6]{}, flank[6]{};
    for (int i = 0; i < 6; ++i) {
        const Tank& t = s.tank[i];
        const Tank& before = r.tank[i];
        ready[i] = can_fire(s,i);
        if (!before.alive) {
            if (t.alive) v += sign(side(i))*12;
            continue;
        }
        int sg = sign(side(i));
        if (!t.alive || t.level < before.level) {
            v -= sg * (loss[i]+(before.hp-1)*damage[i]);
            continue;
        }
        int up = t.level - before.level;
        float u = (t.hp-before.hp)*damage[i] + up * (kind(i) == FAST ? 116.f : 88.f);
        u += plan[i].value[t.pos] * progressWeight;
        if (plan[i].task >= 3 && plan[i].task < 6 && up > 0 && t.pos != s.supply[plan[i].task-3]) u += 37;
        if (!ready[i]) u -= readyPenalty[i];
        v += sg*u;
    }
    for (int k = 0; k < nGate; ++k)
        if (!wall(s.grid[gate[k]])) v += walls[gate[k]];
    // Reward opening the first obstruction along our path.
    for (int i = 0; i < 6; ++i) {
        if (!r.tank[i].alive || s.tank[i].last_fire <= r.turn) continue;
        for (int off : DD) {
            int z = r.tank[i].pos+off;
            for (int h = 1; h <= 2; ++h, z += off) {
                if (wall(r.grid[z])) {
                    if (!wall(s.grid[z]) && !walls[z]) v += sign(side(i))*plan[i].breakValue[z];
                    break;
                }
                if (r.grid[z] >= BASE0) break;
            }
        }
    }
    for (int k = 0; k < s.n_bullets; ++k) {
        const Bullet& b = s.bullet[k];
        int i = b.owner, p = side(i), off = DD[b.dir];
        int z = b.pos, steps = 0;
        do {
            z += off;
            ++steps;
        } while (s.grid[z] == EMPTY || s.grid[z] == WATER);
        int end = steps, victim = -1;
        for (int j = 0; j < 6; ++j) if (s.tank[j].alive) {
            int c = s.tank[j].pos;
            if (dir[b.pos][c] == b.dir && md[b.pos][c] < steps) {
                victim = j;
                steps = md[b.pos][c];
            }
        }
        float chance = max(0.1f, 1.0f - 0.085f * end);
        if (victim >= 0) {
            int j = victim;
            if (steps <= 2) {
                ++front[j];
                danger[j] = true;
            } else if (steps <= 4) v -= sign(side(j)) * (ready[j] ? 2.f : 5.f);
            chance *= (side(j) == p ? 0.6f : 0.15f);
        }
        if (s.grid[z] == BASE0 || s.grid[z] == BASE1) {
            int owner = s.grid[z]-BASE0;
            if (end <= 2*(300-s.turn)) {
                for (int j = 3*owner; j < 3*owner+3; ++j) {
                    int c = s.tank[j].pos;
                    if (!c || dir[b.pos][c] == b.dir) continue;
                    if (md[c][z] <= (end+1)/2 * speed(j)+1) {
                        chance *= 0.76f;
                        break;
                    }
                }
                if (end > 6 && kind(i) != FIRE) chance *= 0.5f;
                if (i != anchor[p] && owner != p && anchor[p] >= 0 && s.tank[anchor[p]].alive) chance *= 0.13f;
                v -= sign(owner) * point * chance;
            }
        } else if (s.grid[z] == BRICK || (s.grid[z] == STEEL && b.steel)) {
            v += (end <= 5 ? 1.1f : 0.70f) * chance * wallReward(i,z);
        }
    }
    for (int i = 0; i < 3; ++i) if (s.tank[i].alive)
    for (int j = 3; j < 6; ++j) if (s.tank[j].alive) {
        int c = s.tank[i].pos, z = s.tank[j].pos;
        int dist = md[c][z];
        if (dist > 4 || !clear(s,c,z)) continue;
        if (dist <= 2) {
            if (ready[i]) {
                ++flank[j];
                if (!ready[j]) danger[j] = true;
            }
            if (ready[j]) {
                ++flank[i];
                if (!ready[i]) danger[i] = true;
            }
        } else {
            if (ready[i] && !ready[j]) v += 2;
            if (ready[j] && !ready[i]) v -= 2;
        }
    }
    float pressure[2]{};
    for (int i = 0; i < 6; ++i) if (s.tank[i].alive) {
        int p = side(i), sg = sign(p), c = s.tank[i].pos;
        float line = lineScore(s,i,ready,danger[i]);
        if (returning[i] && anchor[p] >= 0 && s.tank[anchor[p]].alive) line *= 0.08f;
        float cost = 0;
        if (flank[i] || front[i]) {
            cost = front[i]*(ready[i] ? 7 : 21) + flank[i]*(ready[i] ? 1 : 14);
            if (flank[i] && nearGoal[i] < 50) cost += 3;
            if (front[i]+flank[i] > 1) cost += 12;
            if (returning[i] && ready[i] && flank[i] && !front[i]) cost -= 13;
            if (line > 5) cost += min(line*0.55f, s.tank[i].hp > 1 ? 10.f : 38.f);
            if (!ready[i]) {
                int exits = 0;
                for (int off : DD) exits += s.grid[c+off] == EMPTY;
                if (exits <= 1) cost += 18;
            }
        }
        if (s.tank[i].level < 2) {
            for (int k = 0; k < 3; ++k) if ((s.star_mask & (1<<k)) && md[c][s.supply[k]] <= speed(i))
                v += sg*10;
        }
        v -= sg * cost;
        if (md[c][s.base_pos[1-p]] <= 2 && dir[c][s.base_pos[1-p]] >= 0) {
            for (int j = 3*(1-p); j < 3*(1-p)+3; ++j) {
                if (s.spawn[j] == c && !s.tank[j].alive && respawn_in(s,j) == 1) line *= 0.55f;
            }
        }
        float discount = min(pressure[p],line) * 0.79f;
        pressure[p] += line - discount;
    }
    v += progressWeight * (pressure[0] - pressure[1]);
    return v;
}

struct Actions {
    int n;
    Cmd list[N_CMDS];
    void make(const State& s, int i) {
        n = legal_commands(s,i,list);
        int c = s.tank[i].pos, kept = 0;
        for (int k = 0; k < n; ++k) {
            Cmd a = list[k];
            if (is_move(a) && tank_at(s,c+DD[a-1]) >= 0) continue;
            if (is_fire(a) && s.grid[c+DD[a-5]] == OUTSIDE) continue;
            list[kept++] = a;
        }
        n = kept;
    }
};
constexpr int MAX_PLANS = 48;
struct Menu {
    int n = 0;
    Orders options[MAX_PLANS];
    int add(Orders a) {
        for (int k = 0; k < n; ++k) if (options[k] == a) return k;
        if (n < MAX_PLANS) {
            options[n] = a;
            return n++;
        }
        return 0;
    }
};
// Fictitious play repeatedly asks for the same pair of orders. The search
// enters a new epoch for every position; collisions only lose a cache hit.
struct Matchup {
    unsigned epoch, key;
    float payoff;
};
static Matchup payoffCache[4096];
static unsigned currentEpoch;
inline unsigned orderCode(const Orders& o) {
    // FAST has 25 possible codes; the other two have nine each.
    return o.cmd[0] + 32u * o.cmd[1] + 512u * o.cmd[2];
}
inline float play(const State& s, const Orders& a, const Orders& b) {
    unsigned key = orderCode(a) | (orderCode(b) << 13);
    auto& entry = payoffCache[(key * 2654435761u) >> 20];
    if (entry.epoch != currentEpoch || entry.key != key) {
        State tmp = s;
        step(tmp,a,b);
        entry = {currentEpoch, key, evaluate(tmp)};
    }
    return entry.payoff;
}

// All entries are evaluated from seat 0; seat 1 chooses columns to minimize.
struct Matrix {
    Menu menu[2];
    float pay[MAX_PLANS][MAX_PLANS];
    float freq[2][MAX_PLANS];
    float avg[2][MAX_PLANS];

    void build(const State& s, int iterations) {
        ++currentEpoch;
        Actions actions[6];
        for (int i = 0; i < 6; ++i) actions[i].make(s,i);
        Orders history[2][16]{};
        menu[0].n = menu[1].n = 0;
        // Simultaneous fictitious play, using coordinate best responses to
        // generate a small set of joint actions before solving the full matrix.
        for (int iter = 1; iter <= iterations; ++iter) {
            for (int p = 0; p < 2; ++p) {
                Orders o = history[p][iter-1];
                int first = iter < 3 ? iter-1 : max(1,iter-5);
                int samples = iter-first;
                for (int h = 0; h < 3; ++h) {
                    int a = (iter+h-1)%3, i = 3*p+a;
                    if (actions[i].n <= 1) { o.cmd[a] = STAY; continue; }
                    float best = -1e9f, next = -1e9f, attack = -1e9f;
                    Cmd choice = 0, second = 0, shot = 0;
                    for (int k = 0; k < actions[i].n; ++k) {
                        Cmd cmd = actions[i].list[k];
                        o.cmd[a] = cmd;
                        float sum = 0;
                        for (int j = first; j < iter; ++j) {
                            Orders e = history[1-p][j];
                            sum += p ? -play(s,e,o) : play(s,o,e);
                        }
                        if (sum > best) {
                            next = best; second = choice;
                            best = sum; choice = cmd;
                        } else if (sum > next) {
                            next = sum; second = cmd;
                        }
                        if (is_fire(cmd) && sum > attack) { attack = sum; shot = cmd; }
                    }
                    if (iter > 1) {
                        if (next > best - 35*samples) {
                            o.cmd[a] = second;
                            menu[p].add(o);
                        }
                        if (attack > best - 55*samples) {
                            o.cmd[a] = shot;
                            menu[p].add(o);
                        }
                    }
                    o.cmd[a] = choice;
                }
                history[p][iter] = o;
                menu[p].add(o);
            }
        }
        int prev0 = menu[0].n, prev1 = menu[1].n;
        for (int i = 0; i < prev0; ++i)
            for (int j = 0; j < prev1; ++j)
                pay[i][j] = play(s,menu[0].options[i],menu[1].options[j]);
        if (iterations >= 6) {
            solve(64);
            expandMenu(s);
            for (int i = 0; i < menu[0].n; ++i)
                for (int j = i < prev0 ? prev1 : 0; j < menu[1].n; ++j)
                    pay[i][j] = play(s,menu[0].options[i],menu[1].options[j]);
        }
    }
    // Fictitious play on the joint-action matrix. avg[p] stores the mean
    // payoff against the opponent's empirical strategy, from p's perspective.
    float solve(int steps) {
        std::memset(freq,0,sizeof(freq));
        std::memset(avg,0,sizeof(avg));
        int a = 0, b = 0;
        for (int k = 0; k < steps; ++k) {
            int lastA = a, lastB = b;
            freq[0][a] += 1;
            freq[1][b] += 1;
            a = b = 0;
            for (int i = 0; i < menu[0].n; ++i) {
                avg[0][i] += pay[i][lastB];
                if (avg[0][i] > avg[0][a]) a = i;
            }
            for (int j = 0; j < menu[1].n; ++j) {
                avg[1][j] -= pay[lastA][j];
                if (avg[1][j] > avg[1][b]) b = j;
            }
        }
        for (int p = 0; p < 2; ++p)
            for (int i = 0; i < menu[p].n; ++i) {
                avg[p][i] /= steps;
                freq[p][i] /= steps;
            }
        return (avg[0][a] - avg[1][b])*0.5f;
    }

    void expandMenu(const State& s) {
        // Individual alternatives to the equilibrium joint action: especially
        // useful for sidesteps (several encodings), shield fire and crossing.
        int base[2] = {};
        for (int p = 0; p < 2; ++p) {
            for (int k = 1; k < menu[p].n; ++k)
                if (freq[p][k] > freq[p][base[p]]) base[p] = k;
        }
        for (int p = 0; p < 2; ++p) {
            Orders other = menu[1-p].options[base[1-p]];
            Orders main = menu[p].options[base[p]];
            float def = sign(p)*pay[base[0]][base[1]];
            Orders variants[3] = {main,main,main};
            float alt[3] = {-1e9f,-1e9f,-1e9f};
            for (int a = 0; a < 3; ++a) {
                int i = p*3+a;
                if (!s.tank[i].alive) continue;
                Actions actions;
                actions.make(s,i);
                int n = 0;
                int keys[N_CMDS];
                struct Candidate {
                    float value;
                    Cmd cmd;
                    int code;
                } list[N_CMDS];
                int orig = -1;
                for (int k = 0; k < actions.n; ++k) {
                    Cmd cmd = actions.list[k];
                    Orders move = main;
                    move.cmd[a] = cmd;
                    State tmp = s;
                    step_as(tmp,p,move,other);
                    float value = sign(p)*evaluate(tmp);
                    int code = is_fire(cmd) ? cmd+500 : tmp.tank[i].pos;
                    if (cmd == main.cmd[a]) orig = code;
                    list[n++] = {value,cmd,code};
                }
                std::sort(list, list+n, [](const Candidate& lhs, const Candidate& rhs) {
                    return lhs.value > rhs.value;
                });
                int seen = 0;
                for (int k = 0; k < n; ++k) {
                    const Candidate& x = list[k];
                    if (x.code == orig || std::find(keys,keys+seen,x.code) != keys+seen) continue;
                    if (x.value < def-70) break;
                    Orders move = main;
                    move.cmd[a] = x.cmd;
                    bool direct = false;
                    if (is_fire(x.cmd)) {
                        int d = x.cmd-5;
                        int c = s.tank[i].pos;
                        direct = dir[c][s.base_pos[1-p]] == d;
                        for (int j = 3*(1-p); j < 3*(1-p)+3; ++j) {
                            int z = s.tank[j].pos;
                            if (z && dir[c][z] == d && md[c][z] <= 4) direct = true;
                        }
                    }
                    if (seen < (a == FAST ? 6 : 4) || direct) menu[p].add(move);
                    if (seen == 0) {
                        variants[a] = move;
                        alt[a] = x.value-def;
                    }
                    keys[seen++] = x.code;
                }
            }
            for (int a = 0; a < 3; ++a) {
                for (int b = 0; b < a; ++b) if (alt[a]+alt[b] > -45) {
                    Orders move = variants[a];
                    move.cmd[b] = variants[b].cmd[b];
                    menu[p].add(move);
                }
            }
        }
    }
    int shortlist(const State& s, int p, int* order, int width) const {
        float score[MAX_PLANS];
        int top = 0;
        for (int k = 1; k < menu[1-p].n; ++k)
            if (freq[1-p][k] > freq[1-p][top]) top = k;
        int n = menu[p].n;
        for (int k = 0; k < n; ++k) {
            order[k] = k;
            score[k] = avg[p][k] + 50.f*freq[p][k];
        }
        std::sort(order,order+n,[&](int a,int b){ return score[a] > score[b]; });
        // Keep different outcomes, not just several encodings of the same two-step move.
        int kept = 0;
        uint64_t keys[MAX_PLANS];
        float best = score[order[0]];
        for (int h = 0; h < n && kept < width; ++h) {
            int k = order[h];
            Orders move = menu[p].options[k];
            State st = s;
            step_as(st,p,move,menu[1-p].options[top]);
            uint64_t key = 1;
            for (int a = 0; a < 3; ++a) {
                const auto& t = st.tank[p*3+a];
                int code = is_fire(move.cmd[a]) ? 500+move.cmd[a] : t.pos;
                key = key * 4093 + code*7 + t.hp;
                const auto& enemy = st.tank[(1-p)*3+a];
                key = key * 4093 + enemy.pos*7 + enemy.hp;
            }
            bool seen = false;
            for (int t = 0; t < kept; ++t) seen |= keys[t] == key;
            if (seen && freq[p][k] < 0.1f) continue;
            if (kept >= 3 && score[k] < best - 100) break;
            keys[kept] = key;
            order[kept++] = k;
        }
        return kept;
    }

    // Reduced simultaneous-move games at successive turns. All replies use
    // the same root-relative score, so the cost of preparing a shot or waiting
    // for a wall to fall is traded against the payoff on the next turn.
    bool deepen(const State& s, Matrix& result, int width, int depth) const {
        int ord[2][MAX_PLANS];
        for (int p = 0; p < 2; ++p) {
            int n = shortlist(s,p,ord[p],width);
            result.menu[p].n = n;
            for (int k = 0; k < n; ++k) result.menu[p].options[k] = menu[p].options[ord[p][k]];
        }
        for (int a = 0; a < result.menu[0].n; ++a) {
            for (int b = 0; b < result.menu[1].n; ++b) {
                State child = s;
                step(child,result.menu[0].options[a],result.menu[1].options[b]);
                float val = pay[ord[0][a]][ord[1][b]];
                if (!child.done) {
                    if (budget_left() < 5.5 || WallClock::now() >= replyDeadline) return false;
                    // The second search narrows the root menu selected in the
                    // first. Its orders index exactly the solved child matrices.
                    static Matrix children[SEARCH_WIDTH][SEARCH_WIDTH];
                    Matrix scratch;
                    float future;
                    if (depth > 2) {
                        auto& response = children[ord[0][a]][ord[1][b]];
                        Matrix more;
                        if (!response.deepen(child,more,2,depth-1)) return false;
                        future = more.solve(30);
                    } else {
                        Matrix& response = s.turn == root->turn ? children[a][b] : scratch;
                        response.build(child,s.turn == root->turn ? 5 : 3);
                        future = response.solve(34);
                    }
                    val += (depth == 3 ? 0.63f : 0.76f) * (future - val);
                }
                result.pay[a][b] = val;
            }
        }
        return true;
    }
    Orders choose(int p) {
        int best = 0;
        for (int i = 1; i < menu[p].n; ++i)
            if (freq[p][i] > freq[p][best]) best = i;
        return menu[p].options[best];
    }
};

void start() {
    for (int c = 0; c < CELLS; ++c) {
        X[c] = cell_x(c);
        Y[c] = cell_y(c);
        if (X[c] >= 0 && X[c] < 15 && Y[c] >= 0 && Y[c] < 15)
            cells[Y[c]*15+X[c]] = c;
    }
    for (int c : cells) for (int z : cells) {
        md[c][z] = std::abs(X[c]-X[z])+std::abs(Y[c]-Y[z]);
        dir[c][z] = c == z ? -1 : X[c] == X[z] ? (c < z ? DOWN : UP) :
                    Y[c] == Y[z] ? (c < z ? RIGHT : LEFT) : -1;
    }
    std::fill_n(oldTask,6,-1);
    std::memset(trace,0,sizeof(trace));
    std::memset(quiet,0,sizeof(quiet));
    oldHP[0] = oldHP[1] = 24;
}

Orders think(const State& s, int me) {
    // The referee also has a wall-time backstop. If scheduling stalls,
    // return the last fully solved matrix rather than start another child.
    int wallLimit = s.turn == 0 ? BUDGET_WALL_FIRST_MS : BUDGET_WALL_TURN_MS;
    replyDeadline = WallClock::now() + std::chrono::milliseconds(wallLimit / 2);
    root = &s;
    timeLeft = 300-s.turn;
    // Stars spawning at the end of turn 10 are first collected on turn 11.
    supplyIn = (30 - s.turn % 20) % 20 + 1;
    for (int p = 0; p < 2; ++p) {
        quiet[p] = oldHP[1-p] == s.base_hp[1-p] ? quiet[p]+1 : 0;
    }
    for (int p = 0; p < 2; ++p) oldHP[p] = s.base_hp[p];
    for (int i = 0; i < 6; ++i) {
        repeats[i] = 0;
        if (!s.tank[i].alive) std::fill_n(trace[i],16,0);
        for (int h = 1; h <= 10; ++h) repeats[i] += trace[i][(s.turn+16-h)%16] == s.tank[i].pos;
        trace[i][s.turn%16] = s.tank[i].pos;
    }
    prepareFields(s);
    assign(s,0);
    assign(s,1);
    prepareEval(s);
    Matrix m;
    m.build(s,10);
    m.solve(100);
    Matrix result;
    if (m.deepen(s,result,SEARCH_WIDTH,2)) {
        result.solve(96);
        // Extend only contested positions. Keep the complete two-turn result
        // as a fallback if the narrower three-turn search runs out of time.
        bool contact = false;
        for (int i = 0; i < 3; ++i) if (s.tank[i].alive)
            for (int j = 3; j < 6; ++j) if (s.tank[j].alive)
                if (md[s.tank[i].pos][s.tank[j].pos] <= 4) contact = true;
        if (budget_left() > 19 && (contact || min(s.base_hp[0],s.base_hp[1]) <= 4)) {
            Matrix extended;
            if (result.deepen(s,extended,6,3)) {
                extended.solve(96);
                return extended.choose(me);
            }
        }
        return result.choose(me);
    }
    return m.choose(me);
}
} // namespace player

void init(const tank::State&, int) { player::start(); }
tank::Orders decide(const tank::State& s, int me) { return player::think(s,me); }
