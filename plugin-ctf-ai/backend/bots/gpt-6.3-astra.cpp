// Multi-team CTF, standard C++20. Only the supplied game stream is used.
// Positions are row-major cell indices; hp is converted to remaining hits.
// The planner first assigns jobs, then compares the joint moves/actions
// under several independently predicted opponent policies.
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>
using namespace std;

constexpr int Teams = 15, Units = 3 * Teams, Cells = 49 * 49, Flags = 8;
constexpr int Far = 120;
constexpr int Pickup = -2, Drop = -3, Wait = -1;
constexpr char MoveName[] = "SUDLR";

struct Unit {
    int pos = -1, hp = 0, flag = -1, respawn = -1;
    bool immune = false;
    int life() const { return (hp + 33) / 34; }
    bool carrying() const { return flag >= 0; }
};

struct Flag {
    int pos = -1, holder = -1, due = -1;
};

struct Order {
    int dir = 0, act = Wait;
};
using Orders = array<Order, 3>;

struct State {
    int turn, score[Teams], hit[Units];
    Unit u[Units];
    Flag f[Flags];
};

struct Board {
    int n, size, count, nf, limit, center;
    int base[Teams], spot[Teams + 1];
    array<int, 9> spawn[Teams];
    int adj[Cells][5];
    bool open[Cells];
    unsigned char dist[Cells][Cells], back[Teams][Cells];

    int at(int x, int y) const { return x < 0 ? -1 : y * size + x; }
    int dx(int a, int b) const { return abs(a % size - b % size); }
    int dy(int a, int b) const { return abs(a / size - b / size); }
    int man(int a, int b) const { return dx(a,b) + dy(a,b); }

    void init(const vector<string>& rows) {
        count = size * size;
        center = count / 2;
        nf = max(2, (n + 1) / 2);
        int step[] = {0, -size, size, -1, 1};
        for (int i = 0; i < count; ++i)
            open[i] = rows[i / size][i % size] == '.';
        for (int i = 0; i < count; ++i)
            for (int d = 0; d < 5; ++d)
                adj[i][d] = open[i] && open[i + step[d]] ? i + step[d] : i;

        // Distance <= 2 is also the exact line-of-attack test, including corners.
        int q[Cells];
        for (int i = 0; i < count; ++i) {
            if (!open[i]) continue;
            auto* row = dist[i];
            fill_n(row, count, Far);
            row[i] = 0;
            q[0] = i;
            int end = 1;
            for (int h = 0; h < end; ++h) {
                int a = q[h];
                for (int d = 1; d <= 4; ++d) {
                    int b = adj[a][d];
                    if (row[b] == Far) {
                        row[b] = row[a] + 1;
                        q[end++] = b;
                    }
                }
            }
        }
        for (int t = 0; t < n; ++t) {
            int b = base[t];
            for (int k = 0; k < 9; ++k)
                spawn[t][k] = b + size * (k / 3 - 1) + k % 3 - 1;
            auto key = [&](int p) {
                return pair(man(p, center), dx(p,b) + 2 * dy(p,b));
            };
            stable_sort(spawn[t].begin(), spawn[t].end(),
                        [&](int x, int y) { return key(x) < key(y); });
            fill_n(back[t], count, Far);
            for (int p : spawn[t])
                for (int i = 0; i < count; ++i)
                    back[t][i] = min(back[t][i], dist[p][i]);
        }
    }

    void beginTurn(State& g) const {
        bool used[Cells] = {};
        for (int i = 0; i < 3*n; ++i) {
            Unit& a = g.u[i];
            a.immune = false;
            if (a.pos >= 0) used[a.pos] = true;
        }
        for (int i = 0; i < 3*n; ++i) {
            Unit& a = g.u[i];
            if (a.pos >= 0 || a.respawn > g.turn) continue;
            for (int p : spawn[i / 3]) {
                if (used[p]) continue;
                used[p] = true;
                a = {p, 100, -1, -1, true};
                break;
            }
        }
        // A returning flag's new location isn't visible until the following turn.
        for (int i = 0; i < nf; ++i)
            if (g.f[i].due == g.turn) g.f[i].pos = -1;
    }
};

bool readTurn(Board& b, State& g, int& team) {
    string token;
    int k;
    while (cin >> token) {
        if (token == "INIT") {
            cin >> b.n >> team >> b.size >> b.limit;
            for (int i = 0; i < 5; ++i) cin >> k;
            cin >> token;
            vector<string> rows(b.size);
            for (auto& r : rows) cin >> r;
            cin >> token >> k;
            auto readPos = [&]() { int x,y; cin >> x >> y; return b.at(x,y); };
            for (int i = 0; i < k; ++i) b.base[i] = readPos();
            cin >> token >> k;
            for (int i = 0; i < k; ++i) b.spot[i] = readPos();
            b.init(rows);
        } else if (token == "TURN") {
            cin >> g.turn;
        } else if (token == "SCORE") {
            for (int i = 0; i < b.n; ++i) cin >> g.score[i];
        } else if (token == "UNITS") {
            cin >> k;
            for (int i = 0; i < k; ++i) {
                int id,t,x,y;
                cin >> token >> id >> t >> x >> y;
                auto& a = g.u[id];
                cin >> a.hp >> a.flag >> a.respawn;
                a.pos = b.at(x,y);
            }
        } else if (token == "FLAGS") {
            cin >> k;
            for (int i = 0; i < k; ++i) {
                int id,x,y;
                string status;
                cin >> token >> id >> status >> x >> y;
                auto& f = g.f[id];
                cin >> f.holder >> f.due;
                f.pos = b.at(x,y);
            }
        } else if (token == "EVENTS") {
            cin >> k;
            string line;
            fill_n(g.hit,3*b.n,-1);
            for (int i = 0; i < k; ++i) {
                string type;
                cin >> token >> type;
                if (type == "attack") {
                    int from,to;
                    cin >> from >> to;
                    g.hit[from] = to;
                }
                getline(cin,line);
            }
        } else if (token == "END") return true;
    }
    return false;
}

constexpr int Models = 4;

struct Memory {
    int bestGap[3] = {Far,Far,Far}, stuck[3] = {};
    int delay[3] = {}, flagId[3] = {-1,-1,-1};
    int predictPos[Models][Units] = {};
    int predictShot[Models][Units] = {};
    int forecastTurn[Teams] = {};
    float fit[Teams][Models] = {};
    int last[Units], before[Units], target[3], stall[3];
    uint32_t seed = 0;
    Memory() {
        fill_n(last, Units, -1);
        fill_n(before, Units, -1);
        fill_n(target, 3, -1);
        fill_n(stall, 3, 0);
    }
    float noise() {
        seed = seed * 1664525u + 1013904223u;
        return float(seed >> 8) / 16777216;
    }
};

struct Params {
    float group = 1, aggression = 1, defense = 1, pickup = 1, reach = 1;
    float chase = 1, cover = 1, pace = 1, focus = 1, escape = 1;
    float position = 1, predictWeight = 1, zone = 1, assist = 1, share = 1;
    float regroup = 1, guardOffset = 1, pressure = 1, channel = 1, block = 1;
    float model = .65f, modelRisk = .55f, surround = 1, sticky = 1, bounce = 1;
    float secure = .7f, adapt = .75f;
    float delivery = 1, caution = 1, release = 1, screen = 1, carrierAttack = 1;
    float expand = 1, contest = 1, sprint = 1, respawnPickup = 1;
    float learnShots = 1, sensitivity = 1, learnedRisk = 1, correlation = 1;
    float threat = 1, secureKill = 1, finish = 1;
    float reserve = 1, screenLane = 1, predictSpawn = 1, escortBias = 1;
    float push = 1, momentum = 1, lostRace = 1, preposition = 1;
    float insist = 1, rally = 1, contestBalance = 1, rescue = 1, fragile = 1;
};

