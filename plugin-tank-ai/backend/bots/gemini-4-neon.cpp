// AEGIS-BLITZ v12 — Fast Recall-Bounded Defense, Lean Double-Oracle Depth-3 Nash, Crossfire & Anti-Loop
#include "tank.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace tank;

// Set > 0 for deterministic A/B testing (e.g. 25000), 0 for real matches (CPU budget).
#define FIXED_STEP_BUDGET 0

namespace bot {

// ============================================================================
// Global Match & Budget State
// ============================================================================
static int g_me = 0;
static int g_turn_steps = 0;
static int g_step_limit = 0;
static double g_stop_margin_ms = 5.5;
static double g_turn_max_use_ms = 43.5;
static bool g_time_up = false;

static bool g_own_ring[2][CELLS];
static bool g_direct_ring[2][CELLS];
static int g_steel_count_init = 0;
static int g_water_count_init = 0;
static int g_max_cell = CELLS;

static int g_last_hp_sum = 48;
static int g_last_opp_hp = 24;
static int g_last_my_kills = 0;
static int g_last_kills_sum = 0;
static int g_quiet_turns = 0;
static int16_t g_tank_last_pos[3] = {-1, -1, -1};
static int g_tank_stuck[3] = {0, 0, 0};
static int16_t g_tank_hist[3][8];
static int g_tank_hist_len[3] = {0, 0, 0};
static int g_tank_no_prog[3] = {0, 0, 0};

inline bool check_stop() {
    if (g_time_up) return true;
    ++g_turn_steps;
    if (FIXED_STEP_BUDGET > 0) {
        if (g_turn_steps >= g_step_limit) {
            g_time_up = true;
            return true;
        }
        return false;
    }
    if ((g_turn_steps & 31) == 0) {
        if (budget_left() <= g_stop_margin_ms || budget_used() >= g_turn_max_use_ms) {
            g_time_up = true;
            return true;
        }
    }
    return false;
}

// ============================================================================
// High-Capacity Lazy-Computed Map & Interception Caches
// ============================================================================
static constexpr uint16_t INF_DIST = 10000;

struct LineInfo {
    int8_t dir;       // fire direction toward target base (-1 if not on line)
    int8_t dist;      // distance to base
    int8_t bricks;    // bricks strictly between cell and base
    int8_t steels;    // steels strictly between cell and base
    int8_t side;      // 0=left, 1=right, 2=front
};

struct MapCacheEntry {
    uint64_t hash = 0;
    uint16_t valid_mask = 0; // bit0: lines+base[0/1][0], bit1..2: base[0/1][1], bit3..7: supply[k], bit8..9: recall[0/1]
    uint16_t base_fire_dist[2][2][CELLS];
    uint16_t supply_dist[MAX_SUPPLY][CELLS];
    uint16_t base_recall_dist[2][CELLS];
    LineInfo base_line[2][CELLS];
};

static constexpr int MAP_CACHE_SIZE = 512;
static MapCacheEntry g_map_cache[MAP_CACHE_SIZE];

struct InterceptCacheEntry {
    uint64_t key = 0;
    bool valid = false;
    uint16_t dist[CELLS];
};

static constexpr int INT_CACHE_SIZE = 1024;
static InterceptCacheEntry g_int_cache[INT_CACHE_SIZE];

// Full-state Transposition Table (per-turn generation counter -> O(1) reset!)
struct TTEntry {
    uint64_t key;
    float val;
    uint16_t gen;
    uint8_t depth; // 1 = leaf 1-ply Nash (3x3), 2 = leaf 1-ply Nash (4x4), 3 = depth-2 Nash (3x3->3x3), 4 = depth-3 Nash
};

static constexpr int TT_SIZE = 16384;
static TTEntry g_tt[TT_SIZE];
static uint16_t g_tt_gen = 1;

inline uint64_t mix64(uint64_t z) {
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

inline uint64_t full_state_hash(const State& s) {
    uint64_t h = s.wall_hash ^ (uint64_t(s.turn) * 0x9E3779B97F4A7C15ULL);
    h ^= (uint64_t(s.base_hp[0]) | (uint64_t(s.base_hp[1]) << 8) |
          (uint64_t(s.kills[0]) << 16) | (uint64_t(s.kills[1]) << 24) |
          (uint64_t(s.stars_eaten[0]) << 32) | (uint64_t(s.stars_eaten[1]) << 40) |
          (uint64_t(s.star_mask) << 48)) * 0xBF58476D1CE4E5B9ULL;
    for (int i = 0; i < 6; ++i) {
        const Tank& t = s.tank[i];
        uint64_t tv = uint64_t(uint16_t(t.pos)) |
                      (uint64_t(uint8_t(t.hp + 16)) << 12) |
                      (uint64_t(t.level) << 20) |
                      (uint64_t(t.alive ? 1 : 0) << 24) |
                      (uint64_t(uint16_t(t.respawn_turn)) << 26) |
                      (uint64_t(uint16_t(t.last_fire + 128)) << 42);
        h ^= mix64(tv ^ (uint64_t(i + 1) * 0x9E3779B97F4A7C15ULL));
    }
    for (int k = 0; k < s.n_bullets; ++k) {
        const Bullet& b = s.bullet[k];
        uint64_t bv = uint64_t(uint16_t(b.pos)) |
                      (uint64_t(b.dir) << 12) |
                      (uint64_t(b.owner) << 15) |
                      (uint64_t(b.steel ? 1 : 0) << 19);
        // Order-independent XOR over bullets
        h ^= mix64(bv ^ 0xD6E8FEB86659FD93ULL);
    }
    return h;
}

struct MinHeap {
    uint32_t data[1024];
    int sz = 0;
    inline void clear() { sz = 0; }
    inline void push(uint16_t d, int cell) {
        int i = sz++;
        uint32_t v = (uint32_t(d) << 10) | uint32_t(cell);
        while (i > 0) {
            int p = (i - 1) >> 1;
            if (data[p] <= v) break;
            data[i] = data[p];
            i = p;
        }
        data[i] = v;
    }
    inline uint32_t pop() {
        uint32_t res = data[0];
        uint32_t v = data[--sz];
        int i = 0;
        while (true) {
            int l = (i << 1) + 1;
            if (l >= sz) break;
            int r = l + 1;
            int m = (r < sz && data[r] < data[l]) ? r : l;
            if (v <= data[m]) break;
            data[i] = data[m];
            i = m;
        }
        data[i] = v;
        return res;
    }
};

static MinHeap g_heap;

inline void clear_dist(uint16_t* dist) {
    std::fill_n(dist, g_max_cell, INF_DIST);
}

static void compute_dijkstra(const State& s, uint16_t* dist, bool can_steel, int protect_ring_seat) {
    while (g_heap.sz > 0) {
        uint32_t top = g_heap.pop();
        uint16_t dv = uint16_t(top >> 10);
        int v = int(top & 1023);
        if (dv > dist[v]) continue;

        uint8_t gv = s.grid[v];
        uint16_t enter_v;
        if (gv == EMPTY) enter_v = 2;
        else if (gv == BRICK) enter_v = (protect_ring_seat >= 0 && g_own_ring[protect_ring_seat][v]) ? 45 : 5;
        else if (gv == STEEL && can_steel) enter_v = 6;
        else continue;

        uint16_t nd = dv + enter_v;
        for (int d = 0; d < 4; ++d) {
            int u = v + DIR_DELTA[d];
            uint8_t gu = s.grid[u];
            if (gu == EMPTY || gu == BRICK || (can_steel && gu == STEEL)) {
                if (nd < dist[u]) {
                    dist[u] = nd;
                    g_heap.push(nd, u);
                }
            }
        }
    }
}

static void fill_base_fire_dist(const State& s, MapCacheEntry& e, int target, int can_steel, bool write_lines) {
    const int attacker = 1 - target;
    const int bp = s.base_pos[target];
    const int front_dir = (target == 0) ? UP : DOWN;
    const int dirs[3] = {LEFT, RIGHT, front_dir};

    if (write_lines) {
        for (int c = 0; c < g_max_cell; ++c) {
            e.base_line[target][c] = LineInfo{-1, 99, 99, 99, -1};
        }
    }

    uint16_t* dist = e.base_fire_dist[target][can_steel];
    clear_dist(dist);
    g_heap.clear();

    for (int side = 0; side < 3; ++side) {
        int d = dirs[side];
        int bricks = 0, steels = 0;
        for (int step = 1; step < s.P.size; ++step) {
            int c = bp + step * DIR_DELTA[d];
            uint8_t g = s.grid[c];
            if (g == OUTSIDE || g == BASE0 || g == BASE1) break;
            if (g == STEEL) {
                if (write_lines) {
                    e.base_line[target][c] = LineInfo{int8_t(d ^ 1), int8_t(step), int8_t(bricks), int8_t(steels), int8_t(side)};
                }
                if (can_steel == 1) {
                    uint16_t seed = uint16_t(bricks * 4 + steels * 5 + (step <= 2 ? 0 : (step <= 4 ? 3 : (step <= 6 ? 7 : 12))));
                    if (seed < dist[c]) {
                        dist[c] = seed;
                        g_heap.push(seed, c);
                    }
                }
                steels++;
                if (can_steel == 0 && !write_lines) break;
                continue;
            }
            if (g == WATER) continue;

            int bricks_between = bricks;
            if (write_lines) {
                e.base_line[target][c] = LineInfo{int8_t(d ^ 1), int8_t(step), int8_t(bricks_between), int8_t(steels), int8_t(side)};
            }
            if (can_steel == 1 || steels == 0) {
                uint16_t range_pen = (step <= 2 ? 0 : (step <= 4 ? 3 : (step <= 6 ? 7 : (step <= 8 ? 11 : 15))));
                uint16_t seed = uint16_t(bricks_between * 4 + steels * 5 + range_pen);
                if (seed < dist[c]) {
                    dist[c] = seed;
                    g_heap.push(seed, c);
                }
            }
            if (g == BRICK) bricks++;
        }
    }
    compute_dijkstra(s, dist, can_steel != 0, attacker);
}

static MapCacheEntry& get_map_info(const State& s) {
    const uint64_t h = s.wall_hash ^ 0xA5A5A5A55A5A5A5AULL;
    MapCacheEntry& e = g_map_cache[h & (MAP_CACHE_SIZE - 1)];
    if (e.valid_mask && e.hash == h) return e;

    e.hash = h;
    e.valid_mask = 1;
    fill_base_fire_dist(s, e, 0, 0, true);
    fill_base_fire_dist(s, e, 1, 0, true);
    return e;
}

inline const uint16_t* get_base_fire_dist(const State& s, MapCacheEntry& e, int target, int can_steel) {
    if (can_steel == 1) {
        uint16_t bit = uint16_t(1u << (1 + target));
        if (!(e.valid_mask & bit)) {
            fill_base_fire_dist(s, e, target, 1, false);
            e.valid_mask |= bit;
        }
    }
    return e.base_fire_dist[target][can_steel];
}

inline const uint16_t* get_supply_dist(const State& s, MapCacheEntry& e, int k) {
    uint16_t bit = uint16_t(1u << (3 + k));
    if (!(e.valid_mask & bit)) {
        uint16_t* sd = e.supply_dist[k];
        clear_dist(sd);
        g_heap.clear();
        int sp = s.supply[k];
        sd[sp] = 0;
        g_heap.push(0, sp);
        compute_dijkstra(s, sd, false, -1);
        e.valid_mask |= bit;
    }
    return e.supply_dist[k];
}

inline const uint16_t* get_base_recall_dist(const State& s, MapCacheEntry& e, int seat) {
    uint16_t bit = uint16_t(1u << (8 + seat));
    if (!(e.valid_mask & bit)) {
        uint16_t* rd = e.base_recall_dist[seat];
        clear_dist(rd);
        g_heap.clear();
        for (int t = 0; t < 3; ++t) {
            int sp = s.spawn[tank_id(seat, t)];
            rd[sp] = 0;
            g_heap.push(0, sp);
        }
        int bp = s.base_pos[seat];
        int bx = cell_x(bp), by = cell_y(bp);
        int sides[2] = {cell_of(bx - 2, by), cell_of(bx + 2, by)};
        for (int sc : sides) {
            if (s.grid[sc] == EMPTY || s.grid[sc] == BRICK) {
                if (2 < rd[sc]) { rd[sc] = 2; g_heap.push(2, sc); }
            }
        }
        compute_dijkstra(s, rd, false, seat);
        e.valid_mask |= bit;
    }
    return e.base_recall_dist[seat];
}

static const uint16_t* get_intercept_dist(const State& s, int target_cell, int def_seat) {
    uint64_t key = s.wall_hash ^ (uint64_t(target_cell) * 0x9E3779B97F4A7C15ULL) ^ (uint64_t(def_seat + 1) * 0xBF58476D1CE4E5B9ULL);
    InterceptCacheEntry& e = g_int_cache[key & (INT_CACHE_SIZE - 1)];
    if (e.valid && e.key == key) return e.dist;

    e.key = key;
    e.valid = true;
    clear_dist(e.dist);
    g_heap.clear();

    e.dist[target_cell] = 0;
    g_heap.push(0, target_cell);

    for (int d = 0; d < 4; ++d) {
        bool own_base_behind = false;
        int opp_d = d ^ 1;
        for (int bc = target_cell + DIR_DELTA[opp_d];; bc += DIR_DELTA[opp_d]) {
            uint8_t bg = s.grid[bc];
            if (bg == BASE0 + def_seat) { own_base_behind = true; break; }
            if (bg != EMPTY && bg != WATER) break;
        }
        int c = target_cell;
        for (int step = 1; step <= 4; ++step) {
            c += DIR_DELTA[d];
            uint8_t g = s.grid[c];
            if (g == WATER) continue;
            if (g != EMPTY) break;
            uint16_t seed = uint16_t((step <= 2 ? 1 : 2) + (own_base_behind ? 2 : 0));
            if (seed < e.dist[c]) {
                e.dist[c] = seed;
                g_heap.push(seed, c);
            }
        }
    }

    compute_dijkstra(s, e.dist, false, def_seat);
    return e.dist;
}

// ============================================================================
// Fast Helper Queries
// ============================================================================
inline int manhattan(int c1, int c2) {
    int dx = cell_x(c1) - cell_x(c2);
    int dy = cell_y(c1) - cell_y(c2);
    return (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
}

inline int fast_tank_at(const int16_t tpos[6], int cell) {
    for (int i = 0; i < 6; ++i)
        if (tpos[i] == cell) return i;
    return -1;
}

inline int clear_los_dir(const State& s, const int16_t tpos[6], int a, int b, int& dist_out, bool check_tanks = true) {
    int ax = cell_x(a), ay = cell_y(a);
    int bx = cell_x(b), by = cell_y(b);
    int d = -1;
    if (ax == bx) {
        if (by < ay) { d = UP; dist_out = ay - by; }
        else if (by > ay) { d = DOWN; dist_out = by - ay; }
        else return -1;
    } else if (ay == by) {
        if (bx < ax) { d = LEFT; dist_out = ax - bx; }
        else if (bx > ax) { d = RIGHT; dist_out = bx - ax; }
        else return -1;
    } else {
        return -1;
    }
    int step = DIR_DELTA[d];
    for (int c = a + step; c != b; c += step) {
        uint8_t g = s.grid[c];
        if (g != EMPTY && g != WATER) return -1;
        if (check_tanks && fast_tank_at(tpos, c) >= 0) return -1;
    }
    return d;
}

inline int perp_escape_count(const State& s, const int16_t tpos[6], int pos, int bullet_dir) {
    int p1 = (bullet_dir < 2) ? LEFT : UP;
    int p2 = p1 ^ 1;
    int cnt = 0;
    int c1 = pos + DIR_DELTA[p1];
    int c2 = pos + DIR_DELTA[p2];
    if (s.grid[c1] == EMPTY && fast_tank_at(tpos, c1) < 0) ++cnt;
    if (s.grid[c2] == EMPTY && fast_tank_at(tpos, c2) < 0) ++cnt;
    return cnt;
}

inline double tank_alive_value(int type, int hp, int level, bool steel_rich) {
    double base = (type == FIRE ? 92.0 : (type == FAST ? 88.0 : 82.0));
    double lv_val = 0.0;
    if (level == 1) lv_val = 155.0;
    else if (level >= 2) lv_val = 265.0 + (steel_rich ? 65.0 : 0.0);

    double hp_val = 0.0;
    if (level == 0) {
        hp_val = 34.0 * hp;
    } else {
        if (hp <= 1) hp_val = 14.0;
        else if (hp == 2) hp_val = 66.0;
        else hp_val = 66.0 + 32.0 * (hp - 2);
    }
    return base + lv_val + hp_val;
}

// ============================================================================
// Strategic & Tactical Evaluation Function (v4 proven core, lazy-cached!)
// ============================================================================
static double evaluate(const State& s, int me) {
    const int opp = 1 - me;

    if (s.done) {
        if (s.winner == me) return 1e6 - s.turn * 100.0;
        if (s.winner == opp) return -1e6 + s.turn * 100.0;
        return 0.0;
    }

    MapCacheEntry& mi = get_map_info(s);
    const int turns_left = s.P.max_turns - s.turn;
    const bool steel_rich = (g_steel_count_init >= 14);
    double score = 0.0;

    int16_t tpos[6];
    int b_out[6] = {};
    for (int i = 0; i < 6; ++i) tpos[i] = s.tank[i].alive ? s.tank[i].pos : int16_t(-1);
    for (int k = 0; k < s.n_bullets; ++k) b_out[s.bullet[k].owner]++;

    // 1) Base HP (STRICTLY CONVEX: lower HP has HIGHER marginal value!) & Tiebreaks
    auto base_value = [](int hp) -> double {
        return 190.0 * hp - 2100.0 / (hp + 4.0);
    };
    score += base_value(s.base_hp[me]) - base_value(s.base_hp[opp]);

    double tb_scale = 1.0;
    if (turns_left <= s.base_hp[me] + 4 && turns_left <= s.base_hp[opp] + 4) tb_scale = 3.8;
    else if (turns_left < 45) tb_scale = 1.6;
    // Neck-and-neck base race: both bases could drop to 0 on the same turn -> kills & stars decide winner!
    double kill_tb = tb_scale;
    double star_tb = tb_scale;
    int min_hp_now = std::min(s.base_hp[me], s.base_hp[opp]);
    int hp_diff_abs = std::abs(s.base_hp[me] - s.base_hp[opp]);
    if (min_hp_now <= 6 && hp_diff_abs <= 2) {
        kill_tb = std::max(kill_tb, 2.4);
        star_tb = std::max(star_tb, 1.8);
    }
    score += (s.kills[me] - s.kills[opp]) * (42.0 * kill_tb);
    score += (s.stars_eaten[me] - s.stars_eaten[opp]) * (16.0 * star_tb);

    // 2) Base Protective Ring Integrity
    for (int seat = 0; seat < 2; ++seat) {
        const double sign = (seat == me) ? 1.0 : -1.0;
        const int bp = s.base_pos[seat];
        const int bx = cell_x(bp), by = cell_y(bp);
        const int fy = (seat == 0) ? (by - 1) : (by + 1);
        if (s.grid[cell_of(bx - 1, by)] == BRICK) score += sign * 48.0;
        if (s.grid[cell_of(bx + 1, by)] == BRICK) score += sign * 48.0;
        if (s.grid[cell_of(bx, fy)] == BRICK)     score += sign * 52.0;
        if (s.grid[cell_of(bx - 1, fy)] == BRICK) score += sign * 18.0;
        if (s.grid[cell_of(bx + 1, fy)] == BRICK) score += sign * 18.0;
    }

    // 3) Tank Material, Level, HP, Respawn & Readiness
    bool can_fire_arr[6];
    for (int i = 0; i < 6; ++i) {
        const Tank& t = s.tank[i];
        const int seat = seat_of(i);
        const double sign = (seat == me) ? 1.0 : -1.0;
        can_fire_arr[i] = t.alive && (reload_left(s, i) == 0) && (b_out[i] < bullet_cap(s, i));
        if (t.alive) {
            score += sign * tank_alive_value(type_of(i), t.hp, t.level, steel_rich);
            if (can_fire_arr[i]) score += sign * 9.0;
            else if (b_out[i] >= bullet_cap(s, i)) score -= sign * 6.0;
        } else {
            int rin = respawn_in(s, i);
            score -= sign * (26.0 * rin);
            if (rin <= 1) {
                int occ = fast_tank_at(tpos, s.spawn[i]);
                if (occ >= 0) {
                    if (seat_of(occ) == seat) {
                        score -= sign * 55.0;
                    } else {
                        double vv = tank_alive_value(type_of(occ), s.tank[occ].hp, s.tank[occ].level, steel_rich);
                        score += sign * (0.30 * vv);
                    }
                }
            }
        }
    }

    // 4) In-Flight Bullet Projection (anti-horizon)
    bool base_proj_hit[2][4] = {};
    for (int k = 0; k < s.n_bullets; ++k) {
        const Bullet& b = s.bullet[k];
        const int owner_seat = seat_of(b.owner);
        int c = b.pos;
        const int delta = DIR_DELTA[b.dir];
        bool useful_hit = false;
        int fly_steps = 0;
        for (int step = 1; step <= 14; ++step) {
            c += delta;
            fly_steps = step;
            const uint8_t g = s.grid[c];
            if (g == OUTSIDE) break;
            if (g == WATER) continue;
            if (g == BASE0 || g == BASE1) {
                const int hit_seat = g - BASE0;
                const int turn_off = (step - 1) >> 1;
                if (hit_seat != owner_seat) useful_hit = true;
                if (step <= 8 && turn_off < 4 && !base_proj_hit[hit_seat][turn_off]) {
                    base_proj_hit[hit_seat][turn_off] = true;
                    double val = (step <= 2 ? 120.0 : (step <= 4 ? 68.0 : (step <= 6 ? 32.0 : 14.0)));
                    score += (hit_seat == opp ? val : -val);
                } else if (step > 8 && hit_seat == owner_seat) {
                    score -= (hit_seat == me ? 45.0 : -45.0);
                }
                break;
            }
            if (g == BRICK) {
                if (g_direct_ring[opp][c]) {
                    if (step <= 8) score += (step <= 2 ? 32.0 : 15.0);
                    if (owner_seat == me) useful_hit = true;
                } else if (g_direct_ring[me][c]) {
                    if (step <= 8) score -= (step <= 2 ? 34.0 : 16.0);
                    if (owner_seat == opp) useful_hit = true;
                } else if (step <= 4) {
                    useful_hit = true;
                }
                break;
            }
            if (g == STEEL) {
                if (b.steel && mi.base_line[1 - owner_seat][c].dir >= 0) {
                    useful_hit = true;
                    if (step <= 8) score += (owner_seat == me ? 1.0 : -1.0) * (step <= 2 ? 26.0 : 12.0);
                }
                break;
            }
            int v = fast_tank_at(tpos, c);
            if (v >= 0) {
                const int v_seat = seat_of(v);
                const Tank& vt = s.tank[v];
                if (v_seat != owner_seat) useful_hit = true;
                if (step <= 6) {
                    const uint16_t* bfd_v = get_base_fire_dist(s, mi, 1 - v_seat, (vt.level >= 2 && s.P.level2_steel) ? 1 : 0);
                    double sieging_bonus = (bfd_v[vt.pos] <= 6) ? 150.0 : 0.0;
                    double hit_dmg_val = (vt.hp <= 1)
                        ? (tank_alive_value(type_of(v), vt.hp, vt.level, steel_rich) + 95.0 + sieging_bonus)
                        : (55.0 + 0.35 * sieging_bonus);
                    if (step <= 2) {
                        int esc = perp_escape_count(s, tpos, vt.pos, b.dir);
                        bool can_cancel = can_fire_arr[v];
                        double prob;
                        if (esc == 0 && !can_cancel) prob = 0.86;
                        else if (esc == 0) prob = 0.42;
                        else if (!can_cancel) prob = 0.28;
                        else prob = 0.14;
                        if (v_seat == owner_seat) prob *= 0.85;
                        score += (v_seat == opp ? 1.0 : -1.0) * prob * hit_dmg_val;
                    } else if (step <= 4) {
                        int esc = perp_escape_count(s, tpos, vt.pos, b.dir);
                        double prob = (esc == 0 ? 0.32 : (sieging_bonus > 0.0 ? 0.18 : 0.09));
                        if (v_seat == owner_seat) prob *= 0.6;
                        score += (v_seat == opp ? 1.0 : -1.0) * prob * hit_dmg_val;
                    }
                }
                break;
            }
        }
        if (!useful_hit && fly_steps >= 5 && s.tank[b.owner].alive && b_out[b.owner] >= bullet_cap(s, b.owner)) {
            double lock_pen = double((fly_steps - 2) >> 1) * 7.5;
            score += (owner_seat == me ? -lock_pen : lock_pen);
        }
    }

    // 5) Offense & Unopposed Base-Race Defense Projection
    for (int seat = 0; seat < 2; ++seat) {
        const int target = 1 - seat;
        const double sign = (seat == me) ? 1.0 : -1.0;

        double side_siege[3] = {0.0, 0.0, 0.0};
        double approach_arr[3] = {0.0, 0.0, 0.0};
        double unopposed_sum = 0.0;
        double best_active_commit = 0.0;

        double agg = 1.0;
        if (seat == g_me && g_quiet_turns >= 6 && s.base_hp[g_me] <= s.base_hp[1 - g_me]) agg = 1.28;
        agg *= (1.0 + 0.35 * std::max(0.0, 12.0 - double(s.base_hp[target])) / 12.0);

        for (int t = 0; t < 3; ++t) {
            const int id = tank_id(seat, t);
            const Tank& tk = s.tank[id];
            if (!tk.alive) continue;
            const int can_st = (tk.level >= 2 && s.P.level2_steel) ? 1 : 0;
            const uint16_t* bfd = get_base_fire_dist(s, mi, target, can_st);
            const uint16_t d = bfd[tk.pos];
            const double spd = (t == FAST) ? 1.65 : 1.0;
            const bool zero_rel = (reload_turns(s, id) == 0);
            const int cap = bullet_cap(s, id);

            double atk_eta = (d >= INF_DIST) ? 30.0 : (double(d) / (2.0 * spd));
            double app = std::max(0.0, 120.0 - 7.5 * atk_eta);
            if (tk.level >= 1) app *= 1.15;
            if (zero_rel) app *= 1.12;
            approach_arr[t] = app;

            const LineInfo& li = mi.base_line[target][tk.pos];
            double siege = 0.0;
            bool active_clear_siege = false;
            double dps = zero_rel ? 0.90 : 0.48;

            if (li.dir >= 0 && (li.steels == 0 || can_st)) {
                if (li.bricks == 0 && li.steels == 0) {
                    bool friendly_block = false;
                    bool strong_enemy_block = false;
                    bool weak_enemy_block = false;
                    for (int c = tk.pos + DIR_DELTA[li.dir]; c != s.base_pos[target]; c += DIR_DELTA[li.dir]) {
                        int u = fast_tank_at(tpos, c);
                        if (u >= 0) {
                            if (seat_of(u) == seat) { friendly_block = true; break; }
                            else {
                                if (s.tank[u].hp >= 2 && can_fire_arr[u]) strong_enemy_block = true;
                                else weak_enemy_block = true;
                            }
                        }
                    }
                    if (friendly_block) {
                        if (li.dist <= 3) approach_arr[t] -= (zero_rel ? 42.0 : 18.0);
                    } else {
                        // A fragile 1-HP enemy dancing on the line does NOT stop siege (kills DU/LU fake-block exploit!)
                        active_clear_siege = !strong_enemy_block;
                        if (!strong_enemy_block) atk_eta = 0.0;
                        if (li.dist <= 2) {
                            siege = zero_rel ? 180.0 : 115.0;
                            dps = zero_rel ? 1.0 : 0.50;
                        } else if (li.dist <= 4) {
                            siege = (cap >= 2 ? 155.0 : (zero_rel ? 105.0 : 75.0));
                            dps = (cap >= 2 ? 1.0 : 0.50);
                        } else if (li.dist <= 6) {
                            siege = (cap >= 2 ? 95.0 : 60.0);
                            dps = (cap >= 2 ? 0.67 : 0.35);
                        } else if (li.dist <= 9) {
                            siege = 35.0;
                            dps = 0.25;
                        } else {
                            siege = 18.0;
                            dps = 0.18;
                        }
                        if (strong_enemy_block) {
                            siege *= 0.62;
                            dps *= 0.68;
                        } else if (weak_enemy_block) {
                            siege *= 0.92;
                            dps *= 0.92;
                        }
                    }
                } else if (li.bricks == 1 && li.steels == 0 && li.dist <= 5) {
                    siege = zero_rel ? 70.0 : 48.0;
                    atk_eta = std::min(atk_eta, zero_rel ? 1.0 : 1.5);
                } else if (can_st && li.steels >= 1 && (li.bricks + li.steels) <= 2 && li.dist <= 6) {
                    siege = (li.bricks == 0 ? 62.0 : 42.0);
                    atk_eta = std::min(atk_eta, li.bricks == 0 ? 1.5 : 2.5);
                }
            }

            if (siege > 0.0 && li.side >= 0 && li.side < 3) {
                if (siege > side_siege[li.side]) side_siege[li.side] = siege;
                else approach_arr[t] += siege * 0.15;
            }

            if (atk_eta <= 8.5) {
                const uint16_t* rdist = (atk_eta > 1.5) ? get_base_recall_dist(s, mi, target) : nullptr;
                double min_def_eta = 25.0;
                bool has_direct_counter = false;

                // Fast-path: check if a defender is already close enough to own base to cover a distant attacker!
                double best_recall_eta = 25.0;
                if (rdist != nullptr) {
                    for (int dt = 0; dt < 3; ++dt) {
                        const int did = tank_id(target, dt);
                        const Tank& df = s.tank[did];
                        double dspd = (dt == FAST) ? 1.65 : 1.0;
                        double reta;
                        if (df.alive) {
                            uint16_t rd = rdist[df.pos];
                            reta = (rd >= INF_DIST) ? 25.0 : (double(rd) / (2.0 * dspd) + 1.8);
                        } else {
                            reta = double(respawn_in(s, did)) + 1.8;
                        }
                        if (reta < best_recall_eta) best_recall_eta = reta;
                    }
                }

                if (atk_eta > 2.5 && best_recall_eta <= atk_eta) {
                    // Base already well-covered for a distant attacker: skip expensive intercept Dijkstra!
                    min_def_eta = best_recall_eta;
                } else {
                    const uint16_t* idist = get_intercept_dist(s, tk.pos, target);
                    for (int dt = 0; dt < 3; ++dt) {
                        const int did = tank_id(target, dt);
                        const Tank& df = s.tank[did];
                        double dspd = (dt == FAST) ? 1.65 : 1.0;
                        double deta;
                        if (df.alive) {
                            int dlos = 99;
                            int ldir = clear_los_dir(s, tpos, df.pos, tk.pos, dlos, true);
                            if (ldir >= 0 && dlos <= 4) {
                                deta = (dlos <= 2 ? 0.2 : 0.8);
                                if (can_fire_arr[did] && (df.hp >= tk.hp || reload_turns(s, did) == 0)) {
                                    has_direct_counter = true;
                                }
                            } else {
                                uint16_t dd = idist[df.pos];
                                deta = (dd >= INF_DIST) ? 25.0 : (double(dd) / (2.0 * dspd));
                            }
                            if (rdist != nullptr) {
                                uint16_t rd = rdist[df.pos];
                                double reta = (rd >= INF_DIST) ? 25.0 : (double(rd) / (2.0 * dspd) + 1.8);
                                if (reta < deta) deta = reta;
                            }
                        } else {
                            uint16_t dd = idist[s.spawn[did]];
                            deta = double(respawn_in(s, did)) + ((dd >= INF_DIST) ? 20.0 : (double(dd) / (2.0 * dspd)));
                            if (rdist != nullptr) {
                                double reta = double(respawn_in(s, did)) + 1.8;
                                if (reta < deta) deta = reta;
                            }
                        }
                        if (deta < min_def_eta) min_def_eta = deta;
                    }
                }

                double dist_scale = (li.dir >= 0 && active_clear_siege)
                    ? (li.dist <= 2 ? 1.0 : (li.dist <= 4 ? 0.88 : (li.dist <= 6 ? 0.55 : 0.25)))
                    : std::max(0.0, 1.0 - atk_eta / 9.0);
                double prox = dist_scale;
                double hp_dur = 1.0 + 0.25 * (tk.hp - 1);
                double free_turns = std::max(0.0, min_def_eta - atk_eta) + (active_clear_siege ? (has_direct_counter ? 0.7 : 2.5) : 0.0);
                double capped_turns = std::min(free_turns, 7.5);
                double base_urg = 1.0 + 0.42 * std::max(0.0, 12.0 - double(s.base_hp[target])) / 12.0;

                double uval = prox * dps * hp_dur * base_urg * (capped_turns * 68.0 + min_def_eta * 18.0);
                if (uval > unopposed_sum) {
                    unopposed_sum = uval + 0.62 * unopposed_sum;
                } else {
                    unopposed_sum += 0.62 * uval;
                }

                // Active-sieger commitment tiebreaker: prevents Buridan's Ass hovering between 2 base attackers!
                if (atk_eta <= 1.0 && li.dist <= 6) {
                    double easy_k = (tk.hp <= 1 ? 1.28 : 1.0);
                    double cm = easy_k * (46.0 / (1.0 + 0.55 * min_def_eta));
                    if (cm > best_active_commit) best_active_commit = cm;
                }
            }
        }

        double a0 = approach_arr[0], a1 = approach_arr[1], a2 = approach_arr[2];
        if (a0 < a1) std::swap(a0, a1);
        if (a1 < a2) std::swap(a1, a2);
        if (a0 < a1) std::swap(a0, a1);
        double weighted_approach = 1.55 * a0 + 0.72 * a1 + 0.32 * a2;

        double s0 = side_siege[0], s1 = side_siege[1], s2 = side_siege[2];
        if (s0 < s1) std::swap(s0, s1);
        if (s1 < s2) std::swap(s1, s2);
        if (s0 < s1) std::swap(s0, s1);
        double multi_siege = s0 + 0.70 * s1 + 0.35 * s2;

        score += sign * (agg * (weighted_approach + multi_siege) + unopposed_sum - best_active_commit);
    }

    // 6) Star / Supply Control (lazy supply_dist!)
    int next_sup_turn;
    if (s.turn < s.P.supply_first) next_sup_turn = s.P.supply_first;
    else next_sup_turn = s.P.supply_first + ((s.turn - s.P.supply_first) / s.P.supply_period + 1) * s.P.supply_period;
    const int turns_to_next_pickup = (next_sup_turn < s.P.max_turns) ? (next_sup_turn + 1 - s.turn) : 999;

    const int min_bhp = std::min(s.base_hp[0], s.base_hp[1]);
    const bool choke_map = steel_rich || (g_water_count_init >= 16);
    double star_global_scale = (0.55 + 0.45 * (double(min_bhp) / 24.0)) * (choke_map ? 1.12 : 1.0);

    if (s.n_supply > 0 && star_global_scale > 0.0) {
        double star_urg[MAX_SUPPLY];
        int star_wait[MAX_SUPPLY];
        bool any_active = false;
        for (int k = 0; k < s.n_supply; ++k) {
            bool present = ((s.star_mask >> k) & 1) != 0;
            if (present) {
                star_urg[k] = 1.0;
                star_wait[k] = 0;
                any_active = true;
            } else if (turns_to_next_pickup <= 11) {
                // Full urgency within 11 turns: eff_e = max(eta, wait-1.5) prevents early camping while letting slow tanks start on Turn 1!
                star_urg[k] = 1.0;
                star_wait[k] = turns_to_next_pickup;
                any_active = true;
            } else if (turns_to_next_pickup <= 13) {
                star_urg[k] = double(14 - turns_to_next_pickup) / 3.0;
                star_wait[k] = turns_to_next_pickup;
                any_active = true;
            } else {
                star_urg[k] = 0.0;
                star_wait[k] = 99;
            }
        }

        if (any_active) {
            double eta[2][3][MAX_SUPPLY];
            for (int k = 0; k < s.n_supply; ++k) {
                if (star_urg[k] <= 0.05) {
                    for (int seat = 0; seat < 2; ++seat)
                        for (int t = 0; t < 3; ++t) eta[seat][t][k] = 99.0;
                    continue;
                }
                const uint16_t* sd = get_supply_dist(s, mi, k);
                for (int seat = 0; seat < 2; ++seat) {
                    for (int t = 0; t < 3; ++t) {
                        int id = tank_id(seat, t);
                        const Tank& tk = s.tank[id];
                        if (!tk.alive || tk.level >= s.P.max_level) {
                            eta[seat][t][k] = 99.0;
                        } else {
                            double spd = (t == FAST) ? 1.75 : 1.0;
                            uint16_t d = sd[tk.pos];
                            eta[seat][t][k] = (d >= INF_DIST) ? 99.0 : (double(d) / (2.0 * spd));
                        }
                    }
                }
            }

            double side_star_val[2] = {0.0, 0.0};
            double best_eta[2][MAX_SUPPLY];
            for (int seat = 0; seat < 2; ++seat) {
                for (int k = 0; k < s.n_supply; ++k) best_eta[seat][k] = 99.0;
                double behind_scale = (s.base_hp[seat] + 2 < s.base_hp[1 - seat]) ? 0.70 : 1.0;
                static const int perms[6][3] = {{0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0}};
                double best_assign = -1e9;
                int best_p = 0;
                for (int p = 0; p < 6; ++p) {
                    double v = 0.0;
                    for (int k = 0; k < s.n_supply && k < 3; ++k) {
                        if (star_urg[k] <= 0.05) continue;
                        int t = perms[p][k];
                        double e = eta[seat][t][k];
                        if (e < 17.0) {
                            double eff_e = std::max(e, double(star_wait[k]) - 1.5);
                            const Tank& tk = s.tank[tank_id(seat, t)];
                            double lv_m = (tk.level == 0) ? (t == FAST ? 1.22 : 1.10)
                                                          : (tk.hp <= 1 ? 1.28 : (steel_rich ? 1.22 : 0.78));
                            v += star_urg[k] * lv_m * std::max(0.0, 96.0 - 7.8 * eff_e);
                        }
                    }
                    if (v > best_assign) { best_assign = v; best_p = p; }
                }
                side_star_val[seat] = behind_scale * (best_assign > 0.0 ? best_assign : 0.0);
                for (int k = 0; k < s.n_supply && k < 3; ++k) best_eta[seat][k] = eta[seat][perms[best_p][k]][k];

                for (int t = 0; t < 3; ++t) {
                    int id = tank_id(seat, t);
                    if (!s.tank[id].alive || s.tank[id].level >= s.P.max_level) continue;
                    for (int k = 0; k < s.n_supply; ++k) {
                        if (s.tank[id].pos == s.supply[k]) {
                            bool present = ((s.star_mask >> k) & 1) != 0;
                            if (present) side_star_val[seat] += 85.0 * behind_scale;
                            else if (turns_to_next_pickup <= 2) side_star_val[seat] += 55.0 * behind_scale;
                        }
                    }
                }
            }
            for (int k = 0; k < s.n_supply; ++k) {
                if (star_urg[k] <= 0.15) continue;
                double diff = best_eta[opp][k] - best_eta[me][k];
                if (diff > 0.5 && best_eta[me][k] < 9.0) score += star_global_scale * star_urg[k] * std::min(32.0, diff * 9.0);
                else if (diff < -0.5 && best_eta[opp][k] < 9.0) score -= star_global_scale * star_urg[k] * std::min(32.0, (-diff) * 9.0);
            }
            score += star_global_scale * (side_star_val[me] - side_star_val[opp]);
        }
    }

    // 7) Direct Tank-vs-Tank Combat Alignment, Crossfire & Tactical Safety
    int aim_on_opp[3] = {0, 0, 0};
    int aim_on_me[3] = {0, 0, 0};
    for (int i = 0; i < 3; ++i) {
        const int id_m = tank_id(me, i);
        const Tank& tm = s.tank[id_m];
        if (!tm.alive) continue;
        for (int j = 0; j < 3; ++j) {
            const int id_o = tank_id(opp, j);
            const Tank& to = s.tank[id_o];
            if (!to.alive) continue;
            int dist = 99;
            int dir = clear_los_dir(s, tpos, tm.pos, to.pos, dist, true);
            if (dir < 0 || dist > 5) continue;

            bool m_ready = can_fire_arr[id_m];
            bool o_ready = can_fire_arr[id_o];
            if (dist <= 4) {
                if (m_ready) aim_on_opp[j]++;
                if (o_ready) aim_on_me[i]++;
            }
            double m_val = tank_alive_value(i, tm.hp, tm.level, steel_rich);
            double o_val = tank_alive_value(j, to.hp, to.level, steel_rich);
            int m_esc = perp_escape_count(s, tpos, tm.pos, dir);
            int o_esc = perp_escape_count(s, tpos, to.pos, dir);

            if (dist <= 3) {
                double dist_w = (dist == 1 ? 1.0 : (dist == 2 ? 0.78 : 0.45));
                if (m_ready && !o_ready) {
                    double kill_f = (to.hp <= 1 ? (o_val + 85.0) : 58.0);
                    double trap_m = (o_esc == 0 ? 0.55 : (o_esc == 1 ? 0.25 : 0.14));
                    score += dist_w * trap_m * kill_f;
                } else if (!m_ready && o_ready) {
                    double kill_f = (tm.hp <= 1 ? (m_val + 85.0) : 58.0);
                    double trap_m = (m_esc == 0 ? 0.58 : (m_esc == 1 ? 0.28 : 0.16));
                    score -= dist_w * trap_m * kill_f;
                } else if (m_ready && o_ready) {
                    bool m_zero = (reload_turns(s, id_m) == 0);
                    bool o_zero = (reload_turns(s, id_o) == 0);
                    if (m_zero != o_zero) score += (m_zero ? 14.0 : -14.0) * dist_w;
                    if (tm.hp != to.hp) score += (tm.hp > to.hp ? 10.0 : -10.0) * dist_w;
                }
            }
        }
    }
    // Crossfire bonus: 2+ ready tanks aiming at the same target (target can cancel at most 1 direction!)
    for (int k = 0; k < 3; ++k) {
        if (aim_on_opp[k] >= 2) score += 62.0;
        if (aim_on_me[k] >= 2) score -= 66.0;
    }

    // 8) Anti-Congestion & Anti-Stalemate
    for (int seat = 0; seat < 2; ++seat) {
        const double sign = (seat == me) ? 1.0 : -1.0;
        for (int a = 0; a < 3; ++a) {
            int ia = tank_id(seat, a);
            if (tpos[ia] < 0) continue;
            for (int b = a + 1; b < 3; ++b) {
                int ib = tank_id(seat, b);
                if (tpos[ib] < 0) continue;
                if (manhattan(tpos[ia], tpos[ib]) == 1) score -= sign * 4.0;
            }
        }
    }
    {
        const double sign_gme = (g_me == me) ? 1.0 : -1.0;
        const int g_opp = 1 - g_me;
        const double behind_m = (s.base_hp[g_me] <= s.base_hp[g_opp]) ? 1.85 : 1.0;
        for (int t = 0; t < 3; ++t) {
            int id = tank_id(g_me, t);
            if (!s.tank[id].alive) continue;
            const LineInfo& li = mi.base_line[g_opp][s.tank[id].pos];
            bool clear_siege = (li.dir >= 0 && li.bricks == 0 && li.steels == 0 && li.dist <= 6);
            if (clear_siege) continue;
            if (g_tank_stuck[t] >= 3 && s.tank[id].pos == g_tank_last_pos[t]) {
                score -= sign_gme * behind_m * 24.0 * double(std::min(6, g_tank_stuck[t] - 2));
            } else if (g_tank_no_prog[t] >= 6 && g_tank_hist_len[t] >= 4) {
                int hits = 0;
                for (int h = 0; h < g_tank_hist_len[t]; ++h) {
                    if (g_tank_hist[t][h] == s.tank[id].pos) ++hits;
                }
                if (hits >= 2) {
                    score -= sign_gme * behind_m * 16.0 * double(std::min(5, g_tank_no_prog[t] - 5));
                }
            }
        }
    }

    return score;
}

// ============================================================================
// Fast Heuristic Policy (mode: 0=balanced, 1=defend, 2=full rush)
// ============================================================================
static Orders heuristic_orders(const State& s, int seat, int mode = 0) {
    Orders ord;
    const int opp = 1 - seat;
    MapCacheEntry& mi = get_map_info(s);

    int16_t tpos[6];
    for (int i = 0; i < 6; ++i) tpos[i] = s.tank[i].alive ? s.tank[i].pos : int16_t(-1);

    int next_sup_turn = (s.turn < s.P.supply_first)
        ? s.P.supply_first
        : s.P.supply_first + ((s.turn - s.P.supply_first) / s.P.supply_period + 1) * s.P.supply_period;
    int turns_to_sup = (next_sup_turn < s.P.max_turns) ? (next_sup_turn + 1 - s.turn) : 999;

    int threat_enemy = -1;
    double best_th_score = 1e9;
    uint16_t best_th_d = 99;
    for (int ej = 0; ej < 3; ++ej) {
        int eid = tank_id(opp, ej);
        if (!s.tank[eid].alive) continue;
        int cst = (s.tank[eid].level >= 2 && s.P.level2_steel) ? 1 : 0;
        uint16_t d = get_base_fire_dist(s, mi, seat, cst)[s.tank[eid].pos];
        if (d <= 14) {
            double sc = double(d) + 1.5 * (s.tank[eid].hp - 1);
            if (sc < best_th_score) { best_th_score = sc; best_th_d = d; threat_enemy = eid; }
        }
    }

    int assigned_defender = -1;
    const uint16_t* def_field = nullptr;
    if (mode != 2 && threat_enemy >= 0 && (best_th_d <= 12 || mode == 1)) {
        def_field = get_intercept_dist(s, s.tank[threat_enemy].pos, seat);
        double best_eta = 999.0;
        for (int t = 0; t < 3; ++t) {
            int id = tank_id(seat, t);
            if (!s.tank[id].alive) continue;
            double spd = (t == FAST) ? 1.65 : 1.0;
            double eta = double(def_field[s.tank[id].pos]) / (2.0 * spd);
            if (eta < best_eta) { best_eta = eta; assigned_defender = t; }
        }
    }

    int spearhead = -1;
    double best_atk_eta = 999.0;
    for (int t = 0; t < 3; ++t) {
        if (t == assigned_defender) continue;
        int id = tank_id(seat, t);
        if (!s.tank[id].alive) continue;
        int cst = (s.tank[id].level >= 2 && s.P.level2_steel) ? 1 : 0;
        double spd = (t == FAST) ? 1.65 : 1.0;
        double eta = double(get_base_fire_dist(s, mi, opp, cst)[s.tank[id].pos]) / (2.0 * spd);
        if (eta < best_atk_eta) { best_atk_eta = eta; spearhead = t; }
    }

    for (int t = 0; t < 3; ++t) {
        const int id = tank_id(seat, t);
        const Tank& tk = s.tank[id];
        if (!tk.alive) continue;

        Cmd list[N_CMDS];
        const int n = legal_commands(s, id, list);
        const bool ready = can_fire(s, id);
        const int can_st = (tk.level >= 2 && s.P.level2_steel) ? 1 : 0;

        int danger_dir = -1;
        for (int k = 0; k < s.n_bullets; ++k) {
            const Bullet& b = s.bullet[k];
            int c = b.pos;
            for (int step = 1; step <= 2; ++step) {
                c += DIR_DELTA[b.dir];
                if (c == tk.pos) { danger_dir = b.dir; break; }
                if (s.grid[c] != EMPTY && s.grid[c] != WATER) break;
                if (fast_tank_at(tpos, c) >= 0) break;
            }
            if (danger_dir >= 0) break;
        }
        if (danger_dir >= 0) {
            if (ready) {
                ord.cmd[t] = cmd_fire(danger_dir ^ 1);
                continue;
            }
            int p1 = (danger_dir < 2) ? LEFT : UP;
            int p2 = p1 ^ 1;
            Cmd dodge = STAY;
            for (int d : {p1, p2}) {
                int nc = tk.pos + DIR_DELTA[d];
                if (s.grid[nc] == EMPTY && fast_tank_at(tpos, nc) < 0) { dodge = cmd_move(d); break; }
            }
            if (dodge != STAY) { ord.cmd[t] = dodge; continue; }
        }

        if (ready) {
            int best_shoot_dir = -1, best_d = 99;
            for (int ej = 0; ej < 3; ++ej) {
                int eid = tank_id(opp, ej);
                if (!s.tank[eid].alive) continue;
                int dist = 99;
                int d = clear_los_dir(s, tpos, tk.pos, s.tank[eid].pos, dist, true);
                if (d >= 0 && dist <= 4) {
                    bool own_b = false;
                    for (int c = s.tank[eid].pos + DIR_DELTA[d];; c += DIR_DELTA[d]) {
                        uint8_t g = s.grid[c];
                        if (g == BASE0 + seat) { own_b = true; break; }
                        if (g != EMPTY && g != WATER) break;
                    }
                    if (own_b && dist > 2) continue;
                    int prio = dist - (eid == threat_enemy ? 3 : 0);
                    if (prio < best_d) { best_d = prio; best_shoot_dir = d; }
                }
            }
            if (best_shoot_dir >= 0) {
                ord.cmd[t] = cmd_fire(best_shoot_dir);
                continue;
            }

            if (t != assigned_defender) {
                const LineInfo& li = mi.base_line[opp][tk.pos];
                if (li.dir >= 0 && li.bricks <= 1 && (li.steels == 0 || (can_st && li.steels <= 1))) {
                    bool ok = true;
                    for (int c = tk.pos + DIR_DELTA[li.dir]; c != s.base_pos[opp]; c += DIR_DELTA[li.dir]) {
                        int u = fast_tank_at(tpos, c);
                        if (u >= 0 && seat_of(u) == seat) { ok = false; break; }
                        if (s.grid[c] == BRICK || s.grid[c] == STEEL) break;
                    }
                    if (ok && (li.dist <= 6 || li.bricks > 0)) {
                        ord.cmd[t] = cmd_fire(li.dir);
                        continue;
                    }
                }
            }
        }

        const uint16_t* field = get_base_fire_dist(s, mi, opp, can_st);
        if (t == assigned_defender && def_field != nullptr) {
            field = def_field;
        } else if (mode != 2 && t != spearhead && tk.level < s.P.max_level) {
            int best_k = -1;
            uint16_t best_sd = INF_DIST;
            double spd = (t == FAST) ? 1.75 : 1.0;
            for (int k = 0; k < s.n_supply; ++k) {
                bool present = ((s.star_mask >> k) & 1) != 0;
                if (!present && turns_to_sup > 11) continue;
                const uint16_t* sd_arr = get_supply_dist(s, mi, k);
                uint16_t sd = sd_arr[tk.pos];
                double eta = double(sd) / (2.0 * spd);
                if (!present && eta < turns_to_sup - 2.0) continue;
                if (sd < best_sd) { best_sd = sd; best_k = k; }
            }
            if (best_k >= 0 && best_sd <= 24) field = get_supply_dist(s, mi, best_k);
        }

        Cmd best_cmd = STAY;
        int best_val = int(field[tk.pos]) * 10;
        for (int k = 0; k < n; ++k) {
            Cmd c = list[k];
            if (is_move(c)) {
                int nc = tk.pos + DIR_DELTA[c - 1];
                if (fast_tank_at(tpos, nc) >= 0) continue;
                int v = int(field[nc]) * 10;
                if (v < best_val) { best_val = v; best_cmd = c; }
            } else if (is_move2(c)) {
                int d1 = (c - 9) >> 2, d2 = (c - 9) & 3;
                int c1 = tk.pos + DIR_DELTA[d1];
                if (s.grid[c1] != EMPTY || fast_tank_at(tpos, c1) >= 0) continue;
                int c2 = c1 + DIR_DELTA[d2];
                if (s.grid[c2] != EMPTY || fast_tank_at(tpos, c2) >= 0) continue;
                int v = int(field[c2]) * 10 - 1;
                if (v < best_val) { best_val = v; best_cmd = c; }
            } else if (is_fire(c) && ready) {
                int d = c - 5;
                int nc = tk.pos + DIR_DELTA[d];
                if ((s.grid[nc] == BRICK && !g_own_ring[seat][nc]) || (can_st && s.grid[nc] == STEEL)) {
                    if (field[nc] < field[tk.pos]) {
                        int v = int(field[nc]) * 10 + 15;
                        if (v < best_val) { best_val = v; best_cmd = c; }
                    }
                }
            }
        }
        ord.cmd[t] = best_cmd;
    }
    return ord;
}

// ============================================================================
// Regret Matching+ Nash Equilibrium Solver (with Smart Saddle Tiebreak!)
// ============================================================================
static constexpr int MAX_M = 30;
static constexpr int MAX_N = 26;

struct NashResult {
    double value;
    double p[MAX_M];
    double q[MAX_N];
};

static NashResult solve_nash(const double M[MAX_M][MAX_N], int m, int n, int iters = 160) {
    NashResult res{};
    if (m <= 0 || n <= 0) return res;
    if (m == 1 && n == 1) {
        res.value = M[0][0];
        res.p[0] = 1.0;
        res.q[0] = 1.0;
        return res;
    }

    // Exact pure saddle check with tiebreaking by average payoff!
    double max_row_min = -1e18;
    double best_r_avg = -1e18;
    int best_r = 0;
    for (int i = 0; i < m; ++i) {
        double rmin = 1e18, rsum = 0.0;
        for (int j = 0; j < n; ++j) {
            if (M[i][j] < rmin) rmin = M[i][j];
            rsum += M[i][j];
        }
        if (rmin > max_row_min + 1e-6 || (std::abs(rmin - max_row_min) <= 1e-6 && rsum > best_r_avg)) {
            max_row_min = rmin;
            best_r_avg = rsum;
            best_r = i;
        }
    }
    double min_col_max = 1e18;
    double best_c_avg = 1e18;
    int best_c = 0;
    for (int j = 0; j < n; ++j) {
        double cmax = -1e18, csum = 0.0;
        for (int i = 0; i < m; ++i) {
            if (M[i][j] > cmax) cmax = M[i][j];
            csum += M[i][j];
        }
        if (cmax < min_col_max - 1e-6 || (std::abs(cmax - min_col_max) <= 1e-6 && csum < best_c_avg)) {
            min_col_max = cmax;
            best_c_avg = csum;
            best_c = j;
        }
    }
    if (min_col_max - max_row_min <= 1e-6) {
        res.value = 0.5 * (max_row_min + min_col_max);
        for (int i = 0; i < m; ++i) res.p[i] = (i == best_r ? 1.0 : 0.0);
        for (int j = 0; j < n; ++j) res.q[j] = (j == best_c ? 1.0 : 0.0);
        return res;
    }

    double reg_p[MAX_M] = {}, reg_q[MAX_N] = {};
    double sum_p[MAX_M] = {}, sum_q[MAX_N] = {};
    double cur_p[MAX_M], cur_q[MAX_N];
    const double inv_m = 1.0 / m, inv_n = 1.0 / n;
    for (int i = 0; i < m; ++i) cur_p[i] = inv_m;
    for (int j = 0; j < n; ++j) cur_q[j] = inv_n;

    double w_total = 0.0;
    for (int it = 1; it <= iters; ++it) {
        double row_u[MAX_M];
        double ev = 0.0;
        for (int i = 0; i < m; ++i) {
            double u = 0.0;
            for (int j = 0; j < n; ++j) u += M[i][j] * cur_q[j];
            row_u[i] = u;
            ev += cur_p[i] * u;
        }
        double sp = 0.0;
        for (int i = 0; i < m; ++i) {
            reg_p[i] += row_u[i] - ev;
            if (reg_p[i] < 0.0) reg_p[i] = 0.0;
            sp += reg_p[i];
        }
        if (sp > 1e-12) {
            double inv = 1.0 / sp;
            for (int i = 0; i < m; ++i) cur_p[i] = reg_p[i] * inv;
        } else {
            for (int i = 0; i < m; ++i) cur_p[i] = inv_m;
        }

        double col_u[MAX_N];
        double ev2 = 0.0;
        for (int j = 0; j < n; ++j) {
            double u = 0.0;
            for (int i = 0; i < m; ++i) u += M[i][j] * cur_p[i];
            col_u[j] = u;
            ev2 += cur_q[j] * u;
        }
        double sq = 0.0;
        for (int j = 0; j < n; ++j) {
            reg_q[j] += ev2 - col_u[j];
            if (reg_q[j] < 0.0) reg_q[j] = 0.0;
            sq += reg_q[j];
        }
        if (sq > 1e-12) {
            double inv = 1.0 / sq;
            for (int j = 0; j < n; ++j) cur_q[j] = reg_q[j] * inv;
        } else {
            for (int j = 0; j < n; ++j) cur_q[j] = inv_n;
        }

        double w = double(it);
        w_total += w;
        for (int i = 0; i < m; ++i) sum_p[i] += w * cur_p[i];
        for (int j = 0; j < n; ++j) sum_q[j] += w * cur_q[j];
    }

    double inv_w = 1.0 / w_total;
    for (int i = 0; i < m; ++i) res.p[i] = sum_p[i] * inv_w;
    for (int j = 0; j < n; ++j) res.q[j] = sum_q[j] * inv_w;

    double val = 0.0;
    for (int i = 0; i < m; ++i) {
        if (res.p[i] <= 0.0) continue;
        double u = 0.0;
        for (int j = 0; j < n; ++j) u += M[i][j] * res.q[j];
        val += res.p[i] * u;
    }
    res.value = val;
    return res;
}

// ============================================================================
// Smart Inner-Node Move Pruning & Coordinate Ascent
// ============================================================================
struct CmdScore {
    Cmd cmd;
    double val;
};

inline double eval_pair_1ply(const State& s, int me, const Orders& o_me, const Orders& o_opp) {
    State ns = s;
    step_as(ns, me, o_me, o_opp);
    return evaluate(ns, me);
}

// Checks whether firing in direction `d` from `pos` is NOT strictly dominated (adjacent map edge, own base, or unbreakable steel)
static bool fire_potentially_useful(const State& s, int id, int d) {
    const int seat = seat_of(id);
    const Tank& tk = s.tank[id];
    const bool can_st = (tk.level >= 2 && s.P.level2_steel);
    const int c1 = tk.pos + DIR_DELTA[d];
    const uint8_t g1 = s.grid[c1];
    if (g1 == OUTSIDE || g1 == BASE0 + seat) return false;
    if (g1 == STEEL && !can_st) return false;
    return true;
}

static bool has_nearby_interaction(const State& s, int id) {
    int pos = s.tank[id].pos;
    for (int i = 0; i < 6; ++i) {
        if (i != id && s.tank[i].alive && manhattan(pos, s.tank[i].pos) <= 3) return true;
    }
    for (int k = 0; k < s.n_bullets; ++k) {
        if (manhattan(pos, s.bullet[k].pos) <= 3) return true;
    }
    return false;
}

static Orders coord_pass(const State& s, int seat, Orders cur_ord, const Orders& opp_ord,
                         CmdScore top_cmds[3][N_CMDS], int top_cnt[3], bool record_tops, bool fast_prune = false, bool rev_order = false) {
    static const int fwd_t[3] = {0, 1, 2};
    static const int rev_t[3] = {1, 2, 0};
    const int* order = rev_order ? rev_t : fwd_t;
    for (int idx = 0; idx < 3; ++idx) {
        const int t = order[idx];
        const int id = tank_id(seat, t);
        if (!s.tank[id].alive) {
            cur_ord.cmd[t] = STAY;
            if (record_tops) { top_cmds[t][0] = {STAY, 0.0}; top_cnt[t] = 1; }
            continue;
        }
        Cmd list[N_CMDS];
        const int n = legal_commands(s, id, list);
        Cmd best_c = cur_ord.cmd[t];
        double best_v = -1e18;
        CmdScore local[N_CMDS];
        int ln = 0;

        bool nearby = fast_prune ? has_nearby_interaction(s, id) : true;
        int16_t seen_dest[25];
        int n_seen = 0;

        for (int k = 0; k < n; ++k) {
            Cmd c = list[k];
            if (fast_prune) {
                if (is_fire(c) && !fire_potentially_useful(s, id, c - 5)) continue;
                if (is_move2(c)) {
                    int d1 = (c - 9) >> 2, d2 = (c - 9) & 3;
                    int c1 = s.tank[id].pos + DIR_DELTA[d1];
                    if (d2 == (d1 ^ 1) && s.grid[c1] == EMPTY && !nearby) continue;
                    if (s.grid[c1] != EMPTY && s.grid[c1] != BRICK) continue;
                    if (!nearby && s.grid[c1] == EMPTY) {
                        int c2 = c1 + DIR_DELTA[d2];
                        if (s.grid[c2] != EMPTY) continue;
                        // Deduplicate identical 2-step destinations (e.g. UR == RU in quiet space!)
                        bool dup = false;
                        for (int j = 0; j < n_seen; ++j) if (seen_dest[j] == c2) { dup = true; break; }
                        if (dup) continue;
                        seen_dest[n_seen++] = int16_t(c2);
                    }
                }
            }
            if (check_stop()) break;
            Orders cand = cur_ord;
            cand.cmd[t] = c;
            State ns = s;
            step_as(ns, seat, cand, opp_ord);
            double v = evaluate(ns, seat);
            local[ln++] = {c, v};
            if (v > best_v) { best_v = v; best_c = c; }
        }
        cur_ord.cmd[t] = best_c;
        if (record_tops) {
            if (ln == 0) {
                top_cmds[t][0] = {cur_ord.cmd[t], 0.0};
                top_cnt[t] = 1;
            } else {
                std::sort(local, local + ln, [](const CmdScore& a, const CmdScore& b) { return a.val > b.val; });
                for (int k = 0; k < ln; ++k) top_cmds[t][k] = local[k];
                top_cnt[t] = ln;
            }
        }
    }
    return cur_ord;
}

// Coordinate-ascent best response against a MIXED opponent distribution (Double Oracle!)
static Orders coord_best_response_mixed(const State& s, int seat, Orders cur_ord,
                                        const Orders* opp_acts, const double* opp_w, int k_opp) {
    for (int t = 0; t < 3; ++t) {
        const int id = tank_id(seat, t);
        if (!s.tank[id].alive) { cur_ord.cmd[t] = STAY; continue; }
        Cmd list[N_CMDS];
        const int n = legal_commands(s, id, list);
        Cmd best_c = cur_ord.cmd[t];
        double best_v = -1e18;
        for (int k = 0; k < n; ++k) {
            if (check_stop()) break;
            Orders cand = cur_ord;
            cand.cmd[t] = list[k];
            double ev = 0.0;
            for (int j = 0; j < k_opp; ++j) {
                State ns = s;
                step_as(ns, seat, cand, opp_acts[j]);
                ev += opp_w[j] * evaluate(ns, seat);
            }
            if (ev > best_v) { best_v = ev; best_c = list[k]; }
        }
        cur_ord.cmd[t] = best_c;
    }
    return cur_ord;
}

inline void add_unique_order(Orders* arr, int& cnt, int cap, const Orders& o) {
    if (cnt >= cap) return;
    for (int i = 0; i < cnt; ++i)
        if (arr[i] == o) return;
    arr[cnt++] = o;
}

static void build_portfolio(const Orders* seeds, int n_seeds,
                            const CmdScore top_cmds[3][N_CMDS], const int top_cnt[3],
                            Orders* out, int& cnt, int cap) {
    cnt = 0;
    for (int i = 0; i < n_seeds; ++i) add_unique_order(out, cnt, cap, seeds[i]);

    int max_dev_seeds = std::min(n_seeds, 2);
    for (int si = 0; si < max_dev_seeds; ++si) {
        for (int t = 0; t < 3; ++t) {
            int lim = std::min(top_cnt[t], (t == FAST ? 5 : 4));
            for (int k = 0; k < lim; ++k) {
                Orders o = seeds[si];
                o.cmd[t] = top_cmds[t][k].cmd;
                add_unique_order(out, cnt, cap, o);
            }
        }
    }

    struct JointCand { Orders o; double score; };
    JointCand jc[128];
    int jn = 0;
    int l0 = std::min(top_cnt[0], 4);
    int l1 = std::min(top_cnt[1], 3);
    int l2 = std::min(top_cnt[2], 3);
    for (int a = 0; a < l0; ++a)
        for (int b = 0; b < l1; ++b)
            for (int c = 0; c < l2; ++c) {
                if (jn >= 128) break;
                Orders o;
                o.cmd[0] = top_cmds[0][a].cmd;
                o.cmd[1] = top_cmds[1][b].cmd;
                o.cmd[2] = top_cmds[2][c].cmd;
                jc[jn++] = {o, top_cmds[0][a].val + top_cmds[1][b].val + top_cmds[2][c].val};
            }
    std::sort(jc, jc + jn, [](const JointCand& x, const JointCand& y) { return x.score > y.score; });
    for (int i = 0; i < jn && cnt < cap; ++i) add_unique_order(out, cnt, cap, jc[i].o);
}

// ============================================================================
// Transposition-Cached Inner Simultaneous-Move Solvers (Depth 1, 2, 3)
// ============================================================================
static double solve_leaf_simultaneous(const State& s, int me, int mat_m = 4, int mat_n = 4) {
    if (s.done) return evaluate(s, me);

    const uint8_t need_d = (mat_m >= 4) ? 2 : 1;
    const uint64_t key = full_state_hash(s) ^ (uint64_t(me) * 0x517CC1B727220A95ULL);
    TTEntry& tt = g_tt[key & (TT_SIZE - 1)];
    if (tt.gen == g_tt_gen && tt.key == key && tt.depth >= need_d) {
        return double(tt.val);
    }

    const int opp = 1 - me;
    Orders h_me = heuristic_orders(s, me);
    Orders h_opp = heuristic_orders(s, opp);
    if (check_stop()) return evaluate(s, me);

    CmdScore top_me[3][N_CMDS], top_opp[3][N_CMDS];
    int cnt_me[3] = {1, 1, 1}, cnt_opp[3] = {1, 1, 1};

    // Lean Double-Oracle inner passes (fast -> reaches full 10x7 Depth-3 + 6x5 Rollout!)
    Orders b_me = coord_pass(s, me, h_me, h_opp, top_me, cnt_me, true, true);
    if (check_stop()) return eval_pair_1ply(s, me, b_me, h_opp);
    Orders b_opp = coord_pass(s, opp, h_opp, b_me, top_opp, cnt_opp, true, true);
    if (check_stop()) return eval_pair_1ply(s, me, b_me, b_opp);

    Orders seeds_me[2] = {b_me, h_me};
    Orders seeds_opp[2] = {b_opp, h_opp};
    Orders P_me[MAX_M], P_opp[MAX_N];
    int pm = 0, pn = 0;
    build_portfolio(seeds_me, 2, top_me, cnt_me, P_me, pm, mat_m);
    build_portfolio(seeds_opp, 2, top_opp, cnt_opp, P_opp, pn, mat_n);

    double M[MAX_M][MAX_N];
    for (int i = 0; i < pm; ++i) {
        for (int j = 0; j < pn; ++j) {
            if (check_stop()) return eval_pair_1ply(s, me, b_me, b_opp);
            M[i][j] = eval_pair_1ply(s, me, P_me[i], P_opp[j]);
        }
    }
    double val = solve_nash(M, pm, pn, 36).value;
    if (!g_time_up) {
        tt.key = key;
        tt.val = float(val);
        tt.gen = g_tt_gen;
        tt.depth = need_d;
    }
    return val;
}

static double solve_depth2_node(const State& s, int me) {
    if (s.done) return evaluate(s, me);

    const uint64_t key = full_state_hash(s) ^ (uint64_t(me) * 0x517CC1B727220A95ULL);
    TTEntry& tt = g_tt[key & (TT_SIZE - 1)];
    if (tt.gen == g_tt_gen && tt.key == key && tt.depth >= 3) {
        return double(tt.val);
    }

    const int opp = 1 - me;
    Orders h_me = heuristic_orders(s, me);
    Orders h_opp = heuristic_orders(s, opp);
    CmdScore top_me[3][N_CMDS], top_opp[3][N_CMDS];
    int cnt_me[3] = {1, 1, 1}, cnt_opp[3] = {1, 1, 1};

    Orders b_me = coord_pass(s, me, h_me, h_opp, top_me, cnt_me, true, true);
    if (check_stop()) return evaluate(s, me);
    Orders b_opp = coord_pass(s, opp, h_opp, b_me, top_opp, cnt_opp, true, true);
    if (check_stop()) return eval_pair_1ply(s, me, b_me, b_opp);

    CmdScore dummy2[3][N_CMDS];
    int dcnt2[3];
    Orders b_me2 = coord_pass(s, me, b_me, b_opp, dummy2, dcnt2, false, true, true);
    if (check_stop()) return eval_pair_1ply(s, me, b_me, b_opp);

    Orders seeds_me[3] = {b_me2, b_me, h_me};
    Orders seeds_opp[2] = {b_opp, h_opp};
    Orders P_me[MAX_M], P_opp[MAX_N];
    int pm = 0, pn = 0;
    build_portfolio(seeds_me, 3, top_me, cnt_me, P_me, pm, 4);
    build_portfolio(seeds_opp, 2, top_opp, cnt_opp, P_opp, pn, 4);

    double M[MAX_M][MAX_N];
    for (int i = 0; i < pm; ++i) {
        for (int j = 0; j < pn; ++j) {
            if (check_stop()) return eval_pair_1ply(s, me, b_me, b_opp);
            State ns = s;
            step_as(ns, me, P_me[i], P_opp[j]);
            M[i][j] = solve_leaf_simultaneous(ns, me, 3, 3);
            if (g_time_up) return eval_pair_1ply(s, me, b_me, b_opp);
        }
    }
    double val = solve_nash(M, pm, pn, 36).value;
    if (!g_time_up) {
        tt.key = key;
        tt.val = float(val);
        tt.gen = g_tt_gen;
        tt.depth = 3;
    }
    return val;
}

// True Depth-3 inner solver (2x2 branching -> depth2_node) for Depth-4 root search!
static double solve_depth3_node(const State& s, int me) {
    if (s.done) return evaluate(s, me);

    const uint64_t key = full_state_hash(s) ^ (uint64_t(me) * 0x517CC1B727220A95ULL);
    TTEntry& tt = g_tt[key & (TT_SIZE - 1)];
    if (tt.gen == g_tt_gen && tt.key == key && tt.depth >= 4) {
        return double(tt.val);
    }

    const int opp = 1 - me;
    Orders h_me = heuristic_orders(s, me);
    Orders h_opp = heuristic_orders(s, opp);
    CmdScore top_me[3][N_CMDS], top_opp[3][N_CMDS];
    int cnt_me[3] = {1, 1, 1}, cnt_opp[3] = {1, 1, 1};

    Orders b_me = coord_pass(s, me, h_me, h_opp, top_me, cnt_me, true, true);
    if (check_stop()) return evaluate(s, me);
    Orders b_opp = coord_pass(s, opp, h_opp, b_me, top_opp, cnt_opp, true, true);
    if (check_stop()) return eval_pair_1ply(s, me, b_me, b_opp);

    Orders seeds_me[2] = {b_me, h_me};
    Orders seeds_opp[2] = {b_opp, h_opp};
    Orders P_me[MAX_M], P_opp[MAX_N];
    int pm = 0, pn = 0;
    build_portfolio(seeds_me, 2, top_me, cnt_me, P_me, pm, 2);
    build_portfolio(seeds_opp, 2, top_opp, cnt_opp, P_opp, pn, 2);

    double M[MAX_M][MAX_N];
    for (int i = 0; i < pm; ++i) {
        for (int j = 0; j < pn; ++j) {
            if (check_stop()) return eval_pair_1ply(s, me, b_me, b_opp);
            State ns = s;
            step_as(ns, me, P_me[i], P_opp[j]);
            M[i][j] = solve_depth2_node(ns, me);
            if (g_time_up) return eval_pair_1ply(s, me, b_me, b_opp);
        }
    }
    double val = solve_nash(M, pm, pn, 32).value;
    if (!g_time_up) {
        tt.key = key;
        tt.val = float(val);
        tt.gen = g_tt_gen;
        tt.depth = 4;
    }
    return val;
}

// Fast 3-turn Double-Oracle tactical rollout (5-turn total lookahead horizon!)
static double tactical_rollout(State s, int me, int plies = 3) {
    const int opp = 1 - me;
    CmdScore dummy[3][N_CMDS];
    int dcnt[3];
    for (int p = 0; p < plies && !s.done; ++p) {
        if (check_stop()) break;
        Orders hm = heuristic_orders(s, me);
        Orders ho = heuristic_orders(s, opp);
        Orders bm = coord_pass(s, me, hm, ho, dummy, dcnt, false, true);
        if (check_stop()) break;
        Orders bo = coord_pass(s, opp, ho, bm, dummy, dcnt, false, true);
        step_as(s, me, bm, bo);
    }
    return evaluate(s, me);
}

// ============================================================================
// Root Search: IBR -> Double-Oracle D1 -> Concentric Anytime D2 -> D3 -> D4/Rollout
// ============================================================================
static uint64_t state_hash_fast(const State& s) {
    uint64_t h = s.wall_hash ^ (uint64_t(s.turn) * 0x9E3779B97F4A7C15ULL);
    for (int i = 0; i < 6; ++i) {
        h ^= uint64_t(s.tank[i].pos + 17 * s.tank[i].hp + 131 * s.tank[i].level) * (0xBF58476D1CE4E5B9ULL + i);
        h = (h << 13) | (h >> 51);
    }
    h ^= uint64_t(s.base_hp[0] * 31 + s.base_hp[1]) * 0x94D049BB133111EBULL;
    return h;
}

static Orders pick_from_nash(const State& s, const Orders* A, int m, const double M[MAX_M][MAX_N], int n, const NashResult& nr) {
    if (m <= 0) return Orders{};
    if (m == 1) return A[0];

    int best_i = 0;
    double best_p = -1.0;
    for (int i = 0; i < m; ++i) {
        if (nr.p[i] > best_p) { best_p = nr.p[i]; best_i = i; }
    }
    if (best_p >= 0.70) return A[best_i];

    double exp_v[MAX_M];
    double max_ev = -1e18;
    for (int i = 0; i < m; ++i) {
        double ev = 0.0;
        for (int j = 0; j < n; ++j) ev += M[i][j] * nr.q[j];
        exp_v[i] = ev;
        if (ev > max_ev) max_ev = ev;
    }

    double filt_p[MAX_M];
    double sum = 0.0;
    for (int i = 0; i < m; ++i) {
        if (nr.p[i] >= 0.14 && exp_v[i] >= max_ev - 6.0) {
            filt_p[i] = nr.p[i];
            sum += nr.p[i];
        } else {
            filt_p[i] = 0.0;
        }
    }
    if (sum <= 1e-9) return A[best_i];

    uint64_t h = mix64(state_hash_fast(s));
    double u = double(h & 0xFFFFFFULL) / double(0x1000000ULL) * sum;
    double acc = 0.0;
    for (int i = 0; i < m; ++i) {
        if (filt_p[i] <= 0.0) continue;
        acc += filt_p[i];
        if (u <= acc) return A[i];
    }
    return A[best_i];
}

static Orders sanitize_orders(const State& s, Orders o) {
    for (int t = 0; t < 3; ++t) {
        if (s.P.types[t].speed < 2 && is_move2(o.cmd[t])) o.cmd[t] = STAY;
        if (o.cmd[t] >= N_CMDS) o.cmd[t] = STAY;
    }
    return o;
}

static Orders search_root(const State& s, int me) {
    const int opp = 1 - me;

    // Step 1: Diverse Heuristic Seeds + Iterative Best Response
    Orders h_me = heuristic_orders(s, me, 0);
    Orders h_me_def = heuristic_orders(s, me, 1);
    Orders h_me_rush = heuristic_orders(s, me, 2);
    Orders h_opp = heuristic_orders(s, opp, 0);
    Orders h_opp_rush = heuristic_orders(s, opp, 2);

    CmdScore top_me[3][N_CMDS], top_opp[3][N_CMDS];
    int cnt_me[3] = {1, 1, 1}, cnt_opp[3] = {1, 1, 1};

    Orders m1 = coord_pass(s, me, h_me, h_opp, top_me, cnt_me, true, false);
    if (check_stop()) return sanitize_orders(s, m1);

    Orders o1 = coord_pass(s, opp, h_opp, m1, top_opp, cnt_opp, true, false);
    if (check_stop()) return sanitize_orders(s, m1);

    CmdScore top_me2[3][N_CMDS], top_opp2[3][N_CMDS];
    int cnt_me2[3] = {1, 1, 1}, cnt_opp2[3] = {1, 1, 1};
    Orders m2 = coord_pass(s, me, m1, o1, top_me2, cnt_me2, true, false, true);
    if (check_stop()) return sanitize_orders(s, m2);

    Orders o2 = coord_pass(s, opp, o1, m2, top_opp2, cnt_opp2, true, false, true);
    if (check_stop()) return sanitize_orders(s, m2);

    auto merge_tops = [](CmdScore a[3][N_CMDS], int na[3], const CmdScore b[3][N_CMDS], const int nb[3]) {
        for (int t = 0; t < 3; ++t) {
            for (int i = 0; i < na[t]; ++i) {
                for (int j = 0; j < nb[t]; ++j) {
                    if (a[t][i].cmd == b[t][j].cmd) {
                        a[t][i].val = 0.45 * a[t][i].val + 0.55 * b[t][j].val;
                        break;
                    }
                }
            }
            std::sort(a[t], a[t] + na[t], [](const CmdScore& x, const CmdScore& y) { return x.val > y.val; });
        }
    };
    merge_tops(top_me, cnt_me, top_me2, cnt_me2);
    merge_tops(top_opp, cnt_opp, top_opp2, cnt_opp2);

    Orders m3 = coord_pass(s, me, m2, o2, top_me2, cnt_me2, false, false);

    // Step 2: Build Root Joint Portfolios
    Orders seeds_me[6] = {m2, m3, m1, h_me, h_me_def, h_me_rush};
    Orders seeds_opp[4] = {o2, o1, h_opp, h_opp_rush};
    Orders A_me[MAX_M], A_opp[MAX_N];
    int M_cnt = 0, N_cnt = 0;
    build_portfolio(seeds_me, 6, top_me, cnt_me, A_me, M_cnt, 24);
    build_portfolio(seeds_opp, 4, top_opp, cnt_opp, A_opp, N_cnt, 20);

    // Step 3: Exact 1-Ply Payoff Matrix + True Double-Oracle Expansion!
    double M1[MAX_M][MAX_N];
    for (int i = 0; i < M_cnt; ++i) {
        for (int j = 0; j < N_cnt; ++j) {
            if (check_stop()) return sanitize_orders(s, m2);
            M1[i][j] = eval_pair_1ply(s, me, A_me[i], A_opp[j]);
        }
    }
    NashResult nr1 = solve_nash(M1, M_cnt, N_cnt, 160);
    Orders best_order = pick_from_nash(s, A_me, M_cnt, M1, N_cnt, nr1);
    if (check_stop()) return sanitize_orders(s, best_order);

    // Double-Oracle Pass: find best counter-move to nr1.q (for me) and nr1.p (for opp)!
    {
        struct Supp { int idx; double w; };
        Supp sp_me[MAX_M], sp_opp[MAX_N];
        int k_me = 0, k_opp = 0;
        for (int i = 0; i < M_cnt; ++i) if (nr1.p[i] > 0.04) sp_me[k_me++] = {i, nr1.p[i]};
        for (int j = 0; j < N_cnt; ++j) if (nr1.q[j] > 0.04) sp_opp[k_opp++] = {j, nr1.q[j]};
        std::sort(sp_me, sp_me + k_me, [](const Supp& a, const Supp& b) { return a.w > b.w; });
        std::sort(sp_opp, sp_opp + k_opp, [](const Supp& a, const Supp& b) { return a.w > b.w; });
        k_me = std::min(k_me, 3);
        k_opp = std::min(k_opp, 3);

        Orders top_o[3], top_m[3];
        double wo[3], wm[3];
        for (int j = 0; j < k_opp; ++j) { top_o[j] = A_opp[sp_opp[j].idx]; wo[j] = sp_opp[j].w; }
        for (int i = 0; i < k_me; ++i) { top_m[i] = A_me[sp_me[i].idx]; wm[i] = sp_me[i].w; }

        bool added = false;
        if (k_opp > 0 && M_cnt < MAX_M) {
            Orders br_me = coord_best_response_mixed(s, me, best_order, top_o, wo, k_opp);
            int prev = M_cnt;
            add_unique_order(A_me, M_cnt, MAX_M, br_me);
            if (M_cnt > prev && !g_time_up) {
                for (int j = 0; j < N_cnt; ++j) M1[prev][j] = eval_pair_1ply(s, me, A_me[prev], A_opp[j]);
                added = true;
            }
        }
        if (k_me > 0 && N_cnt < MAX_N && !g_time_up) {
            Orders br_opp = coord_best_response_mixed(s, opp, A_opp[sp_opp[0].idx], top_m, wm, k_me);
            int prev = N_cnt;
            add_unique_order(A_opp, N_cnt, MAX_N, br_opp);
            if (N_cnt > prev && !g_time_up) {
                for (int i = 0; i < M_cnt; ++i) M1[i][prev] = eval_pair_1ply(s, me, A_me[i], A_opp[prev]);
                added = true;
            }
        }
        if (added && !g_time_up) {
            nr1 = solve_nash(M1, M_cnt, N_cnt, 160);
            best_order = pick_from_nash(s, A_me, M_cnt, M1, N_cnt, nr1);
        }
    }
    if (check_stop()) return sanitize_orders(s, best_order);

    // Step 4: Concentric Expanding-Square Anytime Depth-2 Search (4x4 -> 7x6 -> 10x8 -> 13x10)!
    struct RankItem { int idx; double key; };
    RankItem r_me[MAX_M], r_opp[MAX_N];
    for (int i = 0; i < M_cnt; ++i) {
        double ev = 0.0, wmin = 1e18;
        for (int j = 0; j < N_cnt; ++j) {
            ev += M1[i][j] * nr1.q[j];
            if (M1[i][j] < wmin) wmin = M1[i][j];
        }
        r_me[i] = {i, nr1.p[i] * 450.0 + ev + 0.25 * wmin};
    }
    std::sort(r_me, r_me + M_cnt, [](const RankItem& a, const RankItem& b) { return a.key > b.key; });

    for (int j = 0; j < N_cnt; ++j) {
        double ev = 0.0, wmax = -1e18;
        for (int i = 0; i < M_cnt; ++i) {
            ev += M1[i][j] * nr1.p[i];
            if (M1[i][j] > wmax) wmax = M1[i][j];
        }
        r_opp[j] = {j, nr1.q[j] * 450.0 - ev - 0.25 * wmax};
    }
    std::sort(r_opp, r_opp + N_cnt, [](const RankItem& a, const RankItem& b) { return a.key > b.key; });

    const int K2_max_m = std::min(M_cnt, 14);
    const int K2_max_n = std::min(N_cnt, 11);
    Orders B_me[MAX_M], B_opp[MAX_N];
    for (int i = 0; i < K2_max_m; ++i) B_me[i] = A_me[r_me[i].idx];
    for (int j = 0; j < K2_max_n; ++j) B_opp[j] = A_opp[r_opp[j].idx];

    double M2[MAX_M][MAX_N];
    bool comp2[MAX_M][MAX_N] = {};
    NashResult nr2{};
    int d2_m = 0, d2_n = 0;

    static const int d2_shells[][2] = {{4, 4}, {7, 6}, {11, 9}, {14, 11}};
    for (int sh = 0; sh < 4; ++sh) {
        int sm = std::min(K2_max_m, d2_shells[sh][0]);
        int sn = std::min(K2_max_n, d2_shells[sh][1]);
        if (sm <= d2_m && sn <= d2_n) continue;
        bool ok = true;
        for (int i = 0; i < sm && ok; ++i) {
            for (int j = 0; j < sn; ++j) {
                if (comp2[i][j]) continue;
                if (check_stop()) { ok = false; break; }
                State ns = s;
                step_as(ns, me, B_me[i], B_opp[j]);
                M2[i][j] = solve_leaf_simultaneous(ns, me, 5, 5);
                if (g_time_up) { ok = false; break; }
                comp2[i][j] = true;
            }
        }
        if (!ok) break;
        d2_m = sm;
        d2_n = sn;
        nr2 = solve_nash(M2, d2_m, d2_n, 160);
        best_order = pick_from_nash(s, B_me, d2_m, M2, d2_n, nr2);
    }
    if (d2_m == 0 || check_stop()) return sanitize_orders(s, best_order);

    // Step 5: Concentric Expanding-Square Anytime Depth-3 Search (3x3 -> 4x4 -> 6x5 -> 8x6)!
    RankItem r3_me[MAX_M], r3_opp[MAX_N];
    for (int i = 0; i < d2_m; ++i) {
        double ev = 0.0, wmin = 1e18;
        for (int j = 0; j < d2_n; ++j) {
            ev += M2[i][j] * nr2.q[j];
            if (M2[i][j] < wmin) wmin = M2[i][j];
        }
        r3_me[i] = {i, nr2.p[i] * 500.0 + ev + 0.20 * wmin};
    }
    std::sort(r3_me, r3_me + d2_m, [](const RankItem& a, const RankItem& b) { return a.key > b.key; });

    for (int j = 0; j < d2_n; ++j) {
        double ev = 0.0, wmax = -1e18;
        for (int i = 0; i < d2_m; ++i) {
            ev += M2[i][j] * nr2.p[i];
            if (M2[i][j] > wmax) wmax = M2[i][j];
        }
        r3_opp[j] = {j, nr2.q[j] * 500.0 - ev - 0.20 * wmax};
    }
    std::sort(r3_opp, r3_opp + d2_n, [](const RankItem& a, const RankItem& b) { return a.key > b.key; });

    const int K3_max_m = std::min(d2_m, 10);
    const int K3_max_n = std::min(d2_n, 7);
    Orders C_me[MAX_M], C_opp[MAX_N];
    for (int i = 0; i < K3_max_m; ++i) C_me[i] = B_me[r3_me[i].idx];
    for (int j = 0; j < K3_max_n; ++j) C_opp[j] = B_opp[r3_opp[j].idx];

    double M3[MAX_M][MAX_N];
    bool comp3[MAX_M][MAX_N] = {};
    NashResult nr3{};
    int d3_m = 0, d3_n = 0;

    static const int d3_shells[][2] = {{3, 3}, {4, 4}, {6, 5}, {8, 6}, {10, 7}};
    for (int sh = 0; sh < 5; ++sh) {
        int sm = std::min(K3_max_m, d3_shells[sh][0]);
        int sn = std::min(K3_max_n, d3_shells[sh][1]);
        if (sm <= d3_m && sn <= d3_n) continue;
        bool ok = true;
        for (int i = 0; i < sm && ok; ++i) {
            for (int j = 0; j < sn; ++j) {
                if (comp3[i][j]) continue;
                if (check_stop()) { ok = false; break; }
                State ns = s;
                step_as(ns, me, C_me[i], C_opp[j]);
                M3[i][j] = solve_depth2_node(ns, me);
                if (g_time_up) { ok = false; break; }
                comp3[i][j] = true;
            }
        }
        if (!ok) break;
        d3_m = sm;
        d3_n = sn;
        nr3 = solve_nash(M3, d3_m, d3_n, 160);
        best_order = pick_from_nash(s, C_me, d3_m, M3, d3_n, nr3);
    }
    if (d3_m == 0 || check_stop()) return sanitize_orders(s, best_order);

    // Step 6: Full-width (up to 6x5) 4-Turn Double-Oracle Rollout Blend (re-ranked from nr3, NEVER shrinks below 5x5!)
    RankItem r4_me[MAX_M], r4_opp[MAX_N];
    for (int i = 0; i < d3_m; ++i) {
        double ev = 0.0;
        for (int j = 0; j < d3_n; ++j) ev += M3[i][j] * nr3.q[j];
        r4_me[i] = {i, nr3.p[i] * 600.0 + ev};
    }
    std::sort(r4_me, r4_me + d3_m, [](const RankItem& a, const RankItem& b) { return a.key > b.key; });

    for (int j = 0; j < d3_n; ++j) {
        double ev = 0.0;
        for (int i = 0; i < d3_m; ++i) ev += M3[i][j] * nr3.p[i];
        r4_opp[j] = {j, nr3.q[j] * 600.0 - ev};
    }
    std::sort(r4_opp, r4_opp + d3_n, [](const RankItem& a, const RankItem& b) { return a.key > b.key; });

    const int R_m = std::min(d3_m, 6);
    const int R_n = std::min(d3_n, 5);
    Orders D_me[MAX_M], D_opp[MAX_N];
    for (int i = 0; i < R_m; ++i) D_me[i] = C_me[r4_me[i].idx];
    for (int j = 0; j < R_n; ++j) D_opp[j] = C_opp[r4_opp[j].idx];

    double M4r[MAX_M][MAX_N];
    bool r4_ok = true;
    for (int i = 0; i < R_m && r4_ok; ++i) {
        for (int j = 0; j < R_n; ++j) {
            if (check_stop()) { r4_ok = false; break; }
            State ns = s;
            step_as(ns, me, D_me[i], D_opp[j]);
            double rv = tactical_rollout(ns, me, 3);
            if (g_time_up) { r4_ok = false; break; }
            M4r[i][j] = 0.72 * M3[r4_me[i].idx][r4_opp[j].idx] + 0.28 * rv;
        }
    }
    if (r4_ok) {
        NashResult nr4r = solve_nash(M4r, R_m, R_n, 160);
        best_order = pick_from_nash(s, D_me, R_m, M4r, R_n, nr4r);
    }

    return sanitize_orders(s, best_order);
}

}  // namespace bot

// ============================================================================
// Public Bot Interface
// ============================================================================
void init(const tank::State& s, int me) {
    bot::g_me = me;
    bot::g_max_cell = cell_of(s.P.size, s.P.size) + 1;
    if (bot::g_max_cell > CELLS) bot::g_max_cell = CELLS;

    for (int k = 0; k < bot::MAP_CACHE_SIZE; ++k) bot::g_map_cache[k].valid_mask = 0;
    for (int k = 0; k < bot::INT_CACHE_SIZE; ++k) bot::g_int_cache[k].valid = false;
    std::memset(bot::g_tt, 0, sizeof(bot::g_tt));
    bot::g_tt_gen = 1;

    std::memset(bot::g_own_ring, 0, sizeof(bot::g_own_ring));
    std::memset(bot::g_direct_ring, 0, sizeof(bot::g_direct_ring));

    for (int seat = 0; seat < 2; ++seat) {
        int bp = s.base_pos[seat];
        int bx = cell_x(bp), by = cell_y(bp);
        int fy = (seat == 0) ? (by - 1) : (by + 1);
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                int x = bx + dx, y = by + dy;
                if (x >= 0 && y >= 0 && x < s.P.size && y < s.P.size) {
                    bot::g_own_ring[seat][cell_of(x, y)] = true;
                }
            }
        }
        bot::g_direct_ring[seat][cell_of(bx - 1, by)] = true;
        bot::g_direct_ring[seat][cell_of(bx + 1, by)] = true;
        bot::g_direct_ring[seat][cell_of(bx, fy)] = true;
    }

