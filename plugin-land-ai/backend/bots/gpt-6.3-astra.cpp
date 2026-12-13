#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using namespace std;

namespace bot {
using Clock = chrono::steady_clock;
using Bits = uint64_t;
// One row per word, with an impassable one-cell rim in the indexed grids.
// The same cell index works for BFS, stepping and the row mask operations.
constexpr int stride = 64, rows = 50, size = stride * rows;
constexpr int INF = 256, PATH = 128;
constexpr int step[4] = {1, stride, -1, -stride};
constexpr char names[] = "RDLU";
int W, H, N, me, turns, turn, leftTurns;
int spawn[4], orientation[4];
struct Player {
    int pos, dir, len, area, deaths, stuck;
    bool out;
} p[4];

int x(int v) { return v & 63; }
int y(int v) { return v >> 6; }
int cell(int a, int b) { return a + stride * b; }
int md(int a, int b) { return abs(x(a) - x(b)) + abs(y(a) - y(b)); }
Bits bit(int v) { return 1ULL << x(v); }
int direction(int a, int b) {
    for (int d = 0; d < 4; d++)
        if (a + step[d] == b) return d;
    return p[me].dir;
}
int owner[size], trail[size], protect[size];
int start, heading, drawn;
Clock::time_point startTime;

bool lowTime() {
    return Clock::now() - startTime >= chrono::milliseconds(10);
}

bool init() {
    string token;
    int moveMs, initMs;
    if (!(cin >> token >> W >> H >> turns >> N >> me >> moveMs >> initMs)) return false;
    fill_n(owner, size, -2);
    fill_n(trail, size, -1);
    fill_n(protect, size, -1);
    for (int i = 0; i < N; i++) {
        int id, a, b;
        cin >> token >> id >> a >> b;
        spawn[id] = cell(a + 1, b + 1);
        for (int dx = -1; dx <= 1; dx++)
            for (int dy = -1; dy <= 1; dy++)
                protect[spawn[id] + cell(dx, dy)] = id;
    }
    return true;
}

bool readState() {
    string token;
    if (!(cin >> token >> turn)) return false;
    startTime = Clock::now();
    leftTurns = turns - turn;
    for (int i = 0; i < N; i++) {
        int id, a, b;
        char c;
        cin >> token >> id >> a >> b >> c;
        Player &q = p[id];
        int oldDeaths = q.deaths, pos = cell(a + 1, b + 1);
        cin >> q.len >> q.area >> q.deaths;
        if (q.pos == pos && pos == spawn[id] && q.deaths == oldDeaths) q.stuck++;
        else q.stuck = 0;
        q.out = q.stuck >= 2;
        q.pos = pos;
        q.dir = int(find(names, names + 4, c) - names);
        if (!turn) orientation[id] = q.dir;
    }
    for (int *grid : {owner, trail}) {
        cin >> token;
        for (int b = 1; b <= H; b++) {
            cin >> token;
            for (int a = 1; a <= W; a++) {
                char c = token[a - 1];
                grid[cell(a, b)] = c == '.' ? -1 : c - '0';
            }
        }
    }
    start = p[me].pos;
    heading = p[me].dir;
    drawn = p[me].len;
    return bool(cin >> token);
}

// Earliest arrivals without reversing or stepping on one's own line.
int reach[4][size], backTime[4], canCut[4][4], cutCell[4][4];
int prevStep[size], queueBuf[size];
int enemyTime[size], toBase[size], deadline;
int nearPlayer;
struct History {
    int deaths = 0;
    bool isolated = false, usesReset = false;
};
History history[4];
int resetCost[4];
int alertTime[size];
bool active(int id) { return id != me && !p[id].out; }

void arrivals(int i) {
    int *dist = reach[i];
    fill_n(dist, size, INF);
    fill_n(canCut[i], 4, INF);
    int source = p[i].pos;
    dist[source] = 0;
    backTime[i] = p[i].len ? INF : 0;
    queueBuf[0] = source;
    for (int k = 0, n = 1; k < n; k++) {
        int v = queueBuf[k];
        for (int d = 0; d < 4; d++) {
            int w = v + step[d];
            if (owner[w] == -2 || dist[w] <= dist[v] + 1 || trail[w] == i) continue;
            if (k == 0 && d == (p[i].dir ^ 2)) continue;
            dist[w] = dist[v] + 1;
            if (i == me) prevStep[w] = v;
            queueBuf[n++] = w;
            if (owner[w] == i) backTime[i] = min(backTime[i], dist[w]);
            int target = trail[w];
            if (target >= 0 && dist[w] < canCut[i][target]) {
                canCut[i][target] = dist[w];
                cutCell[i][target] = w;
            }
        }
    }
}

void distances() {
    int separation = INF;
    nearPlayer = -1;
    for (int i = 0; i < N; i++) {
        arrivals(i);
        if (active(i) && md(start, p[i].pos) < separation) {
            separation = md(start, p[i].pos);
            nearPlayer = i;
        }
    }
    // Detect a deliberate reset when neither a cut nor a head-on was
    // possible last turn. In a duel always guard this second attack origin.
    for (int i = 0; i < N; i++) if (active(i)) {
        History &h = history[i];
        if (h.isolated && p[i].deaths > h.deaths) h.usesReset = true;
        h.deaths = p[i].deaths;
        h.isolated = true;
        for (int j = 0; j < N; j++) if (j != i && !p[j].out) {
            if (md(p[j].pos, p[i].pos) <= 2 || canCut[j][i] <= 1) h.isolated = false;
        }
        resetCost[i] = N == 2 ? 2 : (h.usesReset ? 4 : INF);
    }
    deadline = INF;
    int n = 0;
    fill_n(toBase, size, INF);
    for (int b = 1; b <= H; b++) for (int v = cell(1, b); v <= cell(W, b); v++) {
        int t = INF;
        for (int i = 0; i < N; i++) if (active(i)) {
            int eta = reach[i][v];
            if (p[i].len) {
                // If they close their loop, they can cross their old line again.
                eta = min(eta, max(backTime[i] + 1, md(p[i].pos, v) + 2));
                if (backTime[i] == INF) eta = min(eta, 2 + md(spawn[i], v));
            }
            t = min(t, eta);
        }
        enemyTime[v] = t;
        for (int i = 0; i < N; i++) if (active(i) && resetCost[i] < INF)
            t = min(t, resetCost[i] + md(spawn[i], v));
        alertTime[v] = t;
        if (trail[v] == me) deadline = min(deadline, t);
        if (owner[v] == me) {
            toBase[v] = 0;
            queueBuf[n++] = v;
        }
    }
    for (int k = 0; k < n; k++) {
        int v = queueBuf[k];
        for (int delta : step) {
            int w = v + delta;
            if (owner[w] != -2 && toBase[w] > toBase[v] + 1 && trail[w] != me) {
                toBase[w] = toBase[v] + 1;
                queueBuf[n++] = w;
            }
        }
    }
}

// Each row fits in a machine word. Strip all water that can escape horizontally,
// then repeatedly drain connected intervals vertically to the outside.
Bits estates[4][rows], lines[4][rows], openTiles[rows];
Bits wall[rows], available[rows], possible[rows];
float weight[rows][stride];
Bits horizontalInterior(Bits blocks) {
    if (!blocks) return 0;
    Bits hi = bit_floor(blocks);
    return (hi - (blocks & -blocks)) & ~blocks;
}

Bits drain(Bits gaps, Bits leak) {
    do {
        // Adding the low bit carries to the far end of the interval.
        Bits b = leak & -leak;
        Bits end = (gaps + b) & ~gaps;
        Bits begin = bit_floor((b - 1) & ~gaps) << 1;
        Bits rest = ~(end - begin);
        gaps &= rest;
        leak &= rest;
    } while (leak);
    return gaps;
}

void prepareBoard() {
    fill_n(openTiles, rows, 0);
    for (int i = 0; i < N; i++) {
        fill_n(estates[i], rows, 0);
        fill_n(lines[i], rows, 0);
    }
    // Opening: build a large base. Later, expanding near the other head
    // also limits the size of their safe loops. Tighten the pressure if ahead.
    float pressure = .66f;
    if (N == 2) {
        const Player &other = p[1 - me];
        int lead = p[me].area - other.area + 3 * (drawn - other.len);
        pressure = turn < 145 ? .55f : 3.8f;
        if (lead > 35) pressure = min(4.f, pressure + 1.15f);
    }
    float factor[4];
    for (int i = 0; i < N; i++) {
        float relative = clamp((p[i].area - p[me].area) / 900.f, -.24f, .30f);
        factor[i] = N == 2 ? 4.f : 1.6f + relative;
        if (p[i].out) factor[i] = 1;
    }
    for (int b = 1; b <= H; b++) {
        for (int a = 1; a <= W; a++) {
            int v = cell(a, b);
            if (protect[v] == -1) openTiles[b] |= bit(v);
            if (owner[v] >= 0) estates[owner[v]][b] |= bit(v);
            if (trail[v] >= 0) lines[trail[v]][b] |= bit(v);
            float center = 1.f - (abs(2 * a - W - 1) + abs(2 * b - H - 1)) / float(W + H);
            float value = owner[v] < 0 ? 1 : factor[owner[v]];
            int edge = min({a, b, W + 1 - a, H + 1 - b});
            // The perimeter has lasting value: land there cannot be
            // taken just by enclosing its surroundings.
            float mod = .9f - .3f * (center - .5f) + .12f;
            if (edge == 1) mod += (N == 2 ? 1.5f : 1.4f);
            if (edge <= 3) mod += .4f;
            mod *= exp(-pressure * enemyTime[v] / 25.f);
            if (N == 4) {
                mod *= exp(-.85f * (md(spawn[me], v) - 24) / 28.f);
                if (leftTurns < 80) mod = 1;
                if (owner[v] < 0) mod *= 1.65f;
            }
            weight[b][a] = weight[b][a - 1] + value * max(mod, .01f);
        }
        wall[b] = estates[me][b] | lines[me][b];
        available[b] = openTiles[b] & ~estates[me][b];
        possible[b] = horizontalInterior(wall[b]);
    }
}

void flood(Bits gaps[], const Bits blocks[], const Bits spans[]) {
    Bits outside = ~0ULL;
    for (int i = 1; i <= H; i++) {
        Bits m = spans[i];
        if (m & outside) m = drain(m, m & outside);
        gaps[i] = m;
        outside = ~(m | blocks[i]);
    }
    int d = -1;
    bool changed;
    do {
        changed = false;
        outside = ~0ULL;
        for (int i = d < 0 ? H : 1; i > 0 && i <= H; i += d) {
            Bits m = gaps[i];
            if (m & outside) {
                gaps[i] = m = drain(m, m & outside);
                changed = true;
            }
            outside = ~(m | blocks[i]);
        }
        d = -d;
    } while (changed);
}

struct Forecast {
    Bits claim[rows], fence[rows], road[rows];
    int t, end, id, lost, total;
    float prob;
};
Forecast threat;

// Project each open enemy line to plausible straight and L-shaped
// finishes. Keep the most consequential capture for order-of-play scoring.
void predict() {
    threat.t = INF;
    threat.prob = 0;
    float danger = 0;
    for (int i = 0; i < N; i++) {
        int r = backTime[i];
        if (!active(i) || p[i].len < 2 || r > min(35, leftTurns)) continue;
        Bits blocks[rows] = {};
        for (int j = 1; j <= H; j++) blocks[j] = estates[i][j] | lines[i][j];
        int budget = min({leftTurns, r + 6, max(r, canCut[me][i] + 2)});
        float best = -1;
        Forecast f{};
        auto consider = [&](int t, int end, bool straight) {
            Bits spans[rows]{}, gaps[rows];
            for (int j = 1; j <= H; j++) spans[j] = horizontalInterior(blocks[j]);
            flood(gaps, blocks, spans);
            int lost = 0, total = 0;
            for (int j = 1; j <= H; j++) {
                Bits mask = (blocks[j] | gaps[j]) & openTiles[j] & ~estates[i][j];
                lost += popcount(mask & estates[me][j]);
                total += popcount(mask);
            }
            float score = (1 + total + .65f * lost) / (p[i].len + 2 * t + 2.f);
            if (t >= canCut[me][i]) score *= .64f;
            if (straight) score *= 1.05f;
            if (score <= best) return;
            best = score;
            f.t = t;
            f.end = end;
            f.total = total;
            f.lost = lost;
            f.id = i;
            for (int j = 1; j <= H; j++) {
                f.claim[j] = (blocks[j] | gaps[j]) & openTiles[j] & ~estates[i][j];
                f.fence[j] = blocks[j];
                f.road[j] = blocks[j] & ~estates[i][j];
            }
        };
        for (int d = 0; d < 4; d++) {
            if (d == (p[i].dir ^ 2)) continue;
            int v = p[i].pos;
            for (int t = 1; t <= budget; t++) {
                int w = v + step[d];
                if (owner[w] == -2 || trail[w] == i) break;
                if (owner[w] == i) {
                    consider(t, w, true);
                    break;
                }
                v = w;
                blocks[y(v)] |= bit(v);
                for (int side : {(d + 1) & 3, (d + 3) & 3}) {
                    int u = v;
                    for (int a = t + 1; a <= budget; a++) {
                        int z = u + step[side];
                        if (owner[z] == -2 || trail[z] == i) break;
                        if (owner[z] == i) {
                            consider(a, z, false);
                            break;
                        }
                        u = z;
                        blocks[y(u)] |= bit(u);
                    }
                    while (u != v) {
                        blocks[y(u)] ^= bit(u);
                        u -= step[side];
                    }
                }
            }
            while (v != p[i].pos) {
                blocks[y(v)] ^= bit(v);
                v -= step[d];
            }
        }
        if (best < 0) continue;
        // Extra time to extend makes this particular return less certain.
        int freedom = max(0, min(leftTurns, canCut[me][i]) - f.t - 3);
        f.prob = clamp(.98f - .019f * f.t - .015f * freedom, .27f, .95f);
        float importance = f.prob * (f.lost * 3 + f.total);
        if (importance > danger) {
            danger = importance;
            threat = f;
        }
    }
}

// Prefix sums price a whole captured horizontal run in constant time.
float scoreMask(const Bits take[], const Bits allow[]) {
    float value = 0;
    for (int i = 1; i <= H; i++) {
        Bits captured = take[i] & allow[i];
        while (captured) {
            Bits low = captured & -captured;
            Bits after = (captured + low) & ~captured;
            value += weight[i][countr_zero(after) - 1] - weight[i][countr_zero(low) - 1];
            captured &= -after;
        }
    }
    return value;
}

// If we close second, our intended landing or an entire section of our
// perimeter may be gone. If we close first we can erase the other player's
// landing or break the wall they need. Re-flood the affected position.
float gain(int n, int end) {
    Bits mask[rows];
    flood(mask, wall, possible);
    for (int i = 1; i <= H; i++) mask[i] |= wall[i];
    float actual = scoreMask(mask, available);
    const Forecast& f = threat;
    if (f.t == INF) return actual;
    if (n > f.t && f.lost > 0) {
        float prob = min(.98f, f.prob * (N == 2 ? 1.3f : 1.4f));
        if (bit(end) & f.claim[y(end)]) return actual * (1 - .89f * prob);
        Bits reduced[rows]{}, spans[rows]{}, gaps[rows], allow[rows];
        for (int j = 1; j <= H; j++) {
            reduced[j] = wall[j] & ~(estates[me][j] & f.claim[j]);
            spans[j] = horizontalInterior(reduced[j]);
            allow[j] = available[j] | f.claim[j];
        }
        flood(gaps, reduced, spans);
        for (int j = 1; j <= H; j++) gaps[j] |= reduced[j];
        return actual + prob * (scoreMask(gaps, allow) - actual);
    }
    if (n < f.t) {
        Bits erased = 0;
        for (int j = 1; j <= H; j++)
            erased |= mask[j] & available[j] & estates[f.id][j];
        if (!erased) return actual;
        bool abort = (mask[y(f.end)] & bit(f.end)) && protect[f.end] == -1;
        int resulting = 0;
        if (!abort) {
            Bits reduced[rows]{}, spans[rows]{}, gaps[rows];
            for (int j = 1; j <= H; j++) {
                reduced[j] = f.fence[j] & ~(estates[f.id][j] & mask[j] & openTiles[j]);
                spans[j] = horizontalInterior(reduced[j]);
            }
            flood(gaps, reduced, spans);
            for (int j = 1; j <= H; j++)
                resulting += popcount((gaps[j] | f.road[j]) & openTiles[j]);
        }
        float prevented = (f.total - resulting) * (abort ? .55f : 1.f);
        float adjustment = clamp(prevented, -actual * .6f, actual * .8f + 18);
        return actual + adjustment * f.prob * (N == 2 ? 1.24f : 1.4f);
    }
    return actual;
}

void toggle(int v) {
    int b = y(v);
    wall[b] ^= bit(v);
    possible[b] = horizontalInterior(wall[b]);
}

// The path prefix consists of secure travel over our land, followed by one
// excursion. At all times wall[] also includes the unclosed part of the path.
struct Plan {
    int len = 0;
    int route[PATH] = {};
    float score = -1;
};
Plan last, plans[4];
int path[PATH], arrival[PATH], approach;
bool safe[4];
int trials, work;
float rate[PATH];
int ray[4][size];

void prepareSearch() {
    trials = work = 0;
    path[0] = start;
    approach = 0;
    arrival[0] = deadline;
    for (int d = 0; d < 4; d++) {
        plans[d] = Plan();
        safe[d] = false;
        // How many steps along this ray before hitting home?
        int dv = step[d];
        for (int k = 1; k <= H; k++) for (int j = 1; j <= W; j++) {
            int v = cell(dv > 0 ? W + 1 - j : j, dv > 0 ? H + 1 - k : k);
            int w = v + dv;
            if (owner[w] == -2 || trail[w] == me) ray[d][v] = INF;
            else if (owner[w] == me) ray[d][v] = 1;
            else ray[d][v] = ray[d][w] + 1;
        }
    }
    // Compare gain per turn over the entire excursion. Fade the
    // time discount near the last turn, when there is no next loop.
    for (int t = 1; t < PATH; t++) {
        float time = t + min(42, drawn) + 4.f;
        float exponent = .96f * clamp((leftTurns - t) / 17.f, 0.f, 1.f);
        rate[t] = pow((leftTurns + min(42, drawn) + 4.f) / time, exponent);
    }
}

void evaluate(int n, float bonus = 1.f) {
    trials++;
    int d = direction(start, path[1]);
    int limit = min(arrival[n - 1], alertTime[path[n]]);
    bool atRisk = threat.t < n && threat.prob > .75f &&
                  (threat.claim[y(path[n])] & bit(path[n]));
    bool secure = limit > n && !(N == 2 && atRisk);
    if (secure || (approach > 0 && enemyTime[path[1]] > 1)) safe[d] = true;
    // Allow projections beyond a strict worst case only when the next move
    // still leaves an actual safe retreat. Recheck that retreat every turn.
    float slack = limit - (n - .72f * approach) - 1;
    float quality = 1;
    if (slack < 0) {
        float risk = (N == 2 ? .2f : .19f) * -slack / (limit + 1.f);
        quality = 1 / (1 + 1.15f * risk + 5.f * risk * risk);
    }
    if (approach && enemyTime[path[1]] <= 1) quality *= .36f;
    float value = gain(n, path[n]);
    if (n - approach + drawn > 120) quality *= .15f;
    float s = (value + .01f) * rate[n] * quality * bonus;
    if (s > plans[d].score) {
        Plan &a = plans[d];
        a.score = s;
        a.len = n;
        copy_n(path, n + 1, a.route);
    }
}

void explicitPlan(int n, float bonus) {
    if (n < 1 || n >= PATH || n > leftTurns || owner[path[n]] != me) return;
    approach = 0;
    if (!drawn) {
        while (approach < n && owner[path[approach + 1]] == me) approach++;
    }
    if (approach == n) return;
    arrival[approach] = deadline;
    int i = approach + 1;
    for (; i < n; i++) {
        int w = path[i];
        if (wall[y(w)] & bit(w)) break;
        arrival[i] = min(arrival[i - 1], alertTime[w]);
        toggle(w);
    }
    if (i == n) evaluate(n, bonus);
    while (--i > approach) toggle(path[i]);
}

void oldPlan() {
    if (last.len <= 1 || last.route[1] != start || last.route[2] == start - step[heading]) return;
    int n = last.len - 1;
    copy_n(last.route + 1, n + 1, path);
    explicitPlan(n, drawn ? 1.035f : 1.095f);
}

// Look for a direct retreat independently of the normal, low-bend loop search.
void retreats() {
    int seen[size], prev[size], eta[size];
    for (int d = 0; d < 4; d++) {
        int first = start + step[d];
        if (d == (heading ^ 2) || owner[first] == -2 || trail[first] == me) continue;
        if (owner[first] == me) {
            if (drawn) {
                path[1] = first;
                explicitPlan(1, 1);
            } else if (enemyTime[first] > 1) safe[d] = true;
            continue;
        }
        fill_n(seen, size, INF);
        seen[first] = 1;
        prev[first] = start;
        eta[first] = min(alertTime[first], deadline);
        queueBuf[0] = first;
        int best = INF;
        for (int k = 0, n = 1; k < n; k++) {
            int v = queueBuf[k];
            int t = seen[v] + 1;
            if (t >= PATH || t > leftTurns || t > best + 3 || (t > eta[v] && best < INF)) continue;
            for (int delta : step) {
                int w = v + delta;
                if (owner[w] == -2 || trail[w] == me || (t == 2 && w == start)) continue;
                int time = min(eta[v], alertTime[w]);
                if (seen[w] < t || (seen[w] == t && time <= eta[w])) continue;
                prev[w] = v;
                eta[w] = time;
                if (owner[w] == me) {
                    if (time > t || best == INF) {
                        int u = w;
                        for (int j = t; j; j--) {
                            path[j] = u;
                            u = prev[u];
                        }
                        explicitPlan(t, 1);
                    }
                    best = min(best, t);
                } else if (seen[w] == INF) queueBuf[n++] = w;
                seen[w] = t;
            }
        }
    }
}

float horizon;
int maxDepth;
bool stopped;

// Prune by an optimistic closing time. This is intentionally less strict
// than the backup-route test in evaluate(): opponents also move away.
float planningLimit(int eta) {
    return horizon * eta + .5f * approach + 1.5f;
}

bool extendLine(int t, int w) {
    if (owner[w] == -2) return false;
    path[t] = w;
    if (owner[w] == me) {
        evaluate(t);
        return false;
    }
    if (wall[y(w)] & bit(w)) return false;
    int limit = min(arrival[t - 1], alertTime[w]);
    int length = t + toBase[w];
    if (length > maxDepth || length > planningLimit(limit)) return false;
    arrival[t] = limit;
    toggle(w);
    return true;
}

void finishRay(int t, int d) {
    int v = path[t];
    int n = t + ray[d][v];
    if (n > maxDepth || n > planningLimit(arrival[t])) return;
    int k = t;
    while (k + 1 < n) {
        v += step[d];
        if (wall[y(v)] & bit(v)) break;
        path[++k] = v;
        arrival[k] = min(arrival[k - 1], alertTime[v]);
        toggle(v);
    }
    if (k + 1 == n && n <= planningLimit(arrival[k])) {
        path[n] = v + step[d];
        evaluate(n);
    }
    while (k > t) toggle(path[k--]);
}

void thirdLeg(int t, int d, int side, int sample) {
    int back = d ^ 2, across = side ^ 2;
    // C-shaped returns also work when we have a very narrow launch pad.
    int k = t;
    while (k < maxDepth && extendLine(k + 1, path[k] + step[back])) {
        k++;
        int v = path[k], n = k + ray[across][v];
        if (n <= maxDepth && (ray[across][v - step[back]] >= INF ||
            ray[across][v + step[back]] >= INF || (k - t) % sample == 0)) {
            finishRay(k, across);
        }
    }
    work += k - t + 1;
    while (k > t) toggle(path[k--]);
    if (ray[d][path[t]] < INF) finishRay(t, d);
}

// Enumerate straight, L, U and four-leg returns. Push/pop trail bits as
// we walk the search tree, sharing the prefix between neighboring loops.
void explore(int d, int sample) {
    int a = approach;
    int first = path[approach] + step[d];
    int limit = min(deadline, enemyTime[first]);
    maxDepth = min({leftTurns, PATH - 1, int(planningLimit(limit))});
    if (maxDepth <= approach) return;
    while (a < maxDepth && extendLine(a + 1, path[a] + step[d])) {
        a++;
        for (int side : {(d + 1) & 3, (d + 3) & 3}) {
            int b = a;
            while (b < maxDepth && extendLine(b + 1, path[b] + step[side])) {
                b++;
                if (sample <= 2 || b - a <= 2 || (b + 3 * a + turn) % (sample - 1) == 0) {
                    thirdLeg(b, d, side, sample);
                }
            }
            while (b > a) toggle(path[b--]);
        }
        if (trials > 4400 || work > 180000 || lowTime()) {
            stopped = true;
            break;
        }
    }
    while (a > approach) toggle(path[a--]);
}

struct Exit {
    int v, dir, dist;
    float priority;
};
int walkDist[size], walkPrev[size];
vector<Exit> exits;
// Interior travel is safe from cuts. BFS to every reachable departure
// edge, then spend more of the search on nearby, open, lucrative exits.
void findExits() {
    exits.clear();
    fill_n(walkDist, size, INF);
    walkDist[start] = 0;
    queueBuf[0] = start;
    for (int k = 0, n = 1; k < n; k++) {
        int v = queueBuf[k], len = walkDist[v];
        for (int d = 0; d < 4; d++) {
            int w = v + step[d];
            if (k == 0 && d == (heading ^ 2)) continue;
            if (owner[w] == -2 || len + 2 > leftTurns || len > 52) continue;
            if (owner[w] == me) {
                if (walkDist[w] == INF) {
                    queueBuf[n++] = w;
                    walkDist[w] = len + 1;
                    walkPrev[w] = v;
                }
                continue;
            }
            float space = 0;
            for (int u = w, j = 0; j < 6 && owner[u] != -2 && owner[u] != me; j++, u += step[d]) {
                space += owner[u] < 0 ? 1.f : (N == 2 ? 2.45f : 1.65f);
            }
            float priority = (min(43, enemyTime[w]) + 3.f) * (space + 9.f) / (len + 6.f);
            if (len <= 1) priority *= 1.2f;
            exits.push_back({v, d, len, priority});
        }
    }
    sort(exits.begin(), exits.end(), [](const Exit& a, const Exit& b) {
        return a.priority > b.priority;
    });
}

void search() {
    horizon = N == 2 ? 1.63f : 1.7f;
    prepareBoard();
    predict();
    prepareSearch();
    oldPlan();
    retreats();
    stopped = false;
    if (drawn) {
        approach = 0;
        for (int d : {heading, (heading + 1) & 3, (heading + 3) & 3}) {
            explore(d, 2);
            if (stopped) break;
        }
    } else {
        findExits();
        vector<Exit> done;
        for (auto e : exits) {
            bool similar = false;
            if (e.dist > 2 && done.size() >= 4) {
                for (const Exit &other : done) {
                    if (e.dir == other.dir && md(e.v, other.v) < 4) {
                        similar = true;
                        break;
                    }
                }
            }
            if (similar) continue;
            approach = e.dist;
            arrival[approach] = deadline;
            int v = e.v;
            for (int i = approach; i > 0; i--) {
                path[i] = v;
                v = walkPrev[v];
            }
            explore(e.dir, enemyTime[e.v] < 19 ? 2 : (done.size() < 4 ? 3 : 5));
            done.push_back(e);
            if (stopped || done.size() >= 26) break;
        }
    }
}

// In a melee, chasing one opponent repeatedly can leave a whole flank
// to the other two. Don't trade our growing loop for a low-impact cut.
bool lowPriority(int i) {
    if (N != 4 || deadline <= backTime[me] || p[i].deaths < 3 + turn / 65) return false;
    int high = p[me].area;
    for (int j = 0; j < N; j++) if (active(j)) high = max(high, p[j].area);
    int potential = p[i].area + 4 * (p[i].len + min(15, backTime[i]));
    return potential < high + 65;
}

// A cut is still effective on the frame in which the victim would close.
int intercept() {
    float best = 0;
    int pick = -1;
    for (int i = 0; i < N; i++) if (active(i) && p[i].len) {
        int t = canCut[me][i];
        if (t > leftTurns || t > deadline || t > backTime[i] || t >= INF) continue;
        if (lowPriority(i) && (t > 1 || (drawn > 4 && owner[cutCell[me][i]] != me))) continue;
        float prize = p[i].len + min(20, backTime[i]) + 5.f;
        if (drawn && deadline > backTime[me] && leftTurns > backTime[me]) {
            if (t + toBase[cutCell[me][i]] > leftTurns && p[me].area < p[i].area) prize *= .25f;
            if (drawn > 4 && prize < (N == 2 ? 1.05f : 1.75f) * drawn) continue;
        }
        if (N == 4 && t > 2 && p[i].area < p[me].area - 120 && drawn > 0) continue;
        // Avoid a repeating trade of cuts near the enemy spawn if behind.
        if (N == 2 && deadline > backTime[me] && p[me].deaths && p[me].area <= p[i].area) {
            int target = cutCell[me][i];
            if (toBase[target] + 1 >= md(target, spawn[i])) continue;
        }
        float value = prize / (t + 1);
        if (value > best) {
            best = value;
            pick = cutCell[me][i];
        }
    }
    if (pick != -1) {
        while (prevStep[pick] != start) pick = prevStep[pick];
        return direction(start, pick);
    }
    return -1;
}

int fallback() {
    int choice = heading;
    float top = -1e6f;
    for (int d = 0; d < 4; d++) {
        int v = start + step[d];
        if (d == (heading ^ 2) || owner[v] == -2 || trail[v] == me) continue;
        float value = (owner[v] == me ? 10.f : 0.f) - toBase[v];
        if (enemyTime[v] <= 1) value -= 20;
        if (nearPlayer >= 0) value -= md(v, p[nearPlayer].pos);
        if (value > top) {
            top = value;
            choice = d;
        }
    }
    return choice;
}

// A reset is useful when a distant intruder crosses our spawn and the
// normal approach would be too late. Enumerate short routes to a reset.
int resetRoute(int v, int dir, bool outside, int remaining) {
    for (int d = 0; d < 4; d++) {
        if (d == (dir ^ 2)) continue;
        int w = v + step[d];
        if (owner[w] == -2 || trail[w] == me) return d;
        if (remaining < 2 || trail[w] >= 0) continue;
        bool out = owner[w] != me;
        if (!out && outside) continue;
        if (out) trail[w] = me;
        int next = resetRoute(w, d, out, remaining - 1);
        if (out) trail[w] = -1;
        if (next >= 0) return d;
    }
    return -1;
}

int teleportCut() {
    float top = 0;
    int pick = -1;
    for (int i = 0; i < N; i++) if (active(i) && p[i].len && backTime[i] <= leftTurns) {
        if (lowPriority(i)) continue;
        int home = backTime[i];
        if (home >= INF || canCut[me][i] <= home) continue;
        int dist = INF, s = spawn[me];
        if (md(s, p[i].pos) - p[i].len > home - 2) continue;
        for (int b = 1; b <= H; b++) for (int v = cell(1, b); v <= cell(W, b); v++) {
            if (trail[v] != i) continue;
            int l = md(v, s);
            if (l < dist) {
                if (l == 0) l = 4;
                else if (v == s - l * step[orientation[me]]) l += 2;
                dist = min(dist, l);
            }
        }
        if (dist >= home) continue;
        float own = drawn ? drawn + min(backTime[me], 20) : 2;
        float theirs = p[i].len + home;
        if (deadline <= backTime[me] || backTime[me] > leftTurns) own *= .20f;
        float merit = theirs - (N == 2 ? 1.3f : .9f) * own - 4;
        if (merit <= top) continue;
        for (int cost = 1; cost <= min(6, home - dist); cost++) {
            int d = resetRoute(start, heading, drawn > 0, cost);
            if (d < 0) continue;
            pick = d;
            top = merit;
            break;
        }
    }
    return pick;
}

// Short endgame: the value of a cut depends on the final ranking, not on
// the lengths of the lines. Simulate joint moves, including simultaneous
// closures. The masks of a player's claim are independent of the other
// players' moves once we know that they survived and made it home.
struct Position {
    Player unit[4];
    Bits land[4][rows], line[4][rows];