// Profiles are indexed by arena size. Duels reward contesting every point;
// in bigger fields preserving the local numbers advantage matters more.
Params profile(int teams) {
    auto bySize = [teams](float duel, float small, float medium, float large) {
        if (teams == 2) return duel;
        if (teams <= 5) return small;
        if (teams <= 10) return medium;
        return large;
    };
    Params p;
    p.group = bySize(0.32f, 0.633f, 0.529f, 0.492f);
    p.aggression = bySize(1.08f, 0.707f, 0.67f, 0.636f);
    p.defense = bySize(1.04f, 1.26f, 1.19f, 1.2f);
    p.pickup = bySize(0.8f, 1.916f, 1.967f, 2.158f);
    p.reach = bySize(0.79f, 0.903f, 0.837f, 0.779f);
    p.chase = bySize(1.08f, 0.497f, 0.615f, 0.666f);
    p.cover = bySize(1.18f, 1.42f, 1.245f, 1.29f);
    p.pace = bySize(0.88f, 1.3f, 1.309f, 1.261f);
    p.focus = bySize(0.19f, 0.59f, 0.59f, 0.59f);
    p.escape = bySize(1.08f, 0.38f, 0.38f, 0.38f);
    p.position = bySize(0.74f, 1.432f, 1.18f, 1.041f);
    p.predictWeight = bySize(0.73f, 0.89f, 0.89f, 0.89f);
    p.zone = bySize(0.8f, 0.869f, 0.941f, 1.015f);
    p.assist = bySize(1.03f, 1.001f, 1.289f, 1.399f);
    p.share = bySize(1.06f, 1.01f, 1.01f, 1.01f);
    p.regroup = bySize(0.93f, 1.38f, 1.38f, 1.38f);
    p.guardOffset = bySize(1.0f, 0.55f, 0.0f, 0.0f);
    p.pressure = bySize(0.0f, 2.16f, 2.312f, 2.37f);
    p.channel = bySize(1.0f, 0.67f, 0.67f, 0.67f);
    p.block = bySize(1.6f, 0.74f, 0.74f, 0.74f);
    p.model = bySize(0.91f, 0.93f, 0.93f, 0.91f);
    p.modelRisk = bySize(0.97f, 0.943f, 0.939f, 0.907f);
    p.surround = bySize(0.66f, 0.45f, 0.45f, 0.45f);
    p.sticky = bySize(0.57f, 0.611f, 0.453f, 0.391f);
    p.bounce = bySize(1.0f, 0.58f, 0.58f, 0.58f);
    p.secure = bySize(0.9f, 0.646f, 0.614f, 0.608f);
    p.adapt = bySize(0.94f, 0.99f, 0.99f, 0.99f);
    p.delivery = bySize(0.4f, 1.62f, 1.62f, 1.62f);
    p.caution = bySize(1.0f, 0.66f, 0.66f, 0.66f);
    p.release = bySize(0.5f, 1.55f, 1.55f, 1.55f);
    p.screen = bySize(0.9f, 0.8f, 0.8f, 0.8f);
    p.carrierAttack = bySize(1.0f, 1.126f, 0.896f, 0.901f);
    p.expand = bySize(1.0f, 1.33f, 1.15f, 1.15f);
    p.contest = bySize(1.0f, 0.93f, 0.93f, 0.93f);
    p.sprint = bySize(1.0f, 1.07f, 1.07f, 1.07f);
    p.respawnPickup = bySize(1.0f, 1.05f, 1.05f, 1.05f);
    p.learnShots = 0.95f;
    p.sensitivity = bySize(1.17f, 1.117f, 1.132f, 1.161f);
    p.learnedRisk = bySize(0.9f, 1.0f, 1.0f, 1.0f);
    p.correlation = 0.88f;
    p.threat = bySize(0.7f, 1.0f, 1.0f, 1.0f);
    p.secureKill = bySize(0.48f, 0.66f, 0.66f, 0.66f);
    p.finish = bySize(1.27f, 1.0f, 1.0f, 1.0f);
    p.reserve = bySize(0.0f, 0.12f, 0.12f, 0.12f);
    p.screenLane = bySize(0.0f, 0.0f, 1.36f, 1.25f);
    p.predictSpawn = bySize(0.0f, 0.0f, 1.2f, 1.28f);
    p.escortBias = bySize(0.0f, 0.72f, 0.74f, 0.61f);
    p.push = bySize(1.0f, 1.357f, 1.249f, 1.238f);
    p.momentum = bySize(1.0f, 1.4f, 1.4f, 1.4f);
    p.lostRace = bySize(0.0f, 0.22f, 0.22f, 0.22f);
    p.preposition = bySize(1.0f, 1.6f, 1.6f, 1.6f);
    p.insist = bySize(0.2f, 0.4f, 0.62f, 0.633f);
    p.rally = bySize(0.0f, 0.4f, 0.66f, 0.66f);
    p.contestBalance = bySize(0.0f, 0.69f, 0.69f, 0.69f);
    p.rescue = bySize(0.0f, 1.0f, 1.0f, 1.0f);
    p.fragile = bySize(0.0f, 1.0f, 1.0f, 1.0f);
    return p;
}

struct Goal {
    int p = -1;
    float value = 0;
    float backup = 0;
    int chase = -1;
};

struct Shot {
    int id = -1;
    float prob = 0, value = 0;
};

struct Option {
    int dir, p, act = Wait;
    float score = 0, pickup = 0;
    float threat[Units] = {};
    float range[Units] = {};
    float attention[Units] = {};
    unsigned char outcomes[Units] = {};
    float moved = 1;
    Shot shots[3];
    int num = 0;

    // With three shooters there can be at most two teammates competing
    // for the same last hit. Retain alternatives to avoid overkill.
    void consider(int id, float prob, float value) {
        range[id] = prob;
        int idx = num;
        while (idx > 0 && shots[idx-1].value < value) {
            if (idx < 3) shots[idx] = shots[idx-1];
            --idx;
        }
        if (idx < 3) {
            shots[idx] = {id,prob,value};
            num = min(3,num+1);
        }
    }
};

struct Enemy {
    float moves[5] = {};
    float attention = 1, value = 1;
};

struct Player {
    using Clock = chrono::steady_clock;
    Clock::time_point started;
    bool lowTime(int ms) const {
        return Clock::now()-started >= chrono::milliseconds(ms);
    }

    const Board& b;
    const State& g;
    int me;
    Memory& mem;
    Params par;
    const unsigned char (*dist)[Cells];
    const unsigned char* home;
    int first, mine, remaining, guard;
    vector<int> live, close, active;
    int owner[Cells], ground[Cells];
    bool returning[Cells] = {};
    int numReturn = 0;
    Goal goals[3][Flags+2], goal[3];
    Enemy enemy[Units];
    Option opt[3][5];
    int options[3] = {};
    bool screening[3] = {};

    Player(const Board& board, const State& state, int team, Memory& m, Params p = {})
        : b(board), g(state), me(team), mem(m), par(p),
          dist(b.dist), home(b.back[team]), first(3 * me),
          mine(b.spot[me]), remaining(b.limit - g.turn + 1) {}

    const Unit& us(int k) const { return g.u[first + k]; }

    void prepare() {
        if (remaining < 24 && remaining > 0 && b.n > 2) {
            float late = min(1.f, (24-remaining)/12.f);
            par.delivery += 1.5f*late;
            par.cover *= 1 + .48f*late;
            par.zone *= 1 - .54f*late;
        }
        if (g.turn == 1) mem.seed = (me + 932) * 112003u + b.n;
        for (int k = 0; k < 3; ++k) {
            int last = mem.last[first+k];
            if (!us(k).carrying() || mem.flagId[k] != us(k).flag || last < 0) mem.delay[k] = 0;
            else if (home[us(k).pos] >= home[last]) mem.delay[k] += 1+home[us(k).pos]-home[last];
            else mem.delay[k] = max(0,mem.delay[k]-1);
            mem.flagId[k] = us(k).flag;
        }
        fill_n(owner, b.count, -1);
        fill_n(ground, b.count, -1);
        for (int i = 0; i < 3*b.n; ++i) {
            int p = g.u[i].pos;
            if (p < 0) continue;
            owner[p] = i;
            if (i/3 == me) {
                if (!g.u[i].carrying()) active.push_back(i-first);
            } else {
                live.push_back(i);
                for (int k = 0; k < 3; ++k) {
                    if (us(k).pos >= 0 && dist[p][us(k).pos] <= 7) {
                        close.push_back(i);
                        break;
                    }
                }
            }
        }
        for (int i = b.n; i >= 0; --i) returning[b.spot[i]] = true;
        for (int i = b.nf-1; i >= 0; --i) {
            auto f = g.f[i];
            if (f.pos >= 0) {
                ground[f.pos] = i;
                if (f.due < 0) returning[f.pos] = false;
            }
            if (f.due == g.turn) ++numReturn;
        }
        guard = mine;
        int steps = b.n == 2 ? 3 : int(round(par.guardOffset * (b.n < 6 ? 2 : 1)));
        for (int s = 0; s < steps; ++s) {
            int next = guard;
            for (int v : b.adj[guard]) {
                if (dist[v][b.center] < dist[guard][b.center] &&
                    b.dx(v,b.center) * b.dx(v,b.center) + b.dy(v,b.center) * b.dy(v,b.center)
                    < b.dx(next,b.center) * b.dx(next,b.center) + b.dy(next,b.center) * b.dy(next,b.center))
                    next = v;
            }
            guard = next;
        }
    }