    bot::g_steel_count_init = 0;
    bot::g_water_count_init = 0;
    for (int y = 0; y < s.P.size; ++y)
        for (int x = 0; x < s.P.size; ++x) {
            uint8_t g = s.grid[cell_of(x, y)];
            if (g == STEEL) bot::g_steel_count_init++;
            else if (g == WATER) bot::g_water_count_init++;
        }

    bot::g_last_hp_sum = s.base_hp[0] + s.base_hp[1];
    bot::g_last_opp_hp = s.base_hp[1 - me];
    bot::g_last_my_kills = 0;
    bot::g_last_kills_sum = 0;
    bot::g_quiet_turns = 0;
    for (int t = 0; t < 3; ++t) {
        bot::g_tank_last_pos[t] = -1;
        bot::g_tank_stuck[t] = 0;
        bot::g_tank_hist_len[t] = 0;
        bot::g_tank_no_prog[t] = 0;
        for (int h = 0; h < 8; ++h) bot::g_tank_hist[t][h] = -1;
    }

    bot::get_map_info(s);
}

tank::Orders decide(const tank::State& s, int me) {
    bot::g_me = me;
    bot::g_turn_steps = 0;
    bot::g_time_up = false;

    if (++bot::g_tt_gen == 0) {
        std::memset(bot::g_tt, 0, sizeof(bot::g_tt));
        bot::g_tt_gen = 1;
    }

    if (s.turn == 0) {
        bot::g_step_limit = (FIXED_STEP_BUDGET > 0) ? (FIXED_STEP_BUDGET * 2) : 0;
        bot::g_stop_margin_ms = 200.0;
        bot::g_turn_max_use_ms = 240.0;
    } else {
        bot::g_step_limit = FIXED_STEP_BUDGET;
        bot::g_stop_margin_ms = 5.5;
        bot::g_turn_max_use_ms = 43.5;
    }

    const int opp = 1 - me;
    int hp_sum = s.base_hp[0] + s.base_hp[1];
    int kills_sum = s.kills[0] + s.kills[1];
    bool progress_me = (s.base_hp[opp] < bot::g_last_opp_hp) || (s.kills[me] > bot::g_last_my_kills);
    if (hp_sum < bot::g_last_hp_sum || kills_sum > bot::g_last_kills_sum) {
        bot::g_quiet_turns = 0;
    } else {
        bot::g_quiet_turns++;
    }
    for (int t = 0; t < 3; ++t) {
        int id = tank_id(me, t);
        if (!s.tank[id].alive) {
            bot::g_tank_last_pos[t] = -1;
            bot::g_tank_stuck[t] = 0;
            bot::g_tank_hist_len[t] = 0;
            bot::g_tank_no_prog[t] = 0;
        } else {
            if (!progress_me && s.tank[id].pos == bot::g_tank_last_pos[t]) {
                bot::g_tank_stuck[t]++;
            } else {
                bot::g_tank_stuck[t] = 0;
            }
            if (progress_me) {
                bot::g_tank_no_prog[t] = 0;
                bot::g_tank_hist_len[t] = 0;
            } else {
                bot::g_tank_no_prog[t]++;
                int n = bot::g_tank_hist_len[t];
                if (n < 8) {
                    bot::g_tank_hist[t][n] = s.tank[id].pos;
                    bot::g_tank_hist_len[t] = n + 1;
                } else {
                    for (int h = 0; h < 7; ++h) bot::g_tank_hist[t][h] = bot::g_tank_hist[t][h + 1];
                    bot::g_tank_hist[t][7] = s.tank[id].pos;
                }
            }
            bot::g_tank_last_pos[t] = s.tank[id].pos;
        }
    }
    bot::g_last_hp_sum = hp_sum;
    bot::g_last_opp_hp = s.base_hp[opp];
    bot::g_last_my_kills = s.kills[me];
    bot::g_last_kills_sum = kills_sum;

    return bot::search_root(s, me);
}