    void close(const bool closing[]) {
        Bits enclosed[4][rows]{};
        for (int i = 0; i < N; i++) if (closing[i]) {
            Bits blocks[rows]{}, spans[rows]{};
            for (int b = 1; b <= H; b++) {
                blocks[b] = land[i][b] | line[i][b];
                spans[b] = horizontalInterior(blocks[b]);
            }
            flood(enclosed[i], blocks, spans);
        }
        for (int b = 1; b <= H; b++) {
            Bits any = 0, contested = 0, roads = 0;
            for (int i = 0; i < N; i++) if (closing[i]) {
                contested |= any & enclosed[i][b];
                any |= enclosed[i][b];
                roads |= line[i][b];
            }
            Bits changed = ((any & ~contested) | roads) & openTiles[b];
            if (!(changed | roads)) continue;
            for (int i = 0; i < N; i++) {
                unit[i].area -= popcount(changed & land[i][b]);
                land[i][b] &= ~changed;
                if (closing[i]) {
                    Bits acquired = (line[i][b] | (enclosed[i][b] & ~roads)) & changed;
                    land[i][b] |= acquired;
                    unit[i].area += popcount(acquired);
                    line[i][b] = 0;
                }
            }
        }
    }

    void play(const int moves[]) {
        int next[4]{};
        bool dead[4]{}, closing[4]{}, any = false;
        for (int i = 0; i < N; i++) if (!p[i].out) {
            int v = next[i] = unit[i].pos + step[moves[i]];
            if (owner[v] == -2) {
                dead[i] = true;
                continue;
            }
            for (int j = 0; j < i; j++) if (!p[j].out) {
                if (v == next[j] || (v == unit[j].pos && next[j] == unit[i].pos))
                    dead[i] = dead[j] = true;
            }
            for (int j = 0; j < N; j++)
                if (line[j][y(v)] & bit(v)) dead[j] = true;
        }
        for (int i = 0; i < N; i++) if (!p[i].out) {
            Player &q = unit[i];
            if (dead[i]) {
                q.pos = spawn[i];
                q.dir = orientation[i];
                q.len = 0;
                q.deaths++;
                fill_n(line[i], rows, 0);
                continue;
            }
            int v = q.pos = next[i];
            q.dir = moves[i];
            if (!(land[i][y(v)] & bit(v))) {
                line[i][y(v)] |= bit(v);
                q.len++;
            } else if (q.len) {
                q.len = 0;
                any = closing[i] = true;
            }
        }
        if (any) close(closing);
    }