    float rivalPriority(int t) const {
        if (b.n == 2 || remaining > 45) return 1;
        // The last few captures only change pairwise results for neighbors
        // in the standings. Use carried flags as fractional points.
        float margin = g.score[t] - g.score[me];
        for (int i = 0; i < b.nf; ++i) {
            int id = g.f[i].holder;
            if (id < 0 || id/3 == t) continue;
            if (id/3 == me && home[g.u[id].pos] <= remaining) margin -= .68f;
        }
        float weight = clamp((46-remaining)/28.0f,0.f,1.f);
        float swing = clamp(1.05f-abs(margin+.5f)*.74f,-.75f,.85f);
        return 1+weight*swing;
    }


    // A neighboring base can send a fresh interceptor across our route.
    // Project the unit's spawn time onto the return lane before the carrier
    // commits, so an escort can get in front rather than chasing from behind.
    struct Lane {
        int intercept = -1;
        float severity = 0;
    } lane[3];

    void scoutLanes() {
        if (b.n < 6) return;
        for (int k = 0; k < 3; ++k) if (us(k).carrying()) {
            int p = us(k).pos;
            int path[9] = {p};
            int length = min(8,int(home[p]));
            for (int i = 1; i <= length; ++i) {
                int prev = path[i-1], best = prev;
                for (int v : b.adj[prev]) {
                    if (home[v] >= home[prev]) continue;
                    if (best == prev || max(b.dx(v,b.base[me]),b.dy(v,b.base[me])) <
                        max(b.dx(best,b.base[me]),b.dy(best,b.base[me]))) best = v;
                }
                path[i] = best;
            }
            for (int j = 0; j < b.n*3; ++j) {
                if (j/3 == me || g.u[j].carrying()) continue;
                int v = g.u[j].pos;
                int wait = 0;
                if (v < 0) {
                    wait = max(0,g.u[j].respawn-g.turn);
                    v = b.spawn[j/3][0];
                }
                if (wait+dist[v][p] > 2*length+2 || home[v] > home[p]+1) continue;
                for (int s = 1; s <= length; ++s) {
                    if (s <= wait+1 || dist[v][path[s]]+wait > s+2) continue;
                    float severity = (9.0f-s)*.15f;
                    if (s+us(k).life()-1 > home[p]) severity *= .48f;
                    if (wait) severity *= .81f;
                    if (severity > lane[k].severity) {
                        int x = path[s];
                        for (int y : b.adj[path[s]])
                            if (dist[y][v] < dist[x][v]) x = y;
                        lane[k] = {x,severity};
                    }
                    break;
                }
            }
        }
    }

    bool needScreen(int k) const {
        if (b.n < 5) return false;
        for (int h = 0; h < 3; ++h) {
            if (!us(h).carrying() || h == k) continue;
            int p = us(h).pos;
            if (home[p] <= 2 || dist[p][us(k).pos] > 9) continue;
            if (lane[h].severity * par.screenLane > .61f) return true;
            int danger = 0;
            for (int j : live) if (!g.u[j].carrying()) {
                int v = g.u[j].pos;
                if (dist[v][p] <= 3 || (dist[v][p] <= 7 && home[v] < home[p]))
                    ++danger;
            }
            if (danger && (active.size() <= 1 || danger > 1 || mem.delay[h] >= 1))
                return true;
        }
        return false;
    }
    // Cut across the next few steps instead of following a vacated square.
    Goal intercept(int k, int id) const {
        const Unit& h = g.u[id];
        int a = us(k).pos, t = id/3, p = h.pos;
        int d = dist[a][p], best = Far, cut = p;
        float merit = -100;
        const auto* dest = b.back[t];
        if (d > 16 || d > 2 * dest[p] + 2) return {};
        int route[9] = {p};
        int steps = min(8, int(dest[p]));
        for (int s = 1; s <= steps; ++s) {
            int v = route[s-1], next = v;
            for (int x : b.adj[v]) {
                if (dest[x] >= dest[v]) continue;
                if (next == v || dist[x][a] > dist[next][a] ||
                    (dist[x][a] == dist[next][a] && x-v == p-mem.last[id]))
                    next = x;
            }
            route[s] = next;
            int eta = dist[a][next];
            if (eta <= s + 2 && best == Far) best = s;
            float worth = -float(max(eta-2,s)) - 0.24f*abs(eta-s-1);
            if (worth > merit) { merit = worth; cut = next; }
        }
        if (best == Far) {
            if (d > 5) return {};
            best = 6;
        }
        int support = 0, rival = 0;
        for (int i = 0; i < b.n*3; ++i) {
            const Unit& v = g.u[i];
            if (v.pos < 0 || v.carrying() || i == first+k || dist[v.pos][p] > 4) continue;
            if (i/3 == t) ++rival;
            else ++support;
        }
        float respawnPickup = best + (h.life()-1) / (1.0f + min(2,support));
        float value = 16.5f - 1.18f*d - 1.5f*max(0,best-1)
                      - 0.95f*max(0,home[cut]-home[mine]) - rival;
        if (b.n == 2) value += 6;
        if (respawnPickup > dest[p]+0.4f) value -= 9;
        if (best > steps || best > remaining) value -= 7;
        if (dest[p] <= 3 && best == 1 && h.life() <= dest[p]+support) value += 4;
        if (remaining < 20 && abs(g.score[t]-g.score[me]) <= 1 && dest[p] <= remaining) value += 6;
        value *= rivalPriority(t);
        return {cut, value * par.chase, 0.52f, id};
    }

    Goal flagGoal(int k, int i) const {
        const auto& f = g.f[i];
        const Unit& a = us(k);
        if (f.holder >= 0) {
            int id = f.holder;
            if (id/3 != me) return intercept(k,id);
            int p = g.u[id].pos, d = dist[a.pos][p];
            if (d > 11 || d > home[p]+3 || home[p] <= 1) return {};
            float best = 0;
            int closest = p;
            for (int j : live) {
                int v = g.u[j].pos;
                if (g.u[j].carrying()) continue;
                int gap = dist[p][v], away = home[v]-home[p];
                if (gap > 9 || gap > 2*home[p]+2) continue;
                // A potential interceptor on the homeward path is more
                // urgent than a closer pursuer who is already behind.
                if (gap >= 3 && away >= gap-1) continue;
                float urgency = 22 - 1.5f*gap - 1.45f*max(0,away)
                                - 1.1f*max(0,dist[a.pos][v]-3) - 0.55f*d;
                if (gap >= 4 && away >= 0) urgency -= 5;
                if (gap <= 2) urgency += 1.45f*par.rescue;
                if (gap <= 2) urgency += 3;
                if (urgency > best) { best = urgency; closest = v; }
            }
            const Lane& ahead = lane[id-first];
            if (ahead.intercept >= 0) {
                float escort = 17.5f*ahead.severity*par.screenLane - .9f*max(0,d-4);
                if (escort > best) {
                    best = escort;
                    closest = ahead.intercept;
                }
            }
            if (screening[k] && best > 0) best += 6.0f*par.escortBias;
            return {closest, best*par.cover, 0.64f, -1};
        }
        if (f.pos < 0) return {};
        int p = f.pos, d = max(1, int(dist[a.pos][p]));
        if (f.due >= 0 && d > f.due-g.turn) return {};
        if (d+home[p] > remaining && b.n > 2 && remaining < 25) return {};
        int near = Far, second = Far, closest = -1;
        for (int j : live) {
            const Unit& v = g.u[j];
            if (v.carrying()) continue;
            int eta = max(1, int(dist[v.pos][p]));
            if (eta < near) {
                second = near;
                near = eta;
                closest = j;
            } else second = min(second, eta);
        }
        int margin = near - d;
        float reach = 1.0f / par.reach;
        float value = (b.n == 2 ? 20.0f : 16.0f) -
            reach * (d + 0.86f*max(0,home[p]-home[mine]) + 0.35f*max(0,dist[p][mine]-6));
        value += 1.35f*clamp(margin,-5,4) + 0.52f*(a.life()-2);
        if (d == 1 && a.pos == p) value += 2;
        if (remaining <= home[p] + d + 5 && remaining >= home[p]+d) value += 10;
        if (margin >= -2 && margin <= 2 && b.n > 2) {
            int ours = 0;
            for (int h : active) if (dist[us(h).pos][p] <= d+2) ++ours;
            int theirs = 0;
            for (int j : live)
                if (!g.u[j].carrying() && dist[g.u[j].pos][p] <= d+2) ++theirs;
            value += par.contestBalance * clamp(ours-theirs,-3,2);
        }
        if (margin < -2 && second >= near+3) value -= 6;
        if (margin < 0 && second <= near+2 && closest >= 0) {
            // If rival teams meet first, they may fight over it for several turns.
            bool contested = false;
            for (int j : live)
                if (j/3 != closest/3 && dist[g.u[j].pos][p] <= near+2) contested = true;
            if (contested) value += min(5, -margin);
        }
        if (mem.target[k] == i) value += 1.5f*par.momentum;
        if (screening[k]) value -= 6.8f*par.escortBias;
        if (b.n > 2 && f.due < 0) {
            if (margin < -2 && closest >= 0 && b.back[closest/3][a.pos] >= b.back[closest/3][p]+1)
                value -= 4.8f*par.lostRace;
        }
        float help = clamp(0.66f - 0.14f*max(0,near-d-1) - 0.07f*max(0,d-near-2), 0.07f, 0.66f);
        if (second <= d+2) help += 0.13f;
        return {p, value, help, -1};
    }


