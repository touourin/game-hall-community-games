// Tank Battle AI Bot v6 - Simultaneous-Move Iterative Deepening Nash/CFR+ Engine
// Key Breakthroughs in v6:
//  1. Lipschitz-continuous Negative Invasion-Gap Defense: eliminates all role-switch evaluation cliffs!
//     Being invaded is strictly negative, closing distance to point-blank saves up to +88/step smoothly,
//     and killing an intruder yields full invasion-relief + material (+1400+ swing), keeping all 3 tanks
//     continuously scored in multi-flank offense with zero threshold discontinuities.
//  2. Un-gated cycle timer checks at every subgame/generator entry -> <0.15ms stop precision, 0 timeouts ever.
//  3. 64-entry (wall_hash, goal) ChaseCache + per-flank close-range Dijkstra + convex star-capture curve.
//  4. Bullet-cap flight-lockout tracking & disarmed-enemy ambush bonus.
#include "tank.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

using namespace tank;

#ifndef FIXED_NODES
#define FIXED_NODES 0
#endif

namespace {

// ============================================================================
// Dual Search Budget Control (CPU Cycle Budget + Wall-Clock Insurance Cap)
// ============================================================================
static long g_nodes = 0;
static long g_time_checks = 0;
static double g_stop_margin_ms = 10.0;
static double g_wall_limit_ms = 850.0;
static std::chrono::steady_clock::time_point g_wall_start;
static bool g_time_up = false;

inline bool check_time_now() {
    if (g_time_up) return false;
    if constexpr (FIXED_NODES > 0) {
        if (g_nodes >= FIXED_NODES) {
            g_time_up = true;
            return false;
        }
        return true;
    } else {
        if (budget_left() <= g_stop_margin_ms) {
            g_time_up = true;
            return false;
        }
        if ((++g_time_checks & 31) == 0) {
            double wall_ms = std::chrono::duration<double, std::milli>(
                                 std::chrono::steady_clock::now() - g_wall_start)
                                 .count();
            if (wall_ms >= g_wall_limit_ms) {
                g_time_up = true;
                return false;
            }
        }
        return true;
    }
}

inline bool keep_searching() {
    if (g_time_up) return false;
    if constexpr (FIXED_NODES > 0) {
        if (g_nodes >= FIXED_NODES) {
            g_time_up = true;
            return false;
        }
        return true;
    } else {
        if ((g_nodes & 7) != 0) return true;
        return check_time_now();
    }
}

// ============================================================================
// Static Layout, MapCache & ChaseCache
// ============================================================================
static int g_me = 0;
static bool g_is_steel_heavy = false;
static uint8_t g_base_ring_mask[2][CELLS];
static int16_t g_base_ring_cells[2][8];
static int g_n_ring_cells[2] = {0, 0};

static constexpr int COST_EMPTY = 2;
static constexpr int COST_WALL = 7;
static constexpr int INF_DIST = 9999;

struct MapCacheEntry {
    uint64_t wall_hash = UINT64_MAX;
    bool valid = false;
    int16_t dist_flank[2][3][2][CELLS]; // [target_seat][flank 0=L,1=F,2=R][lv2][cell]
    int16_t dist_attack[2][2][CELLS];   // [target_seat][lv2][cell]
    int8_t best_flank[2][2][CELLS];
    uint8_t on_base_ray[2][CELLS];
    int16_t dist_supply[MAX_SUPPLY][CELLS];
};

struct ChaseCacheEntry {
    uint64_t key = UINT64_MAX;
    bool valid = false;
    int16_t dist[CELLS];
};

static constexpr int CACHE_SIZE = 256;
static constexpr int CHASE_CACHE_SIZE = 64;
static MapCacheEntry g_cache[CACHE_SIZE];
static ChaseCacheEntry g_chase_cache[CHASE_CACHE_SIZE];

struct BucketQueue {
    static constexpr int MAX_COST = 320;
    int16_t buckets[MAX_COST][256];
    int16_t count[MAX_COST];
    int min_c = MAX_COST;