    float result() const {
        int score = 0;
        for (int i = 0; i < N; i++) if (active(i)) {
            int margin = unit[me].area - unit[i].area;
            score += margin + 100000 * ((margin > 0) - (margin < 0));
        }
        return float(score) - .1f * (unit[me].deaths - p[me].deaths);
    }
};

float finish(const Position &state, int depth, int &choice) {
    float best = -1e8f;
    int replies = N == 2 ? 3 : 27;
    for (int turnBy : {0, 1, 3}) {
        int moves[4]{};
        moves[me] = (state.unit[me].dir + turnBy) & 3;
        float worst = 1e8f, sum = 0;
        for (int r = 0; r < replies; r++) {
            if (depth > 1 && lowTime()) {
                choice = -1;
                return 0;
            }
            int code = r;
            for (int i = 0; i < N; i++) if (i != me) {
                moves[i] = (state.unit[i].dir + 3 + code % 3) & 3;
                code /= 3;
            }
            Position next = state;
            next.play(moves);
            int ignored = -1;
            float value = depth == 1 ? next.result() : finish(next, depth - 1, ignored);
            if (depth > 1 && ignored < 0) {
                choice = -1;
                return 0;
            }
            worst = min(worst, value);
            sum += value;
        }
        // Prefer forcing lines; use the other replies to distinguish
        // moves with similar worst cases.
        float score = .93f * worst + .07f * (sum / replies);
        if (score > best) {
            best = score;
            choice = moves[me];
        }
    }
    return best;
}

int endgame() {
    prepareBoard();
    Position state{};
    for (int i = 0; i < N; i++) {
        state.unit[i] = p[i];
        copy_n(estates[i], rows, state.land[i]);
        copy_n(lines[i], rows, state.line[i]);
    }
    int choice = -1;
    finish(state, leftTurns, choice);
    return choice;
}

int decide() {
    distances();
    if (leftTurns <= (N == 2 ? 4 : 2)) {
        int move = endgame();
        if (move >= 0) return move;
    }
    int cut = intercept();
    if (cut < 0) cut = teleportCut();
    if (cut >= 0) {
        last = Plan();
        return cut;
    }
    search();
    int bestDir = -1;
    float best = -1;
    bool hasSafe = false;
    for (int d = 0; d < 4; d++) if (safe[d] && plans[d].len) hasSafe = true;
    for (int d = 0; d < 4; d++) {
        if (plans[d].score < 0 || (hasSafe && !safe[d])) continue;
        if (plans[d].score > best) {
            best = plans[d].score;
            bestDir = d;
        }
    }
    if (bestDir < 0) {
        last = Plan();
        return fallback();
    }
    last = plans[bestDir];
    return bestDir;
}
}

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    if (!bot::init()) return 0;
    while (bot::readState()) {
        int d = bot::decide();
        cout << bot::turn << ' ' << bot::names[d] << endl;
    }
    return 0;
}