    // Opportunity cost of moving a second or third player away from
    // the places where the next wave of flags can appear.
    float extraRunner(const Goal& z, int k, int rank) const {
        if (!rank) return z.value;
        float value = z.value * z.backup * (rank == 2 ? 0.74f : 1.0f);
        if (b.n == 2 || z.value <= 0) return value;
        float cost = .72f + .31f*max(0,dist[us(k).pos][z.p]-2)
                          + .44f*max(0,home[z.p]-home[mine]-1);
        return value - cost*par.reserve;
    }

    // Up to 3 runners and 8 flags. Score the best ETA once, and additional
    // teammates only for their support value when the pickup is contested.
    void assign() {
        int idle = b.nf;
        int best[3] = {idle,idle,idle};
        int ids[3][Flags+1], cnt[3] = {};
        for (int k = 0; k < 3; ++k) {
            ids[k][cnt[k]++] = idle;
            goals[k][idle] = {guard,0,0,-1};
            if (us(k).pos < 0 || us(k).carrying()) continue;
            for (int i = 0; i < idle; ++i) {
                Goal z = flagGoal(k,i);
                goals[k][i] = z;
                if (z.value > 0.1f && z.p >= 0) ids[k][cnt[k]++] = i;
            }
        }
        float bestValue = -1e9f;
        for (int i = 0; i < cnt[0]; ++i)
        for (int j = 0; j < cnt[1]; ++j)
        for (int l = 0; l < cnt[2]; ++l) {
            int choice[] = {ids[0][i],ids[1][j],ids[2][l]};
            float value = 0;
            for (int k : active) {
                int id = choice[k];
                auto& z = goals[k][id];
                int order = 0;
                for (int h : active) if (choice[h] == id &&
                    (goals[h][id].value > z.value ||
                    (goals[h][id].value == z.value && h < k))) ++order;
                value += extraRunner(z,k,order);
                if (id == idle) continue;
                for (int h : active) if (h < k && choice[h] != id && choice[h] != idle) {
                    const auto& other = goals[h][choice[h]];
                    float fight = min(1.0f,z.backup + other.backup);
                    value -= par.group * fight * min(6.0f,0.85f*max(0,dist[z.p][other.p]-2));
                }
            }
            if (value > bestValue) {
                bestValue = value;
                copy_n(choice,3,best);
            }
        }
        for (int k = 0; k < 3; ++k) {
            goal[k] = goals[k][best[k]];
            int gap = us(k).pos >= 0 ? dist[us(k).pos][goal[k].p] : Far;
            if (best[k] == idle || best[k] != mem.target[k] || gap < mem.bestGap[k]) {
                mem.bestGap[k] = gap;
                mem.stuck[k] = 0;
            } else ++mem.stuck[k];
            mem.target[k] = best[k];
        }
    }

    void predict(int id) {
        Enemy& e = enemy[id];
        const Unit& u = g.u[id];
        int p = u.pos, t = id/3;
        int target = -1, best = Far;
        int other = Far, nearest = Far;
        for (int j : live) {
            if (j == id) continue;
            int d = dist[p][g.u[j].pos];
            if (j/3 != t) other = min(other,d);
        }
        for (int k = 0; k < 3; ++k) {
            if (us(k).pos < 0 || us(k).immune) continue;
            int d = dist[p][us(k).pos];
            nearest = min(nearest,d);
            int merit = 2*d + us(k).life() - 4*us(k).carrying();
            if (merit < best) { best = merit; target = k; }
        }
        int aim = -1;
        int cost = Far;
        for (int i = 0; i < b.nf; ++i) {
            const Flag& f = g.f[i];
            int x = f.pos;
            if (f.holder >= 0 && f.holder/3 != t) x = g.u[f.holder].pos;
            if (x < 0) continue;
            int merit = dist[p][x] * 2 + b.back[t][x]/2;
            if (merit < cost) { cost = merit; aim = x; }
        }
        float sum = 0;
        for (int m = 0; m < 5; ++m) {
            int x = b.adj[p][m];
            if (m && x == p) continue;
            float w = m == 0 ? -0.45f : 0;
            if (u.carrying()) w += 2.35f*(b.back[t][p]-b.back[t][x]);
            else {
                if (aim >= 0) w += (dist[p][aim] <= 2 ? 1.55f : 0.87f)*(dist[p][aim]-dist[x][aim]);
                if (target >= 0 && nearest <= 4 && other >= nearest-1) {
                    const auto& a = us(target);
                    float chase = a.carrying() ? 1.8f : (nearest <= 2 ? 0.78f : 0.42f);
                    w += chase*(dist[p][a.pos]-dist[x][a.pos]);
                }
            }
            if (x != p && owner[x] >= 0) w -= 0.65f;
            if (mem.last[id] >= 0 && x != p && p-mem.last[id] == x-p) w += 0.53f;
            if (mem.last[id] == x && p != x) w -= 0.50f;
            if (u.carrying()) for (int k : active) {
                int d = dist[x][us(k).pos];
                if (d <= 3) w -= 0.65f*(4-d);
            }
            e.moves[m] = exp(w);
            sum += e.moves[m];
        }
        for (float& r : e.moves) r /= sum;
        e.attention = other <= 2 ? (nearest <= 2 ? 0.73f : 0.48f) : (other <= 4 ? 0.87f : 1.0f);
        e.value = 1.0f;
        if (u.carrying()) {
            int left = b.back[t][p];
            e.value = 1.38f*par.carrierAttack + (b.n == 2 ? 0.9f : 0);
            if (left <= 3 && left >= u.life()) e.value += 1.0f;
            if (left <= 2) {
                int attackers = 0;
                for (int h : active) if (dist[us(h).pos][p] <= 4) ++attackers;
                if (left*attackers >= u.life()) e.value += par.finish*2.2f;
                if (left*attackers < u.life()) e.value *= max(.28f,1.f-par.finish*.53f);
            }
            if (other <= 2 && nearest > 2) e.value *= 0.76f;
            e.value *= rivalPriority(t);
            if (left > remaining) e.value *= 0.25f;
            if (remaining < 18 && left <= remaining && abs(g.score[me]-g.score[t]) <= 1) e.value *= 2;
        } else {
            for (int k = 0; k < 3; ++k)
                if (us(k).carrying() && dist[p][us(k).pos] <= 5) e.value += par.screen*0.72f;
            if (aim >= 0 && dist[p][aim] <= 2) e.value += 0.12f;
        }
    }

    // Min-cost path in space-time. A pursuer can match the carrier's speed:
    // getting inside its reach cone early is much worse than crossing at home.
    void routes(int k, float result[5]) const {
        constexpr int horizon = 10;
        const Unit& u = us(k);
        int a = u.pos;
        float dp[2][Cells];
        int nearest[Cells], second[Cells];
        vector<int> region, pursuers;
        vector<pair<int,int>> spawns;
        if (b.n >= 6 && par.predictSpawn > 0) {
            for (int j = 0; j < 3*b.n; ++j) if (j/3 != me && g.u[j].pos < 0) {
                int p = b.spawn[j/3][0], t = max(0,g.u[j].respawn-g.turn);
                if (dist[p][a]+t <= 2*horizon+2) spawns.emplace_back(p,t+1);
            }
        }
        int arrival[Cells];
        for (int j : live)
            if (!g.u[j].carrying() && dist[a][g.u[j].pos] <= 2*horizon+3)
                pursuers.push_back(g.u[j].pos);
        for (int p = 0; p < b.count; ++p) {
            if (!b.open[p] || dist[a][p] > horizon) continue;
            region.push_back(p);
            int x = Far, y = Far;
            for (int v : pursuers) {
                int d = dist[v][p];
                if (d < x) { y = x; x = d; }
                else if (d < y) y = d;
            }
            int soon = Far;
            for (auto [v,t] : spawns) soon = min(soon,t+dist[v][p]);
            arrival[p] = soon;
            nearest[p] = x;
            second[p] = y;
        }
        float discount[horizon+1] = {1};
        for (int t = 1; t <= horizon; ++t) discount[t] = 0.82f*discount[t-1];
        for (int t = horizon; t > 0; --t) {
            auto risk = [t](int d) {
                if (d <= t+2) return 1.0f;
                if (d == t+3) return 0.12f;
                return 0.0f;
            };
            for (int p : region) {
                if (dist[a][p] > t) continue;
                float& cost = dp[t%2][p];
                if (home[p] == 0) {
                    cost = -12;
                    continue;
                }
                float future = home[p];
                if (t < horizon) {
                    future = 1e6f;
                    for (int x : b.adj[p]) future = min(future,1+dp[(t+1)%2][x]);
                } else if (remaining >= home[p]+t) future -= 12;
                float danger = (risk(nearest[p]) + 0.85f*risk(second[p]));
                danger += par.predictSpawn * risk(arrival[p])*.68f;
                cost = future + discount[t]*par.escape*4.2f*danger;
                if (t+home[p] > remaining) cost += 4;
            }
        }
        for (int m = 0; m < 5; ++m) result[m] = dp[1][b.adj[a][m]];
    }