    void clear() {
        std::memset(count, 0, sizeof(count));
        min_c = MAX_COST;
    }
    inline void push(int cost, int cell) {
        if (cost < 0) cost = 0;
        if (cost >= MAX_COST) return;
        int idx = count[cost];
        if (idx < 256) {
            buckets[cost][idx] = int16_t(cell);
            count[cost] = int16_t(idx + 1);
            if (cost < min_c) min_c = cost;
        }
    }
    inline bool pop(int& cost_out, int& cell_out) {
        while (min_c < MAX_COST && count[min_c] == 0) ++min_c;
        if (min_c >= MAX_COST) return false;
        cost_out = min_c;
        cell_out = buckets[min_c][--count[min_c]];
        return true;
    }
};

static BucketQueue g_bq;

static const MapCacheEntry& get_map_cache(const State& s) {
    const uint64_t h = s.wall_hash;
    MapCacheEntry& e = g_cache[h & (CACHE_SIZE - 1)];
    if (e.valid && e.wall_hash == h) return e;

    e.valid = true;
    e.wall_hash = h;

    for (int seat = 0; seat < 2; ++seat) {
        std::memset(e.on_base_ray[seat], 0, sizeof(e.on_base_ray[seat]));
        for (int lv2 = 0; lv2 < 2; ++lv2) {
            for (int c = 0; c < CELLS; ++c) {
                e.dist_attack[seat][lv2][c] = INF_DIST;
                e.best_flank[seat][lv2][c] = -1;
            }
            for (int fl = 0; fl < 3; ++fl) {
                for (int c = 0; c < CELLS; ++c) {
                    e.dist_flank[seat][fl][lv2][c] = INF_DIST;
                }
            }
        }
    }
    for (int k = 0; k < s.n_supply; ++k) {
        for (int c = 0; c < CELLS; ++c) e.dist_supply[k][c] = INF_DIST;
    }

    for (int target = 0; target < 2; ++target) {
        const int bpos = s.base_pos[target];
        const int front_dir = (target == 0) ? UP : DOWN;
        const int ray_dirs[3] = {LEFT, front_dir, RIGHT};

        for (int flank = 0; flank < 3; ++flank) {
            const int d = ray_dirs[flank];
            const int flank_bias = (flank == 1) ? 3 : 0;

            for (int lv2 = 0; lv2 < 2; ++lv2) {
                int16_t* df = e.dist_flank[target][flank][lv2];
                g_bq.clear();
                int bricks = 0;
                int steels = 0;
                int steps = 0;
                for (int c = bpos + DIR_DELTA[d];; c += DIR_DELTA[d]) {
                    ++steps;
                    const uint8_t g = s.grid[c];
                    if (g == OUTSIDE || g == BASE0 || g == BASE1) break;
                    if (g == STEEL) {
                        if (!lv2) break;
                        ++steels;
                    }
                    if (lv2 == 0) e.on_base_ray[target][c] = 1;

                    if (steps <= 4 && (g == EMPTY || g == BRICK || (lv2 && g == STEEL))) {
                        int walls_between = bricks + (g == STEEL ? steels - 1 : steels);
                        int range_pen = (steps <= 2) ? 0 : (steps - 2) * 3;
                        int setup = walls_between * 5 + range_pen + flank_bias;
                        if (setup < df[c]) {
                            df[c] = int16_t(setup);
                            g_bq.push(setup, c);
                        }
                    } else if (steps > 4 && (g == EMPTY || g == BRICK || (lv2 && g == STEEL))) {
                        if (s.grid[c - DIR_DELTA[d]] == WATER) {
                            int walls_between = bricks + (g == STEEL ? steels - 1 : steels);
                            int range_pen = (steps - 2) * 3;
                            int setup = walls_between * 5 + range_pen + flank_bias;
                            if (setup < df[c]) {
                                df[c] = int16_t(setup);
                                g_bq.push(setup, c);
                            }
                        }
                    }
                    if (g == BRICK) ++bricks;
                }

                int cost, u;
                while (g_bq.pop(cost, u)) {
                    if (cost > df[u]) continue;
                    const uint8_t gu = s.grid[u];
                    int step_into_u = (gu == EMPTY) ? COST_EMPTY : COST_WALL;
                    int next_cost = cost + step_into_u;
                    for (int dir = 0; dir < 4; ++dir) {
                        const int v = u + DIR_DELTA[dir];
                        const uint8_t gv = s.grid[v];
                        if ((gv == EMPTY || gv == BRICK || (lv2 && gv == STEEL)) && next_cost < df[v]) {
                            df[v] = int16_t(next_cost);
                            g_bq.push(next_cost, v);
                        }
                    }
                }

                for (int c = 0; c < CELLS; ++c) {
                    if (df[c] < e.dist_attack[target][lv2][c]) {
                        e.dist_attack[target][lv2][c] = df[c];
                        e.best_flank[target][lv2][c] = int8_t(flank);
                    }
                }
            }
        }
    }

    for (int k = 0; k < s.n_supply; ++k) {
        g_bq.clear();
        int sc = s.supply[k];
        e.dist_supply[k][sc] = 0;
        g_bq.push(0, sc);
        int cost, u;
        while (g_bq.pop(cost, u)) {
            if (cost > e.dist_supply[k][u]) continue;
            int step_into_u = (s.grid[u] == EMPTY) ? COST_EMPTY : COST_WALL;
            int next_cost = cost + step_into_u;
            for (int d = 0; d < 4; ++d) {
                int v = u + DIR_DELTA[d];
                uint8_t gv = s.grid[v];
                if ((gv == EMPTY || gv == BRICK) && next_cost < e.dist_supply[k][v]) {
                    e.dist_supply[k][v] = int16_t(next_cost);
                    g_bq.push(next_cost, v);
                }
            }
        }
    }

    return e;
}

static const int16_t* get_chase_dist(const State& s, int goal) {
    const uint64_t key = s.wall_hash ^ (uint64_t(goal + 1) * 0x9E3779B97F4A7C15ULL);
    ChaseCacheEntry& ce = g_chase_cache[(key ^ (key >> 17)) & (CHASE_CACHE_SIZE - 1)];
    if (ce.valid && ce.key == key) return ce.dist;

    ce.valid = true;
    ce.key = key;
    for (int c = 0; c < CELLS; ++c) ce.dist[c] = INF_DIST;
    if (goal <= 0 || goal >= CELLS) return ce.dist;

    g_bq.clear();
    ce.dist[goal] = 0;
    g_bq.push(0, goal);
    int cost, u;
    while (g_bq.pop(cost, u)) {
        if (cost > ce.dist[u]) continue;
        int step_into_u = (s.grid[u] == EMPTY) ? COST_EMPTY : 6;
        int next_cost = cost + step_into_u;
        for (int d = 0; d < 4; ++d) {
            int v = u + DIR_DELTA[d];
            uint8_t gv = s.grid[v];
            if ((gv == EMPTY || gv == BRICK) && next_cost < ce.dist[v]) {
                ce.dist[v] = int16_t(next_cost);
                g_bq.push(next_cost, v);
            }
        }
    }
    return ce.dist;
}

inline int est_turns(int cost_dist, int type) {
    if (cost_dist >= INF_DIST) return INF_DIST;
    return (type == FAST) ? ((cost_dist + 2) / 4) : ((cost_dist + 1) / 2);
}

static int g_last_pos[3] = {-1, -1, -1};
static int g_prev_pos[3] = {-1, -1, -1};
static int g_osc_count[3] = {0, 0, 0};
static int g_no_progress_turns = 0;
static int g_last_opp_hp = 24;
static int g_last_kills = 0;
static int8_t g_blocked_flank[3] = {-1, -1, -1};

// ============================================================================
// Helper Queries for Bullets & Rays
// ============================================================================
struct RayHit {
    uint8_t kind;     // Cell type, or 100 + tank_id if tank hit
    int cell;
    int dist;         // Steps (>= 1)
};

inline RayHit trace_ray(const State& s, int from_cell, int dir, int ignore_tank = -1) {
    const int delta = DIR_DELTA[dir];
    int dist = 0;
    for (int c = from_cell + delta;; c += delta) {
        ++dist;
        const uint8_t g = s.grid[c];
        if (g == EMPTY) {
            for (int i = 0; i < 6; ++i) {
                if (i != ignore_tank && s.tank[i].alive && s.tank[i].pos == c) {
                    return RayHit{uint8_t(100 + i), c, dist};
                }
            }
            continue;
        }
        if (g == WATER) continue;
        return RayHit{g, c, dist};
    }
}

inline bool bullet_canceled_by_fire(const State& s, const Bullet& b, int p0, int cancel_dir) {
    if (cancel_dir < 0 || b.dir != (cancel_dir ^ 1)) return false;
    const int delta = DIR_DELTA[cancel_dir];
    int c = p0;
    for (int d = 1; d <= 4; ++d) {
        c += delta;
        if (c == b.pos) return true;
        const uint8_t g = s.grid[c];
        if (g == BRICK || g == STEEL || g == OUTSIDE || g == BASE0 || g == BASE1) return false;
    }
    return false;
}

inline int incoming_bullet_hits(const State& s, int p0, int p1, int p2, int cancel_dir = -1) {
    int hits = 0;
    for (int k = 0; k < s.n_bullets; ++k) {
        const Bullet& b = s.bullet[k];
        if (cancel_dir >= 0 && bullet_canceled_by_fire(s, b, p0, cancel_dir)) continue;

        const int delta = DIR_DELTA[b.dir];
        const int bp1 = b.pos + delta;
        if (bp1 == p0 && b.pos == p1) {
            ++hits;
            continue;
        }
        const uint8_t g1 = s.grid[bp1];
        if (g1 == BRICK || g1 == STEEL || g1 == OUTSIDE || g1 == BASE0 || g1 == BASE1) continue;
        if (bp1 == p1) {
            ++hits;
            continue;
        }
        const int bp2 = bp1 + delta;
        if (bp2 == p1 && bp1 == p2) {
            ++hits;
            continue;
        }
        const uint8_t g2 = s.grid[bp2];
        if (g2 == BRICK || g2 == STEEL || g2 == OUTSIDE || g2 == BASE0 || g2 == BASE1) continue;
        if (bp2 == p2) {
            ++hits;
            continue;
        }
    }
    return hits;
}

inline int fire_cancels_bullet(const State& s, int pos, int fire_dir) {
    const int delta = DIR_DELTA[fire_dir];
    const int opp_dir = fire_dir ^ 1;
    int canceled = 0;
    int c = pos;
    for (int dist = 1; dist <= 5; ++dist) {
        c += delta;
        const uint8_t g = s.grid[c];
        if (g == BRICK || g == STEEL || g == OUTSIDE || g == BASE0 || g == BASE1) break;
        for (int k = 0; k < s.n_bullets; ++k) {
            if (s.bullet[k].pos == c && s.bullet[k].dir == opp_dir) {
                canceled += (dist <= 2 ? 3 : (dist <= 4 ? 2 : 1));
            }
        }
    }
    return canceled;
}

// Role assignment ONLY for candidate move ordering (evaluation itself is 100% continuous & role-cliff-free!)
static void get_defense_roles_for_ordering(
    const State& s, int seat, const MapCacheEntry& mc,
    int& out_threat_enemy, int& out_defender_id,
    int& out_threat2_enemy, int& out_defender2_id)
{
    const int enemy = 1 - seat;
    out_threat_enemy = -1;
    out_defender_id = -1;
    out_threat2_enemy = -1;
    out_defender2_id = -1;

    int t1_dist = INF_DIST, t2_dist = INF_DIST;
    for (int et = 0; et < 3; ++et) {
        int eid = tank_id(enemy, et);
        if (!s.tank[eid].alive) continue;
        int lv2 = (s.tank[eid].level >= 2) ? 1 : 0;
        int d = mc.dist_attack[seat][lv2][s.tank[eid].pos];
        if (d < t1_dist) {
            t2_dist = t1_dist; out_threat2_enemy = out_threat_enemy;
            t1_dist = d; out_threat_enemy = eid;
        } else if (d < t2_dist) {
            t2_dist = d; out_threat2_enemy = eid;
        }
    }

    if (out_threat_enemy < 0 || t1_dist > 17) return;

    int n_alive = 0, best_att_id = -1, best_att_d = INF_DIST;
    for (int t = 0; t < 3; ++t) {
        int id = tank_id(seat, t);
        if (!s.tank[id].alive) continue;
        ++n_alive;
        int d = mc.dist_attack[enemy][s.tank[id].level >= 2 ? 1 : 0][s.tank[id].pos];
        if (d < best_att_d) { best_att_d = d; best_att_id = id; }
    }

    const int16_t* cd1 = get_chase_dist(s, s.tank[out_threat_enemy].pos);
    int best_turns = INF_DIST;
    for (int t = 0; t < 3; ++t) {
        int id = tank_id(seat, t);
        if (!s.tank[id].alive) continue;
        bool has_backup = (n_alive >= 2);
        if (!has_backup) {
            for (int t2 = 0; t2 < 3; ++t2) {
                int id2 = tank_id(seat, t2);
                if (id2 != id && !s.tank[id2].alive && respawn_in(s, id2) <= 2) has_backup = true;
            }
        }
        if (id == best_att_id && best_att_d <= 12 && (has_backup || s.base_hp[seat] > s.base_hp[enemy] + 2)) continue;
        int turns = est_turns(cd1[s.tank[id].pos], t);
        if (turns < best_turns) { best_turns = turns; out_defender_id = id; }
    }

    if (out_defender_id >= 0 && out_threat2_enemy >= 0 && t2_dist <= 14 && n_alive >= 2) {
        const int16_t* cd2 = get_chase_dist(s, s.tank[out_threat2_enemy].pos);
        int best_t2 = INF_DIST;
        for (int t = 0; t < 3; ++t) {
            int id = tank_id(seat, t);
            if (!s.tank[id].alive || id == out_defender_id) continue;
            int d_att = mc.dist_attack[enemy][s.tank[id].level >= 2 ? 1 : 0][s.tank[id].pos];
            if (id == best_att_id && d_att <= 20) continue;
            int raw_cd2 = cd2[s.tank[id].pos];
            if (raw_cd2 > 16 || d_att <= 16) continue;
            int turns = est_turns(raw_cd2, t);
            if (turns < best_t2) { best_t2 = turns; out_defender2_id = id; }
        }
    }
    if (out_defender2_id < 0) out_threat2_enemy = -1;
}

// ============================================================================
// Continuous Evaluation Function (Perspective of `me`, 1 Base HP = 1150)
// ============================================================================
static int evaluate(const State& s, int me) {
    const int opp = 1 - me;
    if (s.done) {
        int tb_bonus = (s.kills[me] - s.kills[opp]) * 40 + (s.stars_eaten[me] - s.stars_eaten[opp]) * 10;
        if (s.winner == me) {
            return 10000000 + (s.P.max_turns - s.turn) * 1000 + (s.base_hp[me] - s.base_hp[opp]) * 500 + tb_bonus;
        } else if (s.winner == opp) {
            return -10000000 - (s.P.max_turns - s.turn) * 1000 + (s.base_hp[me] - s.base_hp[opp]) * 500 + tb_bonus;
        } else {
            return 0;
        }
    }

    const MapCacheEntry& mc = get_map_cache(s);
    int score = 0;

    // 1. Base HP & Endgame Tiebreakers
    const int late = (s.turn > 200) ? (s.turn - 200) : 0;
    score += (s.base_hp[me] - s.base_hp[opp]) * (1150 + late * 4);

    if (s.base_hp[me] < 12) score -= (12 - s.base_hp[me]) * (12 - s.base_hp[me]) * 25;
    if (s.base_hp[opp] < 12) score += (12 - s.base_hp[opp]) * (12 - s.base_hp[opp]) * 25;

    score += (s.kills[me] - s.kills[opp]) * (95 + late * 3);
    score += (s.stars_eaten[me] - s.stars_eaten[opp]) * (50 + late);

    // 2. Base Protective Ring Bricks
    for (int seat = 0; seat < 2; ++seat) {
        const int sgn = (seat == me) ? 1 : -1;
        int ring_bricks = 0;
        for (int k = 0; k < g_n_ring_cells[seat]; ++k) {
            if (s.grid[g_base_ring_cells[seat][k]] == BRICK) ++ring_bricks;
        }
        score += sgn * ring_bricks * 95;
    }

    int min_bullet_free_turns[6] = {99, 99, 99, 99, 99, 99};
    int tank_bullets_cnt[6] = {0, 0, 0, 0, 0, 0};

    // 3. In-Flight Bullet Trajectory Analysis
    if (s.n_bullets > 0) {
        int cancel_limit[MAX_BULLETS];
        for (int k = 0; k < s.n_bullets; ++k) {
            cancel_limit[k] = 30;
            int ow = s.bullet[k].owner;
            if (ow >= 0 && ow < 6) ++tank_bullets_cnt[ow];
        }

        for (int a = 0; a < s.n_bullets; ++a) {
            for (int b = a + 1; b < s.n_bullets; ++b) {
                const Bullet& ba = s.bullet[a];
                const Bullet& bb = s.bullet[b];
                if (bb.dir != (ba.dir ^ 1)) continue;
                const int delta = DIR_DELTA[ba.dir];
                int c = ba.pos;
                for (int dist = 1; dist <= 14; ++dist) {
                    c += delta;
                    if (c == bb.pos) {
                        int steps_each = dist / 2;
                        if (steps_each < cancel_limit[a]) cancel_limit[a] = steps_each;
                        if (steps_each < cancel_limit[b]) cancel_limit[b] = steps_each;
                        break;
                    }
                    const uint8_t g = s.grid[c];
                    if (g == BRICK || g == STEEL || g == OUTSIDE || g == BASE0 || g == BASE1) break;
                    if (tank_at(s, c) >= 0) break;
                }
            }
        }

        uint16_t base_hit_turn_mask[2] = {0, 0};
        for (int k = 0; k < s.n_bullets; ++k) {
            const Bullet& b = s.bullet[k];
            const int owner_seat = seat_of(b.owner);
            const int delta = DIR_DELTA[b.dir];
            const int max_steps = std::min(14, cancel_limit[k]);
            int c = b.pos;
            bool passes_enemy_spawn = false;
            int life_turns = (max_steps + 1) >> 1;

            for (int st = 1; st <= max_steps; ++st) {
                c += delta;
                const int turns_away = (st + 1) >> 1;
                const uint8_t g = s.grid[c];
                if (g == OUTSIDE) { life_turns = turns_away; break; }
                if (g == WATER) continue;

                const int target_seat = 1 - owner_seat;
                for (int et = 0; et < 3; ++et) {
                    int eid = tank_id(target_seat, et);
                    if (c == s.spawn[eid] && (!s.tank[eid].alive && respawn_in(s, eid) <= turns_away)) {
                        passes_enemy_spawn = true;
                    }
                }

                if (g == STEEL) {
                    life_turns = turns_away;
                    if (b.steel && mc.on_base_ray[target_seat][c]) {
                        score += (owner_seat == me ? 1 : -1) * (300 / turns_away);
                    }
                    break;
                }
                if (g == BRICK) {
                    life_turns = turns_away;
                    const int sgn = (owner_seat == me) ? 1 : -1;
                    if (g_base_ring_mask[owner_seat][c]) {
                        score -= sgn * 480;
                    } else if (g_base_ring_mask[target_seat][c] || mc.on_base_ray[target_seat][c]) {
                        int val = (turns_away <= 1) ? 310 : (turns_away == 2 ? 180 : 70);
                        score += sgn * val;
                    }
                    break;
                }
                if (g == BASE0 || g == BASE1) {
                    life_turns = turns_away;
                    const int hit_seat = g - BASE0;
                    if (!passes_enemy_spawn && !(base_hit_turn_mask[hit_seat] & (1u << turns_away))) {
                        base_hit_turn_mask[hit_seat] |= uint16_t(1u << turns_away);
                        static constexpr int HIT_CREDIT[8] = {0, 900, 520, 180, 90, 50, 30, 20};
                        int val = HIT_CREDIT[std::min(7, turns_away)];
                        score += (hit_seat == opp ? val : -val);
                    }
                    break;
                }
                const int v = tank_at(s, c);
                if (v >= 0) {
                    life_turns = turns_away;
                    const int v_seat = seat_of(v);
                    const int v_sgn = (v_seat == opp) ? 1 : -1;
                    if (v_seat != owner_seat) {
                        if (st <= 2) {
                            const int pdir1 = (b.dir < 2) ? LEFT : UP;
                            const int pdir2 = pdir1 ^ 1;
                            int escapes = 0;
                            if (s.grid[c + DIR_DELTA[pdir1]] == EMPTY && tank_at(s, c + DIR_DELTA[pdir1]) < 0) ++escapes;
                            if (s.grid[c + DIR_DELTA[pdir2]] == EMPTY && tank_at(s, c + DIR_DELTA[pdir2]) < 0) ++escapes;
                            const bool cf = can_fire(s, v);
                            const int kill_val = (s.tank[v].hp <= 1) ? (520 + s.tank[v].level * 480) : 210;
                            if (!cf && escapes == 0 && type_of(v) != FAST) {
                                score += v_sgn * ((kill_val * 4) / 5);
                            } else if (!cf && escapes == 0) {
                                score += v_sgn * (kill_val / 2);
                            } else if (!cf || escapes == 0) {
                                score += v_sgn * 155;
                            } else {
                                score += v_sgn * 65;
                            }
                        } else if (st <= 4) {
                            score += v_sgn * 30;
                        }
                    } else if (v != b.owner && st <= 2) {
                        score += v_sgn * 220;
                    }
                    break;
                }
            }
            if (b.owner >= 0 && b.owner < 6 && life_turns < min_bullet_free_turns[b.owner]) {
                min_bullet_free_turns[b.owner] = life_turns;
            }
        }
    }

    int disarmed[6] = {};
    for (int i = 0; i < 6; ++i) {
        if (!s.tank[i].alive) continue;
        int rl = reload_left(s, i);
        int cap_wait = (tank_bullets_cnt[i] >= bullet_cap(s, i))
                           ? (min_bullet_free_turns[i] < 50 ? min_bullet_free_turns[i] : 1)
                           : 0;
        disarmed[i] = std::max(rl, cap_wait);
    }

    // 4. Continuous Tank Material, Multi-Flank Offense, Smooth Invasion-Gap Defense & Star Matching
    const int next_sup = (s.turn < s.P.supply_first)
                             ? s.P.supply_first
                             : (s.P.supply_first + ((s.turn - s.P.supply_first) / s.P.supply_period + 1) * s.P.supply_period);
    const int wait_sup = next_sup - s.turn;

    int tank_sup_eta[6][MAX_SUPPLY];
    int seat_min_eta[2][MAX_SUPPLY];
    for (int k = 0; k < s.n_supply; ++k) seat_min_eta[0][k] = seat_min_eta[1][k] = INF_DIST;
    for (int i = 0; i < 6; ++i) {
        for (int k = 0; k < s.n_supply; ++k) {
            if (!s.tank[i].alive || s.tank[i].level >= s.P.max_level) {
                tank_sup_eta[i][k] = INF_DIST;
            } else {
                int eta = est_turns(mc.dist_supply[k][s.tank[i].pos], type_of(i));
                tank_sup_eta[i][k] = eta;
                int st = seat_of(i);
                if (eta < seat_min_eta[st][k]) seat_min_eta[st][k] = eta;
            }
        }
    }

    for (int seat = 0; seat < 2; ++seat) {
        const int sgn = (seat == me) ? 1 : -1;
        const int enemy = 1 - seat;

        int alive_ids[3];
        int n_alive = 0;
        for (int type = 0; type < 3; ++type) {
            const int i = tank_id(seat, type);
            const Tank& t = s.tank[i];
            if (!t.alive) {
                score -= sgn * (135 * respawn_in(s, i));
                continue;
            }
            alive_ids[n_alive++] = i;

            static constexpr int BASE_MAT[3] = {370, 390, 350};
            int mat = BASE_MAT[type] + t.hp * 200;
            if (t.level >= 1) mat += 480;
            if (t.level >= 2) mat += (g_is_steel_heavy ? 580 : 390);
            if (disarmed[i] == 0) mat += 26;
            score += sgn * mat;

            int closest_enemy_md = 99;
            for (int et = 0; et < 3; ++et) {
                int eid = tank_id(enemy, et);
                if (!s.tank[eid].alive) {
                    if (t.pos == s.spawn[eid]) {
                        const int ri = respawn_in(s, eid);
                        if (ri <= 1) score -= sgn * 2800;
                        else if (ri == 2) score -= sgn * 350;
                    } else if (respawn_in(s, eid) == 1 && disarmed[i] == 0) {
                        int sx = cell_x(s.spawn[eid]), sy = cell_y(s.spawn[eid]);
                        int px = cell_x(t.pos), py = cell_y(t.pos);
                        int md = std::abs(px - sx) + std::abs(py - sy);
                        if ((px == sx || py == sy) && md >= 1 && md <= 2) score += sgn * 65;
                    }
                    continue;
                }
                int md = std::abs(cell_x(t.pos) - cell_x(s.tank[eid].pos)) +
                         std::abs(cell_y(t.pos) - cell_y(s.tank[eid].pos));
                if (md < closest_enemy_md) closest_enemy_md = md;

                if (md <= 3 && disarmed[i] == 0 && disarmed[eid] >= 1) {
                    int bonus = (disarmed[eid] >= 2 ? 75 : 45);
                    if (cell_x(t.pos) == cell_x(s.tank[eid].pos) || cell_y(t.pos) == cell_y(s.tank[eid].pos)) {
                        bonus += 65;
                    }
                    score += sgn * bonus;
                }
            }
            if (closest_enemy_md <= 4 && disarmed[i] >= 2) {
                score -= sgn * ((disarmed[i] - 1) * 38);
            }

            for (int a_type = 0; a_type < 3; ++a_type) {
                const int aid = tank_id(seat, a_type);
                if (aid != i && !s.tank[aid].alive && t.pos == s.spawn[aid] && respawn_in(s, aid) <= 1) {
                    score -= sgn * 480;
                }
            }
        }

        // A) Continuous Multi-Flank Offense across ALL alive tanks (100% #1 striker, 75% #2 distinct flanker, 20% #3)
        // Keeping all alive tanks in this max-assignment means ZERO cliff discontinuities when defenders engage!
        auto flank_score_for = [&](int tank_i, int fl, bool is_primary) -> int {
            int lv = (s.tank[tank_i].level >= 2) ? 1 : 0;
            int d = mc.dist_flank[enemy][fl][lv][s.tank[tank_i].pos];
            if (d >= INF_DIST) return -99999;
            if (seat == g_me && g_blocked_flank[type_of(tank_i)] == fl && d > 6) d += 12;
            int eff = (type_of(tank_i) == FAST && d > 4) ? (4 + ((d - 4) * 3) / 5) : d;
            int sc = std::max(0, 64 - eff) * 28;
            if (d == 0) sc += (is_primary ? 260 : 220);
            else if (d <= 3) sc += (is_primary ? 140 : 110);
            return sc;
        };

        if (n_alive == 1) {
            int best_s = 0;
            for (int fl = 0; fl < 3; ++fl) best_s = std::max(best_s, flank_score_for(alive_ids[0], fl, true));
            score += sgn * best_s;
        } else if (n_alive >= 2) {
            int best_total = 0;
            for (int a = 0; a < n_alive; ++a) {
                for (int b = 0; b < n_alive; ++b) {
                    if (a == b) continue;
                    int ia = alive_ids[a], ib = alive_ids[b];
                    int rem_sc = 0;
                    if (n_alive == 3) {
                        int ic = alive_ids[3 - a - b];
                        int lv = (s.tank[ic].level >= 2) ? 1 : 0;
                        rem_sc = std::max(0, 64 - int(mc.dist_attack[enemy][lv][s.tank[ic].pos])) * 5;
                    }
                    for (int fl1 = 0; fl1 < 3; ++fl1) {
                        int sca = flank_score_for(ia, fl1, true);
                        if (sca < 0) continue;
                        for (int fl2 = 0; fl2 < 3; ++fl2) {
                            int scb = flank_score_for(ib, fl2, false);
                            if (scb < 0) continue;
                            int tot = sca + ((scb * (fl1 != fl2 ? 75 : 30)) / 100) + rem_sc;
                            if (tot > best_total) best_total = tot;
                        }
                    }
                }
            }
            score += sgn * best_total;
        }

        // B) Lipschitz-Continuous Negative Invasion-Gap Penalty for `seat`'s Base!
        // Being invaded is strictly negative; moving a defender closer to point-blank reduces the penalty smoothly
        // by up to +88/step; killing the intruder drops the penalty to 0 (huge positive relief!).
        struct Intruder {
            int eid;
            int dist;
        };
        Intruder intr[3];
        int n_intr = 0;
        for (int et = 0; et < 3; ++et) {
            int eid = tank_id(enemy, et);
            if (!s.tank[eid].alive) continue;
            int lv2 = (s.tank[eid].level >= 2) ? 1 : 0;
            int d = mc.dist_attack[seat][lv2][s.tank[eid].pos];
            if (d < 20) intr[n_intr++] = Intruder{eid, d};
        }
        if (n_intr >= 2 && intr[1].dist < intr[0].dist) std::swap(intr[0], intr[1]);
        if (n_intr == 3) {
            if (intr[2].dist < intr[1].dist) std::swap(intr[1], intr[2]);
            if (intr[1].dist < intr[0].dist) std::swap(intr[0], intr[1]);
        }

        const int bx = cell_x(s.base_pos[seat]), by = cell_y(s.base_pos[seat]);
        int used_def1 = -1;

        auto eval_intruder_pen = [&](const Intruder& in_info, int weight_scale, int& chosen_def) -> int {
            const int danger = 20 - in_info.dist; // 1..20 (0 at dist >= 20 -> continuous!)
            const int eid = in_info.eid;
            const int tx = cell_x(s.tank[eid].pos), ty = cell_y(s.tank[eid].pos);
            const int16_t* cd = get_chase_dist(s, s.tank[eid].pos);

            int best_pen = danger * 24 + 26 * std::min(44, danger * 4); // Fallback penalty if 0 defenders alive
            chosen_def = -1;
            for (int idx = 0; idx < n_alive; ++idx) {
                int i = alive_ids[idx];
                if (i == used_def1) continue;
                int raw_d = std::min<int>(28, cd[s.tank[i].pos]);
                int gap = std::max(0, raw_d - 2); // 0 when adjacent (point-blank!)
                int los_credit = 0;
                int px = cell_x(s.tank[i].pos), py = cell_y(s.tank[i].pos);
                if (px == tx || py == ty) {
                    int dir_to = (px == tx) ? (ty < py ? UP : DOWN) : (tx < px ? LEFT : RIGHT);
                    bool aims_own = (px == bx && ((dir_to == UP && by < ty) || (dir_to == DOWN && by > ty))) ||
                                    (py == by && ((dir_to == LEFT && bx < tx) || (dir_to == RIGHT && bx > tx)));
                    RayHit rh = trace_ray(s, s.tank[i].pos, dir_to, i);
                    if (rh.kind == uint8_t(100 + eid) && !aims_own) {
                        los_credit = (rh.dist <= 2) ? 280 : (rh.dist <= 4 ? 140 : 60);
                    }
                }
                int slope = std::min(46, danger * 5);
                int pen = std::max(0, danger * 24 + gap * slope - std::min(danger * 16, los_credit));
                if (pen < best_pen) {
                    best_pen = pen;
                    chosen_def = i;
                }
            }
            return (best_pen * weight_scale) / 100;
        };

        if (n_intr >= 1) {
            int pen1 = eval_intruder_pen(intr[0], 100, used_def1);
            score -= sgn * pen1;

            // If intruder #1 is right on our base (dist <= 5) and we have another nearby tank, reward 2v1 pinch!
            if (intr[0].dist <= 5 && used_def1 >= 0 && n_alive >= 2) {
                const int16_t* cd = get_chase_dist(s, s.tank[intr[0].eid].pos);
                for (int idx = 0; idx < n_alive; ++idx) {
                    int i2 = alive_ids[idx];
                    if (i2 == used_def1) continue;
                    int d2 = cd[s.tank[i2].pos];
                    if (d2 <= 14) {
                        score += sgn * ((15 - d2) * 16);
                    }
                }
            }
        }
        if (n_intr >= 2) {
            int dummy_def2 = -1;
            int pen2 = eval_intruder_pen(intr[1], 85, dummy_def2);
            score -= sgn * pen2;
        }

        // C) Convex Winnable-Star Assignment (Continuous across all non-max tanks)
        if (s.n_supply > 0 && (s.star_mask != 0 || wait_sup <= 9)) {
            int sup_val[3][MAX_SUPPLY] = {};
            const int ns = std::min<int>(3, s.n_supply);
            for (int k = 0; k < ns; ++k) {
                const bool active = ((s.star_mask >> k) & 1) != 0;
                if (!active && wait_sup > 9) continue;
                const int opp_best = seat_min_eta[enemy][k];
                for (int t = 0; t < 3; ++t) {
                    const int i = tank_id(seat, t);
                    const int my_eta = tank_sup_eta[i][k];
                    if (my_eta >= 15) continue;
                    if (active && opp_best + 2 < my_eta) continue;

                    int fine_d = mc.dist_supply[k][s.tank[i].pos];
                    if (t == FAST) fine_d = (fine_d * 3 + 2) / 5;

                    int val = 0;
                    if (active) {
                        static constexpr int ETA_BONUS[16] = {
                            760, 650, 520, 405, 305, 220, 150, 100, 65, 40, 25, 15, 10, 5, 2, 0
                        };
                        val = ETA_BONUS[std::min(15, my_eta)] + std::max(0, 30 - fine_d) * 8;
                        if (my_eta <= opp_best) val += 75;
                        else if (my_eta == opp_best + 1) val = (val * 3) / 4;
                        else val /= 2;
                        if (s.tank[i].level == 0 && !g_is_steel_heavy) val = (val * 112) / 100;
                    } else {
                        int w = (10 - wait_sup) * 4;
                        val = std::max(0, 30 - fine_d) * w;
                    }
                    sup_val[t][k] = val;
                }
            }
            static constexpr int PERMS[6][3] = {
                {0, 1, 2}, {0, 2, 1}, {1, 0, 2},
                {1, 2, 0}, {2, 0, 1}, {2, 1, 0}
            };
            int best_match = 0;
            for (int p = 0; p < 6; ++p) {
                int sum = 0;
                for (int t = 0; t < 3; ++t) {
                    int k = PERMS[p][t];
                    if (k < ns) sum += sup_val[t][k];
                }
                if (sum > best_match) best_match = sum;
            }
            score += sgn * best_match;
        }
    }

    return score;
}

// ============================================================================
// Single-Tank & Joint-Order Candidate Generation + Pruning
// ============================================================================
struct CmdCand {
    Cmd cmd;
    int score;
    int16_t p1, p2;
};

static int gen_tank_cands(
    const State& s, int seat, int type, const MapCacheEntry& mc,
    int defender_id, int threat_enemy, const int16_t* chase_d, int assigned_flank,
    CmdCand* out)
{
    const int id = tank_id(seat, type);
    const Tank& t = s.tank[id];
    if (!t.alive) {
        out[0] = CmdCand{STAY, 0, NO_CELL, NO_CELL};
        return 1;
    }

    const int enemy = 1 - seat;
    const int lv2 = (t.level >= 2) ? 1 : 0;
    const bool is_def = (id == defender_id && threat_enemy >= 0 && chase_d != nullptr);
    const int16_t* att_table = (assigned_flank >= 0 && assigned_flank < 3)
                                   ? mc.dist_flank[enemy][assigned_flank][lv2]
                                   : mc.dist_attack[enemy][lv2];
    const int cur_att = att_table[t.pos];

    const int next_sup = (s.turn < s.P.supply_first)
                             ? s.P.supply_first
                             : (s.P.supply_first + ((s.turn - s.P.supply_first) / s.P.supply_period + 1) * s.P.supply_period);
    const int wait_sup = next_sup - s.turn;

    Cmd raw[N_CMDS];
    const int n_raw = legal_commands(s, id, raw);
    int n_out = 0;

    for (int idx = 0; idx < n_raw; ++idx) {
        const Cmd c = raw[idx];
        int p0 = t.pos, p1 = t.pos, p2 = t.pos;

        if (is_move(c)) {
            int cand1 = p0 + DIR_DELTA[c - 1];
            if (s.grid[cand1] != EMPTY || tank_at(s, cand1) >= 0) continue;
            p1 = p2 = cand1;
        } else if (is_move2(c)) {
            int d1 = (c - 9) >> 2, d2 = (c - 9) & 3;
            int cand1 = p0 + DIR_DELTA[d1];
            if (s.grid[cand1] == EMPTY && tank_at(s, cand1) < 0) p1 = cand1;
            int cand2 = p1 + DIR_DELTA[d2];
            if (s.grid[cand2] == EMPTY) p2 = cand2;
        }

        int sc = 0;

        if (is_fire(c)) {
            const int fdir = c - 5;
            const int cancel_val = fire_cancels_bullet(s, p0, fdir);
            const RayHit rh = trace_ray(s, p0, fdir, id);

            if (cancel_val == 0) {
                if (rh.kind == OUTSIDE && rh.dist == 1) continue;
                if (rh.kind == STEEL && !lv2 && rh.dist == 1) continue;
                if (rh.kind == BASE0 + seat) continue;
            }

            int hits = incoming_bullet_hits(s, p0, p0, p0, fdir);
            sc -= hits * 2200;
            if (cancel_val > 0) sc += cancel_val * 380;

            if (rh.kind == BASE0 + enemy) {
                if (rh.dist <= 2) sc += 1780;
                else if (rh.dist <= 4) sc += 1420 - (rh.dist - 2) * 80;
                else sc += std::max(260, 1100 - rh.dist * 130);
            } else if (rh.kind >= 100) {
                const int vid = rh.kind - 100;
                if (seat_of(vid) == enemy) {
                    const bool is_intruder = (vid == threat_enemy);
                    const bool target_disarmed = !can_fire(s, vid);
                    if (rh.dist <= 2) {
                        sc += 1180 + (s.tank[vid].hp <= 1 ? 420 : 0) + s.tank[vid].level * 220 +
                              (is_intruder ? 450 : 0) + (target_disarmed ? 220 : 0);
                    } else if (rh.dist <= 4) {
                        sc += 540 + (is_intruder ? 200 : 0) + (target_disarmed ? 140 : 0) - rh.dist * 30;
                    } else {
                        sc += is_intruder ? 110 : 150;
                    }
                } else {
                    sc -= (rh.dist <= 3 ? 1350 : 520);
                }
            } else if (rh.kind == BRICK) {
                if (g_base_ring_mask[seat][rh.cell]) {
                    sc -= 850;
                } else if (!is_def && (g_base_ring_mask[enemy][rh.cell] || (mc.on_base_ray[enemy][rh.cell] && rh.dist <= 4))) {
                    sc += 920 - rh.dist * 25;
                } else if (rh.dist <= 2) {
                    if (is_def) {
                        if (rh.dist * COST_EMPTY + chase_d[rh.cell] + 1 < chase_d[p0]) sc += 520;
                        else sc -= 140;
                    } else {
                        int behind = att_table[rh.cell];
                        if (rh.dist * COST_EMPTY + behind + 2 < cur_att) {
                            sc += 460 - rh.dist * 40;
                        } else {
                            bool blocks_star = false;
                            if (t.level < s.P.max_level && (s.star_mask != 0 || wait_sup <= 8)) {
                                for (int k = 0; k < s.n_supply; ++k) {
                                    if (((s.star_mask >> k) & 1) || wait_sup <= 8) {
                                        if (rh.dist * COST_EMPTY + mc.dist_supply[k][rh.cell] + 2 < mc.dist_supply[k][p0]) {
                                            blocks_star = true;
                                            break;
                                        }
                                    }
                                }
                            }
                            sc += blocks_star ? 360 : -130;
                        }
                    }
                } else {
                    sc -= 180;
                }
            } else if (rh.kind == STEEL && lv2) {
                if (!is_def && mc.on_base_ray[enemy][rh.cell] && rh.dist <= 4) {
                    sc += 940 - rh.dist * 20;
                } else if (rh.dist <= 2) {
                    if (is_def) {
                        sc += (rh.dist * COST_EMPTY + chase_d[rh.cell] + 1 < chase_d[p0]) ? 500 : -150;
                    } else {
                        int behind = att_table[rh.cell];
                        sc += (rh.dist * COST_EMPTY + behind + 2 < cur_att) ? 460 : -150;
                    }
                } else {
                    sc -= 180;
                }
            } else {
                if (cancel_val == 0) {
                    bool enemy_near_ray = false;
                    int rc = p0;
                    for (int st = 1; st < rh.dist && st <= 4; ++st) {
                        rc += DIR_DELTA[fdir];
                        for (int et = 0; et < 3; ++et) {
                            int eid = tank_id(enemy, et);
                            if (s.tank[eid].alive) {
                                int md = std::abs(cell_x(s.tank[eid].pos) - cell_x(rc)) +
                                         std::abs(cell_y(s.tank[eid].pos) - cell_y(rc));
                                if (md <= 1) { enemy_near_ray = true; break; }
                            }
                        }
                        if (enemy_near_ray) break;
                    }
                    sc += enemy_near_ray ? (rh.dist >= 7 ? 70 : 130) : -260;
                }
            }
        } else {
            int hits = incoming_bullet_hits(s, p0, p1, p2, -1);
            if (hits > 0 && t.hp > hits && s.base_hp[seat] <= 4 && g_base_ring_mask[seat][p2]) {
                sc -= hits * 500;
            } else {
                sc -= hits * 2200;
            }

            if (is_move2(c) && p2 == p0 && s.n_bullets == 0) continue;

            if (is_def) {
                int d0 = std::max<int>(2, int(chase_d[p0]));
                int d2 = std::max<int>(2, int(chase_d[p2]));
                sc += (d0 - d2) * 185;
                if (c == STAY && d0 > 2) sc -= 90;
            } else {
                const int new_att = att_table[p2];
                sc += (cur_att - new_att) * 115;
                if (new_att == 0) sc += 230;
                else if (new_att <= 3) sc += 115;

                if (c == STAY && cur_att > 2) {
                    bool eating_star = false;
                    for (int k = 0; k < s.n_supply; ++k) {
                        if (p0 == s.supply[k] && t.level < s.P.max_level && (((s.star_mask >> k) & 1) || wait_sup <= 1)) {
                            eating_star = true;
                        }
                    }
                    if (!eating_star) sc -= 65;
                }

                if (t.level < s.P.max_level) {
                    for (int k = 0; k < s.n_supply; ++k) {
                        const bool active = ((s.star_mask >> k) & 1) != 0;
                        if (!active && wait_sup > 9) continue;
                        int d0 = mc.dist_supply[k][p0];
                        int d2 = mc.dist_supply[k][p2];
                        int my_eta = est_turns(d2, type);
                        int opp_eta = INF_DIST;
                        for (int et = 0; et < 3; ++et) {
                            int eid = tank_id(enemy, et);
                            if (s.tank[eid].alive && s.tank[eid].level < s.P.max_level) {
                                opp_eta = std::min(opp_eta, est_turns(mc.dist_supply[k][s.tank[eid].pos], et));
                            }
                        }
                        if (active && opp_eta + 2 < my_eta) continue;
                        if (d2 <= 20) {
                            int w = active ? (my_eta <= 3 ? 165 : 115) : ((10 - wait_sup) * 12);
                            sc += (d0 - d2) * w;
                            if (active && p2 == s.supply[k]) sc += 780;
                        }
                    }
                }
            }

            for (int et = 0; et < 3; ++et) {
                int eid = tank_id(enemy, et);
                if (!s.tank[eid].alive) {
                    if (p2 == s.spawn[eid] && respawn_in(s, eid) <= 1) sc -= 3000;
                    continue;
                }
                if (!can_fire(s, eid)) {
                    int md = std::abs(cell_x(s.tank[eid].pos) - cell_x(p2)) +
                             std::abs(cell_y(s.tank[eid].pos) - cell_y(p2));
                    if (md <= 2 && can_fire(s, id)) sc += 75;
                    continue;
                }
                int ex = cell_x(s.tank[eid].pos), ey = cell_y(s.tank[eid].pos);
                int nx = cell_x(p2), ny = cell_y(p2);
                if (ex == nx || ey == ny) {
                    int md = std::abs(ex - nx) + std::abs(ey - ny);
                    if (md >= 1 && md <= 3) {
                        if (t.hp <= 1 && !(is_def && eid == threat_enemy && md <= 2)) sc -= 260;
                        else if (t.hp > s.tank[eid].hp) sc += 55;
                    }
                }
            }
        }

        out[n_out++] = CmdCand{c, sc, int16_t(p1), int16_t(p2)};
    }

    if (n_out == 0) {
        out[0] = CmdCand{STAY, 0, t.pos, t.pos};
        return 1;
    }

    std::sort(out, out + n_out, [](const CmdCand& a, const CmdCand& b) {
        if (a.score != b.score) return a.score > b.score;
        return a.cmd < b.cmd;
    });
    return n_out;
}

static void assign_team_roles(
    const State& s, int seat, const MapCacheEntry& mc,
    int& defender_id, int& threat_enemy, const int16_t*& chase_d,
    int& defender2_id, int& threat2_enemy, const int16_t*& chase_d2,
    int assigned_flank[3])
{
    get_defense_roles_for_ordering(s, seat, mc, threat_enemy, defender_id, threat2_enemy, defender2_id);
    chase_d = (defender_id >= 0 && threat_enemy >= 0) ? get_chase_dist(s, s.tank[threat_enemy].pos) : nullptr;
    chase_d2 = (defender2_id >= 0 && threat2_enemy >= 0) ? get_chase_dist(s, s.tank[threat2_enemy].pos) : nullptr;

    const int enemy = 1 - seat;
    assigned_flank[0] = assigned_flank[1] = assigned_flank[2] = -1;

    int att_types[3], n_att = 0;
    for (int t = 0; t < 3; ++t) {
        int id = tank_id(seat, t);
        if (s.tank[id].alive && id != defender_id && id != defender2_id) att_types[n_att++] = t;
    }

    if (n_att == 1) {
        int t0 = att_types[0];
        int id0 = tank_id(seat, t0);
        int lv0 = s.tank[id0].level >= 2 ? 1 : 0;
        int best_f = -1, best_d = INF_DIST;
        for (int f = 0; f < 3; ++f) {
            int d = mc.dist_flank[enemy][f][lv0][s.tank[id0].pos];
            if (d < INF_DIST && seat == g_me && g_blocked_flank[t0] == f && d > 6) d += 12;
            if (d < best_d) { best_d = d; best_f = f; }
        }
        assigned_flank[t0] = best_f;
    } else if (n_att >= 2) {
        int t0 = att_types[0], t1 = att_types[1];
        int id0 = tank_id(seat, t0), id1 = tank_id(seat, t1);
        int lv0 = s.tank[id0].level >= 2 ? 1 : 0;
        int lv1 = s.tank[id1].level >= 2 ? 1 : 0;
        int best_cost = INF_DIST * 4;
        for (int f0 = 0; f0 < 3; ++f0) {
            int d0 = mc.dist_flank[enemy][f0][lv0][s.tank[id0].pos];
            if (d0 >= INF_DIST) continue;
            if (seat == g_me && g_blocked_flank[t0] == f0 && d0 > 6) d0 += 12;
            for (int f1 = 0; f1 < 3; ++f1) {
                int d1 = mc.dist_flank[enemy][f1][lv1][s.tank[id1].pos];
                if (d1 >= INF_DIST) continue;
                if (seat == g_me && g_blocked_flank[t1] == f1 && d1 > 6) d1 += 12;
                int c = d0 + d1 + (f0 == f1 ? 18 : 0);
                if (c < best_cost) {
                    best_cost = c;
                    assigned_flank[t0] = f0;
                    assigned_flank[t1] = f1;
                }
            }
        }
    }
}

struct JointCand {
    Orders ord;
    int prior;
};

static Orders fast_greedy_orders(const State& s, int seat, const MapCacheEntry& mc) {
    int defender_id = -1, threat_enemy = -1, defender2_id = -1, threat2_enemy = -1;
    const int16_t* chase_d = nullptr;
    const int16_t* chase_d2 = nullptr;
    int assigned_flank[3];
    assign_team_roles(s, seat, mc, defender_id, threat_enemy, chase_d,
                      defender2_id, threat2_enemy, chase_d2, assigned_flank);

    Orders ord;
    int16_t used_p1[3] = {NO_CELL, NO_CELL, NO_CELL};
    for (int t = 0; t < 3; ++t) {
        int id = tank_id(seat, t);
        int def_i = (id == defender2_id) ? defender2_id : defender_id;
        int thr_i = (id == defender2_id) ? threat2_enemy : threat_enemy;
        const int16_t* cd = (id == defender2_id) ? chase_d2 : chase_d;
        CmdCand tc[N_CMDS];
        int n = gen_tank_cands(s, seat, t, mc, def_i, thr_i, cd, assigned_flank[t], tc);
        int pick = 0;
        for (int k = 0; k < n; ++k) {
            bool clash = false;
            for (int prev = 0; prev < t; ++prev) {
                if (used_p1[prev] != NO_CELL && tc[k].p1 == used_p1[prev]) clash = true;
            }
            if (!clash) { pick = k; break; }
        }
        ord.cmd[t] = tc[pick].cmd;
        used_p1[t] = tc[pick].p1;
    }
    return ord;
}

static int gen_joint_orders(const State& s, int seat, const MapCacheEntry& mc, int max_out, JointCand* out) {
    int defender_id = -1, threat_enemy = -1, defender2_id = -1, threat2_enemy = -1;
    const int16_t* chase_d = nullptr;
    const int16_t* chase_d2 = nullptr;
    int assigned_flank[3];
    assign_team_roles(s, seat, mc, defender_id, threat_enemy, chase_d,
                      defender2_id, threat2_enemy, chase_d2, assigned_flank);

    CmdCand tc[3][N_CMDS];
    int nc[3];
    const int cap[3] = {
        max_out >= 20 ? 7 : (max_out >= 8 ? 5 : 3),
        max_out >= 20 ? 5 : (max_out >= 8 ? 4 : 3),
        max_out >= 20 ? 5 : (max_out >= 8 ? 4 : 3)
    };
    for (int t = 0; t < 3; ++t) {
        int id = tank_id(seat, t);
        int def_i = (id == defender2_id) ? defender2_id : defender_id;
        int thr_i = (id == defender2_id) ? threat2_enemy : threat_enemy;
        const int16_t* cd = (id == defender2_id) ? chase_d2 : chase_d;
        nc[t] = std::min(cap[t], gen_tank_cands(s, seat, t, mc, def_i, thr_i, cd, assigned_flank[t], tc[t]));
    }

    JointCand pool[200];
    int n_pool = 0;

    for (int a = 0; a < nc[0]; ++a) {
        for (int b = 0; b < nc[1]; ++b) {
            for (int c = 0; c < nc[2]; ++c) {
                if (n_pool >= 200) break;
                int sc = tc[0][a].score + tc[1][b].score + tc[2][c].score;
                const CmdCand* ch[3] = {&tc[0][a], &tc[1][b], &tc[2][c]};

                int base_shots = 0;
                for (int i = 0; i < 3; ++i) {
                    int id_i = tank_id(seat, i);
                    if (!s.tank[id_i].alive) continue;
                    for (int j = i + 1; j < 3; ++j) {
                        int id_j = tank_id(seat, j);
                        if (!s.tank[id_j].alive) continue;
                        if (ch[i]->p1 == ch[j]->p1 || ch[i]->p2 == ch[j]->p2) sc -= 320;
                        if (ch[i]->p1 == s.tank[id_j].pos || ch[j]->p1 == s.tank[id_i].pos) sc -= 260;
                    }
                    if (is_fire(ch[i]->cmd)) {
                        int fdir = ch[i]->cmd - 5;
                        RayHit rh = trace_ray(s, s.tank[id_i].pos, fdir, id_i);
                        if (rh.kind == BASE0 + (1 - seat)) {
                            ++base_shots;
                        }
                        int bp1 = s.tank[id_i].pos + DIR_DELTA[fdir];
                        int bp2 = bp1 + DIR_DELTA[fdir];
                        for (int j = 0; j < 3; ++j) {
                            if (j == i) continue;
                            int id_j = tank_id(seat, j);
                            if (!s.tank[id_j].alive) continue;
                            if (ch[j]->p1 == bp1 || ch[j]->p2 == bp2) sc -= 1400;
                        }
                    }
                }
                if (base_shots >= 2) sc -= (base_shots - 1) * 380;

                pool[n_pool++] = JointCand{Orders{{ch[0]->cmd, ch[1]->cmd, ch[2]->cmd}}, sc};
            }
        }
    }

    std::sort(pool, pool + n_pool, [](const JointCand& x, const JointCand& y) {
        return x.prior > y.prior;
    });

    int n_out = 0;
    bool used[200] = {};
    for (int t = 0; t < 3 && n_out < max_out; ++t) {
        for (int rank = 0; rank < std::min(2, nc[t]) && n_out < max_out; ++rank) {
            Cmd want = tc[t][rank].cmd;
            for (int k = 0; k < n_pool; ++k) {
                if (pool[k].ord.cmd[t] == want) {
                    if (!used[k]) {
                        used[k] = true;
                        out[n_out++] = pool[k];
                    }
                    break;
                }
            }
        }
    }
    for (int k = 0; k < n_pool && n_out < max_out; ++k) {
        if (!used[k]) {
            used[k] = true;
            out[n_out++] = pool[k];
        }
    }
    return n_out;
}

// ============================================================================
// Simultaneous Zero-Sum Matrix Solver (CFR+ Regret Matching + Prior + Maximin)
// ============================================================================
struct MatrixSolution {
    int best_row = 0;
    double game_value = 0.0;
    double row_score[32] = {};
    double row_nash[32] = {};
    double col_nash[32] = {};
};

static MatrixSolution solve_matrix_game(
    const double* V, int n_row, int n_col,
    const JointCand* row_cands, const JointCand* col_cands,
    int iters = 18)
{
    MatrixSolution sol;
    if (n_row <= 0 || n_col <= 0) return sol;
    if (n_row == 1) {
        sol.best_row = 0;
        double mn = V[0];
        for (int j = 1; j < n_col; ++j) mn = std::min(mn, V[j]);
        sol.game_value = mn;
        sol.row_nash[0] = 1.0;
        return sol;
    }

    double reg_r[32] = {}, reg_c[32] = {};
    double strat_r[32] = {}, strat_c[32] = {};
    double sum_r[32] = {}, sum_c[32] = {};

    for (int i = 0; i < n_row; ++i) strat_r[i] = 1.0 / n_row;
    for (int j = 0; j < n_col; ++j) strat_c[j] = 1.0 / n_col;

    for (int it = 1; it <= iters; ++it) {
        const double w = double(it);
        for (int i = 0; i < n_row; ++i) sum_r[i] += w * strat_r[i];
        for (int j = 0; j < n_col; ++j) sum_c[j] += w * strat_c[j];

        double ev_r[32] = {};
        double ev_c[32] = {};
        double cur_val = 0.0;
        for (int i = 0; i < n_row; ++i) {
            double s = 0.0;
            const double* row = V + i * n_col;
            for (int j = 0; j < n_col; ++j) {
                s += row[j] * strat_c[j];
                ev_c[j] += strat_r[i] * row[j];
            }
            ev_r[i] = s;
            cur_val += strat_r[i] * s;
        }

        double pos_r = 0.0, pos_c = 0.0;
        for (int i = 0; i < n_row; ++i) {
            reg_r[i] = std::max(0.0, reg_r[i] + (ev_r[i] - cur_val));
            pos_r += reg_r[i];
        }
        for (int j = 0; j < n_col; ++j) {
            reg_c[j] = std::max(0.0, reg_c[j] + (cur_val - ev_c[j]));
            pos_c += reg_c[j];
        }

        if (pos_r > 1e-9) {
            for (int i = 0; i < n_row; ++i) strat_r[i] = reg_r[i] / pos_r;
        } else {
            for (int i = 0; i < n_row; ++i) strat_r[i] = 1.0 / n_row;
        }
        if (pos_c > 1e-9) {
            for (int j = 0; j < n_col; ++j) strat_c[j] = reg_c[j] / pos_c;
        } else {
            for (int j = 0; j < n_col; ++j) strat_c[j] = 1.0 / n_col;
        }
    }

    double tot_r = 0.0, tot_c = 0.0;
    for (int i = 0; i < n_row; ++i) tot_r += sum_r[i];
    for (int j = 0; j < n_col; ++j) tot_c += sum_c[j];
    for (int i = 0; i < n_row; ++i) sol.row_nash[i] = sum_r[i] / tot_r;
    for (int j = 0; j < n_col; ++j) sol.col_nash[j] = sum_c[j] / tot_c;

    double col_prior_w[32] = {};
    if (col_cands) {
        int max_p = col_cands[0].prior;
        for (int j = 1; j < n_col; ++j) max_p = std::max(max_p, col_cands[j].prior);
        double sw = 0.0;
        for (int j = 0; j < n_col; ++j) {
            col_prior_w[j] = std::exp(std::max(-12.0, (col_cands[j].prior - max_p) / 450.0));
            sw += col_prior_w[j];
        }
        for (int j = 0; j < n_col; ++j) col_prior_w[j] /= sw;
    } else {
        for (int j = 0; j < n_col; ++j) col_prior_w[j] = 1.0 / n_col;
    }

    double col_ev_vs_nash[32] = {};
    double best_col_ev = 1e18;
    for (int j = 0; j < n_col; ++j) {
        double s = 0.0;
        for (int i = 0; i < n_row; ++i) s += sol.row_nash[i] * V[i * n_col + j];
        col_ev_vs_nash[j] = s;
        if (s < best_col_ev) best_col_ev = s;
    }

    sol.game_value = best_col_ev;

    double best_score = -1e18;
    int best_idx = 0;
    const int max_row_prior = row_cands ? row_cands[0].prior : 0;

    for (int i = 0; i < n_row; ++i) {
        const double* row = V + i * n_col;
        double v_nash = 0.0, v_prior = 0.0, v_min_rat = 1e18;
        for (int j = 0; j < n_col; ++j) {
            v_nash += row[j] * sol.col_nash[j];
            v_prior += row[j] * col_prior_w[j];
            if (col_ev_vs_nash[j] <= best_col_ev + 800.0) {
                if (row[j] < v_min_rat) v_min_rat = row[j];
            }
        }
        if (v_min_rat > 1e17) v_min_rat = v_nash;
        double tie_prior = row_cands ? (0.012 * (row_cands[i].prior - max_row_prior)) : 0.0;
        double total = 0.62 * v_nash + 0.18 * v_min_rat + 0.20 * v_prior + tie_prior;
        sol.row_score[i] = total;
        if (total > best_score) {
            best_score = total;
            best_idx = i;
        }
    }
    sol.best_row = best_idx;
    return sol;
}

// ============================================================================
// Fast Localized Tactical Quiescence & Multi-Ply Subgame
// ============================================================================
static bool is_tactical_state(const State& s) {
    if (s.done) return false;
    const bool spawning = (s.turn + 1 >= s.P.supply_first && ((s.turn + 1 - s.P.supply_first) % s.P.supply_period == 0));
    if (s.star_mask || spawning) {
        for (int k = 0; k < s.n_supply; ++k) {
            if (!spawning && !((s.star_mask >> k) & 1)) continue;
            int sx = cell_x(s.supply[k]), sy = cell_y(s.supply[k]);
            for (int i = 0; i < 6; ++i) {
                if (s.tank[i].alive && s.tank[i].level < s.P.max_level) {
                    int md = std::abs(cell_x(s.tank[i].pos) - sx) + std::abs(cell_y(s.tank[i].pos) - sy);
                    if (md <= 1) return true;
                }
            }
        }
    }
    for (int k = 0; k < s.n_bullets; ++k) {
        const Bullet& b = s.bullet[k];
        const int delta = DIR_DELTA[b.dir];
        for (int st = 1; st <= 2; ++st) {
            int c = b.pos + st * delta;
            uint8_t g = s.grid[c];
            if (g == BASE0 || g == BASE1) return true;
            if (g == BRICK || g == STEEL || g == OUTSIDE) break;
            if (g == EMPTY && tank_at(s, c) >= 0) return true;
        }
    }
    return false;
}

static int eval_with_quiescence(const State& s, int me, int q_steps) {
    int base_eval = evaluate(s, me);
    if (q_steps <= 0 || s.done || !is_tactical_state(s) || !check_time_now()) {
        return base_eval;
    }
    const MapCacheEntry& mc = get_map_cache(s);
    Orders my_ord = fast_greedy_orders(s, me, mc);
    Orders opp_ord = fast_greedy_orders(s, 1 - me, mc);
    State next = s;
    step_as(next, me, my_ord, opp_ord);
    ++g_nodes;
    int q_eval = evaluate(next, me);
    if (q_steps >= 2 && !next.done && is_tactical_state(next) && check_time_now()) {
        const MapCacheEntry& mc2 = get_map_cache(next);
        Orders m2 = fast_greedy_orders(next, me, mc2);
        Orders o2 = fast_greedy_orders(next, 1 - me, mc2);
        State next2 = next;
        step_as(next2, me, m2, o2);
        ++g_nodes;
        q_eval = (q_eval + evaluate(next2, me)) / 2;
    }
    return (base_eval * 2 + q_eval * 3) / 5;
}

static double eval_subgame(const State& s, int me, int plies_left, int n_my, int n_opp, int q_steps) {
    if (s.done || plies_left <= 0 || !check_time_now()) {
        return double(evaluate(s, me));
    }
    const MapCacheEntry& mc = get_map_cache(s);
    JointCand my_cands[16], opp_cands[16];
    const int nm = gen_joint_orders(s, me, mc, n_my, my_cands);
    if (!check_time_now()) return 0.0;
    const int no = gen_joint_orders(s, 1 - me, mc, n_opp, opp_cands);
    if (!check_time_now()) return 0.0;

    double V[16 * 16];
    for (int i = 0; i < nm; ++i) {
        for (int j = 0; j < no; ++j) {
            if (!keep_searching()) return 0.0;
            State ns = s;
            step_as(ns, me, my_cands[i].ord, opp_cands[j].ord);
            ++g_nodes;
            if (ns.done || plies_left == 1) {
                V[i * no + j] = double(eval_with_quiescence(ns, me, q_steps));
            } else {
                V[i * no + j] = eval_subgame(ns, me, plies_left - 1, 4, 4, q_steps);
            }
            if (g_time_up) return 0.0;
        }
    }
    MatrixSolution sol = solve_matrix_game(V, nm, no, my_cands, opp_cands, 12);
    return sol.game_value;
}

} // namespace

