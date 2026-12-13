// Simultaneous-action Bomberman. All information comes from the public state.
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <queue>
#include <string>
#include <utility>
#include <vector>

#if defined(__GNUC__) && !defined(__clang__) && (defined(__x86_64__) || defined(__i386__))
#pragma GCC target("popcnt")
#endif

namespace {
using namespace std;
using Clock = chrono::steady_clock;
using U64 = uint64_t;
using Byte = uint8_t;
using Cell = uint16_t;

constexpr int W = 25, N = W * W, WORDS = 10, MAXP = 10, H = 24;
constexpr int step[5] = {-W, W, -1, 1, 0};
constexpr char dirs[] = "UDLRS";
int n, players, me, limit, fuse, radius, capacity, duration, shrinkStart, interval;
int turn, middle, center, leftAlive, rival;
int pos[MAXP], prior[MAXP], lastSeen[N];
int oldAction = 4, blockedTurns, repeated, quiet;
bool justDropped[MAXP];
float credit[MAXP], bombHabit[MAXP], stillHabit[MAXP];
int edge[N], expires[N], centerDist[N], centerRing[N], baseDegree[N];
Clock::time_point started, deadline;
unsigned drawSeed = 178931;
bool expired() { return Clock::now() >= deadline; }
double ms() { return chrono::duration<double, milli>(Clock::now() - started).count(); }

unsigned randomWord() {
    drawSeed ^= drawSeed << 13;
    drawSeed ^= drawSeed >> 17;
    drawSeed ^= drawSeed << 5;
    return drawSeed;
}
float uniform() { return (randomWord() >> 8) * (1.f / 16777216.f); }
int at(int x, int y) { return y * W + x; }
int dist(int p, int q) { return abs(p / W - q / W) + abs(p % W - q % W); }
int target(int p, int a) { return p + step[a % 5]; }
int shrink(int t) { return t < shrinkStart ? 0 : 1 + (t - shrinkStart) / interval; }

struct Grid {
    U64 v[WORDS];
    bool has(int p) const { return (v[p >> 6] >> (p & 63)) & 1; }
    void add(int p) { v[p >> 6] |= U64(1) << (p & 63); }
    void remove(int p) { v[p >> 6] &= ~(U64(1) << (p & 63)); }
};
struct Bomb {
    Cell p;
    Byte owner, due;
};
Grid floorAt[H + 1], initialCrates, fireFrom[MAXP];
Bomb initialBomb[20];
int bombCount;
Grid initialFire;
char board[N];

bool init() {
    string token;
    if (!(cin >> token >> n >> players >> me >> limit >> fuse >> radius >> capacity
              >> duration >> shrinkStart >> interval)) return false;
    middle = n / 2;
    center = at(middle, middle);
    drawSeed ^= unsigned(me + 1) * 31019231u;
    fill(lastSeen, lastSeen + N, -200);
    fill(bombHabit, bombHabit + MAXP, .19f);
    fill(stillHabit, stillHabit + MAXP, .18f);
    fill(board, board + N, '#');
    for (int p = 0; p < N; ++p) {
        int x = p % W, y = p / W;
        edge[p] = min({x, y, n - 1 - x, n - 1 - y});
        centerDist[p] = dist(p, center);
        centerRing[p] = middle - edge[p];
    }
    return true;
}

bool readState() {
    string token, row;
    if (!(cin >> token >> turn)) return false;
    started = Clock::now();
    initialCrates = initialFire = {};
    for (auto &g : fireFrom) g = {};
    for (auto &g : floorAt) g = {};
    cin >> token;
    for (int y = 0; y < n; ++y) {
        cin >> row;
        for (int x = 0; x < n; ++x) {
            int p = at(x, y);
            int dt = shrinkStart + (edge[p] - 1) * interval - turn;
            board[p] = dt <= 0 ? '#' : row[x];
            expires[p] = board[p] == '#' ? 0 : dt;
            if (board[p] == '+') initialCrates.add(p);
            if (expires[p] > 0) floorAt[0].add(p);
        }
    }
    for (int d = 1; d <= H; ++d) {
        floorAt[d] = floorAt[d - 1];
        if (shrink(turn + d) != shrink(turn + d - 1))
            for (int p = 0; p < N; ++p) if (expires[p] == d) floorAt[d].remove(p);
    }
    copy(pos, pos + players, prior);
    leftAlive = 0;
    int id, x, y, alive, count, end;
    for (int i = 0; i < players; ++i) {
        cin >> token >> id >> x >> y >> alive;
        pos[id] = alive && expires[at(x, y)] > 0 ? at(x, y) : 0;
        leftAlive += pos[id] != 0;
    }
    fill(justDropped, justDropped + MAXP, false);
    cin >> token >> count;
    bombCount = 0;
    for (int i = 0; i < count; ++i) {
        cin >> token >> id >> x >> y >> end;
        if (end == turn + fuse - 1) justDropped[id] = true;
        if (expires[at(x, y)] > 0)
            initialBomb[bombCount++] = {Cell(at(x, y)), Byte(id), Byte(max(0, end - turn))};
    }
    cin >> token >> count;
    while (count--) {
        cin >> token >> x >> y >> end;
        if (end >= turn && expires[at(x, y)]) initialFire.add(at(x, y));
    }
    cin >> token >> count;
    while (count--) {
        int num, den, death;
        cin >> token >> id;
        cin >> death >> num >> den;
        credit[id] = float(num) / den;
    }
    cin >> token >> count;
    while (count--) {
        cin >> token >> x >> y >> id >> end;
        if (end >= turn && expires[at(x, y)]) fireFrom[id].add(at(x, y));
    }
    if (!(cin >> token) || token != "END") return false;
    for (int i = 0; i < players; ++i) {
        if (prior[i] && pos[i]) {
            bombHabit[i] += .065f * (float(justDropped[i]) - bombHabit[i]);
            stillHabit[i] += .07f * (float(pos[i] == prior[i]) - stillHabit[i]);
        }
    }
    int us = pos[me];
    blockedTurns = us && us == prior[me] && oldAction % 5 != 4 ? blockedTurns + 1 : 0;
    repeated = turn - lastSeen[us] <= 4 ? repeated + 1 : max(0, repeated - 2);
    quiet = bombCount ? 0 : quiet + 1;
    lastSeen[us] = turn;
    if (!turn)
        for (int p = 0; p < N; ++p) drawSeed = drawSeed * 1000003u + board[p];
    return true;
}

U64 mix(U64 x) {
    x ^= x >> 30;
    x *= 0xbf58476d1ce4e5b9ULL;
    x ^= x >> 27;
    x *= 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

// Positions do not affect the terrain unless a bomb is placed. Intern these
// terrain timelines so all movement pairs can share blasts and escape maps.
struct World {
    int t, count, next;
    unsigned exploded;
    Byte used[MAXP];
    Bomb bombs[20];
    Grid boxes, open, fire, mine, theirs;
    Grid pass, wait; // legal and safe through this blast and next turn's shrink
    U64 boxKey, key;

    bool canDrop(int id, int p) const { return used[id] < capacity && open.has(p); }
    bool burns(int p) const;
    bool myHit(int p) const;
    bool theirHit(int p) const;
};
constexpr int WORLD_CAP = 36000, WORLD_TAB = 1 << 16;
World worlds[WORLD_CAP];
int worldTable[WORLD_TAB], worldCount;
struct Budget {};
bool World::burns(int p) const { return fire.has(p) || worlds[next].fire.has(p); }
bool World::myHit(int p) const { return mine.has(p) || worlds[next].mine.has(p); }
bool World::theirHit(int p) const { return theirs.has(p) || worlds[next].theirs.has(p); }

U64 bombKey(Bomb b) { return mix((1u << 24) + b.p + (b.owner << 10) + (b.due << 14)); }

int storeWorld(const World& src) {
    int slot = int(src.key & (WORLD_TAB - 1));
    int old = worldTable[slot];
    if (old && worlds[old].key == src.key) return old;
    if (worldCount + 1 >= WORLD_CAP) throw Budget{};
    int index = ++worldCount;
    worldTable[slot] = index;
    auto &w = worlds[index];
    w.t = src.t;
    w.next = 0;
    w.count = src.count;
    w.boxKey = src.boxKey;
    w.key = src.key;
    w.boxes = src.boxes;
    w.fire = src.fire;
    w.mine = src.mine;
    w.theirs = src.theirs;
    for (int k = 0; k < WORDS; ++k)
        w.open.v[k] = floorAt[w.t].v[k] & ~w.boxes.v[k];
    memset(w.used, 0, sizeof(w.used));
    for (int j = 0; j < w.count; ++j) {
        Bomb b = w.bombs[j] = src.bombs[j];
        w.open.remove(b.p);
        ++w.used[b.owner];
    }
    return index;
}

int resetWorlds() {
    worldCount = 0;
    memset(worldTable, 0, sizeof(worldTable));
    World root{};
    root.boxes = initialCrates;
    root.fire = initialFire;
    root.mine = fireFrom[me];
    root.theirs = fireFrom[rival];
    root.count = bombCount;
    root.key = mix(19923);
    for (int j = 0; j < bombCount; ++j) {
        root.bombs[j] = initialBomb[j];
        root.key ^= bombKey(root.bombs[j]);
    }
    return storeWorld(root);
}

// All requested placements are at distinct, eligible pre-move positions.
int place(int id, const Bomb *added, int count) {
    if (!count) return id;
    World &w = worlds[id];
    U64 key = w.key;
    for (int j = 0; j < count; ++j) key ^= bombKey(added[j]);
    int slot = int(key & (WORLD_TAB - 1));
    int old = worldTable[slot];
    if (old && worlds[old].key == key) return old;
    World temp;
    temp.key = key;
    temp.t = w.t;
    temp.boxKey = w.boxKey;
    temp.boxes = w.boxes;
    temp.fire = w.fire;
    temp.mine = w.mine;
    temp.theirs = w.theirs;
    temp.count = w.count + count;
    copy(w.bombs, w.bombs + w.count, temp.bombs);
    copy(added, added + count, temp.bombs + w.count);
    return storeWorld(temp);
}

int advance(int id) {
    World &w = worlds[id];
    if (w.next) return w.next;
    World out;
    out.t = w.t + 1;
    out.boxes = w.boxes;
    out.boxKey = w.boxKey;
    out.fire = out.mine = out.theirs = {};
    out.count = 0;
    unsigned pending = 0, gone = 0;
    for (int j = 0; j < w.count; ++j) {
        Bomb b = w.bombs[j];
        if (b.due <= w.t || w.fire.has(b.p)) pending |= 1u << j;
    }
    U64 flamesKey = 0;
    // Rays must test the original snapshot, not the progressively cleared boxes.
    while (pending) {
        int j = countr_zero(pending);
        pending &= pending - 1;
        gone |= 1u << j;
        Bomb b = w.bombs[j];
        Grid *source = b.owner == me ? &out.mine : (b.owner == rival ? &out.theirs : nullptr);
        flamesKey ^= mix(58173u + b.p + 1024u * b.owner);
        out.fire.add(b.p);
        if (source) source->add(b.p);
        for (int d = 0; d < 4; ++d) {
            int q = b.p;
            for (int r = 0; r < radius; ++r) {
                q += step[d];
                if (expires[q] <= w.t) break;
                out.fire.add(q);
                if (source) source->add(q);
                if (w.open.has(q)) continue;
                if (w.boxes.has(q)) {
                    if (out.boxes.has(q)) {
                        out.boxes.remove(q);
                        out.boxKey ^= mix(124091u + q);
                    }
                } else {
                    for (int z = 0; z < w.count; ++z)
                        if (w.bombs[z].p == q && !(gone & (1u << z))) pending |= 1u << z;
                }
                break;
            }
        }
    }
    out.key = mix(19923 + out.t) ^ out.boxKey;
    if (gone) out.key ^= mix(flamesKey ^ w.boxKey);
    for (int j = 0; j < w.count; ++j) {
        Bomb b = w.bombs[j];
        if (!(gone & (1u << j)) && expires[b.p] > out.t) {
            out.key ^= bombKey(b);
            out.bombs[out.count++] = b;
        }
    }
    w.exploded = gone;
    w.next = storeWorld(out);
    for (int k = 0; k < WORDS; ++k) {
        w.wait.v[k] = floorAt[out.t].v[k] & ~(w.fire.v[k] | out.fire.v[k]);
        w.pass.v[k] = w.wait.v[k] & w.open.v[k];
    }
    return w.next;
}

// Four turns cover every bomb remaining just after a move. A local slice of
// five machine words covers the full four-step diamond even across word edges.
struct Slice {
    static constexpr int K = 5;
    U64 bits[K];
    int size() const {
        int cnt = 0;
        for (U64 x : bits) cnt += popcount(x);
        return cnt;
    }
    bool has(int p) const { return (bits[p >> 6] >> (p & 63)) & 1; }
};
inline U64 spread(const Slice &s, int k) {
    U64 lo = k ? s.bits[k - 1] : 0;
    U64 hi = k + 1 < Slice::K ? s.bits[k + 1] : 0;
    U64 v = s.bits[k];
    return (v << 1) | (v >> 1) | (v << W) | (v >> W)
         | (lo >> 63) | (hi << 63) | (lo >> (64 - W)) | (hi << (64 - W));
}

struct Escape {
    float value;
    int life, width, choices, first;
};
struct EscapeCache {
    unsigned key, stamp;
    Escape escape;
};
unsigned generation;
EscapeCache escapeCache[1 << 16];

// Count only cells lying on a path all the way through the last blast. The
// backward pass distinguishes five apparent options from one true exit.
Escape escape(int id, int p) {
    unsigned key = unsigned(id * 1024 + p);
    auto &cache = escapeCache[(key * 2654435769u) >> 16];
    if (cache.stamp == generation && cache.key == key) return cache.escape;
    int start = clamp((p - 4 * (W + 1)) / 64, 0, WORDS - Slice::K);
    int c = p - 64 * start;
    Slice cells[5];
    cells[0] = {};
    cells[0].bits[c >> 6] = U64(1) << (c & 63);
    const World *frames[4];
    int life = 0;
    for (int t = 0; t < 4; ++t) {
        const auto &w = worlds[id];
        frames[t] = &w;
        id = advance(id);
        U64 any = 0;
        for (int k = 0; k < Slice::K; ++k) {
            U64 r = cells[t].bits[k] & w.wait.v[k + start];
            r |= spread(cells[t], k) & w.pass.v[k + start];
            cells[t + 1].bits[k] = r;
            any |= r;
        }
        if (!any) break;
        ++life;
    }
    int widths[5]{};
    widths[life] = cells[life].size();
    for (int t = life - 1; t >= 1; --t) {
        const World &w = *frames[t];
        Slice legal;
        for (int k = 0; k < Slice::K; ++k)
            legal.bits[k] = cells[t + 1].bits[k] & w.pass.v[k + start];
        for (int k = 0; k < Slice::K; ++k)
            cells[t].bits[k] &= spread(legal, k) | cells[t + 1].bits[k];
        widths[t] = cells[t].size();
    }
    int first = 0;
    if (life) {
        for (int a = 0; a < 5; ++a)
            if (cells[1].has(c + step[a])) first |= 1 << a;
    }
    float value = 2.2f * widths[1] + 1.05f * widths[2] + .74f * widths[3] + .62f * widths[4];
    if (widths[1] <= 1) value -= 8;
    if (!(first & 16)) value -= 3;
    if (widths[4] < 5) value -= (5 - widths[4]) * 2.3f;
    // An escape into space about to be walled off is not a full escape.
    int future = min(H, worlds[id].t + 7);
    if (life == 4 && shrink(turn + future) > shrink(turn + worlds[id].t)) {
        int permanent = 0;
        for (int k = 0; k < Slice::K; ++k)
            permanent += popcount(cells[4].bits[k] & floorAt[future].v[start + k]);
        value -= .65f * (widths[4] - permanent);
        if (permanent < 4) value -= (4 - permanent) * 5.5f;
    }
    cache = {key, generation, {value, life, widths[4], widths[1], first}};
    return cache.escape;
}

constexpr int INF = 10000;
int toPlayer[MAXP][N], pathCost[N], toCore[N], otherDist[N], stub[N];
float area[N], positionValue[N];
int distanceToRival;
bool duel, closeGame;
int untilRing;

void distances(int p, int *out) {
    fill(out, out + N, INF);
    int queue[N], l = 0, r = 0;
    queue[r++] = p;
    out[p] = 0;
    while (l < r) {
        int u = queue[l++];
        for (int d = 0; d < 4; ++d) {
            int q = u + step[d];
            if (board[q] == '.' && out[q] == INF) {
                out[q] = out[u] + 1;
                queue[r++] = q;
            }
        }
    }
}

// Strip dead ends from the *next* usable road network. In particular, the
// penultimate even-centered shrink leaves eight tempting one-cell cul-de-sacs.
void escapeNetwork() {
    int queue[N], degree[N]{}, head = 0, tail = 0;
    fill(stub, stub + N, INF);
    for (int p = 0; p < N; ++p) if (board[p] == '.' && expires[p] > 13) {
        for (int d = 0; d < 4; ++d) {
            int q = p + step[d];
            degree[p] += board[q] == '.' && expires[q] > 13;
        }
        if (degree[p] < 2) queue[tail++] = p;
    }
    while (head < tail) {
        int p = queue[head++];
        for (int d = 0; d < 4; ++d) {
            int q = p + step[d];
            if (degree[q] >= 2 && --degree[q] == 1) queue[tail++] = q;
        }
    }
    head = tail = 0;
    for (int p = 0; p < N; ++p) if (degree[p] >= 2) {
        stub[p] = 0;
        queue[tail++] = p;
    }
    while (head < tail) {
        int p = queue[head++];
        for (int d = 0; d < 4; ++d) {
            int q = p + step[d];
            if (stub[q] == INF && board[q] == '.') {
                stub[q] = stub[p] + 1;
                queue[tail++] = q;
            }
        }
    }
}

// Traversing a sealed row costs several turns: place, retreat, let fire clear.
// A cost field through crates lets the opening aim at useful breaches instead
// of greedily farming boxes in an irrelevant corner.
void pathsTo(int *cost, bool towardRival) {
    using Pair = pair<int, int>;
    priority_queue<Pair, vector<Pair>, greater<Pair>> pq;
    fill(cost, cost + N, INF);
    for (int p = 0; p < N; ++p) if (board[p] != '#') {
        bool end = towardRival ? p == pos[rival] : centerDist[p] <= (middle % 2 ? 0 : 1);
        if (end) {
            cost[p] = 0;
            pq.push({0, p});
        }
    }
    while (!pq.empty()) {
        auto [v, p] = pq.top();
        pq.pop();
        if (cost[p] != v) continue;
        int nv = v + (board[p] == '+' ? 6 : 1);
        for (int d = 0; d < 4; ++d) {
            int q = p + step[d];
            if (board[q] != '#' && cost[q] > nv) {
                cost[q] = nv;
                pq.push({nv, q});
            }
        }
    }
}

float shrinkTax(int p, int t) {
    int room = expires[p] - t;
    if (room > 16) return 0;
    if (room > 6) return (17 - room) * 1.65f;
    return 19 + (6 - room) * (room > 2 ? 4.f : 7.f);
}

void analyzeMap() {
    int us = pos[me];
    duel = leftAlive <= 2;
    untilRing = shrinkStart + (middle - 3) * interval - turn;
    closeGame = untilRing <= 10;
    int nearest = INF * 2;
    rival = me;
    for (int i = 0; i < players; ++i) if (pos[i]) {
        distances(pos[i], toPlayer[i]);
        if (i == me) continue;
        int md = dist(pos[i], us);
        int near = min(toPlayer[i][us] * 3, md * 3 + 10) + md;
        if (near < nearest) {
            nearest = near;
            rival = i;
        }
    }
    distanceToRival = toPlayer[rival][us];
    pathsTo(toCore, false);
    pathsTo(pathCost, true);
    escapeNetwork();
    for (int p = 0; p < N; ++p) if (expires[p]) {
        baseDegree[p] = 0;
        for (int d = 0; d < 4; ++d) baseDegree[p] += board[p + step[d]] == '.';
        otherDist[p] = INF;
        for (int i = 0; i < players; ++i) if (pos[i] && i != me && i != rival)
            otherDist[p] = min(otherDist[p], toPlayer[i][p]);
        area[p] = 0;
        for (int y = max(1, p / W - 3); y <= min(n - 2, p / W + 3); ++y)
            for (int x = max(1, p % W - 3); x <= min(n - 2, p % W + 3); ++x) {
                int q = at(x, y), r = dist(p, q);
                if (r <= 3 && board[q] == '.' && expires[q] > 7)
                    area[p] += r <= 2 ? 1.f : .5f;
            }
        float central = turn + 48 >= shrinkStart ? 3.25f : 1.15f;
        if (untilRing <= 52) central = 4.f;
        float s = -central * (.66f * centerRing[p] + .34f * centerDist[p]);
        s -= min(toCore[p], 24) * (turn + 35 > shrinkStart ? 1.1f : .26f);
        if (stub[p] < INF) s -= min(4, stub[p]) * (duel ? 5.f : 10.f);
        if (!duel && board[p] == '.') {
            // Long straight lanes without a side exit can be pinched from
            // both ends, even if they are part of a cycle.
            int side = 4;
            for (int d = 0; d < 4; ++d) {
                int q = p;
                for (int j = 0; j < 4 && expires[q] > 8 && board[q] == '.'; ++j) {
                    if ((board[q - W] == '.' || board[q + W] == '.') &&
                        (board[q - 1] == '.' || board[q + 1] == '.')) {
                        side = min(j, side);
                        break;
                    }
                    q += step[d];
                }
            }
            s -= 6 * max(0, side - 1);
        }
        if (untilRing <= 4 * interval) {
            bool hub = (middle % 2) ? p == center : centerRing[p] == 1;
            float importance = untilRing <= interval + 12 ? 1.f : .55f;
            if (hub) s += importance * (middle % 2 ? 43 : 26);
            if (middle % 2 && centerDist[p] == 1) s += 8 * importance;
            if (!(middle % 2) && centerRing[p] == 2) s -= 10 * importance;
            if (centerRing[p] <= 1 && baseDegree[p] >= 3) s += 2.7f;
        }
        if (!duel && !(middle % 2) && turn + 40 >= shrinkStart) {
            // The eight inner cells are the only loop left two shrinks
            // before the finish. Enter it before the radial gates jam.
            if (centerRing[p] == 1) s += untilRing < 58 ? 27 : 7;
            if (centerDist[p] == 1 && untilRing <= interval + 2) s += 5;
        }
        positionValue[p] = s;
    }
}

// A tiny zero-sum matrix game. A saddle point is by far the usual case.
// Otherwise pivot a positive-payoff LP; the dual gives our mixed policy.
struct GameMatrix {
    int m, n;
    float v[10][10];

    float solve(float *policy = nullptr, float caution = 0) const {
        float lo = -1e8f, hi = 1e8f, mn = 1e8f, mx = -1e8f;
        float cols[10];
        fill(cols, cols + n, -1e8f);
        int best = 0;
        for (int i = 0; i < m; ++i) {
            float row = 1e8f;
            for (int j = 0; j < n; ++j) {
                row = min(row, v[i][j]);
                cols[j] = max(cols[j], v[i][j]);
            }
            mn = min(mn, row);
            if (row > lo) {
                best = i;
                lo = row;
            }
        }
        for (int j = 0; j < n; ++j) {
            hi = min(hi, cols[j]);
            mx = max(mx, cols[j]);
        }
        if (policy) {
            fill(policy, policy + m, 0.f);
            policy[best] = 1.f;
        }
        if (hi <= lo + 1e-5f) return lo;
        double a[11][11];
        int basic[10], freeVar[10];
        double range = max(1e-5, double(mx - mn));
        for (int i = 0; i < m; ++i) {
            basic[i] = i;
            for (int j = 0; j < n; ++j) a[i][j] = 1. + (v[i][j] - mn) / range;
            a[i][n] = 1.;
        }
        for (int j = 0; j < n; ++j) {
            freeVar[j] = m + j;
            a[m][j] = -1.;
        }
        a[m][n] = 0.;
        for (int iter = 0; iter < 32; ++iter) {
            int col = -1;
            for (int j = 0; j < n; ++j)
                if (a[m][j] < -1e-9 && (col < 0 || a[m][j] < a[m][col])) col = j;
            if (col < 0) break;
            int row = -1;
            double minimum = 1e20;
            for (int i = 0; i < m; ++i) if (a[i][col] > 1e-10) {
                double ratio = a[i][n] / a[i][col];
                if (ratio < minimum) {
                    row = i;
                    minimum = ratio;
                }
            }
            if (row < 0) return lo;
            swap(basic[row], freeVar[col]);
            double inv = 1. / a[row][col];
            a[row][col] = 1.;
            for (int j = 0; j <= n; ++j) a[row][j] *= inv;
            for (int i = 0; i <= m; ++i) if (i != row) {
                double factor = a[i][col];
                a[i][col] = 0.;
                for (int j = 0; j <= n; ++j) a[i][j] -= factor * a[row][j];
            }
        }
        if (!(a[m][n] > 0)) return lo;
        if (policy) {
            fill(policy, policy + m, 0.f);
            for (int j = 0; j < n; ++j) if (freeVar[j] < m)
                policy[freeVar[j]] = max(0.f, float(a[m][j] / a[m][n]));
        }
        float result = clamp(float(mn + range * (1. / a[m][n] - 1.)), lo, hi);
        return result + caution * (lo - result);
    }
};

struct Moves {
    int count, simple, act[10];
    Moves() = default;
    Moves(const World &w, int who, int p) {
        simple = 0;
        for (int d = 0; d < 4; ++d) if (w.open.has(p + step[d])) act[simple++] = d;
        act[simple++] = 4;
        count = simple;
        if (w.canDrop(who, p)) {
            for (int i = 0; i < simple; ++i) act[count++] = act[i] + 5;
        }
    }
};
struct Battle {
    GameMatrix game;
    Moves ours, enemy;
};

float resultScore(bool aDies, bool bDies, bool ourKill, bool theirKill, int t) {
    if (duel) {
        // Do not let a player with a big kill lead "force" us into
        // throwing away a survival point merely by threatening suicide.
        if (!aDies) return 1100.f - t * 3 + (ourKill ? 20 : 0);
        if (!bDies) return -1100.f + t * 3 - (theirKill ? 20 : 0);
        float gap = credit[me] - credit[rival] + int(ourKill) - int(theirKill);
        if (gap > .001f) return 1005.f - t * 3;
        if (gap < -.001f) return -1005.f + t * 3;
        return -4;
    }
    if (aDies) return -1200.f + int(ourKill) * 120 + t * 6;
    return (ourKill ? 590.f : 425.f) - t * 2;
}

// A shrink kill does not end the action: the last player must still dodge
// that turn's explosions. If trapped, choose the best simultaneous score.
float shrinkResult(int id, int x, int y) {
    const auto &w = worlds[id];
    int t = w.t;
    bool da = expires[x] <= t, db = expires[y] <= t;
    if (!duel || (da && db)) return resultScore(da, db, false, false, t);
    int survivor = da ? y : x;
    advance(id);
    float best = da ? 2000.f : -2000.f;
    for (int d = 0; d < 5; ++d) {
        int q = survivor + step[d];
        if (d != 4 && !w.open.has(q)) continue;
        if (!w.burns(q)) return resultScore(da, db, false, false, t);
        float v = resultScore(true, true, da && w.myHit(q), db && w.theirHit(q), t);
        best = da ? min(best, v) : max(best, v);
    }
    return best;
}

int contested(const Escape &e, int us, int them) {
    if (dist(us, them) > 2 || (e.first & 16)) return 0;
    int free = 0;
    for (int d = 0; d < 4; ++d)
        if ((e.first & (1 << d)) && dist(us + step[d], them) > 1) ++free;
    return free ? 0 : (e.choices == 1 ? 56 : 20);
}

float evaluate(int id, int a, int b) {
    const auto &w = worlds[id];
    int t = w.t;
    Escape x = escape(id, a), y = escape(id, b);
    if (x.life < 4 || y.life < 4) {
        if (x.life < y.life) return -965.f + (t + x.life) * 6;
        if (x.life > y.life) return (duel ? 965.f : 445.f) - (t + y.life) * 5;
        if (!duel) return -865.f + (t + x.life) * 6;
        // Both run out of space simultaneously. Look at the source when a
        // player must die on this particular turn, not just the death time.
        if (x.life == 0) {
            bool kill = w.myHit(b), killed = w.theirHit(a);
            return .77f * resultScore(true, true, kill, killed, t);
        }
    }
    float va = x.value + positionValue[a] - shrinkTax(a, t);
    float vb = y.value + positionValue[b] - shrinkTax(b, t);
    va -= contested(x, a, b);
    vb -= contested(y, b, a);
    va -= w.used[me] == 2 ? 3.f : 0;
    vb -= w.used[rival] == 2 ? 3.f : 0;
    if (!duel) {
        va -= max(0, 5 - otherDist[a]) * 4.5f;
        return 1.3f * va - .68f * vb;
    }
    return va - vb;
}

struct SearchCache {
    U64 key;
    float value;
    unsigned stamp;
    int bound;
};
struct Hint {
    U64 key;
    unsigned stamp;
    int row, col;
};
SearchCache trans[1 << 17];
Hint hints[1 << 15];
int nodes, deepest;
namespace tiny { bool probe(const World&, int, int, float&); }

constexpr float BIG = 5000;
float search(int id, int a, int b, int depth, Battle *root = nullptr,
             float alpha = -BIG, float beta = BIG);

// A child game has at most four distinct bomb configurations, regardless of
// how many direction pairs it has. Resolve movements only after both drops.
struct Simultaneous {
    int id, a, b, depth, t;
    Moves ma, mb;
    int branches[4]{};

    Simultaneous(int id0, int p, int q, int dep) :
        id(id0), a(p), b(q), depth(dep), t(worlds[id0].t),
        ma(worlds[id0], me, p), mb(worlds[id0], rival, q) {}

    float payoff(int i, int j, float alpha, float beta) {
        int ai = ma.act[i], bj = mb.act[j];
        bool dropA = ai >= 5, dropB = bj >= 5;
        int &branch = branches[dropA + 2 * dropB];
        if (!branch) {
            Bomb drops[2];
            int number = 0;
            if (dropA) drops[number++] = {Cell(a), Byte(me), Byte(t + fuse)};
            if (dropB) drops[number++] = {Cell(b), Byte(rival), Byte(t + fuse)};
            branch = place(id, drops, number);
            advance(branch);
        }
        const auto &placed = worlds[branch];
        int u = target(a, ai), v = target(b, bj);
        if (dropB && u == b) u = a;
        if (dropA && v == a) v = b;
        int x = u == v ? a : u, y = u == v ? b : v;
        bool da = placed.burns(x), db = placed.burns(y);
        if (da || db) {
            if (!duel && !da && (expires[x] <= t + 1 || escape(placed.next, x).life < 4))
                return -710;
            return resultScore(da, db, db && placed.myHit(y), da && placed.theirHit(x), t);
        }
        if (expires[x] <= t + 1 || expires[y] <= t + 1)
            return shrinkResult(placed.next, x, y);
        return search(placed.next, x, y, depth - 1, nullptr, alpha, beta);
    }

    int guess(const Moves &moves, int p) const {
        int best = moves.simple - 1;
        float score = -BIG;
        for (int i = 0; i < moves.simple; ++i) {
            int q = target(p, moves.act[i]);
            float s = 2.5f * baseDegree[q] + positionValue[q] - shrinkTax(q, t + 1);
            if (worlds[id].fire.has(q)) s -= 100;
            if (p == q) s += .16f;
            if (s > score) {
                best = i;
                score = s;
            }
        }
        return best;
    }

    // Test a putative saddle by looking for one profitable deviation at a
    // time. Each test uses a bound from the pivot, recursively. A cycle can
    // indicate a mixed equilibrium; only then do we need the entire matrix.
    float solve(float alpha, float beta, int &row, int &col, Battle *root) {
        if (!root) {
            unsigned tried[10]{};
            for (int k = 0; k < 7; ++k) {
                if (tried[row] & (1u << col)) break;
                tried[row] |= 1u << col;
                float v = payoff(row, col, alpha, beta);
                int old = col;
                if (v > alpha) {
                    float ceiling = min(v, beta);
                    for (int j = 0; j < mb.count; ++j) if (j != col) {
                        if (payoff(row, j, alpha, ceiling) < ceiling) {
                            col = j;
                            break;
                        }
                    }
                    if (col != old) continue;
                    if (v >= beta) return beta;
                }
                float floor = max(v, alpha);
                old = row;
                for (int i = 0; i < ma.count; ++i) if (i != row) {
                    if (payoff(i, col, floor, beta) > floor) {
                        row = i;
                        break;
                    }
                }
                if (row == old) return floor;
            }
        }
        GameMatrix g{};
        g.m = ma.count;
        g.n = mb.count;
        float low = -BIG, high = BIG;
        float worst[10];
        fill(worst, worst + g.n, -BIG);
        for (int i = 0; i < g.m; ++i) {
            float floor = BIG;
            for (int j = 0; j < g.n; ++j) {
                float v = g.v[i][j] = payoff(i, j, -BIG, BIG);
                floor = min(floor, v);
                worst[j] = max(worst[j], v);
            }
            if (floor > low) { row = i; low = floor; }
        }
        for (int j = 0; j < g.n; ++j)
            if (worst[j] < high) { col = j; high = worst[j]; }
        if (root) {
            root->game = g;
            root->ours = ma;
            root->enemy = mb;
        }
        if (high <= low) return low;
        return g.solve(nullptr, duel ? .10f : .32f);
    }
};

float search(int id, int a, int b, int depth, Battle *root, float alpha, float beta) {
    U64 state = ((U64(id) << 10) + a) << 10 | b;
    U64 key = state * 16 + depth;
    auto &tt = trans[(key * 11400714819323198485ULL) >> 47];
    if (!root && tt.stamp == generation && tt.key == key) {
        if (tt.bound == 0 || (tt.bound < 0 && tt.value <= alpha) ||
            (tt.bound > 0 && tt.value >= beta)) return tt.value;
    }
    if ((++nodes & 127) == 0 && expired()) throw Budget{};
    if (!root && worlds[id].t >= untilRing && duel) {
        float v;
        if (tiny::probe(worlds[id], a, b, v)) {
            tt = {key, v, generation, 0};
            return v;
        }
    }
    if (!depth) {
        float v = evaluate(id, a, b);
        tt = {key, v, generation, 0};
        return v;
    }
    Simultaneous game(id, a, b, depth);
    auto &hint = hints[(state * 11400714819323198485ULL) >> 49];
    bool hit = hint.stamp == generation && hint.key == state;
    int row = hit ? hint.row : game.guess(game.ma, a);
    int col = hit ? hint.col : game.guess(game.mb, b);
    float value = game.solve(alpha, beta, row, col, root);
    hint = {state, generation, row, col};
    tt = {key, value, generation, (value >= beta) - (value <= alpha)};
    return value;
}

// Development and route planning when no one can force immediate contact.
constexpr int PLAN = 12;
float objective[N], route[10], plantGain, repeats[N];
int rootId;

int singleDrop(int id, int p, int who) {
    Bomb b{Cell(p), Byte(who), Byte(worlds[id].t + fuse)};
    return place(id, &b, 1);
}

void objectives() {
    for (int p = 0; p < N; ++p) if (expires[p]) {
        float v = positionValue[p] + .43f * area[p];
        if (duel) {
            float chase = untilRing > 24 ? 1.9f : .65f;
            v -= chase * min(50, pathCost[p]) + .63f * min(30, toCore[p]);
        } else {
            int d = min(toPlayer[rival][p], otherDist[p]);
            float space = turn + 50 < shrinkStart ? 1.f : (untilRing > 85 ? .70f : .20f);
            float approach = leftAlive >= 4 && turn + 60 < shrinkStart ? .50f : 1.28f;
            v -= min(45, toCore[p]) * approach;
            v -= space * max(0, 8 - d) * (leftAlive > 3 ? 6.8f : 4.9f);
            v -= space * max(0, 6 - otherDist[p]) * 4.3f;
            v += .58f * area[p];
        }
        objective[p] = v;
    }
}

// Estimate the value of a breach, ignoring boxes already scheduled to go.
float breach(const World &w, const World &after, int p) {
    int boxes = 0;
    float improvement = 0;
    for (int d = 0; d < 4; ++d) {
        int q = p;
        for (int r = 1; r <= radius; ++r) {
            q += step[d];
            if (expires[q] <= w.t + fuse) break;
            if (after.boxes.has(q)) {
                ++boxes;
                float better = objective[q] - objective[p];
                if (expires[q + step[d]] > w.t + fuse)
                    better = max(better, objective[q + step[d]] - objective[p] - 2);
                improvement = max(improvement, better - r);
                break;
            }
            if (!w.open.has(q) && !w.boxes.has(q)) break;
        }
    }
    if (!boxes) return 0;
    return 5.5f + 2.4f * boxes + min(16.f, improvement) * .78f;
}

// Check a prospective mining site through the placement turn *and* the
// complete remaining fuse. Waiting on the new bomb is allowed.
bool canMine(int id, int p) {
    int dropped = singleDrop(id, p, me);
    int after = advance(dropped);
    const auto &w = worlds[dropped];
    for (int d = 0; d < 5; ++d) {
        int q = p + step[d];
        if ((d == 4 ? w.wait : w.pass).has(q) && escape(after, q).life == 4) return true;
    }
    return false;
}

void planRoute(int id, int offset) {
    int timeline[PLAN + 6];
    timeline[0] = id;
    for (int t = 1; t <= PLAN + 5; ++t) timeline[t] = advance(timeline[t - 1]);
    const auto &after = worlds[timeline[PLAN + 5]];
    int us = pos[me];
    if (!offset) plantGain = breach(worlds[id], after, us);
    Byte paths[2][N]{};
    int queue[2][N], lengths[2] = {1, 0};
    queue[0][0] = us;
    paths[0][us] = 31;
    int checked[N]{};
    for (int t = 0; t <= PLAN; ++t) {
        int i = t & 1;
        int j = i ^ 1;
        const auto &w = worlds[timeline[t]];
        lengths[j] = 0;
        for (int h = 0; h < lengths[i]; ++h) {
            int p = queue[i][h];
            int flags = paths[i][p];
            paths[i][p] = 0;
            if (t && expires[p] > t + 2) {
                float v = objective[p] - 1.24f * t - 1.5f * shrinkTax(p, t);
                v -= .6f * min(6.f, repeats[p]);
                if (expires[p] > t + 5 && w.canDrop(me, p)) {
                    float gain = breach(w, after, p);
                    if (gain > 0) {
                        if (!checked[p] || (checked[p] < 0 && t == 6))
                            checked[p] = canMine(timeline[t], p) ? 1 : -1;
                        if (checked[p] > 0) v += gain;
                    }
                }
                for (int d = 0; d < 5; ++d) if (flags & (1 << d))
                    route[offset + d] = max(route[offset + d], v);
            }
            if (t == PLAN) continue;
            for (int d = 0; d < 5; ++d) {
                int q = p + step[d];
                if (!(d == 4 ? w.wait : w.pass).has(q)) continue;
                if (!paths[j][q]) queue[j][lengths[j]++] = q;
                paths[j][q] |= Byte(t ? flags : (1 << d));
            }
        }
    }
}

void plan() {
    objectives();
    for (auto &x : repeats) x *= .87f;
    repeats[pos[me]] += 1;
    fill(route, route + 10, -400.f);
    planRoute(rootId, 0);
    if (worlds[rootId].canDrop(me, pos[me])) planRoute(singleDrop(rootId, pos[me], me), 5);
    for (int a = 0; a < 10; ++a) if (route[a] > -390) {
        int q = target(pos[me], a);
        float progress = clamp(objective[q] - objective[pos[me]], -6.f, 6.f);
        route[a] += .39f * progress;
        route[a] -= min(3.f, repeats[q]) * .72f;
        route[a] -= a % 5 == 4 ? 1.15f : 0;
        if (a % 5 == oldAction % 5 && a % 5 != 4) route[a] += .52f;
        if (a >= 5) route[a] += plantGain ? .94f * plantGain + 1.3f : -5.f;
    }
    float best = *max_element(route, route + 10);
    for (auto &s : route) s = max(-42.f, s - best);
}

// Flood a union of possible enemy locations. The backward test asks for a
// path not relying on winning a race for a contested square, even if several
// opponents coordinate to block successive exits.
Grid neighbors(const Grid &g) {
    Grid out;
    for (int k = 0; k < WORDS; ++k) {
        U64 x = g.v[k], l = k ? g.v[k - 1] : 0, r = k + 1 < WORDS ? g.v[k + 1] : 0;
        out.v[k] = (x << 1) | (x >> 1) | (x << W) | (x >> W)
                 | (l >> 63) | (r << 63) | (l >> (64 - W)) | (r << (64 - W));
    }
    return out;
}

Grid secureCells(int id) {
    Grid enemies{}, contest[5];
    int timeline[6] = {id};
    for (int i = 0; i < players; ++i) if (pos[i] && i != me) enemies.add(pos[i]);
    for (int t = 0; t <= 4; ++t) {
        auto &w = worlds[timeline[t]];
        timeline[t + 1] = advance(timeline[t]);
        Grid near = neighbors(enemies);
        for (int k = 0; k < WORDS; ++k) {
            contest[t].v[k] = enemies.v[k] | (near.v[k] & w.open.v[k]);
            enemies.v[k] = contest[t].v[k] & w.wait.v[k];
        }
    }
    Grid viable = floorAt[5];
    for (int t = 4; t > 0; --t) {
        auto &w = worlds[timeline[t]];
        Grid go;
        for (int k = 0; k < WORDS; ++k)
            go.v[k] = viable.v[k] & w.pass.v[k] & ~contest[t].v[k];
        Grid from = neighbors(go);
        for (int k = 0; k < WORDS; ++k)
            viable.v[k] = from.v[k] | (viable.v[k] & w.wait.v[k]);
    }
    return viable;
}

struct Safety {
    float worst, expected, pressure;
    bool safe, clear, resilient;
    float viable, protectedPath;
    bool currentExit;
};
Safety safety[10];

Grid preceding(const World &w, const Grid &survive) {
    Grid go;
    for (int k = 0; k < WORDS; ++k) go.v[k] = survive.v[k] & w.pass.v[k];
    Grid previous = neighbors(go);
    for (int k = 0; k < WORDS; ++k)
        previous.v[k] |= survive.v[k] & w.wait.v[k];
    return previous;
}

// In multi-way fights the player not selected for the duel tree can turn
// an apparently safe fuse into a chain. Intersect the escape sets after
// potential placements one and two turns from now, working backward.
Grid crowdDefense(int id) {
    int after = advance(id), later = advance(after);
    Grid viable = floorAt[2];
    for (int delay = 2; delay > 0; --delay) {
        int base = delay == 2 ? later : after;
        const auto &w = worlds[base];
        Grid visited{};
        for (int i = 0; i < players; ++i) {
            if (!pos[i] || i == me || dist(pos[i], pos[me]) > 7 || w.used[i] >= capacity) continue;
            int p = pos[i];
            for (int dx = -delay; dx <= delay; ++dx) {
                int room = delay - abs(dx);
                for (int dy = -room; dy <= room; ++dy) {
                    int q = p + dx + W * dy;
                    if (q < 0 || q >= N || abs(q % W - p % W) > delay ||
                        !w.open.has(q) || w.fire.has(q) || visited.has(q)) continue;
                    if (toPlayer[i][q] > delay || dist(q, pos[me]) > 6) continue;
                    visited.add(q);
                    int line[6];
                    line[0] = singleDrop(base, q, i);
                    for (int k = 0; k < 5; ++k) line[k + 1] = advance(line[k]);
                    Grid survive = floorAt[delay + 5];
                    for (int k = 4; k >= 0; --k) survive = preceding(worlds[line[k]], survive);
                    for (int k = 0; k < WORDS; ++k) viable.v[k] &= survive.v[k];
                }
            }
        }
        if (delay == 2) viable = preceding(worlds[after], viable);
    }
    return viable;
}

float safeValue(int id, int p, const Grid &secure, int &life) {
    const auto &w = worlds[id];
    if (w.burns(p) || expires[p] <= 1) {
        life = w.burns(p) ? 0 : 1;
        return -980.f + 30.f * life;
    }
    Escape e = escape(w.next, p);
    life = e.life + 1;
    if (e.life < 4) return -920.f + 55 * e.life;
    float quality = e.value - shrinkTax(p, 1);
    if (!secure.has(p)) quality -= (e.choices == 1 ? 97 : 53);
    return quality;
}

// In a crowd the other players need not share a policy. Enumerate independent
// placement subsets, including chain detonations and possible move failures.
void risks(const Moves &ma) {
    int us = pos[me];
    int close[16], k = 0;
    const auto &root = worlds[rootId];
    for (int i = 0; i < players; ++i) if (i != me && pos[i] && root.canDrop(i, pos[i])) {
        if (dist(us, pos[i]) <= 7) close[k++] = i;
    }
    sort(close, close + k, [us](int a, int b) { return dist(us, pos[a]) < dist(us, pos[b]); });
    int subset = min(k, 4);
    int cases = (1 << subset) + (k > subset ? k - subset + 1 : 0);
    for (int i = 0; i < ma.count; ++i)
        safety[ma.act[i]] = {1e6f, 0, 0, true, true, true, 0, 0, false};
    float probSum = 0;
    for (int c = 0; c < cases; ++c) {
        int mask = c;
        if (c >= (1 << subset))
            mask = (c == cases - 1) ? (1 << k) - 1 : 1 << (subset + c - (1 << subset));
        Bomb drops[MAXP];
        int len = 0;
        float prob = 1;
        for (int j = 0; j < k; ++j) {
            int who = close[j];
            float rate = clamp(.10f + .9f * bombHabit[who], .15f, .55f);
            if (mask & (1 << j)) {
                drops[len++] = {Cell(pos[who]), Byte(who), Byte(fuse)};
                prob *= rate;
            } else prob *= 1 - rate;
        }
        probSum += prob;
        for (int i0 = 0; i0 < ma.count; i0 += ma.simple) {
            if (i0) drops[len] = {Cell(us), Byte(me), Byte(fuse)};
            int id = place(rootId, drops, len + (i0 != 0));
            int next = advance(id);
            auto &w = worlds[id];
            Grid secure = secureCells(id);
            Grid defend = floorAt[1];
            if (!duel && otherDist[us] <= 8 && len <= 2 && w.count && ms() < 2.3)
                defend = crowdDefense(id);
            int stayLife;
            float stay = safeValue(id, us, secure, stayLife);
            for (int i = i0; i < i0 + ma.simple; ++i) {
                int a = ma.act[i];
                int q = target(us, a);
                if (!w.open.has(q)) q = us;
                bool block = false;
                if (q != us) {
                    for (int h = 0; h < players; ++h) if (h != me && pos[h] && dist(pos[h], q) <= 1)
                        block = true;
                }
                int life;
                float v = safeValue(id, q, secure, life);
                float worst = v;
                if (block) {
                    worst = min(worst, stay);
                    v = v * .73f + stay * .27f - 3;
                    life = min(life, stayLife);
                }
                Safety &s = safety[a];
                s.worst = min(worst, s.worst);
                s.expected += v * prob;
                s.safe &= life == 5;
                bool unopposed = secure.has(q) && (!block || secure.has(us));
                s.clear &= unopposed;
                s.resilient &= defend.has(q) && (!block || defend.has(us));
                if (life == 5) {
                    if (!mask) s.currentExit = true;
                    s.viable += prob;
                    if (unopposed) s.protectedPath += prob;
                }
                if (duel || mask || life < 5) continue;
                // Count distinct survivable replies after simultaneous movement.
                for (int h = 0; h < players; ++h) {
                    int p = pos[h];
                    if (h == me || !p || dist(us, p) > 6) continue;
                    int choices = 0, width = 0;
                    for (int d = 0; d < 5; ++d) {
                        int z = p + step[d];
                        if (d != 4 && !w.open.has(z)) continue;
                        if (z == q) z = p;
                        if (!w.wait.has(z)) continue;
                        auto e = escape(next, z);
                        if (e.life == 4) {
                            ++choices;
                            width = max(width, e.width);
                        }
                    }
                    if (!choices) s.pressure += w.myHit(p) ? 95.f : 67.f;
                    else if (choices <= 2) s.pressure += (3 - choices) + max(0, 6 - width);
                }
            }
        }
    }
    for (int i = 0; i < ma.count; ++i) {
        auto &s = safety[ma.act[i]];
        s.expected /= probSum;
        s.viable /= probSum;
        s.protectedPath /= probSum;
    }
}

int travel(const Moves &ma) {
    float best = -1e8f;
    int answer = 4;
    for (int i = 0; i < ma.count; ++i) {
        int a = ma.act[i];
        auto s = safety[a];
        float v = route[a] + .13f * s.expected + .08f * s.worst + s.pressure;
        if (!s.safe) v -= 150;
        if (!s.clear) v -= 8;
        if (!s.resilient) v -= 42;
        v += uniform() * .18f;
        if (v > best) {
            answer = a;
            best = v;
        }
    }
    return answer;
}

float priorWeight(int a) {
    float drop = clamp(.8f * bombHabit[rival] + .06f, .13f, .55f);
    int p = pos[rival];
    float momentum = prior[rival] && p - prior[rival] == step[a % 5] ? 1.90f : 1.f;
    if (a % 5 == 4) momentum = .52f + 2.6f * stillHabit[rival];
    return momentum * (a >= 5 ? drop : 1 - drop);
}

int sampleMove(const float *policy, const Moves &moves) {
    float f = uniform();
    int best = 0;
    for (int i = 0; i < moves.count; ++i) {
        if (policy[i] > policy[best]) best = i;
        f -= policy[i];
        if (f < 0) return moves.act[i];
    }
    return moves.act[best];
}

// Exact small-board subgame. In the final 3x3 the center is either a
// permanent wall (8-cycle) or the hub of a five-cell cross.
namespace tiny {
struct State {
    uint16_t bombs[2]; // nibbles: position + 1 at each of four fuse ages
    Byte p, q, boxes, fa, fb;
};
constexpr int SIZE = 1 << 16, HASH = SIZE * 2;
struct Node {
    State s;
    int m, n, child[40], last;
    bool ready;
};
Node graph[SIZE];
U64 keys[HASH];
int indices[HASH];
int total, count, cells[8], indexAt[N], norm[8][8], perm[8][8];
int moveDir[8][8], adj[8], ray[256][8], transBits[8][256], transBomb[8][256];
int occ[65536], used[65536];

int transform(int p, int sym) {
    int x = p % W - middle, y = p / W - middle;
    if (sym & 1) swap(x, y);
    if (sym & 2) x = -x;
    if (sym & 4) y = -y;
    return center + x + W * y;
}

void setup() {
    count = 0;
    fill(indexAt, indexAt + N, -1);
    for (int y = middle - 1; y <= middle + 1; ++y)
        for (int x = middle - 1; x <= middle + 1; ++x) if ((x & 1) || (y & 1)) {
            indexAt[at(x, y)] = count;
            cells[count++] = at(x, y);
        }
    for (int a = 0; a < count; ++a) {
        moveDir[a][a] = 4;
        adj[a] = 0;
        for (int d = 0; d < 4; ++d) {
            int j = indexAt[cells[a] + step[d]];
            if (j < 0) continue;
            adj[a] |= 1 << j;
            moveDir[a][j] = d;
        }
        for (int z = 0; z < 256; ++z) {
            int blast = 1 << a;
            for (int d = 0; d < 4; ++d) {
                for (int l = 1; l <= 2; ++l) {
                    int j = indexAt[cells[a] + l * step[d]];
                    if (j < 0) break;
                    blast |= 1 << j;
                    if (z & (1 << j)) break;
                }
            }
            ray[z][a] = blast;
        }
    }
    for (int sym = 0; sym < 8; ++sym) {
        for (int p = 0; p < count; ++p) perm[sym][p] = indexAt[transform(cells[p], sym)];
        for (int v = 0; v < 256; ++v) {
            int mask = 0, b = 0;
            for (int p = 0; p < count; ++p) if (v & (1 << p)) mask |= 1 << perm[sym][p];
            for (int j : {0, 4}) {
                int p = ((v >> j) & 15) - 1;
                if (p >= 0 && p < count) b |= (1 + perm[sym][p]) << j;
            }
            transBits[sym][v] = mask;
            transBomb[sym][v] = b;
        }
    }
    for (int p = 0; p < count; ++p) for (int q = 0; q < count; ++q) {
        int low = 100;
        for (int s = 0; s < 8; ++s) {
            int v = 8 * perm[s][p] + perm[s][q];
            if (v < low) { norm[p][q] = s; low = v; }
        }
    }
    for (int k = 1; k < 65536; ++k) {
        int p = k & 15;
        used[k] = used[k >> 4] + (p != 0);
        occ[k] = occ[k >> 4] | (p ? 1 << (p - 1) : 0);
    }
}

U64 canonical(const State &s) {
    int z = norm[s.p][s.q];
    const auto &t = transBomb[z];
    const auto &u = transBits[z];
    int a = s.bombs[0], b = s.bombs[1];
    unsigned bombs = unsigned(t[a & 255]) | (unsigned(t[a >> 8]) << 8)
                   | (unsigned(t[b & 255]) << 16) | (unsigned(t[b >> 8]) << 24);
    unsigned rest = u[s.fa] | (u[s.fb] << 8) | (u[s.boxes] << 16)
                  | (perm[z][s.p] << 24) | (perm[z][s.q] << 27);
    return (U64(rest) << 32) | bombs;
}

// Terminal indices encode death flags and the two possible kill credits.
int result(int da, int db, int ka, int kb) {
    return -(da + 2 * db + 4 * ka + 8 * kb);
}

int finish(const State &s) {
    if (count == 8) return result(1, 1, 0, 0);
    int c = indexAt[center];
    bool a = s.p != c, b = s.q != c;
    bool ka = (s.bombs[0] & 15) == c + 1;
    bool kb = (s.bombs[1] & 15) == c + 1;
    return result(a || ka || kb, b || ka || kb, !b && ka, !a && kb);
}

int get(const State &s) {
    U64 key = canonical(s);
    unsigned h = mix(key) & (HASH - 1);
    while (indices[h] && keys[h] != key) h = (h + 1) & (HASH - 1);
    if (indices[h]) return indices[h];
    if (total + 1 >= SIZE) throw Budget{};
    keys[h] = key;
    indices[h] = ++total;
    graph[total].s = s;
    graph[total].last = finish(s);
    graph[total].ready = false;
    return total;
}

int moves(int p, int block, int *out) {
    int n = 0;
    for (unsigned u = adj[p] & ~block; u; u &= u - 1) out[n++] = countr_zero(u);
    out[n++] = p;
    return n;
}

void expand(Node &node) {
    State s = node.s;
    int a = s.p, b = s.q, ba = s.bombs[0], bb = s.bombs[1];
    int block = occ[ba] | occ[bb] | s.boxes;
    int ma[5], mb[5];
    int na = moves(a, block, ma), nb = moves(b, block, mb);
    node.m = na * (1 + (used[ba] < 2 && !(block & (1 << a))));
    node.n = nb * (1 + (used[bb] < 2 && !(block & (1 << b))));
    for (int i = 0; i < node.m; i += na) for (int j = 0; j < node.n; j += nb) {
        int own = occ[ba] | (i ? 1 << a : 0);
        int opp = occ[bb] | (j ? 1 << b : 0);
        int solid = own | opp | s.boxes, ha = 0, hb = 0;
        int dueA = ba & 15, dueB = bb & 15;
        unsigned queue = (dueA ? 1 << (dueA - 1) : 0) | (dueB ? 1 << (dueB - 1) : 0);
        unsigned gone = 0;
        while (queue) {
            int p = countr_zero(queue);
            int blast = ray[solid][p];
            (own & (1 << p) ? ha : hb) |= blast;
            gone |= 1 << p;
            queue = (queue | (blast & (own | opp))) & ~gone;
        }
        int hit = ha | hb;
        int fire = hit | s.fa | s.fb;
        State next{};
        next.boxes = s.boxes & ~hit;
        next.fa = ha;
        next.fb = hb;
        next.bombs[0] = (ba >> 4) | (i ? (a + 1) << 12 : 0);
        next.bombs[1] = (bb >> 4) | (j ? (b + 1) << 12 : 0);
        if (gone) for (auto &bombs : next.bombs) {
            for (int shift = 0; shift < 16; shift += 4) {
                int p = (bombs >> shift) & 15;
                if (p && (gone & (1 << (p - 1)))) bombs &= ~(15 << shift);
            }
        }
        for (int x = 0; x < na; ++x) {
            int u = ma[x] == b && j ? a : ma[x];
            for (int y = 0; y < nb; ++y) {
                int v = mb[y] == a && i ? b : mb[y];
                next.p = u == v ? a : u;
                next.q = u == v ? b : v;
                int p = 1 << next.p, q = 1 << next.q;
                int child;
                if (fire & (p | q)) child = result(bool(fire & p), bool(fire & q),
                         bool((s.fa | ha) & q), bool((s.fb | hb) & p));
                else child = get(next);
                node.child[(i + x) * node.n + j + y] = child;
            }
        }
    }
}

struct Pay {
    float exact, practical;
};
struct Memo {
    Pay value;
    unsigned version;
};
Memo cache[26][SIZE];
Pay results[16];
unsigned version;
int mode = 99, calls, warmed;
bool initialized;

void scoring(int category) {
    if (category == mode) return;
    mode = category;
    ++version;
    warmed = 0;
    for (int k = 1; k < 16; ++k) {
        int diff = category + 2 * (((k >> 2) & 1) - ((k >> 3) & 1));
        int survival = ((k >> 1) & 1) - (k & 1);
        float outcome = survival ? float(survival) : float((diff > 0) - (diff < 0));
        results[k] = {outcome, outcome};
    }
}

Pay solve(int id, int turns) {
    if (id < 0) return results[-id];
    Node &node = graph[id];
    if (!turns) return results[-node.last];
    auto &entry = cache[turns][id];
    if (entry.version == version) return entry.value;
    if ((++calls & 255) == 0 && expired()) throw Budget{};
    if (!node.ready) {
        expand(node);
        node.ready = true;
    }
    GameMatrix exact, practical;
    exact.m = practical.m = node.m;
    exact.n = practical.n = node.n;
    for (int i = 0; i < node.m; ++i) {
        float mean = 0;
        for (int j = 0; j < node.n; ++j) {
            Pay pay = solve(node.child[i * node.n + j], turns - 1);
            exact.v[i][j] = pay.exact;
            practical.v[i][j] = pay.practical;
            mean += pay.practical;
        }
        mean /= node.n;
        for (int j = 0; j < node.n; ++j) {
            float &v = practical.v[i][j];
            v = .997f * (.82f * v + .18f * mean);
        }
    }
    entry = {{exact.solve(), practical.solve()}, version};
    return entry.value;
}

int category(float margin) {
    int c = abs(margin) < .001f ? 0 : (abs(margin) < .999f ? 1 : (abs(margin) < 1.001f ? 2 : 3));
    return margin < 0 ? -c : c;
}

// Populate the graph in bounded slices in the turns before the last shrink.
// Precompute ordinary empty-ring states; unusual entries are solved lazily.
void prepare() {
    if (untilRing > (middle % 2 ? 15 : 58)) return;
    if (!initialized) {
        setup();
        initialized = true;
    }
    scoring(duel ? category(credit[me] - credit[rival]) : 0);
    if (warmed >= count * count || untilRing <= 0) return;
    deadline = started + chrono::microseconds(duel ? 3400 : 1300);
    try {
        while (warmed < count * count) {
            State s{};
            s.p = warmed / count;
            s.q = warmed % count;
            if (s.p != s.q) solve(get(s), interval);
            ++warmed;
        }
    } catch (const Budget&) {}
}

bool convert(const World &w, int a, int b, State &s) {
    if (!initialized || !duel || leftAlive != 2 || w.t < untilRing) return false;
    if (indexAt[a] < 0 || indexAt[b] < 0) return false;
    s.p = indexAt[a];
    s.q = indexAt[b];
    for (int h = 0; h < count; ++h) {
        int p = cells[h];
        if (w.boxes.has(p)) s.boxes |= 1 << h;
        if (w.mine.has(p)) s.fa |= 1 << h;
        if (w.theirs.has(p)) s.fb |= 1 << h;
        if (w.fire.has(p) && !w.mine.has(p) && !w.theirs.has(p)) return false;
    }
    for (int i = 0; i < w.count; ++i) {
        auto bomb = w.bombs[i];
        int z = indexAt[bomb.p];
        if (z < 0 || (bomb.owner != me && bomb.owner != rival)) return false;
        int shift = (bomb.due - w.t) * 4;
        s.bombs[bomb.owner != me] |= (z + 1) << shift;
    }
    return true;
}

bool probe(const World &w, int a, int b, float &v) {
    State s{};
    if (!convert(w, a, b, s)) return false;
    Pay pay = solve(get(s), max(0, untilRing + interval - w.t));
    v = 1000.f * pay.exact + 62.f * pay.practical;
    return true;
}

int choose(const World &w) {
    State s{};
    if (!convert(w, pos[me], pos[rival], s)) return -1;
    int left = untilRing + interval;
    if (left <= 0) return 4;
    // The cached representative may be rotated. Expand the actual state so
    // matrix rows refer to our current directions.
    Node here{};
    here.s = s;
    expand(here);
    GameMatrix g;
    g.m = here.m;
    g.n = here.n;
    int list[5], block = s.boxes | occ[s.bombs[0]] | occ[s.bombs[1]];
    int countA = moves(s.p, block, list);
    Moves ma;
    ma.count = g.m;
    for (int i = 0; i < g.m; ++i) {
        ma.act[i] = moveDir[s.p][list[i % countA]] + 5 * (i >= countA);
        float mean = 0, practical[10];
        for (int j = 0; j < g.n; ++j) {
            auto pay = solve(here.child[i * g.n + j], left - 1);
            g.v[i][j] = pay.exact;
            practical[j] = pay.practical;
            mean += pay.practical;
        }
        mean /= g.n;
        float bias = 0;
        if (count == 8) {
            // When several rows all secure the draw, force the opponent to
            // find the narrow reply instead of circling the board forever.
            float guarantee = *min_element(g.v[i], g.v[i] + g.n);
            if (guarantee >= -.0001f && i >= countA && left >= 5) bias += .080f;
            if (!block && left >= 5 && i < countA) {
                int to = list[i];
                if (adj[to] & (1 << s.q)) bias += .015f;
                if (centerDist[cells[to]] == 1) bias += .008f;
            }
        }
        for (int j = 0; j < g.n; ++j)
            g.v[i][j] += bias + .10f * (.62f * practical[j] + .38f * mean);
    }
    float policy[10];
    g.solve(policy);
    return sampleMove(policy, ma);
}
} // namespace tiny

// Measure pressure against a rival who makes an ordinary retreat, not just
// against a stationary target. A good first bomb cuts off *several* replies
// while leaving the second slot available for a timed chain.
float initiative(const Moves &enemyMoves) {
    int us = pos[me], p = pos[rival];
    const auto &root = worlds[rootId];
    if (!root.canDrop(me, us) || dist(us, p) > 6) return 0;
    float value[2]{};
    bool exposed[2]{};
    for (int drop = 0; drop <= 1; ++drop) {
        int id = drop ? singleDrop(rootId, us, me) : rootId;
        int next = advance(id);
        const auto &w = worlds[id];
        float best = -50, sum = 0;
        for (int i = 0; i < enemyMoves.simple; ++i) {
            int q = target(p, enemyMoves.act[i]);
            if (!w.open.has(q)) q = p;
            float quality = -30;
            if (w.wait.has(q)) {
                Escape e = escape(next, q);
                if (e.life == 4) quality = e.value;
            }
            best = max(best, quality);
            sum += quality;
        }
        value[drop] = .56f * best + .44f * sum / enemyMoves.simple;
        for (int t = 0; t <= fuse; ++t) {
            next = advance(id);
            if (worlds[next].fire.has(p)) exposed[drop] = true;
            id = next;
        }
    }
    float pressure = max(0.f, value[0] - value[1]);
    float bonus = .74f * min(pressure, 20.f);
    if (exposed[1] && !exposed[0]) bonus += 3.5f;
    if (!root.used[me] && bonus > 1) bonus += 2.8f;
    return bonus;
}

// Joint rollouts for crowded positions. All candidate actions use the same
// first set of opponent intentions, then players react to the new state.
namespace crowd {
float scores[10];
int rounds;
int finalTurn;
struct Group {
    int cell[MAXP], died[MAXP], count;
    float kills[MAXP];
};

unsigned sourceMask(int id, int p) {
    unsigned mask = 0;
    if (!id) {
        for (int i = 0; i < players; ++i) if (fireFrom[i].has(p)) mask |= 1u << i;
        return mask;
    }
    const World &w = worlds[id];
    for (unsigned gone = w.exploded; gone; gone &= gone - 1) {
        auto b = w.bombs[countr_zero(gone)];
        int diff = p - b.p;
        if (!diff) mask |= 1u << b.owner;
        else if (abs(diff) <= radius || (diff % W == 0 && abs(diff) <= radius * W)) {
            int inc = (diff < 0 ? -1 : 1) * (abs(diff) <= radius ? 1 : W);
            int q = b.p + inc;
            while (q != p && w.open.has(q)) q += inc;
            if (q == p) mask |= 1u << b.owner;
        }
    }
    return mask;
}

int jointStep(Group &group, int id, const int *act, int &previous) {
    const World &before = worlds[id];
    int t = before.t;
    Bomb drops[MAXP];
    int nDrops = 0;
    for (int i = 0; i < players; ++i) if (group.cell[i]) {
        int p = group.cell[i];
        if (expires[p] <= t) {
            group.died[i] = t;
            group.cell[i] = 0;
            --group.count;
        } else if (act[i] >= 5 && before.canDrop(i, p)) {
            drops[nDrops++] = {Cell(p), Byte(i), Byte(t + fuse)};
        }
    }
    id = place(id, drops, nDrops);
    int next = advance(id);
    const auto &w = worlds[id];
    int dest[MAXP]{};
    unsigned stopped = 0;
    for (int i = 0; i < players; ++i) if (group.cell[i]) {
        int q = target(group.cell[i], act[i]);
        dest[i] = w.open.has(q) ? q : group.cell[i];
        if (dest[i] == group.cell[i]) stopped |= 1u << i;
        for (int j = 0; j < i; ++j) if (dest[j] == dest[i])
            stopped |= (1u << i) | (1u << j);
    }
    unsigned queue = stopped;
    while (queue) {
        int p = group.cell[countr_zero(queue)];
        queue &= queue - 1;
        for (int i = 0; i < players; ++i) if (dest[i] == p && !(stopped & (1u << i))) {
            stopped |= 1u << i;
            queue |= 1u << i;
        }
    }
    for (int i = 0; i < players; ++i) if (group.cell[i]) {
        if (!(stopped & (1u << i))) group.cell[i] = dest[i];
        int q = group.cell[i];
        if (w.burns(q)) {
            unsigned owners = 0;
            if (w.fire.has(q)) owners = sourceMask(previous, q);
            if (worlds[next].fire.has(q)) owners |= sourceMask(id, q);
            owners &= ~(1u << i);
            if (owners) {
                float share = 1.f / popcount(owners);
                for (; owners; owners &= owners - 1) group.kills[countr_zero(owners)] += share;
            }
            group.died[i] = t;
            group.cell[i] = 0;
            --group.count;
        }
    }
    previous = id;
    return next;
}

struct Choice {
    float value;
    int dir;
};

Choice pilotMove(const Group &g, int id, int who, float noise) {
    int p = g.cell[who], next = advance(id);
    const World &w = worlds[id];
    Choice choice{-1e6f, 4};
    bool mustRun = !w.wait.has(p);
    for (int d = 0; d < 5; ++d) {
        int q = p + step[d];
        if (d != 4 && !w.open.has(q)) continue;
        float v;
        if (w.burns(q)) v = -1200;
        else if (expires[q] <= w.t + 1) v = -950;
        else {
            Escape e = escape(next, q);
            v = .6f * e.value + positionValue[q] - shrinkTax(q, w.t + 1);
            if (e.life < 4 && w.t + 2 + e.life < finalTurn) v += -780 + 132 * e.life;
            if (d != 4) {
                for (int j = 0; j < players; ++j)
                    if (j != who && g.cell[j] && dist(g.cell[j], q) <= 1) {
                        v -= mustRun ? 180 : (g.cell[j] == q ? 10 : 4);
                        break;
                    }
            } else if (!w.open.has(p)) v -= 2;
            if (!w.t && prior[who] && p - prior[who] == step[d]) v += 2;
        }
        v += noise * uniform();
        if (v > choice.value) choice = {v, d};
    }
    return choice;
}

int pilot(const Group &g, int id, int who, float aggression) {
    int p = g.cell[who];
    const World &w = worlds[id];
    if (expires[p] <= w.t) return 4;
    float noise = who == me ? 3.8f : 9.f;
    auto base = pilotMove(g, id, who, noise);
    if (!w.canDrop(who, p)) return base.dir;
    bool panic = base.value < -170;
    float chance = who == me ? .25f : clamp(bombHabit[who] + aggression, .09f, .88f);
    if (uniform() > (panic ? .59f : chance)) return base.dir;
    int branch = singleDrop(id, p, who);
    auto with = pilotMove(g, branch, who, noise);
    int count = 0, hit = 0;
    for (int j = 0; j < players; ++j) if (j != who && g.cell[j]) {
        int q = g.cell[j];
        if (dist(p, q) <= radius && (q / W == p / W || q % W == p % W)) ++count;
        if (worlds[branch].burns(q) && !w.burns(q)) ++hit;
    }
    float bonus = -3.f + 7 * count + 27 * hit + (panic ? 8 : 0);
    if (p == center && w.t >= untilRing - 4) bonus += 12;
    return with.value + bonus > base.value ? with.dir + 5 : base.dir;
}

float utility(const Group &g, int id) {
    float point[MAXP]{};
    int stamp[MAXP]{};
    int t = worlds[id].t;
    int own = g.cell[me];
    for (int i = 0; i < players; ++i) if (pos[i]) {
        stamp[i] = g.cell[i] ? 100 : g.died[i];
        if (g.count > 1 && g.cell[i] && expires[g.cell[i]] <= t) stamp[i] = t;
    }
    for (int i = 0; i < players; ++i) if (pos[i]) {
        point[i] = .5f * g.kills[i];
        for (int j = 0; j < players; ++j) if (pos[j] && j != i)
            point[i] += stamp[i] > stamp[j] ? 1.f : (stamp[i] == stamp[j] ? .5f : 0.f);
    }
    float score = .21f * (g.kills[me] - credit[me]);
    for (int i = 0; i < players; ++i) if (pos[i] && i != me) {
        if (stamp[i] == 100 && stamp[me] == 100) {
            float gap = point[me] - point[i];
            score += clamp(gap * .27f, -.5f, .5f);
        } else {
            float delta = point[me] - point[i];
            score += delta > .001f ? 1.f : (delta < -.001f ? -1.f : 0.f);
        }
    }
    if (own && g.count > 1 && stamp[me] == 100) {
        auto e = escape(id, own);
        if (e.life < 4 && t + e.life + 1 < finalTurn)
            score -= .55f * (g.count - 1);
        else
            score += clamp(e.value * .004f + positionValue[own] * .012f, -.4f, .55f);
    }
    return score;
}

void estimate(const Moves &ma) {
    fill(scores, scores + 10, 0.f);
    rounds = 0;
    finalTurn = untilRing + interval;
    bool lastCross = (middle % 2) && untilRing <= 5;
    Group initial{};
    copy(pos, pos + players, initial.cell);
    copy(credit, credit + players, initial.kills);
    initial.count = leftAlive;
    int us = pos[me];
    int horizon = min(6, finalTurn + 1);
    int candidates[10], size = 0;
    bool anySafe = false;
    for (int k = 0; k < ma.count; ++k) anySafe |= safety[ma.act[k]].safe;
    for (int k = 0; k < ma.count; ++k) {
        int a = ma.act[k];
        if (!safety[a].safe && anySafe && !lastCross && untilRing > 0) {
            scores[a] = -float(leftAlive);
            continue;
        }
        candidates[size++] = a;
    }
    if (size < 2 || horizon <= 0) return;
    float sums[10]{};
    try {
        while (rounds < 80 && !expired() && worldCount < WORLD_CAP - 200) {
            int first[MAXP];
            float aggression = .42f * uniform();
            for (int i = 0; i < players; ++i) {
                if (!pos[i] || me == i || dist(us, pos[i]) > 11) first[i] = 4;
                else first[i] = pilot(initial, rootId, i, aggression);
            }
            float sample[10];
            unsigned seed = randomWord();
            for (int j = 0; j < size; ++j) {
                if (expired()) return;
                drawSeed = seed;
                int a = candidates[j], prev = 0;
                first[me] = a;
                Group g = initial;
                int id = jointStep(g, rootId, first, prev);
                int actions[MAXP];
                for (int d = 1; d < horizon && g.count > 1; ++d) {
                    for (int i = 0; i < players; ++i) {
                        if (!g.cell[i] || dist(g.cell[i], us) > 11) actions[i] = 4;
                        else {
                            drawSeed = unsigned(mix(seed + 32 * d + i)) | 1u;
                            actions[i] = pilot(g, id, i, aggression);
                        }
                    }
                    id = jointStep(g, id, actions, prev);
                }
                sample[a] = utility(g, id);
            }
            drawSeed = seed;
            ++rounds;
            for (int j = 0; j < size; ++j) {
                int a = candidates[j];
                sums[a] += sample[a];
                scores[a] = sums[a] / rounds;
            }
        }
    } catch (const Budget&) {}
}
} // namespace crowd

// Fit a small conditional movement model online. This is used only to
// distinguish otherwise acceptable tactics; the adversarial game still
// considers replies to which the model assigns negligible probability.
namespace belief {
constexpr int FEATURES = 14;
using Features = array<float, FEATURES>;
constexpr Features priorWeights{.50f, -.04f, -.68f, -1.f, .23f, .19f, .16f,
                               -1.45f, .35f, .69f, -.54f, -.41f, .28f, -.45f};
struct Model {
    Features weights = priorWeights;
    Features features[10];
    float probability[10]{};
    int time = -5, oldUs = 0;
    int observed = 0;
};
Model models[MAXP];

void observe() {
    for (int i = 0; i < players; ++i) {
        auto &m = models[i];
        if (m.time != turn - 1 || !pos[i]) continue;
        int delta = pos[i] - prior[i];
        if (delta == 0 && blockedTurns && m.oldUs == pos[me]) {
            int q = target(pos[me], oldAction);
            if (dist(q, pos[i]) == 1) delta = q - pos[i];
        }
        int d = 0;
        while (d < 5 && step[d] != delta) ++d;
        if (d == 5) continue;
        int a = d + 5 * justDropped[i];
        if (m.probability[a] == 0) continue;
        float rate = .105f / (1.f + .005f * m.observed++);
        for (int k = 0; k < FEATURES; ++k) {
            float predicted = 0;
            for (int b = 0; b < 10; ++b) predicted += m.probability[b] * m.features[b][k];
            float gradient = m.features[a][k] - predicted;
            float shift = m.weights[k] - priorWeights[k];
            m.weights[k] = priorWeights[k] + clamp(.997f * shift + rate * gradient, -2.f, 2.f);
        }
    }
}

void forecast(const Battle &shallow, const Battle &deep, float *probs) {
    int p = pos[rival], us = pos[me];
    Model &m = models[rival];
    const auto &g = shallow.game;
    float quick[10], slow[10], maxQuick = BIG, maxSlow = BIG;
    for (int j = 0; j < g.n; ++j) {
        quick[j] = slow[j] = -BIG;
        for (int i = 0; i < g.m; ++i) {
            quick[j] = max(quick[j], g.v[i][j]);
            slow[j] = max(slow[j], deep.game.v[i][j]);
        }
        maxQuick = min(maxQuick, quick[j]);
        maxSlow = min(maxSlow, slow[j]);
    }
    int stay = shallow.ours.simple - 1;
    float high = -1e8f;
    for (int j = 0; j < g.n; ++j) {
        int a = shallow.enemy.act[j], d = a % 5, q = p + step[d];
        float unopposed = g.v[stay][j];
        float instantThreat = float(quick[j] > 500 && maxQuick < 100);
        float setup = float(a >= 5 && (us / W == p / W || us % W == p % W) && dist(p, us) <= 3);
        auto &f = m.features[a];
        f = {float(d < 4 && prior[rival] + step[d] == p),
             float(d < 4 && q == prior[rival]), float(d == 4), float(q == us),
             float(centerDist[p] - centerDist[q]), float(centerRing[p] - centerRing[q]),
             float(dist(p, us) - dist(q, us)), float(a >= 5), setup,
             clamp(-unopposed * .055f, -2.f, 2.f),
             min(3.f, .09f * (quick[j] - maxQuick)),
             min(3.f, .09f * (slow[j] - maxSlow)),
             float(baseDegree[q] - baseDegree[p]) * .5f, instantThreat};
        float logit = 0;
        for (int k = 0; k < FEATURES; ++k) logit += m.weights[k] * f[k];
        if (unopposed < -600) logit += 1.f;
        if (unopposed > 650 && maxQuick < 400) logit -= 4;
        probs[j] = logit;
        high = max(high, logit);
    }
    float sum = 0;
    for (int j = 0; j < g.n; ++j) {
        probs[j] = expf(probs[j] - high);
        sum += probs[j];
    }
    fill(m.probability, m.probability + 10, 0.f);
    for (int j = 0; j < g.n; ++j) {
        int a = shallow.enemy.act[j];
        probs[j] = .96f * (probs[j] / sum) + .04f / g.n;
        m.probability[a] = probs[j];
    }
    m.time = turn;
    m.oldUs = us;
}
} // namespace belief

// Is a second placement a credible threat after this exchange? Compare the
// rival's best exits before/after the drop, and require a way out ourselves.
float followUp(int a, int b) {
    int us = pos[me], p = pos[rival];
    int u = target(us, a), v = target(p, b);
    if (a >= 5 && v == us) v = p;
    if (b >= 5 && u == p) u = us;
    if (u == v) { u = us; v = p; }
    if (dist(u, v) > 5) return 0;
    Bomb drops[2];
    int k = 0;
    if (a >= 5) drops[k++] = {Cell(us), Byte(me), Byte(fuse)};
    if (b >= 5) drops[k++] = {Cell(p), Byte(rival), Byte(fuse)};
    int id = place(rootId, drops, k);
    int base = advance(id);
    if (!worlds[base].canDrop(me, u) || !worlds[id].wait.has(u) || !worlds[id].wait.has(v))
        return 0;
    Escape original = escape(base, v);
    if (original.life < 4) return 0;
    int placed = singleDrop(base, u, me);
    int next = advance(placed);
    const auto &w = worlds[placed];
    float ours = -100, enemy = -100;
    int exits = 0;
    for (int d = 0; d < 5; ++d) {
        int x = u + step[d], y = v + step[d];
        if ((d == 4 ? w.wait : w.pass).has(x)) {
            auto e = escape(next, x);
            if (e.life == 4) ours = max(ours, e.value - 8 * (d != 4 && dist(x, v) <= 1));
        }
        if ((d == 4 ? w.wait : w.pass).has(y)) {
            auto e = escape(next, y);
            if (e.life == 4) {
                enemy = max(enemy, e.value);
                ++exits;
            }
        }
    }
    if (ours < -14) return 0;
    if (!exits) return 82;
    float gain = max(0.f, original.value - enemy - 4);
    if (exits == 1 && original.choices >= 2) gain += 11;
    if (worlds[next].mine.has(v)) gain += 14;
    if (ours < enemy) gain *= .56f;
    return min(27.f, gain);
}

int chooseBattle(const Battle &battle, const Battle &shallow) {
    const auto &g = battle.game;
    float ceiling[10], floor[10], priorP[10];
    float lower = -1e8f, upper = 1e8f;
    fill(ceiling, ceiling + g.n, -1e8f);
    for (int i = 0; i < g.m; ++i) {
        floor[i] = *min_element(g.v[i], g.v[i] + g.n);
        lower = max(lower, floor[i]);
        for (int j = 0; j < g.n; ++j) ceiling[j] = max(ceiling[j], g.v[i][j]);
    }
    for (int j = 0; j < g.n; ++j) upper = min(upper, ceiling[j]);
    float sum = 0;
    for (int j = 0; j < g.n; ++j) {
        float regret = ceiling[j] - upper;
        priorP[j] = priorWeight(battle.enemy.act[j]) * (.12f + .88f / (1 + regret * .035f));
        sum += priorP[j];
    }
    if (duel) {
        float learned[10];
        belief::forecast(shallow, battle, learned);
        for (int j = 0; j < g.n; ++j)
            priorP[j] = .78f * learned[j] + .22f * priorP[j] / sum;
        sum = 1;
    }
    GameMatrix adjusted = g;
    int us = pos[me], enemy = pos[rival];
    float press = 0;
    if (worldCount < WORLD_CAP - 50) press = initiative(battle.enemy);
    bool defending = untilRing <= 2 * interval && centerRing[us] <= 1;
    bool crowd = otherDist[us] <= 8;
    bool finale = !duel && untilRing <= 4;
    bool claimRing = !duel && !(middle % 2) && untilRing > 4 && turn + 48 >= shrinkStart;
    bool anySafe = false;
    for (int i = 0; i < g.m; ++i) anySafe |= safety[battle.ours.act[i]].safe;
    for (int i = 0; i < g.m; ++i) {
        int a = battle.ours.act[i];
        int q = target(us, a);
        Safety s = safety[a];
        float expectation = 0;
        for (int j = 0; j < g.n; ++j)
            expectation += priorP[j] * clamp(g.v[i][j], -320.f, 235.f);
        expectation /= sum;
        float gain = 0;
        if (finale && crowd::rounds) {
            gain = .10f * max(-220.f, s.expected);
            if (middle % 2 && us == center && a >= 5 && untilRing + interval > 4)
                gain += 260;
            if (a >= 5 && untilRing + interval == 5) gain += 90;
        } else if (!duel) {
            gain = .36f * s.expected + .25f * s.worst + .65f * s.pressure;
            // In a dense scrum *every* move may fail against some set of
            // simultaneous placements. Distinguish how many of those worlds
            // still have a viable and a collision-proof escape.
            gain -= (1 - s.viable) * 530 + (1 - s.protectedPath) * (crowd ? 160 : 55);
            if (!s.currentExit) gain -= 360;
            if (!s.safe && anySafe) gain -= 1850;
            else if (!s.clear) gain -= crowd ? 57 : 23;
            if (!s.resilient) gain -= 380;
            gain -= max(0, 6 - otherDist[q]) * 5;
            gain += .64f * route[a];
            if (crowd && untilRing > 60) {
                gain -= max(0, 6 - dist(q, enemy)) * 3.5f;
                if (a >= 5) gain -= 9;
            }
            if (a >= 5 && expires[us] <= interval + 3 && !closeGame) {
                gain -= 9;
                if (edge[q] < edge[us] || stub[q] > 0) gain -= 32;
            }
            if (a >= 5 && plantGain > 0 && s.clear && s.resilient && untilRing > 36)
                gain += min(9.f, .65f * plantGain);
        } else {
            gain = .045f * clamp(s.expected, -70.f, 50.f);
            if (!s.safe && anySafe && floor[i] < -500) gain -= 380;
            float chase = dist(us, enemy) >= 4 ? 2.85f : .48f;
            gain += (dist(us, enemy) - dist(q, enemy)) * chase;
            gain += (distanceToRival >= 6 ? .35f : .085f) * route[a];
            if (floor[i] > -120 && untilRing > 5 && worldCount < WORLD_CAP - 200) {
                float threats = 0;
                for (int j = 0; j < g.n; ++j) {
                    if (g.v[i][j] > 650) {
                        threats += priorP[j] * 96.f;
                    } else if (priorP[j] > .035f) {
                        threats += priorP[j] * followUp(a, battle.enemy.act[j]);
                    }
                }
                gain += min(25.f, threats) * (defending ? .5f : .96f);
            }
        }
        float approach = positionValue[q] - positionValue[us];
        gain += clamp(approach, -16.f, 16.f) * (untilRing <= 65 ? .88f : .33f);
        if (a >= 5 && s.safe && s.worst > -60) {
            float factor = duel ? .82f : (crowd ? .24f : .62f);
            if (defending || !s.clear) factor *= .50f;
            gain += press * factor;
        }
        if (claimRing) {
            float urgency = untilRing <= 2 * interval + 8 ? 1.f : .16f;
            if (centerRing[q] == 1) {
                gain += urgency * (centerRing[us] == 1 ? 115.f : 80.f);
                if (centerDist[q] == 1 && untilRing <= interval) gain += 6;
                if (baseDegree[q] >= 3 && untilRing > interval) gain += 7;
            }
            if (centerRing[q] > 1 && s.safe)
                gain += urgency * 10 * (centerDist[us] - centerDist[q]);
            if (a >= 5) {
                if (untilRing == 5 && centerRing[us] > 1 && blockedTurns >= 2)
                    gain += 110;
                else if (s.pressure - safety[a - 5].pressure < 50 &&
                         (untilRing < 65 || !plantGain))
                    gain -= max(.52f, urgency) * (centerRing[us] > 1 ? 125.f : 86.f);
            }
        }
        if (blockedTurns >= 2 && quiet >= 2 && !defending) {
            if (a == oldAction) gain -= min(16.f, 2.5f * blockedTurns);
            if (a >= 5 && s.clear && s.safe) gain += 4;
        }
        if (repeated > 6 && quiet > 6 && !defending && duel) {
            if (a >= 5 && s.safe && s.clear) gain += min(9.f, .8f * quiet);
            gain += uniform() * 4.f;
        }
        if (a % 5 == 4) gain -= .78f;
        if (a >= 5) gain += duel ? .86f : -.75f;
        gain -= .80f * min(repeats[q], 4.f);
        if (q == enemy) gain -= 1.3f;
        gain += uniform() * .65f;
        if (!duel && crowd::rounds) {
            float scale = finale ? 280.f : (untilRing < 20 ? 146.f : 92.f);
            gain += scale * crowd::scores[a] * min(1.f, crowd::rounds * .14f);
        }
        if (duel && lower > 700 && floor[i] < 600) gain -= 1000;
        if (lower > -200 && floor[i] < -620 && !closeGame) gain -= duel ? 390 : 700;
        for (int j = 0; j < g.n; ++j) {
            float confidence = duel ? .22f : .10f;
            float v = g.v[i][j];
            if (!duel && crowd && v > 90) v = 90 + (v - 90) * .23f;
            if (finale && crowd::rounds) {
                v *= .035f;
                confidence = .02f;
            }
            adjusted.v[i][j] = (1 - confidence) * v + confidence * expectation + gain;
        }
    }
    float policy[10];
    adjusted.solve(policy);
    return sampleMove(policy, battle.ours);
}

int decide() {
    if (!pos[me]) return 4;
    belief::observe();
    analyzeMap();
    ++generation;
    nodes = deepest = 0;
    rootId = resetWorlds();
    tiny::prepare();
    if (untilRing <= 0 && duel && rival != me) {
        deadline = started + chrono::milliseconds(10);
        try {
            int a = tiny::choose(worlds[rootId]);
            if (a >= 0) return a;
        } catch (const Budget&) {}
    }
    int us = pos[me];
    Moves moves(worlds[rootId], me, us);
    int fallback = 4;
    try {
        plan();
        risks(moves);
        fallback = travel(moves);
    } catch (const Budget&) {
        return fallback;
    }
    if (rival == me) return fallback;
    int enemy = pos[rival];
    int md = dist(us, enemy);
    if (distanceToRival > 8 && (md > 5 || pathCost[us] > 13)) return fallback;
    crowd::rounds = 0;
    bool many = !duel && (otherDist[us] <= 6 || untilRing <= 12);
    if (many) {
        deadline = started + chrono::microseconds(untilRing <= 10 ? 6200 : 3900);
        crowd::estimate(moves);
    }
    double budget = md <= 4 ? 6.8 : (md <= 6 ? 3.8 : 1.7);
    if (many) budget = 6.8;
    if (closeGame) budget = 8.0;
    deadline = started + chrono::microseconds(int(budget * 1000));
    Battle best{}, shallow{};
    try {
        for (int d = 1; d <= 8; ++d) {
            if (d > 1 && (expired() || (d > 3 && ms() > budget * .40))) break;
            if (d > 2 && many && untilRing <= 4 && crowd::rounds) break;
            Battle temp{};
            search(rootId, us, enemy, d, &temp);
            best = temp;
            if (d == 1) shallow = temp;
            deepest = d;
        }
    } catch (const Budget&) {
        // Keep the last complete matrix, never a partially searched action.
    }
    if (!deepest) return fallback;
    return chooseBattle(best, shallow);
}
} // namespace

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    if (!init()) return 0;
    while (readState()) {
        int a = decide();
        oldAction = a;
        cout << turn << ' ' << dirs[a % 5] << ' ' << a / 5 << '\n' << flush;
    }
    return 0;
}