    float pickupBonus(int k, int x, float incoming, float block) const {
        const Unit& a = us(k);
        if (home[x] == 0) return 120;
        if (home[x] >= remaining) return -30;
        int allies = 0;
        for (int h : active)
            if (k != h && dist[us(h).pos][x] <= 3) ++allies;
        float danger = 0;
        int minDist = Far;
        for (int id : close) {
            auto& v = g.u[id];
            if (v.carrying()) continue;
            int d = dist[x][v.pos];
            minDist = min(minDist,d);
            int ahead = home[x]-home[v.pos];
            float risk = (d <= 2 ? 1.0f : d == 3 ? 0.70f : d == 4 ? 0.20f : 0);
            if (ahead >= 1 && d <= 5) risk = max(risk, 0.75f);
            if (d == 3 && ahead == -3) risk *= 0.64f;
            if (v.life() == 1 && allies) risk *= 0.56f;
            danger += risk*enemy[id].attention;
        }
        if (minDist >= 5 && danger < 0.5f) return 18;
        float budget = min(3.0f, float(a.life())) - incoming;
        float dangerTurns = min(float(home[x]), 3.0f-0.67f*allies);
        float excess = danger*dangerTurns-budget;
        float value = 9.2f - 3.5f*danger - 3.2f*clamp(excess,-1.0f,1.5f) - 2*incoming;
        if (danger < 0.4f) value = max(value,10.0f);
        if (home[x] <= 2 && excess <= 0) value += 11;
        if (a.life() == 1 && minDist <= 4 && allies) value -= par.fragile*2.2f;
        if (remaining <= home[x] + 2) value += 12;
        if (danger > .55f && allies > 0) value += (par.contest-1)*2.25f;
        if (excess > 0 && a.life() == 1 && danger > 0.6f) value -= 5;
        return value*par.pickup*(1-0.74f*block);
    }


    // Estimate the next exchange if these two groups meet. Count fighting
    // capacity once per unit, attenuating teammates that are a fragile late.
    float combatPower(int k, int x, int id) const {
        float blue = .6f + .2f*us(k).life(), red = 0;
        int v = g.u[id].pos;
        auto weight = [](int s) {
            constexpr float contribution[] = {1,1,1,.95f,.72f,.44f,.21f,.08f};
            return s < 8 ? contribution[s] : 0.0f;
        };
        for (int h : active) if (h != k)
            blue += (.6f+.2f*us(h).life())*weight(dist[us(h).pos][v]);
        for (int j : close) {
            if (g.u[j].carrying()) continue;
            float support = j/3 == id/3 ? 1 : .47f;
            red += support * (.6f+.2f*g.u[j].life()) * weight(max(0,dist[x][g.u[j].pos]-1));
        }
        return clamp((blue-red)/max(1.f,red),-1.f,1.f);
    }


    void moveCarrier(int k, Option& o, float cost, float danger, float block) {
        const Unit& a = us(k);
        int p = a.pos, x = o.p;
        int progress = home[p]-home[x];
        int delay = mem.delay[k];
        int allies = 0, nearest = Far, front = Far;
        for (int h : active) if (dist[us(h).pos][x] <= 3) ++allies;
        for (int j : close) if (!g.u[j].carrying()) {
            int v = g.u[j].pos;
            int d = dist[v][x];
            nearest = min(nearest,d);
            if (home[v] <= home[x] || d <= 2) front = min(front,d);
        }
        o.score -= cost;
        if (home[x] == 0) {
            o.score += 110*(1-0.84f*block);
            return;
        }
        // Detour while a screen is being established, but don't let a
        // chain of incoming respawns drive us indefinitely away from home.
        float hurry = min(4.5f,.45f*delay);
        if (home[p] >= remaining-1) hurry += 9;
        o.score += par.delivery * progress * (0.52f+hurry);
        float loss = min(float(a.life()),danger)*5.1f;
        float dead = clamp(danger - a.life() + 1.0f, 0.0f, 1.0f);
        o.score -= par.caution*loss + 16*dead;
        if (progress < 0 && nearest <= 5 && !allies) o.score -= 0.5f;
        if (nearest <= 5 && allies) o.score += .64f*par.screen*allies;

        // Put the flag down before contact to free the carrier's attack.
        // A teammate can also collect it next turn if we have to fight.
        if (home[x]+2 >= remaining || home[x] < a.life() || par.release <= 0) return;
        int reach = min(5, int(1.5f+1.6f*par.release));
        bool pressure = nearest <= 2 && danger > .6f;
        bool cut = front <= reach && delay >= 2 && progress >= 0;
        bool stalled = delay >= 5 && front <= reach+1;
        if ((pressure || cut || stalled) && (allies == 0 || delay >= 5 || a.life() == 1)) {
            o.act = Drop;
            if (danger <= .5f && nearest <= 4) o.score += .75f*par.release;
        }
    }