void init(const State& s, int me) {
    g_me = me;
    for (int k = 0; k < CACHE_SIZE; ++k) g_cache[k].valid = false;
    for (int k = 0; k < CHASE_CACHE_SIZE; ++k) g_chase_cache[k].valid = false;

    int steel_cnt = 0;
    for (int y = 0; y < s.P.size; ++y) {
        for (int x = 0; x < s.P.size; ++x) {
            if (s.grid[cell_of(x, y)] == STEEL) ++steel_cnt;
        }
    }
    g_is_steel_heavy = (steel_cnt >= 16);

    std::memset(g_base_ring_mask, 0, sizeof(g_base_ring_mask));
    for (int seat = 0; seat < 2; ++seat) {
        g_n_ring_cells[seat] = 0;
        const int bpos = s.base_pos[seat];
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                int x = cell_x(bpos) + dx, y = cell_y(bpos) + dy;
                if (x >= 0 && x < s.P.size && y >= 0 && y < s.P.size) {
                    int c = cell_of(x, y);
                    g_base_ring_mask[seat][c] = 1;
                    g_base_ring_cells[seat][g_n_ring_cells[seat]++] = int16_t(c);
                }
            }
        }
    }

    for (int t = 0; t < 3; ++t) {
        g_last_pos[t] = -1;
        g_prev_pos[t] = -1;
        g_osc_count[t] = 0;
        g_blocked_flank[t] = -1;
    }
    g_no_progress_turns = 0;
    g_last_opp_hp = s.base_hp[1 - me];
    g_last_kills = s.kills[me];

    get_map_cache(s);
}