    void buildOptions(int k) {
        const Unit& a = us(k);
        int p = a.pos;
        if (p < 0) {
            options[k] = 1;
            opt[k][0].p = -1;
            opt[k][0].dir = 0;
            return;
        }
        bool carrier = a.carrying();
        const Goal z = goal[k];
        float path[5] = {};
        if (carrier) routes(k,path);
        int nearby = 0;
        for (int h : active) if (h != k && dist[us(h).pos][p] <= 4) ++nearby;
        for (int m = 0; m < 5; ++m) {
            int x = b.adj[p][m];
            if (x == p && m) continue;
            Option& o = opt[k][options[k]++];
            o.dir = m;
            o.p = x;
            float score = 0;
            if (!carrier) {
                float pace = z.value > 0 ? (z.chase >= 0 ? 1.48f : 1.2f) : 0.75f;
                if (mem.stuck[k] >= 4) pace += par.insist*min(1.55f,.16f*(mem.stuck[k]-3));
                if (z.p == x && z.value > 0) score += 0.6f;
                if (ground[z.p] >= 0 && z.value > 0) {
                    int allies = 0;
                    for (int h : active)
                        if (h != k && dist[us(h).pos][z.p] < dist[p][z.p]) ++allies;
                    if (allies != 0) pace += .38f*par.rally;
                }
                if (z.chase < 0 && z.value > 0 && ground[z.p] >= 0) {
                    if (remaining <= home[z.p]+dist[p][z.p]+2) pace *= 2;
                    if (z.value > 13) pace *= par.sprint;
                    int eta = dist[p][z.p];
                    if (eta <= 5 && remaining <= home[z.p]+eta+1) pace += 3.4f;
                    if (eta <= 5 && (z.p == mine || home[z.p] <= home[mine]+1))
                        pace += (par.push-1)*.82f;
                }
                score += par.pace*pace*(z.value>0 ? 1.0f : par.regroup)*(dist[p][z.p]-dist[x][z.p]);
                if (z.value <= 0 && b.n > 2) {
                    float best = 0, next = 0;
                    for (int j = 0; j <= b.n; ++j) {
                        int v = b.spot[j];
                        if (v == mine || !returning[v] || dist[mine][v] > 11) continue;
                        float influence = max(0,7-dist[x][v]) * (v == b.center ? 0.65f : 1.0f);
                        if (influence > best) { next = best; best = influence; }
                        else next = max(next,influence);
                    }
                    score += par.channel * (0.42f*best + 0.18f*next);
                }
                if (numReturn && returning[x] && z.value <= 0)
                    score += par.preposition * (b.n > 5 ? .78f : 1.1f);
                if (dist[p][z.p] >= 3)
                    score -= 0.052f*max(b.dx(x,z.p),b.dy(x,z.p));
                score -= 0.12f*par.pressure*max(0,home[x]-home[mine]-1);
            }
            if (x == mem.last[first+k] && x != p) score -= 0.32f;
            if (!carrier && b.n >= 3 && b.n <= 6 && z.value <= 0)
                score += par.expand*0.76f*(dist[p][b.center]-dist[x][b.center]);
            if (x == p && x != z.p) score -= 0.08f;
            float attackRisk = 0, block = 0, otherRisk = 0;
            float support = 0, hazard = 0;
            for (int id : close) {
                const auto& u = g.u[id];
                int v = u.pos, d = dist[x][v], old = dist[p][v];
                if (d > 5) continue;
                const auto& e = enemy[id];
                float hit = 0;
                if (d <= 3) {
                    for (int j = 0; j < 5; ++j) {
                        int w = b.adj[v][j];
                        if (dist[x][w] <= 2) hit += e.moves[j];
                        if (p != x && (w == x || (x == v && w == p))) block += e.moves[j];
                    }
                }
                if (u.immune || a.immune) continue;
                if (!u.carrying()) {
                    float danger = 0;
                    if (d <= 3) {
                        float ambush = old <= 2 ? 0.70f : (d < old ? 0.36f : 0.25f);
                        float prop = clamp(par.predictWeight * (1-ambush), 0.f, 1.f);
                        danger = (prop*hit + 1-prop) * e.attention;
                    }
                    o.threat[id] = danger;
                    if (d <= 4) {
                        float factor = d <= 2 ? 1.0f : d == 3 ? 0.78f : 0.45f;
                        o.attention[id] = factor;
                        if (!carrier) {
                            float power = combatPower(k,x,id);
                            if (power > 0) support = max(support,power*factor);
                            if (power < 0) hazard += factor * -power;
                        }
                    }
                    attackRisk += danger;
                    if (!carrier) {
                        otherRisk += (d == 4 ? 0.40f : d == 5 ? 0.12f : 0.55f)*e.attention;
                    }
                }
                if (carrier || old > 4 || d > 3) continue;
                if (d <= 1 || (old <= 2 && d < old)) hit = 1;
                float val = e.value;
                if (u.carrying() && id == z.chase) val += 0.29f;
                if (d < old && old <= 2) val += 0.06f;
                if (old <= 2 && d > old) hit *= 0.88f;
                if (d == 3 && old >= 3) hit *= 0.90f;
                if (d == 3 && old < 3) hit *= 0.78f;
                if (d <= 2 && d >= old) hit *= 0.94f;
                if (d <= 2 && d < old && d == 2 && !u.carrying()) hit += 0.18f*(1-hit);
                float expected = hit * val * (u.life() == 1 ? 1.47f : u.life() == 2 ? 1.08f : 1);
                o.consider(id,hit,expected);
            }
            block = min(1.0f,block);
            if (x != p && owner[x] >= 0 && owner[x]/3 != me) block = max(block,0.30f);
            o.moved = 1-block;
            score -= par.block*block*(carrier ? 6.5f : 1.8f);
            if (carrier) {
                moveCarrier(k,o,path[m],attackRisk,block);
            } else {
                float force = 1 + nearby*0.85f;
                score += 2.65f*par.position*support - 2.0f*par.zone*hazard;
                score -= par.defense*(max(0.0f,otherRisk-0.44f*force)*1.25f +
                         min(1.0f,attackRisk)*max(0.f, 0.7f-0.30f*nearby));
                if (ground[x] >= 0) {
                    float pick = pickupBonus(k,x,attackRisk,block);
                    if (screening[k] && home[x] > 2 && remaining > home[x]+4) {
                        int allies = int(active.size());
                        pick -= par.escortBias * (allies == 1 ? 16 : 9);
                    }
                    if (pick > 0) {
                        o.act = Pickup;
                        o.pickup = pick;
                    }
                } else if (numReturn && returning[x]) {
                    o.act = Pickup;
                    o.pickup = par.respawnPickup*1.25f*min(numReturn,2);
                }
            }
            float jitter = mem.stall[k] >= 3 && z.p != p ? 0.32f : 0.085f;
            o.score += score + mem.noise()*jitter;
        }
    }

    float formation(int k, const Option& a, int h, const Option& c) const {
        if (a.p < 0 || c.p < 0) return 0;
        if (a.p == c.p) return -10000;
        int d = dist[a.p][c.p];
        if (us(k).carrying() || us(h).carrying()) {
            if (us(k).carrying() && c.p == us(k).pos && a.p != us(h).pos) return -0.3f;
            if (us(h).carrying() && a.p == us(h).pos && c.p != us(k).pos) return -0.3f;
            return 0;
        }
        bool split = mem.target[k] != mem.target[h];
        float coeff = (split ? 0.38f : 1.0f) * par.group;
        float result = -0.43f*min(7,max(0,d-2)) -0.1f*min(10,d);
        if (d <= 2 && !close.empty()) result += 0.3f;
        float shared = 0;
        if (d <= 6) {
            for (int id : close)
                shared = max(shared, a.attention[id]*c.attention[id]);
        }
        float collision = 0;
        if (a.p == us(h).pos) collision += 1-c.moved;
        if (c.p == us(k).pos) collision += 1-a.moved;
        return result*coeff + 1.55f*shared*par.assist - collision*par.block*2.2f;
    }

    float exposure(const Option* chosen[]) const {
        float taken[3] = {};
        for (int id : close) {
            float weight[3] = {}, total = 0, worst = 0;
            for (int k = 0; k < 3; ++k) {
                float w = chosen[k]->threat[id];
                if (w == 0) continue;
                worst = max(worst,w);
                weight[k] = w*w * (us(k).carrying() ? 4.0f : (us(k).life() == 1 ? 1.6f : 1));
                total += weight[k];
            }
            if (total == 0) continue;
            for (int k : active) {
                float share = 0.90f*par.share;
                taken[k] += share*worst*weight[k]/total + (1-share)*chosen[k]->threat[id];
            }
        }
        float result = 0;
        for (int k : active) {
            float health = us(k).life();
            float loss = min(health, taken[k]) + 0.10f*max(0.0f,taken[k]-health);
            float death = clamp(taken[k]-health+1,0.0f,1.0f);
            result += (loss*5.15f + death*2.35f);
        }
        return par.defense * result;
    }

    // Damage resolves all at once. Score combined shots, not independent
    // "best targets", so the last hit is valuable and overkill is not.
    float damage(const Option* chosen[], int actions[]) const {
        if (chosen[0]->num+chosen[1]->num+chosen[2]->num == 0) {
            float value = 0;
            for (int k = 0; k < 3; ++k) {
                actions[k] = chosen[k]->act;
                value += chosen[k]->pickup;
            }
            return value;
        }
        float best = -1e6f;
        int limits[3] = {};
        for (int k : active) limits[k] = chosen[k]->num + (chosen[k]->pickup > 0);
        for (int i = 0; i < max(1,limits[0]); ++i)
        for (int j = 0; j < max(1,limits[1]); ++j)
        for (int h = 0; h < max(1,limits[2]); ++h) {
            int index[] = {i,j,h};
            int act[3];
            float value = 0;
            for (int k = 0; k < 3; ++k) {
                const Option& option = *chosen[k];
                if (index[k] >= option.num) {
                    act[k] = option.act;
                    value += option.pickup;
                    continue;
                }
                const Shot& shot = option.shots[index[k]];
                int id = act[k] = shot.id;
                float prev = 0, both = 0;
                int hp = g.u[id].life();
                for (int q = 0; q < k; ++q) {
                    if (act[q] == id) {
                        float prob = chosen[q]->range[id];
                        both += prev*prob;
                        prev += prob;
                    }
                }
                float hit = shot.prob;
                float kill = 0;
                if (hp == 1) {
                    hit *= max(0.f,1-prev+both);
                    kill = hit;
                } else if (hp == 2) {
                    kill = hit*(prev-2*both);
                    hit *= 1-both;
                } else kill = hit*both;
                if (prev > 0 && par.correlation > 0 && option.outcomes[id]) {
                    float exactHit = 0, exactKill = 0;
                    for (int m = 0; m < Models; ++m) if (option.outcomes[id] & (1<<m)) {
                        int count = 0;
                        for (int l = 0; l < k; ++l)
                            if (act[l] == id && (chosen[l]->outcomes[id] & (1<<m))) ++count;
                        if (count < hp) exactHit += belief[id/3][m];
                        if (count+1 == hp) exactKill += belief[id/3][m];
                    }
                    float blend = par.model * par.correlation;
                    hit += (exactHit-hit)*blend;
                    kill += (exactKill-kill)*blend;
                }
                float benefit = 5.5f * hit + par.focus*(2.9f*kill + 0.52f*min(prev,1.f)*hit);
                if (hp == 2) benefit += 0.42f*hit;
                if (g.u[id].carrying()) benefit += par.secureKill * 2.35f*kill;
                value += benefit*enemy[id].value*par.aggression;
            }
            if (value > best) {
                best = value;
                copy_n(act,3,actions);
            }
        }
        return best;
    }


    // Infer which kind of local policy each team has actually been playing.
    // All four forecasts are made before committing our moves.

    void learn() {
        for (int t = 0; t < b.n; ++t) {
            if (t == me) continue;
            float sum = 0;
            for (int q = 0; q < Models; ++q) {
                float& rating = mem.fit[t][q];
                if (mem.forecastTurn[t] == g.turn-1 && g.turn > 1) {
                    for (int i = 3*t; i < 3*t+3; ++i) {
                        int want = mem.predictPos[q][i], last = mem.last[i];
                        if (want < 0 || last < 0) continue;
                        int next = g.u[i].pos;
                        if (next >= 0 && (next != last || next == want)) {
                            float acc = want == next ? 1.f : 0.f;
                            rating += .05f*(acc-rating);
                        }
                        int hit = g.hit[i], proposed = mem.predictShot[q][i];
                        // Misses aren't directly observable. Only penalize a
                        // predicted attack if it would have connected.
                        if (hit >= 0 || (proposed >= 0 && next >= 0 && g.u[proposed].pos >= 0 &&
                                         dist[next][g.u[proposed].pos] <= 2)) {
                            float acc = hit >= 0 && hit == proposed ? 1.f : 0.f;
                            rating += .095f*par.learnShots*(acc-rating);
                        }
                    }
                }
                belief[t][q] = exp(clamp(par.sensitivity * 8.f*(rating-.55f),-3.5f,3.5f));
                sum += belief[t][q];
            }
            for (int q = 0; q < Models; ++q)
                belief[t][q] = (1.0f-par.adapt)/Models + par.adapt*belief[t][q]/sum;
        }
    }
    // A rush policy and a combat-first policy, different from our own
    // allocation algorithm. In particular they don't wait for safe pickups.
    Orders simpleForecast(int t, bool rush) const {
        Orders out;
        int covered[Units] = {};
        int used[3] = {-1,-1,-1};
        for (int k = 0; k < 3; ++k) {
            int id = 3*t+k;
            auto& a = g.u[id];
            int p = a.pos;
            if (p < 0) continue;
            int aim = b.spot[t];
            float bestDist = 100;
            for (int f = 0; f < b.nf; ++f) {
                int x = g.f[f].pos;
                if (g.f[f].holder >= 0 && g.f[f].holder/3 != t) x = g.u[g.f[f].holder].pos;
                if (x < 0) continue;
                float value = dist[p][x] + 0.28f*b.back[t][x];
                if (value < bestDist) { bestDist = value; aim = x; }
            }
            float best = -1e6f;
            for (int m = 0; m < 5; ++m) {
                int x = b.adj[p][m];
                if (x == p && m) continue;
                float value = a.carrying() ? -3.5f*b.back[t][x] : -(rush ? 2.3f : 1.0f)*dist[x][aim];
                if (x != p && owner[x] >= 0) value -= 0.54f;
                if (x == p) value -= 0.06f;
                if (mem.last[id] >= 0 && p-mem.last[id] == x-p) value += 0.23f;
                if (x == used[0] || x == used[1]) value -= 25;
                int target = Wait;
                float fire = 0;
                for (int j = 0; j < 3*b.n; ++j) {
                    const Unit& v = g.u[j];
                    if (j/3 == t || v.immune || v.pos < 0) continue;
                    int d = dist[x][v.pos];
                    if (d > 3) continue;
                    if (!v.carrying()) {
                        if (a.carrying()) value -= (4-d)*1.65f;
                        else value -= rush ? .12f*(4-d) : d < 3 ? .78f : .36f;
                    }
                    if (a.carrying() || a.immune) continue;
                    float score = d <= 1 ? 6 : d == 2 ? 4.6f : 1.9f;
                    if (v.carrying()) score += 3;
                    if (!rush && covered[j] >= v.life()) score *= 0.24f;
                    else score += .65f*(3-v.life()) + .35f*covered[j];
                    if (score > fire) { fire = score; target = j; }
                }
                if (!a.carrying() && ground[x] >= 0 && (rush || fire < 4.6f)) {
                    fire = rush ? 11.0f : 5.8f;
                    target = Pickup;
                }
                value += fire;
                if (value > best) {
                    best = value;
                    out[k] = {m,target};
                    used[k] = x;
                }
            }
            if (out[k].act >= 0) ++covered[out[k].act];
        }
        return out;
    }

    struct Scenario {
        int want[Units], act[Units];
        int claims[Cells];
        int resolved[Units];
    } scene[Models];
    float belief[Teams][Models];
    vector<int> combat, movers;
    bool interaction[3] = {};
    bool collisionPossible = false;

    bool forecast() {
        bool involved[Teams] = {};
        for (int i : close) {
            bool relevant = false;
            for (int k = 0; k < 3; ++k) {
                if (us(k).pos < 0) continue;
                int d = dist[us(k).pos][g.u[i].pos];
                if (d <= 4) interaction[k] = relevant = true;
                if (d <= 2) collisionPossible = true;
            }
            if (relevant) {
                involved[i/3] = true;
                combat.push_back(i);
            }
        }
        for (int k = 0; k < 3; ++k) if (us(k).pos >= 0)
            for (int h = 0; h < k; ++h)
                if (us(h).pos >= 0 && dist[us(h).pos][us(k).pos] == 1)
                    interaction[k] = interaction[h] = true;
        if (combat.empty()) return false;
        learn();
        for (int i : live) if (involved[i/3]) movers.push_back(i);
        for (int q = 0; q < Models; ++q) {
            auto& s = scene[q];
            fill_n(s.claims,b.count,0);
            for (int i : live) if (!involved[i/3]) { s.want[i] = g.u[i].pos; ++s.claims[g.u[i].pos]; }
            for (int t = 0; t < b.n; ++t) if (involved[t]) {
                if (lowTime(11)) return false;
                Orders orders;
                if (q < 2) orders = simpleForecast(t,q == 0);
                else {
                    Params style;
                    if (q == 2) {
                        style.aggression = 1.28f; style.defense = .92f;
                        style.share = 1; style.group = .8f; style.zone = .28f;
                        style.pickup = 1.15f;
                    } else {
                        style.aggression = .76f; style.defense = 1.12f;
                        style.pickup = 1.9f; style.pace = 1.34f;
                        style.group = .74f; style.focus = .57f;
                    }
                    Memory scratch;
                    scratch.seed = mem.seed + t + q;
                    copy_n(mem.last,Units,scratch.last);
                    orders = Player(b,g,t,scratch,style).plan(false);
                }
                for (int k = 0; k < 3; ++k) {
                    int id = 3*t+k, x = g.u[id].pos;
                    if (x < 0) { mem.predictPos[q][id] = -1; continue; }
                    s.want[id] = b.adj[x][orders[k].dir];
                    s.act[id] = orders[k].act;
                    mem.predictShot[q][id] = orders[k].act;
                    mem.predictPos[q][id] = s.want[id];
                    ++s.claims[s.want[id]];
                }
            }
            if (!collisionPossible) {
                const Option* stationary[] = {&opt[0][0],&opt[1][0],&opt[2][0]};
                resolve(s,stationary,s.resolved);
            }
        }
        for (int t = 0; t < b.n; ++t) if (involved[t]) mem.forecastTurn[t] = g.turn;
        return true;
    }

    // Resolve all contests for a tile, opponent swaps, and any chain
    // of followers behind a blocked unit. Friendly cycles are allowed.
    void resolve(Scenario& s, const Option* chosen[], int pos[]) const {
        bool stuck[Units] = {};
        for (int k = 0; k < 3; ++k) if (chosen[k]->p >= 0) {
            int i = first+k, p = s.want[i] = chosen[k]->p;
            ++s.claims[p];
            int j = owner[p];
            if (j >= 0 && j/3 != me && s.want[j] == us(k).pos)
                stuck[i] = stuck[j] = true;
        }
        for (int i : movers) {
            int p = s.want[i], j = owner[p];
            if (s.claims[p] > 1 || p == g.u[i].pos) stuck[i] = true;
            else if (j >= 0 && j/3 != i/3 && s.want[j] == g.u[i].pos)
                stuck[i] = stuck[j] = true;
        }
        for (int k = 0; k < 3; ++k) if (chosen[k]->p >= 0) {
            int p = chosen[k]->p;
            if (s.claims[p] > 1 || p == us(k).pos) stuck[first+k] = true;
            --s.claims[p];
        }
        bool changed;
        do {
            changed = false;
            for (int k = 0; k < 3; ++k) if (chosen[k]->p >= 0 && !stuck[first+k]) {
                int j = owner[chosen[k]->p];
                if (j >= 0 && stuck[j]) changed = stuck[first+k] = true;
            }
            for (int i : movers) if (!stuck[i]) {
                int j = owner[s.want[i]];
                if (j >= 0 && stuck[j]) changed = stuck[i] = true;
            }
        } while (changed);
        for (int i : movers) pos[i] = stuck[i] ? g.u[i].pos : s.want[i];
        for (int k = 0; k < 3; ++k)
            pos[first+k] = stuck[first+k] ? us(k).pos : chosen[k]->p;
    }