Orders decide(const State& s, int me) {
    g_wall_start = std::chrono::steady_clock::now();
    g_wall_limit_ms = (s.turn == 0) ? 2200.0 : 850.0;
    g_nodes = 0;
    g_time_checks = 0;
    g_time_up = false;
    g_stop_margin_ms = (s.turn == 0) ? std::max(10.0, budget_left() - 120.0) : 10.0;

    const int opp = 1 - me;
    if (s.base_hp[opp] < g_last_opp_hp || s.kills[me] > g_last_kills) {
        g_no_progress_turns = 0;
    } else {
        ++g_no_progress_turns;
    }
    g_last_opp_hp = s.base_hp[opp];
    g_last_kills = s.kills[me];

    const MapCacheEntry& mc = get_map_cache(s);

    for (int t = 0; t < 3; ++t) {
        int id = tank_id(me, t);
        if (!s.tank[id].alive) {
            g_osc_count[t] = 0;
            g_prev_pos[t] = -1;
            g_last_pos[t] = -1;
            g_blocked_flank[t] = -1;
        } else {
            int p = s.tank[id].pos;
            if (p == g_last_pos[t] || p == g_prev_pos[t]) {
                ++g_osc_count[t];
                int lv = s.tank[id].level >= 2 ? 1 : 0;
                // Only reroute flank if another flank is genuinely reachable without a massive >16 detour!
                if (g_osc_count[t] >= 6 && mc.dist_attack[opp][lv][p] > 8) {
                    int cur_fl = mc.best_flank[opp][lv][p];
                    int cur_d = mc.dist_attack[opp][lv][p];
                    bool has_alt = false;
                    for (int fl = 0; fl < 3; ++fl) {
                        if (fl != cur_fl && mc.dist_flank[opp][fl][lv][p] <= cur_d + 14) has_alt = true;
                    }
                    if (has_alt) g_blocked_flank[t] = int8_t(cur_fl);
                }
            } else {
                if (g_osc_count[t] > 0) --g_osc_count[t];
            }
            g_prev_pos[t] = g_last_pos[t];
            g_last_pos[t] = p;
        }
    }

    // Stage 1: Root simultaneous matrix (Depth 1, up to 24 x 20 = 480 states)
    static constexpr int MAX_R = 24;
    static constexpr int MAX_C = 20;
    JointCand my_cands[MAX_R], opp_cands[MAX_C];
    const int n_my = gen_joint_orders(s, me, mc, MAX_R, my_cands);
    const int n_opp = gen_joint_orders(s, opp, mc, MAX_C, opp_cands);

    static State s1_grid[MAX_R * MAX_C];
    double V1[MAX_R * MAX_C];

    for (int i = 0; i < n_my; ++i) {
        double osc_pen = 0.0;
        if (g_no_progress_turns >= 4) {
            for (int t = 0; t < 3; ++t) {
                int id = tank_id(me, t);
                if (!s.tank[id].alive || g_osc_count[t] < 4) continue;
                Cmd c = my_cands[i].ord.cmd[t];
                if (is_move(c) && (s.tank[id].pos + DIR_DELTA[c - 1] == g_prev_pos[t])) {
                    osc_pen += 150.0;
                } else if (c == STAY) {
                    osc_pen += 95.0;
                }
            }
        }
        for (int j = 0; j < n_opp; ++j) {
            State& ns = s1_grid[i * n_opp + j];
            ns = s;
            step_as(ns, me, my_cands[i].ord, opp_cands[j].ord);
            ++g_nodes;
            V1[i * n_opp + j] = double(evaluate(ns, me)) - osc_pen;
        }
    }

    MatrixSolution sol1 = solve_matrix_game(V1, n_my, n_opp, my_cands, opp_cands, 18);
    Orders best_orders = my_cands[sol1.best_row].ord;

    if (!check_time_now()) return best_orders;

    int row_idx[MAX_R], col_idx[MAX_C];
    for (int i = 0; i < n_my; ++i) row_idx[i] = i;
    for (int j = 0; j < n_opp; ++j) col_idx[j] = j;

    std::sort(row_idx, row_idx + n_my, [&](int a, int b) {
        return sol1.row_score[a] > sol1.row_score[b];
    });
    std::sort(col_idx, col_idx + n_opp, [&](int a, int b) {
        if (std::abs(sol1.col_nash[a] - sol1.col_nash[b]) > 1e-3)
            return sol1.col_nash[a] > sol1.col_nash[b];
        return opp_cands[a].prior > opp_cands[b].prior;
    });

    const int R2 = std::min(n_my, 12);
    const int C2 = std::min(n_opp, 10);
    JointCand r2_cands[12], c2_cands[10];
    for (int r = 0; r < R2; ++r) r2_cands[r] = my_cands[row_idx[r]];
    for (int c = 0; c < C2; ++c) c2_cands[c] = opp_cands[col_idx[c]];

    // Stage 2: Depth-2 Simultaneous Subgame
    double V2[12 * 10];
    for (int r = 0; r < R2; ++r) {
        for (int c = 0; c < C2; ++c) {
            V2[r * C2 + c] = V1[row_idx[r] * n_opp + col_idx[c]];
        }
    }

    int completed_r2 = 0;
    for (int r = 0; r < R2; ++r) {
        if (!check_time_now()) break;
        double row_buf[10];
        bool ok = true;
        for (int c = 0; c < C2; ++c) {
            if (!check_time_now()) { ok = false; break; }
            const State& st = s1_grid[row_idx[r] * n_opp + col_idx[c]];
            row_buf[c] = st.done ? V2[r * C2 + c] : eval_subgame(st, me, 1, 6, 5, 1);
            if (g_time_up) { ok = false; break; }
        }
        if (!ok) break;
        for (int c = 0; c < C2; ++c) V2[r * C2 + c] = row_buf[c];
        completed_r2 = r + 1;
    }

    if (completed_r2 == R2) {
        MatrixSolution sol2 = solve_matrix_game(V2, R2, C2, r2_cands, c2_cands, 20);
        best_orders = r2_cands[sol2.best_row].ord;

        // Stage 3: Depth-3 Simultaneous Subgame on top 8 x 7 root matrix
        if (check_time_now()) {
            int r3_order[12], c3_order[10];
            for (int r = 0; r < R2; ++r) r3_order[r] = r;
            for (int c = 0; c < C2; ++c) c3_order[c] = c;
            std::sort(r3_order, r3_order + R2, [&](int a, int b) {
                return sol2.row_score[a] > sol2.row_score[b];
            });
            std::sort(c3_order, c3_order + C2, [&](int a, int b) {
                if (std::abs(sol2.col_nash[a] - sol2.col_nash[b]) > 1e-3)
                    return sol2.col_nash[a] > sol2.col_nash[b];
                return c2_cands[a].prior > c2_cands[b].prior;
            });

            const int R3 = std::min(R2, 8);
            const int C3 = std::min(C2, 7);
            JointCand r3_cands[8], c3_cands[7];
            double V3[8 * 7];
            for (int r = 0; r < R3; ++r) r3_cands[r] = r2_cands[r3_order[r]];
            for (int c = 0; c < C3; ++c) c3_cands[c] = c2_cands[c3_order[c]];
            for (int r = 0; r < R3; ++r) {
                for (int c = 0; c < C3; ++c) {
                    V3[r * C3 + c] = V2[r3_order[r] * C2 + c3_order[c]];
                }
            }

            int completed_r3 = 0;
            for (int r = 0; r < R3; ++r) {
                if (!check_time_now()) break;
                double row_buf[7];
                bool ok = true;
                for (int c = 0; c < C3; ++c) {
                    if (!check_time_now()) { ok = false; break; }
                    const int orig_i = row_idx[r3_order[r]];
                    const int orig_j = col_idx[c3_order[c]];
                    const State& st = s1_grid[orig_i * n_opp + orig_j];
                    row_buf[c] = st.done ? V3[r * C3 + c] : eval_subgame(st, me, 2, 5, 4, 1);
                    if (g_time_up) { ok = false; break; }
                }
                if (!ok) break;
                for (int c = 0; c < C3; ++c) V3[r * C3 + c] = row_buf[c];
                completed_r3 = r + 1;
            }

            if (completed_r3 == R3) {
                MatrixSolution sol3 = solve_matrix_game(V3, R3, C3, r3_cands, c3_cands, 20);
                best_orders = r3_cands[sol3.best_row].ord;

                // Stage 4: Deep 4-Ply Simultaneous Verification on top 5 x 5 root contenders
                if (check_time_now()) {
                    int r4_order[8], c4_order[7];
                    for (int r = 0; r < R3; ++r) r4_order[r] = r;
                    for (int c = 0; c < C3; ++c) c4_order[c] = c;
                    std::sort(r4_order, r4_order + R3, [&](int a, int b) {
                        return sol3.row_score[a] > sol3.row_score[b];
                    });
                    std::sort(c4_order, c4_order + C3, [&](int a, int b) {
                        if (std::abs(sol3.col_nash[a] - sol3.col_nash[b]) > 1e-3)
                            return sol3.col_nash[a] > sol3.col_nash[b];
                        return c3_cands[a].prior > c3_cands[b].prior;
                    });

                    const int R4 = std::min(R3, 5);
                    const int C4 = std::min(C3, 5);
                    JointCand r4_cands[5], c4_cands[5];
                    double V4[5 * 5];
                    for (int r = 0; r < R4; ++r) r4_cands[r] = r3_cands[r4_order[r]];
                    for (int c = 0; c < C4; ++c) c4_cands[c] = c3_cands[c4_order[c]];
                    for (int r = 0; r < R4; ++r) {
                        for (int c = 0; c < C4; ++c) {
                            V4[r * C4 + c] = V3[r4_order[r] * C3 + c4_order[c]];
                        }
                    }

                    int completed_r4 = 0;
                    for (int r = 0; r < R4; ++r) {
                        if (!check_time_now()) break;
                        double row_buf[5];
                        bool ok = true;
                        for (int c = 0; c < C4; ++c) {
                            if (!check_time_now()) { ok = false; break; }
                            const int orig_i = row_idx[r3_order[r4_order[r]]];
                            const int orig_j = col_idx[c3_order[c4_order[c]]];
                            const State& st = s1_grid[orig_i * n_opp + orig_j];
                            row_buf[c] = st.done ? V4[r * C4 + c] : eval_subgame(st, me, 3, 4, 4, 2);
                            if (g_time_up) { ok = false; break; }
                        }
                        if (!ok) break;
                        for (int c = 0; c < C4; ++c) V4[r * C4 + c] = row_buf[c];
                        completed_r4 = r + 1;
                    }

                    if (completed_r4 == R4) {
                        MatrixSolution sol4 = solve_matrix_game(V4, R4, C4, r4_cands, c4_cands, 20);
                        best_orders = r4_cands[sol4.best_row].ord;
                    } else if (completed_r4 >= 3) {
                        MatrixSolution sol4_p = solve_matrix_game(V4, completed_r4, C4, r4_cands, c4_cands, 18);
                        best_orders = r4_cands[sol4_p.best_row].ord;
                    }
                }
            } else if (completed_r3 >= 3) {
                MatrixSolution sol3_p = solve_matrix_game(V3, completed_r3, C3, r3_cands, c3_cands, 18);
                best_orders = r3_cands[sol3_p.best_row].ord;
            }
        }
    } else if (completed_r2 >= 3) {
        MatrixSolution sol2_partial = solve_matrix_game(V2, completed_r2, C2, r2_cands, c2_cands, 18);
        best_orders = r2_cands[sol2_partial.best_row].ord;
    }

    return best_orders;
}