    // The attack order has to be the same across all simultaneous outcomes.
    // Accumulate reach first, then allocate the three attacks jointly.
    float tactics(const Option* chosen[], int actions[]) {
        float shot[3][Units] = {};
        unsigned char outcomes[3][Units] = {};
        float danger = 0;
        float extra = 0;
        float success[3] = {};
        for (int q = 0; q < Models; ++q) {
            auto& s = scene[q];
            int* pos = s.resolved;
            if (collisionPossible) resolve(s,chosen,pos);
            else for (int k = 0; k < 3; ++k) pos[first+k] = chosen[k]->p;
            int wounds[3] = {};
            float harm[3] = {};
            float contact[3] = {};
            for (int id : combat) {
                const Unit& v = g.u[id];
                if (v.immune) continue;
                int x = pos[id];
                int target = s.act[id];
                bool armed = !v.carrying();
                int friends = 0;
                for (int k : active) {
                    if (us(k).immune || dist[pos[first+k]][x] > 2) continue;
                    shot[k][id] += belief[id/3][q];
                    outcomes[k][id] |= 1<<q;
                    ++friends;
                }
                for (int k = 0; k < 3; ++k) {
                    int p = pos[first+k];
                    if (p < 0 || us(k).immune || !armed) continue;
                    bool firing = target == first+k;
                    if (dist[p][x] <= 2) {
                        if (firing) {
                            ++wounds[k];
                            harm[k] += 1.0f + par.learnedRisk*(Models*belief[id/3][q]-1);
                        }
                        float pressure = target == Pickup && ground[x] >= 0 ? 0.12f : 1.0f;
                        if (friends > 1) pressure *= .72f;
                        contact[k] += pressure;
                    }
                }
                if (armed && target == Pickup && ground[x] >= 0 && friends) {
                    extra += par.threat*(b.n == 2 ? 3.4f : 1.9f) / Models;
                }
                if (friends >= 2 && armed)
                    extra += par.surround * (friends-1) * .85f / Models;
            }
            for (int k = 0; k < 3; ++k) {
                int p = pos[first+k];
                if (p < 0) continue;
                const Unit& u = us(k);
                int hp = u.life(), dealt = wounds[k];
                if (u.carrying()) {
                    if (home[p] == 0 && dealt < hp) extra += 30.0f / Models;
                    extra -= par.modelRisk * (dealt >= hp ? 14.f : 6.f*dealt) / Models;
                } else {
                    float cost = 5.15f*min(hp,dealt) + (dealt >= hp ? 2.35f : 0);
                    if (dealt > 0) cost *= harm[k]/dealt;
                    danger += cost / Models;
                    float sticky = min(contact[k],float(hp)) - 0.65f*dealt;
                    extra -= par.sticky * 1.5f*sticky / Models;
                    if (chosen[k]->pickup > 0 && chosen[k]->p == p && hp > dealt) {
                        float escape = 1.0f;
                        if (home[p] != 0 && contact[k] > .4f) {
                            escape = hp-dealt > contact[k] && home[p] <= 1 ? 1.0f : .36f;
                        }
                        success[k] += escape / Models;
                    }
                }
                if (p != chosen[k]->p && p != goal[k].p) {
                    float loss = u.carrying() ? 5.5f : 1.4f;
                    extra -= par.bounce * loss / Models;
                }
            }
        }

        Option altered[3];
        const Option* view[] = {&altered[0],&altered[1],&altered[2]};
        for (int k = 0; k < 3; ++k) {
            const Option& z = *chosen[k];
            Option& o = altered[k];
            o.act = z.act;
            if (z.pickup > 0) o.pickup = z.pickup*(1.0f-par.secure*(1-success[k]));
            if (us(k).carrying() || us(k).pos < 0 || us(k).immune) continue;
            for (int j : combat) {
                float hit = z.range[j]*(1-par.model) + shot[k][j]*par.model;
                if (hit <= 0) continue;
                o.outcomes[j] = outcomes[k][j];
                int hp = g.u[j].life();
                float value = hit * enemy[j].value * (hp == 1 ? 1.47f : hp == 2 ? 1.08f : 1);
                o.consider(j,hit,value);
            }
        }
        return damage(view,actions) - par.defense*par.modelRisk*danger + extra;
    }
    Orders plan(bool outer = true) {
        if (outer) started = Clock::now();
        prepare();
        if (outer && par.screenLane > 0) scoutLanes();
        for (int k : active) screening[k] = needScreen(k);
        assign();
        for (int id : close) predict(id);
        for (int k = 0; k < 3; ++k) buildOptions(k);
        float pairScore[3][3][5][5] = {};
        for (int k = 0; k < 3; ++k) for (int h = k+1; h < 3; ++h)
            for (int i = 0; i < options[k]; ++i) for (int j = 0; j < options[h]; ++j)
                pairScore[k][h][i][j] = formation(k,opt[k][i],h,opt[h][j]);

        // A distant, isolated runner cannot change the local collision
        // graph or either side's shots. Reuse the fight for its other moves.
        struct Evaluation {
            bool valid = false;
            int action[3];
            float score;
        };
        Evaluation cache[125];
        bool simulate = outer && forecast();
        bool reuse = simulate && !(interaction[0] && interaction[1] && interaction[2]);
        Orders best;
        float bestScore = -1e8f;
        for (int i = 0; i < options[0]; ++i) {
            if (outer && i && lowTime(17)) break;
            for (int j = 0; j < options[1]; ++j)
            for (int h = 0; h < options[2]; ++h) {
                const Option* picks[] = {&opt[0][i], &opt[1][j], &opt[2][h]};
                float score = pairScore[0][1][i][j]+pairScore[0][2][i][h]+pairScore[1][2][j][h];
                if (score < -500) continue;
                score += picks[0]->score + picks[1]->score + picks[2]->score;
                int actions[3];
                if (reuse) {
                    int key = (interaction[0] ? 25*i : 0) + (interaction[1] ? 5*j : 0) + (interaction[2] ? h : 0);
                    auto& e = cache[key];
                    float independent = 0;
                    for (int k = 0; k < 3; ++k) if (!interaction[k]) {
                        independent += picks[k]->pickup;
                        if (us(k).carrying() && home[picks[k]->p] == 0) independent += 30;
                    }
                    if (!e.valid) {
                        e.valid = true;
                        e.score = tactics(picks,e.action) - exposure(picks)*(1-par.modelRisk) - independent;
                    }
                    score += e.score + independent;
                    for (int k = 0; k < 3; ++k)
                        actions[k] = interaction[k] ? e.action[k] : picks[k]->act;
                } else if (simulate) {
                    score -= exposure(picks)*(1-par.modelRisk);
                    score += tactics(picks,actions);
                } else {
                    score -= exposure(picks);
                    score += damage(picks,actions);
                }
                if (score > bestScore) {
                    bestScore = score;
                    for (int k = 0; k < 3; ++k) best[k] = {picks[k]->dir,actions[k]};
                }
            }
        }
        for (int k = 0; k < 3; ++k) {
            if (us(k).pos >= 0 && us(k).pos == mem.before[first+k]) ++mem.stall[k];
            else mem.stall[k] = 0;
        }
        for (int id = 0; id < 3*b.n; ++id) {
            mem.before[id] = mem.last[id];
            mem.last[id] = g.u[id].pos;
        }
        return best;
    }
};

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    static Board board;
    State game{};
    int team = 0;
    Memory memory;
    while (readTurn(board,game,team)) {
        board.beginTurn(game);
        Orders orders = Player(board,game,team,memory,profile(board.n)).plan();
        cout << game.turn;
        for (Order o : orders) {
            cout << ' ' << MoveName[o.dir] << ' ';
            if (o.act == Wait) cout << '-';
            else if (o.act == Pickup) cout << 'P';
            else if (o.act == Drop) cout << 'X';
            else cout << o.act;
        }
        cout << endl;
    }
}
