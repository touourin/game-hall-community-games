// High-performance multi-player (2-10p) Bomberman AI (v3)
// - Bitboard exact forward rules engine (zero-allocation, sub-microsecond)
// - Exact t_apocalypse playable-horizon alignment
// - Adversarial Voronoi Escape Shield + Long-Range Choke Interception
// - Collision-bounce memory & anti-deadlock symmetry breaking + 1-cell shrink alcove ban
// - Iterative-Deepening Simultaneous-Move 1v1 Combat & 3x3/5x5 Endgame Minimax Solver
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <queue>
#include <sstream>
#include <string>
#include <vector>

using namespace std;

static constexpr int MAX_N = 27;
static constexpr int MAX_CELLS = MAX_N * MAX_N; // 729
static constexpr int WORDS = 12;                // 12 * 64 = 768 >= 729
static constexpr int MAX_P = 12;
static constexpr int MAX_H = 16;

static const char DIR_CHARS[6] = "UDLRS";
static const int DX[5] = {0, 0, -1, 1, 0};
static const int DY[5] = {-1, 1, 0, 0, 0};

struct Bitboard {
    uint64_t w[WORDS]{};

    inline void clear() {
        for (int i = 0; i < WORDS; ++i) w[i] = 0;
    }
    inline bool test(int c) const {
        return (w[c >> 6] >> (c & 63)) & 1ULL;
    }
    inline void set(int c) {
        w[c >> 6] |= (1ULL << (c & 63));
    }
    inline void reset(int c) {
        w[c >> 6] &= ~(1ULL << (c & 63));
    }
    inline bool any() const {
        uint64_t acc = 0;
        for (int i = 0; i < WORDS; ++i) acc |= w[i];
        return acc != 0;
    }
    inline int count() const {
        int s = 0;
        for (int i = 0; i < WORDS; ++i) s += popcount(w[i]);
        return s;
    }
    inline Bitboard operator|(const Bitboard& o) const {
        Bitboard r;
        for (int i = 0; i < WORDS; ++i) r.w[i] = w[i] | o.w[i];
        return r;
    }
    inline Bitboard operator&(const Bitboard& o) const {
        Bitboard r;
        for (int i = 0; i < WORDS; ++i) r.w[i] = w[i] & o.w[i];
        return r;
    }
    inline Bitboard operator~() const {
        Bitboard r;
        for (int i = 0; i < WORDS; ++i) r.w[i] = ~w[i];
        return r;
    }
    inline Bitboard& operator|=(const Bitboard& o) {
        for (int i = 0; i < WORDS; ++i) w[i] |= o.w[i];
        return *this;
    }
    inline Bitboard& operator&=(const Bitboard& o) {
        for (int i = 0; i < WORDS; ++i) w[i] &= o.w[i];
        return *this;
    }
    inline Bitboard and_not(const Bitboard& o) const {
        Bitboard r;
        for (int i = 0; i < WORDS; ++i) r.w[i] = w[i] & ~o.w[i];
        return r;
    }
};

#ifndef PERSONA_AGGRO
#define PERSONA_AGGRO 1.0
#endif
#ifndef PERSONA_IDEAL_DIST_2P
#define PERSONA_IDEAL_DIST_2P 3
#endif
#ifndef PERSONA_CAUTION
#define PERSONA_CAUTION 1.0
#endif

// Game configuration (from INIT)
int N = 13, P = 2, ME = 0, LIMIT = 300, FUSE = 4, RANGE = 3, CAP = 2, FIRE = 2, SHRINK = 150, EVERY = 20;
int CELLS = 169;
int T = 0;

// Precomputed geometry tables
Bitboard valid_mask, not_col0_mask, not_colN1_mask;
Bitboard shrink_alive_mask[MAX_N];
Bitboard shrink_dead_mask[MAX_N];
int neighbor_cell[MAX_CELLS][5];
int ray_cell[MAX_CELLS][4][MAX_N];
int cell_x[MAX_CELLS], cell_y[MAX_CELLS], cell_edge[MAX_CELLS], cell_shrink_turn[MAX_CELLS];
int max_board_shrink_turn = 0;

inline int cell_id(int x, int y) { return y * N + x; }

inline Bitboard expand_neighbors(const Bitboard& b) {
    Bitboard u, d, l, r;
    r.w[0] = b.w[0] << 1;
    for (int i = 1; i < WORDS; ++i) r.w[i] = (b.w[i] << 1) | (b.w[i - 1] >> 63);
    r &= not_col0_mask;

    for (int i = 0; i < WORDS - 1; ++i) l.w[i] = (b.w[i] >> 1) | (b.w[i + 1] << 63);
    l.w[WORDS - 1] = b.w[WORDS - 1] >> 1;
    l &= not_colN1_mask;

    int sh = N, rsh = 64 - N;
    d.w[0] = b.w[0] << sh;
    for (int i = 1; i < WORDS; ++i) d.w[i] = (b.w[i] << sh) | (b.w[i - 1] >> rsh);
    d &= valid_mask;

    for (int i = 0; i < WORDS - 1; ++i) u.w[i] = (b.w[i] >> sh) | (b.w[i + 1] << rsh);
    u.w[WORDS - 1] = b.w[WORDS - 1] >> sh;
    return (u | d) | (l | r);
}

void init_geometry() {
    CELLS = N * N;
    valid_mask.clear();
    not_col0_mask.clear();
    not_colN1_mask.clear();
    for (int l = 0; l < MAX_N; ++l) {
        shrink_alive_mask[l].clear();
        shrink_dead_mask[l].clear();
    }
    max_board_shrink_turn = 0;
    for (int y = 0; y < N; ++y) {
        for (int x = 0; x < N; ++x) {
            int c = cell_id(x, y);
            cell_x[c] = x;
            cell_y[c] = y;
            int edge = min({x, y, N - 1 - x, N - 1 - y});
            cell_edge[c] = edge;
            cell_shrink_turn[c] = SHRINK + max(0, edge - 1) * EVERY;
            bool permanent_wall = (x == 0 || y == 0 || x == N - 1 || y == N - 1 || (x % 2 == 0 && y % 2 == 0));
            if (!permanent_wall) {
                max_board_shrink_turn = max(max_board_shrink_turn, cell_shrink_turn[c]);
            }
            valid_mask.set(c);
            if (x > 0) not_col0_mask.set(c);
            if (x < N - 1) not_colN1_mask.set(c);
            for (int l = 0; l < MAX_N; ++l) {
                if (edge > l) shrink_alive_mask[l].set(c);
                else shrink_dead_mask[l].set(c);
            }
            for (int d = 0; d < 5; ++d) {
                int nx = x + DX[d], ny = y + DY[d];
                if (nx >= 0 && ny >= 0 && nx < N && ny < N) neighbor_cell[c][d] = cell_id(nx, ny);
                else neighbor_cell[c][d] = -1;
            }
            for (int d = 0; d < 4; ++d) {
                for (int r = 0; r < MAX_N; ++r) {
                    int nx = x + DX[d] * r, ny = y + DY[d] * r;
                    if (nx >= 0 && ny >= 0 && nx < N && ny < N) ray_cell[c][d][r] = cell_id(nx, ny);
                    else ray_cell[c][d][r] = -1;
                }
            }
        }
    }
}

struct Player {
    int x = 0, y = 0, c = 0;
    int alive = 0;
    int death_turn = -1;
    long long kill_num = 0, kill_den = 1;
    double kill_pts = 0.0;
};

struct Bomb {
    int owner, c, at;
};

struct Flame {
    int c, end;
};

struct FlameSource {
    int c, owner, end;
};

vector<string> board_str;
Bitboard cur_open_bb, cur_crate_bb, cur_wall_bb;
array<Player, MAX_P> players;
vector<Bomb> bombs;
vector<Flame> flames;
vector<FlameSource> sources;

// Persistent cross-turn memory
array<int, MAX_P> prev_pos;
vector<int> recent_history;
bool first_turn_seen = false;
int last_turn_orig = -1;
int last_turn_want = -1;
int last_bounced_target = -1;
int bounce_streak = 0;
int recent_bounce_cell = -1;
int recent_bounce_count = 0;
int recent_bounce_turn = -100;

struct SchedBomb {
    int step_k;
    int owner;
    int c;
};

struct Forecast {
    int H = 0;
    array<Bitboard, MAX_H> open_before;
    array<Bitboard, MAX_H> occupied_before;
    array<Bitboard, MAX_H> enterable;
    array<Bitboard, MAX_H> safe_after;
    array<Bitboard, MAX_H> my_flame;
    array<Bitboard, MAX_H> opp_flame;
    array<int, MAX_H> my_active_bombs{};
    Bitboard all_destroyed_crates;
    Bitboard my_destroyed_crates;
};

static int scratch_at_idx[MAX_CELLS];
static bool scratch_at_init = false;

Forecast simulate_forecast_custom(
    int start_turn, int H,
    Bitboard open_bb, Bitboard crate_bb, Bitboard wall_bb,
    const Bomb* init_bs, int init_nb,
    const array<Bitboard, MAX_H>& init_lethal,
    const array<Bitboard, MAX_H>& init_my_f,
    const array<Bitboard, MAX_H>& init_opp_f,
    const SchedBomb* sched = nullptr, int n_sched = 0)
{
    if (!scratch_at_init) {
        fill(begin(scratch_at_idx), end(scratch_at_idx), -1);
        scratch_at_init = true;
    }
    Forecast out;
    out.H = H;
    out.all_destroyed_crates.clear();
    out.my_destroyed_crates.clear();

    array<Bitboard, MAX_H> lethal_flame;
    for (int k = 0; k < H; ++k) {
        lethal_flame[k] = init_lethal[k];
        out.my_flame[k] = init_my_f[k];
        out.opp_flame[k] = init_opp_f[k];
    }

    Bomb bs[48];
    int nb = min(48, init_nb);
    for (int i = 0; i < nb; ++i) bs[i] = init_bs[i];

    int range_lim = min(RANGE, MAX_N - 1);

    for (int k = 0; k < H; ++k) {
        int now = start_turn + k;
        if (now >= SHRINK && (now - SHRINK) % EVERY == 0) {
            int layer = min(MAX_N - 1, 1 + (now - SHRINK) / EVERY);
            const Bitboard& alive_m = shrink_alive_mask[layer];
            open_bb &= alive_m;
            crate_bb &= alive_m;
            wall_bb |= shrink_dead_mask[layer];
            lethal_flame[k] &= alive_m;
            out.my_flame[k] &= alive_m;
            out.opp_flame[k] &= alive_m;
            int w_nb = 0;
            for (int i = 0; i < nb; ++i) {
                if (!wall_bb.test(bs[i].c)) bs[w_nb++] = bs[i];
            }
            nb = w_nb;
        }

        Bitboard occ_bb;
        occ_bb.clear();
        int owner_cnt[MAX_P]{};
        for (int i = 0; i < nb; ++i) {
            occ_bb.set(bs[i].c);
            if (bs[i].owner >= 0 && bs[i].owner < P) owner_cnt[bs[i].owner]++;
        }
        for (int s = 0; s < n_sched; ++s) {
            if (sched[s].step_k == k) {
                int ow = sched[s].owner;
                int c = sched[s].c;
                if (ow >= 0 && ow < P && owner_cnt[ow] < CAP && open_bb.test(c) && !occ_bb.test(c) && nb < 48) {
                    bs[nb++] = {ow, c, now + FUSE};
                    occ_bb.set(c);
                    owner_cnt[ow]++;
                }
            }
        }

        out.open_before[k] = open_bb;
        out.occupied_before[k] = occ_bb;
        out.enterable[k] = open_bb.and_not(occ_bb);
        out.my_active_bombs[k] = owner_cnt[ME];

        int q[48], qh = 0, qt = 0;
        bool queued[48]{};
        bool exploded[48]{};
        for (int i = 0; i < nb; ++i) {
            scratch_at_idx[bs[i].c] = i;
            if (bs[i].at <= now || lethal_flame[k].test(bs[i].c)) {
                q[qt++] = i;
                queued[i] = true;
            }
        }

        if (qt > 0) {
            Bitboard hit_bb, my_hit_bb, opp_hit_bb;
            hit_bb.clear();
            my_hit_bb.clear();
            opp_hit_bb.clear();

            while (qh < qt) {
                int idx = q[qh++];
                if (exploded[idx]) continue;
                exploded[idx] = true;
                const Bomb& b = bs[idx];
                bool is_me = (b.owner == ME);
                hit_bb.set(b.c);
                if (is_me) my_hit_bb.set(b.c);
                else opp_hit_bb.set(b.c);

                for (int d = 0; d < 4; ++d) {
                    for (int r = 1; r <= range_lim; ++r) {
                        int nc = ray_cell[b.c][d][r];
                        if (nc < 0 || wall_bb.test(nc)) break;
                        hit_bb.set(nc);
                        if (is_me) my_hit_bb.set(nc);
                        else opp_hit_bb.set(nc);
                        if (crate_bb.test(nc)) break;
                        int other = scratch_at_idx[nc];
                        if (other >= 0) {
                            if (!queued[other]) {
                                queued[other] = true;
                                q[qt++] = other;
                            }
                            break;
                        }
                    }
                }
            }

            for (int i = 0; i < nb; ++i) scratch_at_idx[bs[i].c] = -1;
            int w_nb = 0;
            for (int i = 0; i < nb; ++i) {
                if (!exploded[i]) bs[w_nb++] = bs[i];
            }
            nb = w_nb;

            Bitboard destroyed = crate_bb & hit_bb;
            Bitboard my_destr = crate_bb & my_hit_bb;
            out.all_destroyed_crates |= destroyed;
            out.my_destroyed_crates |= my_destr;
            crate_bb = crate_bb.and_not(destroyed);
            open_bb |= destroyed;

            int max_fk = min(H, k + FIRE);
            for (int fk = k; fk < max_fk; ++fk) {
                lethal_flame[fk] |= hit_bb;
                out.my_flame[fk] |= my_hit_bb;
                out.opp_flame[fk] |= opp_hit_bb;
            }
        } else {
            for (int i = 0; i < nb; ++i) scratch_at_idx[bs[i].c] = -1;
        }

        out.safe_after[k] = open_bb.and_not(lethal_flame[k]);
    }
    return out;
}

Forecast simulate_forecast(int H, const SchedBomb* sched = nullptr, int n_sched = 0) {
    array<Bitboard, MAX_H> init_lethal, init_my_f, init_opp_f;
    for (int k = 0; k < H; ++k) {
        init_lethal[k].clear();
        init_my_f[k].clear();
        init_opp_f[k].clear();
    }
    for (const auto& f : flames) {
        int max_k = min(H - 1, f.end - T);
        for (int k = 0; k <= max_k; ++k) init_lethal[k].set(f.c);
    }
    for (const auto& s : sources) {
        int max_k = min(H - 1, s.end - T);
        for (int k = 0; k <= max_k; ++k) {
            if (s.owner == ME) init_my_f[k].set(s.c);
            else init_opp_f[k].set(s.c);
        }
    }
    return simulate_forecast_custom(
        T, H, cur_open_bb, cur_crate_bb, cur_wall_bb,
        bombs.data(), (int)bombs.size(),
        init_lethal, init_my_f, init_opp_f, sched, n_sched);
}

struct ReachInfo {
    int life = 0;
    int end_cnt = 0;
    Bitboard end_bb;
};

struct FullReach {
    int life = 0;
    int end_cnt = 0;
    array<Bitboard, MAX_H> at_step;
};

inline int step_terrain(const Forecast& fc, int k, int orig, int d) {
    if (d == 4) return orig;
    int nc = neighbor_cell[orig][d];
    if (nc >= 0 && fc.enterable[k].test(nc)) return nc;
    return orig;
}

ReachInfo reach_from(const Forecast& fc, int start_c, int start_k, int blocked_cell_k1 = -1) {
    ReachInfo res;
    res.end_bb.clear();
    if (start_c < 0) return res;
    if (start_k > 0) {
        if (!fc.safe_after[start_k - 1].test(start_c)) return res;
        res.life = start_k;
    }
    Bitboard curr;
    curr.clear();
    curr.set(start_c);

    for (int k = start_k; k < fc.H; ++k) {
        curr &= fc.open_before[k];
        if (!curr.any()) return res;
        Bitboard enter = fc.enterable[k];
        if (k == 1 && blocked_cell_k1 >= 0) enter.reset(blocked_cell_k1);
        Bitboard moved = expand_neighbors(curr) & enter;
        Bitboard next = (curr | moved) & fc.safe_after[k];
        if (!next.any()) return res;
        curr = next;
        res.life = k + 1;
    }
    res.end_bb = curr;
    res.end_cnt = curr.count();
    return res;
}

FullReach full_reach_from_0(const Forecast& fc, int start_c) {
    FullReach res;
    for (int k = 0; k < fc.H; ++k) res.at_step[k].clear();
    Bitboard curr;
    curr.clear();
    curr.set(start_c);
    for (int k = 0; k < fc.H; ++k) {
        curr &= fc.open_before[k];
        if (!curr.any()) break;
        Bitboard next = (curr | (expand_neighbors(curr) & fc.enterable[k])) & fc.safe_after[k];
        if (!next.any()) break;
        curr = next;
        res.at_step[k] = curr;
        res.life = k + 1;
    }
    if (res.life == fc.H && fc.H > 0) {
        res.end_cnt = res.at_step[fc.H - 1].count();
    }
    return res;
}

struct VoronoiEscape {
    int unsealed_life = 0;
    int unsealed_cnt = 0;
    int strict_life = 0;
    int strict_cnt = 0;
    bool strict_collinear_blastable = false;
    Bitboard strict_end_bb;
};

bool is_collinear_corridor_blastable(const Bitboard& bb, int cnt, const Bitboard& bomber_zone) {
    if (cnt <= 0 || cnt > 3 || !bomber_zone.any()) return false;
    int cells[3], n = 0;
    for (int wi = 0; wi < WORDS && n < 3; ++wi) {
        uint64_t bits = bb.w[wi];
        while (bits && n < 3) {
            int c = (wi << 6) + countr_zero(bits);
            cells[n++] = c;
            bits &= (bits - 1);
        }
    }
    bool same_x = true, same_y = true;
    for (int i = 1; i < n; ++i) {
        if (cell_x[cells[i]] != cell_x[cells[0]]) same_x = false;
        if (cell_y[cells[i]] != cell_y[cells[0]]) same_y = false;
    }
    if (!same_x && !same_y) return false;

    int range_lim = min(RANGE, MAX_N - 1);
    for (int d = 0; d < 4; ++d) {
        if (n > 1 && same_x && DX[d] != 0) continue;
        if (n > 1 && same_y && DY[d] != 0) continue;
        for (int r = 0; r <= range_lim; ++r) {
            int bc = (r == 0) ? cells[0] : ray_cell[cells[0]][d][r];
            if (bc < 0 || cur_wall_bb.test(bc)) break;
            if (bomber_zone.test(bc)) {
                bool covers_all = true;
                for (int i = 0; i < n; ++i) {
                    int dist = abs(cell_x[bc] - cell_x[cells[i]]) + abs(cell_y[bc] - cell_y[cells[i]]);
                    if (dist > range_lim) { covers_all = false; break; }
                    if (cell_x[bc] != cell_x[cells[i]] && cell_y[bc] != cell_y[cells[i]]) { covers_all = false; break; }
                }
                if (covers_all) return true;
            }
        }
    }
    return false;
}

VoronoiEscape analyze_voronoi_escape(const Forecast& fc, int runner_k0_dest, const Bitboard& blocker_k0_end, const Bitboard& bomber_k0_end) {
    VoronoiEscape out;
    out.strict_end_bb.clear();
    if (runner_k0_dest < 0 || !fc.safe_after[0].test(runner_k0_dest)) return out;

    out.unsealed_life = 1;
    out.strict_life = 1;

    Bitboard u_curr, s_curr;
    u_curr.clear(); u_curr.set(runner_k0_dest);
    s_curr.clear(); s_curr.set(runner_k0_dest);

    Bitboard blk_curr = blocker_k0_end;
    Bitboard bmb_curr = bomber_k0_end;
    Bitboard early_bomber_zone = bmb_curr;

    for (int k = 1; k < fc.H; ++k) {
        blk_curr &= fc.open_before[k];
        Bitboard blk_expand = expand_neighbors(blk_curr) & fc.enterable[k];
        Bitboard blk_next = (blk_curr | blk_expand) & fc.safe_after[k];

        if (k <= 2 && bmb_curr.any()) {
            bmb_curr &= fc.open_before[k];
            bmb_curr = (bmb_curr | (expand_neighbors(bmb_curr) & fc.enterable[k])) & fc.safe_after[k];
            early_bomber_zone |= bmb_curr;
        }

        if (u_curr.any()) {
            u_curr &= fc.open_before[k];
            if (u_curr.any()) {
                Bitboard u_enter = fc.enterable[k].and_not(blk_curr);
                u_curr = (u_curr | (expand_neighbors(u_curr) & u_enter)) & fc.safe_after[k];
                if (u_curr.any()) out.unsealed_life = k + 1;
            }
        }

        if (s_curr.any()) {
            s_curr &= fc.open_before[k];
            if (s_curr.any()) {
                Bitboard contested_or_occ = blk_curr | blk_expand;
                Bitboard s_enter = fc.enterable[k].and_not(contested_or_occ);
                s_curr = (s_curr | (expand_neighbors(s_curr) & s_enter)) & fc.safe_after[k];
                if (s_curr.any()) out.strict_life = k + 1;
            }
        }

        blk_curr = blk_next;
        if (!u_curr.any() && !s_curr.any()) break;
    }

    if (out.unsealed_life == fc.H) out.unsealed_cnt = u_curr.count();
    if (out.strict_life == fc.H) {
        out.strict_end_bb = s_curr;
        out.strict_cnt = s_curr.count();
        if (out.strict_cnt >= 1 && out.strict_cnt <= 3) {
            out.strict_collinear_blastable = is_collinear_corridor_blastable(s_curr, out.strict_cnt, early_bomber_zone);
        }
    }
    return out;
}

inline pair<int, int> resolve_2p_step(int orig_a, int want_a, int orig_b, int want_b) {
    if (want_a == want_b) return {orig_a, orig_b};
    if (want_a == orig_b && want_b == orig_a) return {want_a, want_b};
    int res_a = want_a, res_b = want_b;
    if (res_b == orig_b && res_a == orig_b) res_a = orig_a;
    if (res_a == orig_a && res_b == orig_a) res_b = orig_b;
    return {res_a, res_b};
}

// ============================================================================
// EXACT SIMULTANEOUS-MOVE 1v1 COMBAT & ENDGAME SOLVER (FIRE == 2)
// ============================================================================
struct DuelState {
    int turn = 0;
    int opp_id = 1;
    Bitboard open_bb, crate_bb, wall_bb;
    Bitboard flame_cur, flame_nxt;
    Bitboard my_f_cur, my_f_nxt;
    Bitboard opp_f_cur, opp_f_nxt;
    Bomb bs[8];
    int nb = 0;
    int my_c = 0, opp_c = 0;
    bool my_alive = true, opp_alive = true;
    double my_kpts = 0.0, opp_kpts = 0.0;
};

DuelState step_duel(const DuelState& st, int my_act, int opp_act) {
    DuelState nxt = st;
    int t = st.turn;
    int opp = st.opp_id;

    // 1. Shrink
    if (t >= SHRINK && (t - SHRINK) % EVERY == 0) {
        int layer = min(MAX_N - 1, 1 + (t - SHRINK) / EVERY);
        const Bitboard& alive_m = shrink_alive_mask[layer];
        nxt.open_bb &= alive_m;
        nxt.crate_bb &= alive_m;
        nxt.wall_bb |= shrink_dead_mask[layer];
        nxt.flame_cur &= alive_m;
        nxt.my_f_cur &= alive_m;
        nxt.opp_f_cur &= alive_m;
        int w_nb = 0;
        for (int i = 0; i < nxt.nb; ++i) {
            if (!nxt.wall_bb.test(nxt.bs[i].c)) nxt.bs[w_nb++] = nxt.bs[i];
        }
        nxt.nb = w_nb;
        if (nxt.my_alive && nxt.wall_bb.test(nxt.my_c)) nxt.my_alive = false;
        if (nxt.opp_alive && nxt.wall_bb.test(nxt.opp_c)) nxt.opp_alive = false;
    }

    // 2. Bomb placement
    Bitboard occ;
    occ.clear();
    int my_bcnt = 0, opp_bcnt = 0;
    for (int i = 0; i < nxt.nb; ++i) {
        occ.set(nxt.bs[i].c);
        if (nxt.bs[i].owner == ME) my_bcnt++;
        else if (nxt.bs[i].owner == opp) opp_bcnt++;
    }
    int my_d = my_act >> 1, my_pl = my_act & 1;
    int opp_d = opp_act >> 1, opp_pl = opp_act & 1;

    if (nxt.my_alive && my_pl && my_bcnt < CAP && !occ.test(nxt.my_c) && nxt.nb < 8) {
        nxt.bs[nxt.nb++] = {ME, nxt.my_c, t + FUSE};
        occ.set(nxt.my_c);
    }
    if (nxt.opp_alive && opp_pl && opp_bcnt < CAP && !occ.test(nxt.opp_c) && nxt.nb < 8) {
        nxt.bs[nxt.nb++] = {opp, nxt.opp_c, t + FUSE};
        occ.set(nxt.opp_c);
    }

    // 3. Movement
    Bitboard enter = nxt.open_bb.and_not(occ);
    auto step_one = [&](int c, int d) {
        if (d == 4) return c;
        int nc = neighbor_cell[c][d];
        return (nc >= 0 && enter.test(nc)) ? nc : c;
    };
    if (nxt.my_alive && nxt.opp_alive) {
        int mw = step_one(nxt.my_c, my_d);
        int ow = step_one(nxt.opp_c, opp_d);
        auto [mr, or_] = resolve_2p_step(nxt.my_c, mw, nxt.opp_c, ow);
        nxt.my_c = mr;
        nxt.opp_c = or_;
    } else if (nxt.my_alive) {
        nxt.my_c = step_one(nxt.my_c, my_d);
    } else if (nxt.opp_alive) {
        nxt.opp_c = step_one(nxt.opp_c, opp_d);
    }

    // 4. Explosions
    if (!scratch_at_init) {
        fill(begin(scratch_at_idx), end(scratch_at_idx), -1);
        scratch_at_init = true;
    }
    int q[8], qh = 0, qt = 0;
    bool queued[8]{}, exploded[8]{};
    for (int i = 0; i < nxt.nb; ++i) {
        scratch_at_idx[nxt.bs[i].c] = i;
        if (nxt.bs[i].at <= t || nxt.flame_cur.test(nxt.bs[i].c)) {
            q[qt++] = i;
            queued[i] = true;
        }
    }

    Bitboard hit_bb, my_hit, opp_hit;
    hit_bb.clear(); my_hit.clear(); opp_hit.clear();

    if (qt > 0) {
        int range_lim = min(RANGE, MAX_N - 1);
        while (qh < qt) {
            int idx = q[qh++];
            if (exploded[idx]) continue;
            exploded[idx] = true;
            const Bomb& b = nxt.bs[idx];
            bool is_me = (b.owner == ME);
            hit_bb.set(b.c);
            if (is_me) my_hit.set(b.c);
            else opp_hit.set(b.c);

            for (int d = 0; d < 4; ++d) {
                for (int r = 1; r <= range_lim; ++r) {
                    int nc = ray_cell[b.c][d][r];
                    if (nc < 0 || nxt.wall_bb.test(nc)) break;
                    hit_bb.set(nc);
                    if (is_me) my_hit.set(nc);
                    else opp_hit.set(nc);
                    if (nxt.crate_bb.test(nc)) break;
                    int other = scratch_at_idx[nc];
                    if (other >= 0) {
                        if (!queued[other]) {
                            queued[other] = true;
                            q[qt++] = other;
                        }
                        break;
                    }
                }
            }
        }
        for (int i = 0; i < nxt.nb; ++i) scratch_at_idx[nxt.bs[i].c] = -1;
        int w_nb = 0;
        for (int i = 0; i < nxt.nb; ++i) if (!exploded[i]) nxt.bs[w_nb++] = nxt.bs[i];
        nxt.nb = w_nb;

        Bitboard destr = nxt.crate_bb & hit_bb;
        nxt.crate_bb = nxt.crate_bb.and_not(destr);
        nxt.open_bb |= destr;

        nxt.flame_cur |= hit_bb;
        nxt.my_f_cur |= my_hit;
        nxt.opp_f_cur |= opp_hit;
    } else {
        for (int i = 0; i < nxt.nb; ++i) scratch_at_idx[nxt.bs[i].c] = -1;
    }

    // 5. Flame deaths & exact kill attribution
    if (nxt.my_alive && nxt.flame_cur.test(nxt.my_c)) {
        nxt.my_alive = false;
        if (nxt.opp_f_cur.test(nxt.my_c)) nxt.opp_kpts += 0.5;
    }
    if (nxt.opp_alive && nxt.flame_cur.test(nxt.opp_c)) {
        nxt.opp_alive = false;
        if (nxt.my_f_cur.test(nxt.opp_c)) nxt.my_kpts += 0.5;
    }

    // Advance flames to turn t + 1 (for FIRE == 2, flames created on t persist onto t + 1)
    nxt.flame_cur = st.flame_nxt | hit_bb;
    nxt.my_f_cur = st.my_f_nxt | my_hit;
    nxt.opp_f_cur = st.opp_f_nxt | opp_hit;
    nxt.flame_nxt.clear();
    nxt.my_f_nxt.clear();
    nxt.opp_f_nxt.clear();
    nxt.turn = t + 1;
    return nxt;
}

double eval_duel_terminal(const DuelState& st, double max_dead_score) {
    double my_surv = (st.my_alive == st.opp_alive) ? (P - 1.5) : (st.my_alive ? (P - 1.0) : (P - 2.0));
    double op_surv = (st.my_alive == st.opp_alive) ? (P - 1.5) : (st.opp_alive ? (P - 1.0) : (P - 2.0));
    double my_tot = my_surv + st.my_kpts;
    double op_tot = op_surv + st.opp_kpts;

    double v = 0.0;
    if (my_tot > op_tot + 1e-9) v += 50000.0;
    else if (my_tot < op_tot - 1e-9) v -= 50000.0;

    if (max_dead_score >= 0.0) {
        if (my_tot > max_dead_score + 1e-9) v += 12000.0;
        else if (my_tot < max_dead_score - 1e-9) v -= 12000.0;
    }
    if (st.my_alive && !st.opp_alive) v += 4000.0;
    else if (!st.my_alive && st.opp_alive) v -= 4000.0;

    // Faster win, slower loss
    int dt = st.turn - T;
    if (v > 0) v -= 15.0 * dt;
    else if (v < 0) v += 15.0 * dt;
    return v;
}

double eval_duel_leaf(const DuelState& st, double max_dead_score) {
    if (!st.my_alive || !st.opp_alive || st.turn >= LIMIT) {
        return eval_duel_terminal(st, max_dead_score);
    }
    int rem = max(0, min(LIMIT - st.turn, max_board_shrink_turn - st.turn));
    if (rem == 0) {
        // Next step t_apocalypse kills both to shrink simultaneously!
        DuelState end_st = st;
        end_st.my_alive = false;
        end_st.opp_alive = false;
        return eval_duel_terminal(end_st, max_dead_score);
    }
    int h = min(8, rem);
    array<Bitboard, MAX_H> il, im, io;
    for (int k = 0; k < h; ++k) { il[k].clear(); im[k].clear(); io[k].clear(); }
    il[0] = st.flame_cur; im[0] = st.my_f_cur; io[0] = st.opp_f_cur;
    if (h > 1) { il[1] = st.flame_nxt; im[1] = st.my_f_nxt; io[1] = st.opp_f_nxt; }

    Forecast fc = simulate_forecast_custom(
        st.turn, h, st.open_bb, st.crate_bb, st.wall_bb,
        st.bs, st.nb, il, im, io, nullptr, 0);

    ReachInfo mr = reach_from(fc, st.my_c, 0);
    ReachInfo or_ = reach_from(fc, st.opp_c, 0);

    bool m_ok = (mr.life == h);
    bool o_ok = (or_.life == h);
    if (m_ok && !o_ok) {
        return 42000.0 - 200.0 * or_.life + 15.0 * log(1.0 + mr.end_cnt);
    }
    if (!m_ok && o_ok) {
        return -42000.0 + 200.0 * mr.life - 15.0 * log(1.0 + or_.end_cnt);
    }
    if (!m_ok && !o_ok) {
        if (mr.life != or_.life) return (mr.life > or_.life) ? 35000.0 : -35000.0;
        return (st.my_kpts > st.opp_kpts) ? 10000.0 : (st.my_kpts < st.opp_kpts ? -10000.0 : 0.0);
    }

    int my_b = 0, op_b = 0;
    for (int i = 0; i < st.nb; ++i) {
        if (st.bs[i].owner == ME) my_b++;
        else if (st.bs[i].owner == st.opp_id) op_b++;
    }
    double val = 28.0 * (log(1.0 + mr.end_cnt) - log(1.0 + or_.end_cnt));
    val += 4.5 * (cell_edge[st.my_c] - cell_edge[st.opp_c]);
    val += 6.0 * ((CAP - my_b) - (CAP - op_b));
    return val;
}

int gen_duel_actions(const DuelState& st, bool for_me, int out_acts[10]) {
    int c = for_me ? st.my_c : st.opp_c;
    int owner = for_me ? ME : st.opp_id;
    int bcnt = 0;
    Bitboard occ;
    occ.clear();
    for (int i = 0; i < st.nb; ++i) {
        occ.set(st.bs[i].c);
        if (st.bs[i].owner == owner) bcnt++;
    }
    Bitboard alive_open = st.open_bb;
    if (st.turn >= SHRINK && (st.turn - SHRINK) % EVERY == 0) {
        int layer = min(MAX_N - 1, 1 + (st.turn - SHRINK) / EVERY);
        alive_open &= shrink_alive_mask[layer];
    }
    bool can_pl = (bcnt < CAP && !occ.test(c) && alive_open.test(c));
    Bitboard enter = alive_open.and_not(occ);

    int na = 0;
    // Order moves without bomb first, then with bomb
    for (int pl = 0; pl <= (can_pl ? 1 : 0); ++pl) {
        for (int d = 0; d < 5; ++d) {
            if (d != 4) {
                int nc = neighbor_cell[c][d];
                if (nc < 0 || !enter.test(nc)) continue; // identical to S
            }
            out_acts[na++] = (d << 1) | pl;
        }
    }
    if (na == 0) out_acts[na++] = (4 << 1) | 0;
    return na;
}

struct DuelTimer {
    chrono::steady_clock::time_point t0;
    double limit_ms;
    bool aborted = false;
    int nodes = 0;
    inline bool check_abort() {
        if ((++nodes & 15) == 0) {
            double ms = chrono::duration<double, milli>(chrono::steady_clock::now() - t0).count();
            if (ms >= limit_ms) aborted = true;
        }
        return aborted;
    }
};

double duel_maximin_rec(const DuelState& st, int depth, double alpha, double beta, double max_dead_score, DuelTimer& timer) {
    if (timer.check_abort()) return 0.0;
    if (depth <= 0 || !st.my_alive || !st.opp_alive || st.turn >= LIMIT || st.turn >= max_board_shrink_turn) {
        return eval_duel_leaf(st, max_dead_score);
    }

    int my_acts[10], opp_acts[10];
    int n_my = gen_duel_actions(st, true, my_acts);
    int n_op = gen_duel_actions(st, false, opp_acts);

    double best_my = -1e18;
    for (int i = 0; i < n_my; ++i) {
        double worst_vs_opp = 1e18;
        double sum_opp = 0.0;
        for (int j = 0; j < n_op; ++j) {
            DuelState nxt = step_duel(st, my_acts[i], opp_acts[j]);
            double v = duel_maximin_rec(nxt, depth - 1, alpha, worst_vs_opp, max_dead_score, timer);
            if (timer.aborted) return 0.0;
            worst_vs_opp = min(worst_vs_opp, v);
            sum_opp += v;
            if (worst_vs_opp <= alpha - 2500.0) break; // soft alpha cutoff
        }
        double blended = 0.88 * worst_vs_opp + 0.12 * (sum_opp / n_op);
        if (blended > best_my) best_my = blended;
        if (worst_vs_opp > alpha) alpha = worst_vs_opp;
        if (alpha >= beta) break;
    }
    return best_my;
}

double recent_visit_penalty(int c) {
    double pen = 0.0;
    int sz = (int)recent_history.size();
    for (int i = 0; i < sz; ++i) {
        if (recent_history[i] == c) {
            int age = sz - 1 - i;
            pen += 1.0 / (1.0 + 0.25 * age);
        }
    }
    return pen;
}

pair<int, int> decide_turn() {
    auto t_start = chrono::steady_clock::now();
    int alive_count = 0;
    for (int i = 0; i < P; ++i) if (players[i].alive) alive_count++;

    double time_budget_ms = (T == 0) ? 400.0 : (alive_count >= 7 ? 9.5 : (alive_count >= 4 ? 13.5 : 18.0));
    auto elapsed_ms = [&]() -> double {
        return chrono::duration<double, milli>(chrono::steady_clock::now() - t_start).count();
    };

    const Player& me = players[ME];
    int my_c = me.c;

    // Detect if our intended movement last turn was collision-bounced!
    if (!first_turn_seen) {
        prev_pos.fill(-1);
        first_turn_seen = true;
    } else {
        if (last_turn_orig >= 0 && last_turn_want >= 0 && last_turn_want != last_turn_orig && my_c == last_turn_orig) {
            if (last_turn_want == last_bounced_target) bounce_streak++;
            else {
                last_bounced_target = last_turn_want;
                bounce_streak = 1;
            }
            if (last_turn_want == recent_bounce_cell && T - recent_bounce_turn <= 4) {
                recent_bounce_count++;
            } else {
                recent_bounce_cell = last_turn_want;
                recent_bounce_count = 1;
            }
            recent_bounce_turn = T;
        } else {
            bounce_streak = 0;
            last_bounced_target = -1;
            if (my_c != last_turn_orig) {
                recent_bounce_cell = -1;
                recent_bounce_count = 0;
            }
        }
    }
    recent_history.push_back(my_c);
    if (recent_history.size() > 28) recent_history.erase(recent_history.begin());

    // CRITICAL FIX: Cap H at remaining playable turns before max_board_shrink_turn apocalypse!
    int playable_left = max(1, min(LIMIT - T, max_board_shrink_turn - T));
    int H = min(14, playable_left);

    Forecast fc_base = simulate_forecast(H, nullptr, 0);

    array<FullReach, MAX_P> base_reach;
    for (int i = 0; i < P; ++i) {
        if (players[i].alive) base_reach[i] = full_reach_from_0(fc_base, players[i].c);
    }

    int owner_bombs[MAX_P]{};
    int earliest_owner_explode[MAX_P];
    fill(begin(earliest_owner_explode), end(earliest_owner_explode), 999999);
    bool cell_has_bomb[MAX_CELLS]{};
    for (const auto& b : bombs) {
        if (b.owner >= 0 && b.owner < P) {
            owner_bombs[b.owner]++;
            earliest_owner_explode[b.owner] = min(earliest_owner_explode[b.owner], b.at);
        }
        cell_has_bomb[b.c] = true;
    }

    double max_dead_score = -1.0;
    for (int i = 0; i < P; ++i) {
        if (!players[i].alive && players[i].death_turn >= 0) {
            int higher = 0, tied = 0;
            for (int j = 0; j < P; ++j) {
                int stamp_j = players[j].alive ? (LIMIT + 1) : players[j].death_turn;
                if (stamp_j > players[i].death_turn) higher++;
                else if (stamp_j == players[i].death_turn) tied++;
            }
            int r = 1 + higher;
            double surv = double(P - r) - 0.5 * double(tied - 1);
            bool has_pending = (owner_bombs[i] > 0);
            if (!has_pending) {
                for (const auto& s : sources) if (s.owner == i && s.end >= T) { has_pending = true; break; }
            }
            double sc = surv + players[i].kill_pts + (has_pending ? 0.5 : 0.0);
            max_dead_score = max(max_dead_score, sc);
        }
    }

    array<int, MAX_CELLS> my_dist;
    array<int, MAX_CELLS> min_enemy_dist;
    array<int, MAX_CELLS> second_enemy_dist;
    my_dist.fill(9999);
    min_enemy_dist.fill(9999);
    second_enemy_dist.fill(9999);

    auto run_open_bfs = [&](int start_c, array<int, MAX_CELLS>& dist_out) {
        dist_out.fill(9999);
        int q[MAX_CELLS], qh = 0, qt = 0;
        dist_out[start_c] = 0;
        q[qt++] = start_c;
        while (qh < qt) {
            int c = q[qh++];
            int nd = dist_out[c] + 1;
            for (int d = 0; d < 4; ++d) {
                int nc = neighbor_cell[c][d];
                if (nc >= 0 && cur_open_bb.test(nc) && dist_out[nc] > nd) {
                    dist_out[nc] = nd;
                    q[qt++] = nc;
                }
            }
        }
    };

    run_open_bfs(my_c, my_dist);
    array<array<int, MAX_CELLS>, MAX_P> enemy_bfs;
    for (int i = 0; i < P; ++i) {
        if (i != ME && players[i].alive) {
            run_open_bfs(players[i].c, enemy_bfs[i]);
            for (int c = 0; c < CELLS; ++c) {
                int d = enemy_bfs[i][c];
                if (d < min_enemy_dist[c]) {
                    second_enemy_dist[c] = min_enemy_dist[c];
                    min_enemy_dist[c] = d;
                } else if (d < second_enemy_dist[c]) {
                    second_enemy_dist[c] = d;
                }
            }
        }
    }

    int my_comp_max_shrink = cell_shrink_turn[my_c];
    int my_comp_size = 0;
    for (int c = 0; c < CELLS; ++c) {
        if (my_dist[c] < 9999) {
            my_comp_size++;
            my_comp_max_shrink = max(my_comp_max_shrink, cell_shrink_turn[c]);
        }
    }
    bool sealed_from_final_zone = (my_comp_max_shrink < max_board_shrink_turn);

    array<int, MAX_CELLS> center_dijkstra;
    center_dijkstra.fill(99999);
    {
        using PII = pair<int, int>;
        priority_queue<PII, vector<PII>, greater<PII>> pq;
        for (int c = 0; c < CELLS; ++c) {
            if (!cur_wall_bb.test(c) && cell_shrink_turn[c] == max_board_shrink_turn) {
                center_dijkstra[c] = 0;
                pq.push({0, c});
            }
        }
        while (!pq.empty()) {
            auto [cost, c] = pq.top();
            pq.pop();
            if (cost > center_dijkstra[c]) continue;
            for (int d = 0; d < 4; ++d) {
                int nc = neighbor_cell[c][d];
                if (nc < 0 || cur_wall_bb.test(nc)) continue;
                int step_c = cur_open_bb.test(nc) ? 1 : (fc_base.all_destroyed_crates.test(nc) ? 2 : 6);
                if (cost + step_c < center_dijkstra[nc]) {
                    center_dijkstra[nc] = cost + step_c;
                    pq.push({cost + step_c, nc});
                }
            }
        }
    }

    array<int, MAX_CELLS> opp_crate_dijkstra;
    opp_crate_dijkstra.fill(99999);
    int sole_opp = -1;
    if (alive_count == 2) {
        for (int i = 0; i < P; ++i) if (i != ME && players[i].alive) sole_opp = i;
    }
    {
        using PII = pair<int, int>;
        priority_queue<PII, vector<PII>, greater<PII>> pq;
        for (int i = 0; i < P; ++i) {
            if (i != ME && players[i].alive) {
                opp_crate_dijkstra[players[i].c] = 0;
                pq.push({0, players[i].c});
            }
        }
        while (!pq.empty()) {
            auto [cost, c] = pq.top();
            pq.pop();
            if (cost > opp_crate_dijkstra[c]) continue;
            for (int d = 0; d < 4; ++d) {
                int nc = neighbor_cell[c][d];
                if (nc < 0 || cur_wall_bb.test(nc)) continue;
                int step_c = cur_open_bb.test(nc) ? 1 : (fc_base.all_destroyed_crates.test(nc) ? 2 : 6);
                if (cost + step_c < opp_crate_dijkstra[nc]) {
                    opp_crate_dijkstra[nc] = cost + step_c;
                    pq.push({cost + step_c, nc});
                }
            }
        }
    }

    int total_open_cells = cur_open_bb.count();
    int total_undoomed_crates = cur_crate_bb.and_not(fc_base.all_destroyed_crates).count();
    int closest_enemy_manhattan = 999, closest_enemy_graph = min_enemy_dist[my_c];
    vector<int> nearby_enemies;
    for (int i = 0; i < P; ++i) {
        if (i != ME && players[i].alive) {
            int md = abs(players[i].x - me.x) + abs(players[i].y - me.y);
            closest_enemy_manhattan = min(closest_enemy_manhattan, md);
            if (md <= 10) nearby_enemies.push_back(i);
        }
    }
    sort(nearby_enemies.begin(), nearby_enemies.end(), [&](int a, int b) {
        int da = abs(players[a].x - me.x) + abs(players[a].y - me.y);
        int db = abs(players[b].x - me.x) + abs(players[b].y - me.y);
        if (da != db) return da < db;
        return enemy_bfs[a][my_c] < enemy_bfs[b][my_c];
    });

    auto crate_blast_value_at = [&](int c) -> double {
        double val = 0.0;
        int range_lim = min(RANGE, MAX_N - 1);
        double base_per_crate = (alive_count == 2) ? 12.0 : (alive_count <= 4 ? 10.0 : 8.5);
        if (my_comp_size < 18) base_per_crate += 6.0;
        for (int d = 0; d < 4; ++d) {
            for (int r = 1; r <= range_lim; ++r) {
                int nc = ray_cell[c][d][r];
                if (nc < 0 || cur_wall_bb.test(nc)) break;
                if (cur_crate_bb.test(nc)) {
                    if (!fc_base.all_destroyed_crates.test(nc)) {
                        double cv = base_per_crate;
                        if (sealed_from_final_zone && center_dijkstra[nc] < center_dijkstra[c]) {
                            cv += 16.0;
                        } else if (center_dijkstra[nc] + 2 < center_dijkstra[c]) {
                            cv += 5.0;
                        }
                        if (alive_count == 2 && closest_enemy_graph >= 9999 && opp_crate_dijkstra[nc] < opp_crate_dijkstra[c]) {
                            cv += 14.0;
                        }
                        val += cv;
                    }
                    break;
                }
                if (cell_has_bomb[nc]) break;
            }
        }
        return val;
    };

    array<int, MAX_CELLS> static_open_deg{};
    array<double, MAX_CELLS> cell_intrinsic;
    array<double, MAX_CELLS> propagated_pot;
    cell_intrinsic.fill(-1e9);
    propagated_pot.fill(-1e9);

    int center_c = cell_id(N / 2, N / 2);
    bool has_single_throne = (N % 4 == 3);
    int throne_trigger_turn = has_single_throne ? (cell_shrink_turn[center_c] - EVERY) : -1;
    int star_shrink_turn = has_single_throne ? (throne_trigger_turn - EVERY) : -1;
    int next_global_shrink = (T < SHRINK) ? SHRINK : (SHRINK + ((T - SHRINK) / EVERY + 1) * EVERY);
    int turns_to_next_shrink = next_global_shrink - T;

    int center_occupant = -1;
    for (int i = 0; i < P; ++i) {
        if (players[i].alive && players[i].c == center_c) {
            center_occupant = i;
            break;
        }
    }

    {
        using PDI = pair<double, int>;
        priority_queue<PDI> pq;
        for (int c = 0; c < CELLS; ++c) {
            if (!cur_open_bb.test(c)) continue;
            int x = cell_x[c], y = cell_y[c];
            int until = cell_shrink_turn[c] - T;

            double v = 0.0;
            if (until <= 6) v -= 160.0;
            else if (until <= 16) v -= 4.5 * (17 - until);
            else if (until <= 30) v -= 1.0 * (31 - until);
            v += min(6.0, 0.75 * cell_edge[c]);

            // Crowded late-ring early inward migration: claim scarce interior seats BEFORE doorways clog!
            if (alive_count >= 3 && cell_shrink_turn[c] <= next_global_shrink && turns_to_next_shrink <= 20) {
                double crowd_mult = (total_open_cells <= 40) ? 3.2 : 1.5;
                v -= crowd_mult * (21 - turns_to_next_shrink);
            }

            int deg = 0, terrain_deg = 0;
            for (int d = 0; d < 4; ++d) {
                int nc = neighbor_cell[c][d];
                if (nc >= 0 && cur_open_bb.test(nc)) {
                    terrain_deg++;
                    if (!cell_has_bomb[nc]) deg++;
                }
            }
            static_open_deg[c] = terrain_deg;
            bool is_intersection = (x % 2 == 1 && y % 2 == 1);
            if (is_intersection) v += 2.2;
            if (deg >= 3) v += 2.8;

            double cbv = crate_blast_value_at(c);
            // CRITICAL: Ban empty degree-1 shrink-border coffins (e.g. (12,7) / (14,11) even-edge alcoves!)
            if (terrain_deg == 1 && cbv < 1e-6 && c != center_c) {
                if (until <= EVERY + 2) v -= 85.0;
                else if (min_enemy_dist[c] <= 8) v -= 32.0;
                else v -= 6.0;
            } else if (deg == 1 && cbv < 1e-6 && c != center_c) {
                v -= (min_enemy_dist[c] <= 7 ? 18.0 : 4.0);
            }

            double crate_weight = (closest_enemy_graph <= 5 && !sealed_from_final_zone && my_comp_size >= 20) ? 0.22 : 0.55;
            v += crate_weight * cbv;

            int ed1 = min_enemy_dist[c];
            int ed2 = second_enemy_dist[c];
            if (alive_count == 2) {
                bool score_leading_safe = (sole_opp >= 0 && players[ME].kill_pts > players[sole_opp].kill_pts + 1e-9 &&
                                           (P - 1.5 + players[ME].kill_pts) > max_dead_score + 1e-9);
                if (ed1 < 9999) {
                    int ideal_d = (owner_bombs[ME] < CAP && !score_leading_safe) ? PERSONA_IDEAL_DIST_2P : 5;
                    v += PERSONA_AGGRO * max(-18.0, 14.0 - 2.2 * abs(ed1 - ideal_d));
                } else if (opp_crate_dijkstra[c] < 99999) {
                    v -= 0.45 * opp_crate_dijkstra[c];
                }
            } else if (alive_count <= 4) {
                if (ed1 < 9999) {
                    v += PERSONA_AGGRO * max(-10.0, 7.0 - 1.3 * abs(ed1 - 4));
                }
                if (ed1 <= 5 && ed2 <= 5) v -= 13.0 * PERSONA_CAUTION;
            } else {
                if (ed1 < 9999) {
                    if (ed1 <= 2) v -= 9.0 * PERSONA_CAUTION;
                    else if (ed1 <= 6) v += 1.6 * min(ed1, 6);
                }
                if (ed1 <= 6 && ed2 <= 6) {
                    v -= (14.0 - ed1 - ed2) * 2.4 * PERSONA_CAUTION;
                }
            }

            // Invincible 5-cell Star Throne Strategy (3p, 5p, 8p where N % 4 == 3):
            // Claim (center, center) BEFORE star_shrink_turn locks the board into K_{1,4}!
            if (has_single_throne && T >= star_shrink_turn - 22) {
                if (T < star_shrink_turn) {
                    if (center_occupant == -1 || center_occupant == ME) {
                        if (c == center_c) {
                            v += (T >= star_shrink_turn - 6) ? 180.0 : (T >= star_shrink_turn - 14 ? 75.0 : 32.0);
                        } else if (is_intersection && abs(x - N / 2) <= 2 && abs(y - N / 2) <= 2) {
                            v += 16.0;
                        }
                    } else {
                        // An enemy is camping (center, center) while 5x5 is still open — position to bomb-dislodge them!
                        bool hits_center = (x == N / 2 && abs(y - N / 2) <= RANGE) || (y == N / 2 && abs(x - N / 2) <= RANGE);
                        if (hits_center && owner_bombs[ME] < CAP) v += 24.0;
                        else if (is_intersection && abs(x - N / 2) <= 2 && abs(y - N / 2) <= 2) v += 14.0;
                    }
                } else {
                    // Inside K_{1,4} star phase (star_shrink_turn <= T < throne_trigger_turn)
                    if (c == center_c) v += 220.0;
                }
            }

            if (sealed_from_final_zone && center_dijkstra[c] < 99999) {
                v -= 1.15 * center_dijkstra[c];
            }

            cell_intrinsic[c] = v;
            propagated_pot[c] = v;
            pq.push({v, c});
        }

        double step_decay = 1.35;
        while (!pq.empty()) {
            auto [v, c] = pq.top();
            pq.pop();
            if (v < propagated_pot[c] - 1e-9) continue;
            for (int d = 0; d < 4; ++d) {
                int nc = neighbor_cell[c][d];
                if (nc < 0 || !cur_open_bb.test(nc)) continue;
                double cost = cell_has_bomb[nc] ? 3.5 : step_decay;
                if (v - cost > propagated_pot[nc]) {
                    propagated_pot[nc] = v - cost;
                    pq.push({v - cost, nc});
                }
            }
        }
    }

    // Run Iterative-Deepening Simultaneous-Move 1v1 Combat & Endgame Solver when in 1v1 combat or <=20-cell arena!
    array<array<double, 2>, 5> duel_solver_bonus{};
    bool has_duel_solver = false;
    if (alive_count == 2 && sole_opp >= 0 && FIRE == 2 &&
        (total_open_cells <= 20 || abs(players[sole_opp].x - me.x) + abs(players[sole_opp].y - me.y) <= 4)) {

        DuelState root_ds;
        root_ds.turn = T;
        root_ds.opp_id = sole_opp;
        root_ds.open_bb = cur_open_bb;
        root_ds.crate_bb = cur_crate_bb;
        root_ds.wall_bb = cur_wall_bb;
        root_ds.flame_cur.clear(); root_ds.flame_nxt.clear();
        root_ds.my_f_cur.clear(); root_ds.my_f_nxt.clear();
        root_ds.opp_f_cur.clear(); root_ds.opp_f_nxt.clear();
        for (const auto& f : flames) {
            if (f.end >= T) root_ds.flame_cur.set(f.c);
            if (f.end >= T + 1) root_ds.flame_nxt.set(f.c);
        }
        for (const auto& s : sources) {
            if (s.end >= T) {
                if (s.owner == ME) root_ds.my_f_cur.set(s.c);
                else root_ds.opp_f_cur.set(s.c);
            }
            if (s.end >= T + 1) {
                if (s.owner == ME) root_ds.my_f_nxt.set(s.c);
                else root_ds.opp_f_nxt.set(s.c);
            }
        }
        root_ds.nb = min(8, (int)bombs.size());
        for (int i = 0; i < root_ds.nb; ++i) root_ds.bs[i] = bombs[i];
        root_ds.my_c = my_c;
        root_ds.opp_c = players[sole_opp].c;
        root_ds.my_alive = true;
        root_ds.opp_alive = true;
        root_ds.my_kpts = players[ME].kill_pts;
        root_ds.opp_kpts = players[sole_opp].kill_pts;

        int my_acts[10], opp_acts[10];
        int n_my = gen_duel_actions(root_ds, true, my_acts);
        int n_op = gen_duel_actions(root_ds, false, opp_acts);

        int max_target_depth = (total_open_cells <= 14) ? 4 : 3;
        DuelTimer dtimer{t_start, (T == 0 ? 60.0 : 3.5), false, 0};

        // Iterative deepening: depth = 2 .. max_target_depth (depth-1 transitions + depth-1 recursive plies)
        for (int depth = 2; depth <= max_target_depth; ++depth) {
            double mat[10][10]{};
            bool completed = true;
            for (int i = 0; i < n_my && completed; ++i) {
                for (int j = 0; j < n_op; ++j) {
                    DuelState nxt = step_duel(root_ds, my_acts[i], opp_acts[j]);
                    double v = duel_maximin_rec(nxt, depth - 1, -1e18, 1e18, max_dead_score, dtimer);
                    if (dtimer.aborted) { completed = false; break; }
                    mat[i][j] = v;
                }
            }
            if (!completed) break;

            // Identify rational opponent moves (opponent avoids guaranteed self-loss if opponent has a non-losing move)
            double opp_best_guarantee = -1e18;
            double opp_guar[10];
            for (int j = 0; j < n_op; ++j) {
                double worst_for_opp = -1e18; // max over i of mat[i][j] (since mat is ME's utility)
                for (int i = 0; i < n_my; ++i) worst_for_opp = max(worst_for_opp, mat[i][j]);
                opp_guar[j] = -worst_for_opp;
                opp_best_guarantee = max(opp_best_guarantee, opp_guar[j]);
            }
            bool opp_rational[10]{};
            int n_rat = 0;
            for (int j = 0; j < n_op; ++j) {
                if (opp_guar[j] >= opp_best_guarantee - 15000.0) {
                    opp_rational[j] = true;
                    n_rat++;
                }
            }

            for (int i = 0; i < n_my; ++i) {
                double all_worst = 1e18, rat_worst = 1e18, rat_sum = 0.0;
                for (int j = 0; j < n_op; ++j) {
                    all_worst = min(all_worst, mat[i][j]);
                    if (n_rat == 0 || opp_rational[j]) {
                        rat_worst = min(rat_worst, mat[i][j]);
                        rat_sum += mat[i][j];
                    }
                }
                double rat_avg = rat_sum / max(1, n_rat);
                double combined = 0.65 * rat_worst + 0.20 * all_worst + 0.15 * rat_avg;
                int d = my_acts[i] >> 1, pl = my_acts[i] & 1;
                duel_solver_bonus[d][pl] = combined;
            }
            has_duel_solver = true;
        }
    }

    bool can_place_now = (owner_bombs[ME] < CAP && !cell_has_bomb[my_c]);
    Forecast fc_place;
    if (can_place_now) {
        SchedBomb sb{0, ME, my_c};
        fc_place = simulate_forecast(H, &sb, 1);
    }

    array<Forecast, 2> fc_all_threats;
    for (int pl = 0; pl <= 1; ++pl) {
        if (pl == 1 && !can_place_now) continue;
        SchedBomb sbs[16];
        int n_sb = 0;
        if (pl == 1) sbs[n_sb++] = {0, ME, my_c};
        for (int e : nearby_enemies) {
            int ec = players[e].c;
            if (owner_bombs[e] < CAP && !cell_has_bomb[ec] && n_sb < 16) {
                sbs[n_sb++] = {0, e, ec};
            }
        }
        fc_all_threats[pl] = simulate_forecast(H, sbs, n_sb);
    }

    int n_indiv_threats = min((int)nearby_enemies.size(), 3);
    struct IndivThreat {
        int e;
        bool can_bomb_k0;
        Forecast fc_k0[2];
    };
    vector<IndivThreat> indiv_threats(n_indiv_threats);
    for (int ti = 0; ti < n_indiv_threats; ++ti) {
        int e = nearby_enemies[ti];
        indiv_threats[ti].e = e;
        bool cb = (owner_bombs[e] < CAP && !cell_has_bomb[players[e].c]);
        indiv_threats[ti].can_bomb_k0 = cb;
        if (cb) {
            for (int pl = 0; pl <= 1; ++pl) {
                if (pl == 1 && !can_place_now) continue;
                SchedBomb sbs[2];
                int ns = 0;
                if (pl == 1) sbs[ns++] = {0, ME, my_c};
                sbs[ns++] = {0, e, players[e].c};
                indiv_threats[ti].fc_k0[pl] = simulate_forecast(H, sbs, ns);
            }
        }
    }

    Forecast fc_my_k1_bomb[2][5];
    bool has_my_k1_bomb[2][5]{};
    if (!nearby_enemies.empty() && abs(players[nearby_enemies[0]].x - me.x) + abs(players[nearby_enemies[0]].y - me.y) <= 6) {
        for (int pl = 0; pl <= 1; ++pl) {
            if (pl == 1 && !can_place_now) continue;
            const Forecast& fc0 = (pl == 1) ? fc_place : fc_base;
            if (H >= 2 && fc0.my_active_bombs[1] < CAP) {
                for (int d = 0; d < 5; ++d) {
                    int dest = step_terrain(fc0, 0, my_c, d);
                    if (d != 4 && dest == my_c) continue;
                    if (!fc0.safe_after[0].test(dest) || fc0.occupied_before[1].test(dest)) continue;
                    SchedBomb sbs[2];
                    int ns = 0;
                    if (pl == 1) sbs[ns++] = {0, ME, my_c};
                    sbs[ns++] = {1, ME, dest};
                    fc_my_k1_bomb[pl][d] = simulate_forecast(H, sbs, ns);
                    has_my_k1_bomb[pl][d] = true;
                }
            }
        }
    }

    array<Bitboard, 2> all_enemies_k0_end;
    array<Bitboard, 2> bomber_enemies_k0_end;
    for (int pl = 0; pl <= 1; ++pl) {
        if (pl == 1 && !can_place_now) continue;
        const Forecast& fc0 = (pl == 1) ? fc_place : fc_base;
        all_enemies_k0_end[pl].clear();
        bomber_enemies_k0_end[pl].clear();
        for (int i = 0; i < P; ++i) {
            if (i == ME || !players[i].alive) continue;
            Bitboard e0; e0.clear();
            if (fc0.open_before[0].test(players[i].c)) e0.set(players[i].c);
            Bitboard e1 = (e0 | (expand_neighbors(e0) & fc0.enterable[0])) & fc0.safe_after[0];
            all_enemies_k0_end[pl] |= e1;
            if (owner_bombs[i] < CAP || earliest_owner_explode[i] <= T + 1) {
                bomber_enemies_k0_end[pl] |= e1;
            }
        }
    }

    array<VoronoiEscape, MAX_P> enemy_passive_voronoi;
    {
        Bitboard my_k0_stay; my_k0_stay.clear();
        if (fc_base.safe_after[0].test(my_c)) my_k0_stay.set(my_c);
        Bitboard my_bomber = (owner_bombs[ME] < CAP || earliest_owner_explode[ME] <= T + 1) ? my_k0_stay : Bitboard{};
        for (int e : nearby_enemies) {
            if (base_reach[e].life == H) {
                VoronoiEscape best_ve;
                for (int ed = 0; ed < 5; ++ed) {
                    int ew = step_terrain(fc_base, 0, players[e].c, ed);
                    if (ed != 4 && ew == players[e].c) continue;
                    VoronoiEscape ve = analyze_voronoi_escape(fc_base, ew, my_k0_stay, my_bomber);
                    if (ve.unsealed_life > best_ve.unsealed_life ||
                        (ve.unsealed_life == best_ve.unsealed_life && ve.strict_cnt > best_ve.strict_cnt)) {
                        best_ve = ve;
                    }
                }
                enemy_passive_voronoi[e] = best_ve;
            }
        }
    }

    ReachInfo stay_now_check = reach_from(fc_base, my_c, 1);
    bool in_active_danger = (!fc_base.safe_after[0].test(my_c) || stay_now_check.life < H);

    bool any_surviving_move = false;
    bool any_surviving_forced_kill = false;
    for (int pl = 0; pl <= 1; ++pl) {
        if (pl == 1 && !can_place_now) continue;
        const Forecast& fc = (pl == 1) ? fc_place : fc_base;
        for (int d = 0; d < 5; ++d) {
            int want = step_terrain(fc, 0, my_c, d);
            if (d != 4 && want == my_c) continue;
            if (reach_from(fc, want, 1).life == H) {
                any_surviving_move = true;
                if (alive_count == 2 && sole_opp >= 0) {
                    bool opp_lives = false;
                    for (int ed = 0; ed < 5; ++ed) {
                        int ew = step_terrain(fc, 0, players[sole_opp].c, ed);
                        auto [mr, er] = resolve_2p_step(my_c, want, players[sole_opp].c, ew);
                        if (reach_from(fc, mr, 1).life < H || reach_from(fc, er, 1).life == H) { opp_lives = true; break; }
                    }
                    if (!opp_lives) any_surviving_forced_kill = true;
                }
            }
        }
    }

    double best_score = -1e30;
    pair<int, int> best_action = {4, 0};

    for (int place = 0; place <= 1; ++place) {
        if (place == 1 && !can_place_now) continue;
        const Forecast& fc = (place == 1) ? fc_place : fc_base;
        ReachInfo reach_orig = reach_from(fc, my_c, 1);

        for (int d = 0; d < 5; ++d) {
            int want = step_terrain(fc, 0, my_c, d);
            if (d != 4 && want == my_c) continue;

            ReachInfo reach_want = (want == my_c) ? reach_orig : reach_from(fc, want, 1);

            bool forced_bounce = false;
            bool freely_blockable = false;
            bool contested_lightly = false;

            if (want != my_c) {
                for (int j = 0; j < P; ++j) {
                    if (j == ME || !players[j].alive) continue;
                    int pj = players[j].c;
                    int md_j_want = abs(players[j].x - cell_x[want]) + abs(players[j].y - cell_y[want]);
                    if (md_j_want > 1) continue;

                    bool j_survives_contesting = false;
                    for (int ed = 0; ed < 5; ++ed) {
                        int j_want = step_terrain(fc, 0, pj, ed);
                        auto [m_res, j_res] = resolve_2p_step(my_c, want, pj, j_want);
                        ReachInfo jr = reach_from(fc, j_res, 1);
                        bool j_ok = (jr.life == H);
                        if (m_res == my_c) {
                            bool j_doomed_anyway = (base_reach[j].life < H);
                            if (j_ok || j_doomed_anyway) j_survives_contesting = true;
                        }
                    }
                    bool j_has_non_want_safe = false;
                    bool j_want_is_safe = false;
                    for (int ed = 0; ed < 5; ++ed) {
                        int j_w = step_terrain(fc, 0, pj, ed);
                        if (reach_from(fc, j_w, 1).life == H) {
                            if (j_w == want) j_want_is_safe = true;
                            else j_has_non_want_safe = true;
                        }
                    }
                    if (j_want_is_safe && !j_has_non_want_safe && pj != want) {
                        forced_bounce = true;
                    }
                    if (j_survives_contesting) freely_blockable = true;
                    contested_lightly = true;
                }
                // Empirical bounce observation: if we bounced trying to enter `want` from an outer degree-1 shrinking alcove,
                // treat repeating `want` immediately as a forced bounce so `Stay` (yielding 1 turn to clear the doorway) can win!
                if (bounce_streak > 0 && want == last_bounced_target && want != center_c &&
                    static_open_deg[my_c] == 1 && cell_shrink_turn[my_c] <= next_global_shrink &&
                    turns_to_next_shrink >= 3 && turns_to_next_shrink <= 15) {
                    int min_rival_id = 999;
                    for (int j = 0; j < P; ++j) {
                        if (j != ME && players[j].alive &&
                            abs(players[j].x - cell_x[want]) + abs(players[j].y - cell_y[want]) <= 1) {
                            min_rival_id = min(min_rival_id, j);
                        }
                    }
                    if (recent_bounce_count <= 1 || (min_rival_id < 999 && ME > min_rival_id)) {
                        forced_bounce = true;
                    }
                }
            }

            int expected_dest = forced_bounce ? my_c : want;
            const ReachInfo& eff_reach = forced_bounce ? reach_orig : reach_want;
            bool my_survives = (eff_reach.life == H);

            double score = 0.0;

            bool verified_1v1_kamikaze_win = false;
            if (!my_survives && alive_count == 2 && sole_opp >= 0 &&
                !any_surviving_forced_kill &&
                !(any_surviving_move && base_reach[sole_opp].life < H)) {

                int my_die_k = eff_reach.life;
                const Forecast& fc_check_opp = (indiv_threats.size() > 0 && indiv_threats[0].e == sole_opp && indiv_threats[0].can_bomb_k0)
                                               ? indiv_threats[0].fc_k0[place] : fc;

                bool opp_could_credit_us = true;
                if (my_die_k == 0) {
                    if (!fc_check_opp.open_before[0].test(expected_dest)) opp_could_credit_us = false;
                    else opp_could_credit_us = fc_check_opp.opp_flame[0].test(expected_dest);
                } else if (!any_surviving_move || T >= max_board_shrink_turn - 8 ||
                           (owner_bombs[sole_opp] >= CAP && earliest_owner_explode[sole_opp] > T + my_die_k)) {
                    if (owner_bombs[sole_opp] >= CAP && earliest_owner_explode[sole_opp] > T + my_die_k && !fc.opp_flame[my_die_k].any()) {
                        opp_could_credit_us = false;
                    }
                }

                if (!opp_could_credit_us || !any_surviving_move) {
                    bool all_opp_die_in_time = true;
                    bool all_tie_give_us_lead = true;
                    for (int ed = 0; ed < 5; ++ed) {
                        int ow = step_terrain(fc, 0, players[sole_opp].c, ed);
                        auto [m_r, o_r] = resolve_2p_step(my_c, want, players[sole_opp].c, ow);
                        if (m_r != expected_dest) { all_opp_die_in_time = false; break; }
                        FullReach or_full;
                        for (int k = 0; k < H; ++k) or_full.at_step[k].clear();
                        int o_life = 0;
                        if (fc.safe_after[0].test(o_r)) {
                            o_life = 1;
                            Bitboard oc; oc.clear(); oc.set(o_r);
                            or_full.at_step[0] = oc;
                            for (int k = 1; k < H; ++k) {
                                oc &= fc.open_before[k];
                                if (!oc.any()) break;
                                Bitboard on = (oc | (expand_neighbors(oc) & fc.enterable[k])) & fc.safe_after[k];
                                if (!on.any()) break;
                                oc = on;
                                or_full.at_step[k] = oc;
                                o_life = k + 1;
                            }
                        }
                        if (o_life > my_die_k) { all_opp_die_in_time = false; break; }
                        if (o_life == my_die_k) {
                            Bitboard opp_death_candidates;
                            opp_death_candidates.clear();
                            if (my_die_k == 0) {
                                opp_death_candidates.set(o_r);
                            } else {
                                Bitboard prev = or_full.at_step[my_die_k - 1] & fc.open_before[my_die_k];
                                if (or_full.at_step[my_die_k - 1].and_not(fc.open_before[my_die_k]).any()) {
                                    double my_sc = (P - 2 + 0.5) + players[ME].kill_pts;
                                    double op_sc = (P - 2 + 0.5) + players[sole_opp].kill_pts + (opp_could_credit_us ? 0.5 : 0.0);
                                    if (!(my_sc > op_sc + 1e-9 && my_sc > max_dead_score + 1e-9)) {
                                        all_tie_give_us_lead = false;
                                        break;
                                    }
                                }
                                opp_death_candidates = prev | (expand_neighbors(prev) & fc.enterable[my_die_k]);
                            }
                            bool guaranteed_my_kill_credit = (!opp_death_candidates.and_not(fc.my_flame[my_die_k]).any()) && opp_death_candidates.any();
                            double my_final = (P - 2 + 0.5) + players[ME].kill_pts + (guaranteed_my_kill_credit ? 0.5 : 0.0);
                            double op_final = (P - 2 + 0.5) + players[sole_opp].kill_pts + (opp_could_credit_us ? 0.5 : 0.0);
                            if (!(my_final > op_final + 1e-9 && my_final > max_dead_score + 1e-9)) {
                                all_tie_give_us_lead = false;
                                break;
                            }
                        } else {
                            double my_final = (P - 1.0) + players[ME].kill_pts;
                            double op_final = (P - 2.0) + players[sole_opp].kill_pts + (opp_could_credit_us ? 0.5 : 0.0);
                            if (!(my_final > op_final + 1e-9 && my_final > max_dead_score + 1e-9)) {
                                all_tie_give_us_lead = false;
                                break;
                            }
                        }
                    }
                    if (all_opp_die_in_time && all_tie_give_us_lead) {
                        verified_1v1_kamikaze_win = true;
                    }
                }
            }

            if (verified_1v1_kamikaze_win) {
                score = H * 100000.0 + 3500.0;
                if (has_duel_solver) score += 0.35 * duel_solver_bonus[d][place];
                if (score > best_score) {
                    best_score = score;
                    best_action = {d, place};
                }
                continue;
            }

            score = eff_reach.life * 100000.0;

            if (!my_survives) {
                int my_die_k = eff_reach.life;
                int my_die_turn = T + my_die_k;
                for (int e : nearby_enemies) {
                    int e_max_l = 0;
                    Bitboard e_die_cells;
                    e_die_cells.clear();
                    for (int ed = 0; ed < 5; ++ed) {
                        int ew = step_terrain(fc, 0, players[e].c, ed);
                        auto [mr, er] = resolve_2p_step(my_c, want, players[e].c, ew);
                        ReachInfo eri = reach_from(fc, er, 1);
                        e_max_l = max(e_max_l, eri.life);
                        e_die_cells.set(er);
                    }
                    if (T + e_max_l < my_die_turn) {
                        score += 2500.0;
                    } else if (T + e_max_l == my_die_turn) {
                        score += 1200.0;
                        if (my_die_k < H && place == 1 && (fc.my_flame[my_die_k].any() && !fc_base.my_flame[my_die_k].any())) {
                            score += 1800.0; // harvest kill-shares in unavoidable multi-player apocalypse!
                        }
                    }
                }
                if (my_die_k < H && !fc.opp_flame[my_die_k].test(expected_dest)) {
                    score += 450.0; // deny opponents kill-credit on our death
                }
                if (place == 1) score += 60.0;
                score += eff_reach.end_cnt * 2.0;
                if (has_duel_solver) score += 0.35 * duel_solver_bonus[d][place];
                if (score > best_score) {
                    best_score = score;
                    best_action = {d, place};
                }
                continue;
            }

            // === SURVIVING ACTION (eff_reach.life == H) ===

            // Asymmetric Anti-Deadlock Doorway-Yield Protocol!
            // ONLY yield for 1 turn when trapped inside a degree-1 outer shrinking alcove (with >= 3 turns left before shrink),
            // NEVER yield the center throne, NEVER yield on the last 2 turns before shrink, and NEVER yield when already inside!
            if (bounce_streak > 0 && want == last_bounced_target) {
                if (reach_orig.life < H) {
                    // Staying at my_c risks death: strongly prefer any OTHER safe neighbor!
                    score -= 22000.0 * min(3, bounce_streak);
                } else if (want != center_c &&
                           static_open_deg[my_c] == 1 &&
                           cell_shrink_turn[my_c] <= next_global_shrink &&
                           turns_to_next_shrink >= 3 && turns_to_next_shrink <= 15) {
                    int min_rival_id = 999;
                    for (int j = 0; j < P; ++j) {
                        if (j != ME && players[j].alive &&
                            abs(players[j].x - cell_x[want]) + abs(players[j].y - cell_y[want]) <= 1) {
                            min_rival_id = min(min_rival_id, j);
                        }
                    }
                    bool should_yield = (recent_bounce_count <= 1) || (min_rival_id < 999 && ME > min_rival_id);
                    if (should_yield) score -= 3600.0;
                } else {
                    score -= 48.0 * bounce_streak;
                }
            }

            // Never step into an empty degree-1 shrink-border coffin when an enemy is nearby!
            if (expected_dest != my_c && static_open_deg[expected_dest] == 1 &&
                crate_blast_value_at(expected_dest) < 1e-6 && expected_dest != center_c &&
                closest_enemy_manhattan <= 8) {
                if (cell_shrink_turn[expected_dest] - T <= EVERY + 2) score -= 4500.0;
                else score -= 350.0;
            }

            // Integrate Exact Simultaneous-Move DuelSolver verdict!
            if (has_duel_solver) {
                double dsb = duel_solver_bonus[d][place];
                // Clamp so DuelSolver strongly guides multi-turn checkmates & trap avoidance without exceeding hard H*100000 tier
                score += clamp(dsb * 0.85, -44000.0, 44000.0);
            }

            // 2a. Immediate k=0 body-block bounce vulnerability
            if (freely_blockable && reach_orig.life < H) {
                score -= 46000.0 + 1500.0 * (H - reach_orig.life);
            } else if (contested_lightly && want != my_c) {
                if (reach_orig.life < H) score -= 9000.0;
                else score -= 1.2;
            }

            // 2b. Universal Multi-Turn Adversarial Voronoi Escape Shield
            VoronoiEscape my_ve = analyze_voronoi_escape(fc, expected_dest, all_enemies_k0_end[place], bomber_enemies_k0_end[place]);
            bool voronoi_trapped = false;
            if (my_ve.unsealed_life < H) {
                voronoi_trapped = true;
                score -= (place == 1 ? 42000.0 : 33000.0) + 900.0 * (H - my_ve.unsealed_life);
            } else if (my_ve.strict_life < H) {
                voronoi_trapped = true;
                score -= (place == 1 ? 31000.0 : 22000.0) + 600.0 * (H - my_ve.strict_life);
            } else if (my_ve.strict_collinear_blastable) {
                voronoi_trapped = true;
                score -= (place == 1 ? 28000.0 : 19000.0);
            } else {
                score += 7.5 * PERSONA_CAUTION * log(1.0 + my_ve.strict_cnt);
            }

            // 2c. Individual closest enemy k=0 bomb + body-block & k=1 step-to-choke + bomb/block
            int min_cautious_cnt = eff_reach.end_cnt;
            bool killed_by_single_k0 = false;
            int worst_k0_life = H;
            bool killed_by_single_k1 = false;

            for (int ti = 0; ti < n_indiv_threats; ++ti) {
                int e = indiv_threats[ti].e;
                int ec = players[e].c;
                bool enemy_desperate_or_kamikaze_viable = (base_reach[e].life < H) ||
                    (alive_count == 2 && players[e].kill_pts + 0.5 >= players[ME].kill_pts - 1e-9);

                if (indiv_threats[ti].can_bomb_k0) {
                    const Forecast& tfc = indiv_threats[ti].fc_k0[place];
                    int worst_my_life_vs_e = H;
                    int worst_my_cnt_vs_e = 999;
                    bool e_has_credible_attack = false;

                    for (int ed = 0; ed < 5; ++ed) {
                        int ew = step_terrain(tfc, 0, ec, ed);
                        if (ed != 4 && ew == ec) continue;
                        auto [mr, er] = resolve_2p_step(my_c, want, ec, ew);
                        ReachInfo er_info = reach_from(tfc, er, 1);
                        if (er_info.life == H || enemy_desperate_or_kamikaze_viable) {
                            e_has_credible_attack = true;
                            int blk1 = (H >= 2 && tfc.safe_after[1].test(er) && reach_from(tfc, er, 2).life == H) ? er : -1;
                            ReachInfo mr_info = reach_from(tfc, mr, 1, blk1);
                            if (mr_info.life < worst_my_life_vs_e) {
                                worst_my_life_vs_e = mr_info.life;
                                worst_my_cnt_vs_e = mr_info.end_cnt;
                            } else if (mr_info.life == worst_my_life_vs_e) {
                                worst_my_cnt_vs_e = min(worst_my_cnt_vs_e, mr_info.end_cnt);
                            }
                        }
                    }
                    if (e_has_credible_attack) {
                        min_cautious_cnt = min(min_cautious_cnt, worst_my_cnt_vs_e);
                        if (worst_my_life_vs_e < H) {
                            killed_by_single_k0 = true;
                            worst_k0_life = min(worst_k0_life, worst_my_life_vs_e);
                        }
                    }
                }

                int md_dest_e = abs(players[e].x - cell_x[expected_dest]) + abs(players[e].y - cell_y[expected_dest]);
                if (!killed_by_single_k0 && !has_duel_solver && ti < 2 && md_dest_e <= 5 && H >= 3 && elapsed_ms() < time_budget_ms * 0.72) {
                    for (int ed = 0; ed < 5; ++ed) {
                        int ew = step_terrain(fc, 0, ec, ed);
                        if (ed != 4 && ew == ec) continue;
                        auto [mr, er] = resolve_2p_step(my_c, want, ec, ew);
                        if (mr != expected_dest) continue;
                        if (!fc.safe_after[0].test(er)) continue;
                        if (abs(cell_x[er] - cell_x[expected_dest]) + abs(cell_y[er] - cell_y[expected_dest]) > 3) continue;

                        if (owner_bombs[e] < CAP && !fc.occupied_before[1].test(er)) {
                            SchedBomb sbs[2];
                            int ns = 0;
                            if (place == 1) sbs[ns++] = {0, ME, my_c};
                            sbs[ns++] = {1, e, er};
                            Forecast fc1 = simulate_forecast(H, sbs, ns);
                            bool enemy_can_live = (reach_from(fc1, er, 1).life == H) || enemy_desperate_or_kamikaze_viable;
                            if (enemy_can_live) {
                                bool e_can_stay_er = fc1.safe_after[1].test(er) && (reach_from(fc1, er, 2).life == H);
                                bool we_have_escape = false;
                                for (int md1 = 0; md1 < 5; ++md1) {
                                    int mw1 = step_terrain(fc1, 1, expected_dest, md1);
                                    if (e_can_stay_er && mw1 == er) mw1 = expected_dest;
                                    if (reach_from(fc1, mw1, 2).life == H) {
                                        we_have_escape = true;
                                        break;
                                    }
                                }
                                if (!we_have_escape) {
                                    killed_by_single_k1 = true;
                                    break;
                                }
                            }
                        }
                    }
                }
            }

            if (killed_by_single_k0) {
                score -= 39000.0 + 1200.0 * (H - worst_k0_life);
            } else if (killed_by_single_k1) {
                score -= 21000.0;
            }

            // 2d. All-nearby-enemies simultaneous k=0 bombs check
            ReachInfo reach_all_t = reach_from(fc_all_threats[place], expected_dest, 1);
            if (reach_all_t.life < H) {
                score -= (killed_by_single_k0 ? 1500.0 : 15000.0) + 500.0 * (H - reach_all_t.life);
            } else {
                score += 4.5 * PERSONA_CAUTION * log(1.0 + reach_all_t.end_cnt);
            }

            score += 13.0 * log(1.0 + eff_reach.end_cnt) + 6.0 * log(1.0 + max(0, min_cautious_cnt));
            if (eff_reach.end_cnt == 1) score -= 450.0;
            else if (eff_reach.end_cnt == 2) score -= 120.0;
            else if (eff_reach.end_cnt == 3) score -= 35.0;

            bool self_completely_secure = (!voronoi_trapped && !killed_by_single_k0 && !killed_by_single_k1 && !(freely_blockable && reach_orig.life < H));

            // 3. Offensive Tactics
            double aggro_scale = PERSONA_AGGRO * ((alive_count == 2) ? 1.0 : (alive_count <= 4 ? 0.70 : 0.45));
            int can_hold_dest_k1 = (H >= 2 && fc.safe_after[1].test(expected_dest) && reach_from(fc, expected_dest, 2).life == H) ? expected_dest : -1;

            Bitboard my_k0_dest_bb; my_k0_dest_bb.clear(); my_k0_dest_bb.set(expected_dest);
            bool i_have_bomb_soon = (fc.my_active_bombs[min(1, H - 1)] < CAP || earliest_owner_explode[ME] <= T + 1);
            Bitboard my_bomber_bb = i_have_bomb_soon ? my_k0_dest_bb : Bitboard{};

            for (int ti = 0; ti < (int)nearby_enemies.size(); ++ti) {
                int e = nearby_enemies[ti];
                int ec = players[e].c;
                bool e_was_alive = (base_reach[e].life == H && base_reach[e].end_cnt > 0);

                if (e_was_alive) {
                    int surviving_ed_cnt = 0;
                    int best_e_end_cnt = 0;
                    int max_e_life = 0;
                    array<int, 5> e_land_cells;
                    array<bool, 5> ed_survives{};

                    for (int ed = 0; ed < 5; ++ed) {
                        int ew = step_terrain(fc, 0, ec, ed);
                        auto [mr, er] = resolve_2p_step(my_c, want, ec, ew);
                        e_land_cells[ed] = er;
                        int blk = (mr == expected_dest) ? can_hold_dest_k1 : -1;
                        ReachInfo eri = reach_from(fc, er, 1, blk);
                        max_e_life = max(max_e_life, eri.life);
                        if (eri.life == H) {
                            ed_survives[ed] = true;
                            surviving_ed_cnt++;
                            best_e_end_cnt = max(best_e_end_cnt, eri.end_cnt);
                        }
                    }

                    if (surviving_ed_cnt == 0) {
                        bool my_flame_present = fc.my_flame[min(H - 1, max_e_life)].any();
                        score += my_flame_present ? 10500.0 : 8800.0;
                        if (reach_from(fc, ec, 0).life < H) {
                            int dist_after = abs(cell_x[expected_dest] - players[e].x) + abs(cell_y[expected_dest] - players[e].y);
                            score += min(3, dist_after) * 25.0;
                        }
                    } else {
                        double frac_cut = max(0.0, 1.0 - double(best_e_end_cnt) / double(max(1, base_reach[e].end_cnt)));
                        if (place == 1) {
                            score += aggro_scale * (28.0 * frac_cut);
                            if (best_e_end_cnt <= 3 && base_reach[e].end_cnt >= 5) score += aggro_scale * 140.0;
                            if (surviving_ed_cnt == 1 && base_reach[e].end_cnt >= 4) score += aggro_scale * 95.0;
                        } else {
                            score += aggro_scale * (10.0 * frac_cut);
                        }

                        if (self_completely_secure && ti < 2) {
                            VoronoiEscape best_eve;
                            int seen_er[5], n_seen = 0;
                            for (int ed = 0; ed < 5; ++ed) {
                                if (!ed_survives[ed]) continue;
                                int er = e_land_cells[ed];
                                bool dup = false;
                                for (int s = 0; s < n_seen; ++s) if (seen_er[s] == er) { dup = true; break; }
                                if (dup) continue;
                                seen_er[n_seen++] = er;
                                VoronoiEscape eve = analyze_voronoi_escape(fc, er, my_k0_dest_bb, my_bomber_bb);
                                if (eve.unsealed_life > best_eve.unsealed_life ||
                                    (eve.unsealed_life == best_eve.unsealed_life && eve.strict_life > best_eve.strict_life) ||
                                    (eve.unsealed_life == best_eve.unsealed_life && eve.strict_life == best_eve.strict_life && eve.strict_cnt > best_eve.strict_cnt)) {
                                    best_eve = eve;
                                }
                            }
                            const VoronoiEscape& pve = enemy_passive_voronoi[e];
                            if (best_eve.unsealed_life < H && (pve.unsealed_life == H || place == 1)) {
                                score += aggro_scale * 2200.0;
                            } else if (best_eve.strict_life < H && (pve.strict_life == H || place == 1)) {
                                score += aggro_scale * 1150.0;
                            } else if (best_eve.strict_collinear_blastable && (!pve.strict_collinear_blastable || place == 1)) {
                                score += aggro_scale * 900.0;
                            }
                        }

                        int md_now = abs(players[e].x - me.x) + abs(players[e].y - me.y);
                        if (self_completely_secure && !has_duel_solver && ti < 2 && md_now <= 5 && H >= 3 && elapsed_ms() < time_budget_ms * 0.85) {
                            int trapped_branches = 0;
                            int total_surv_branches = 0;
                            int seen_er[5], n_seen = 0;
                            for (int ed = 0; ed < 5; ++ed) {
                                if (!ed_survives[ed]) continue;
                                int er = e_land_cells[ed];
                                bool dup = false;
                                for (int s = 0; s < n_seen; ++s) if (seen_er[s] == er) { dup = true; break; }
                                if (dup) continue;
                                seen_er[n_seen++] = er;
                                total_surv_branches++;

                                bool branch_killed = false;
                                for (int p1 = 0; p1 <= 1 && !branch_killed; ++p1) {
                                    if (p1 == 1 && !has_my_k1_bomb[place][d]) continue;
                                    const Forecast& fc1 = (p1 == 1) ? fc_my_k1_bomb[place][d] : fc;
                                    for (int md1 = 0; md1 < 5; ++md1) {
                                        int mw1 = step_terrain(fc1, 1, expected_dest, md1);
                                        if (md1 != 4 && mw1 == expected_dest) continue;
                                        if (reach_from(fc1, mw1, 2).life < H) continue;
                                        if (mw1 != expected_dest && (mw1 == er || abs(cell_x[mw1] - cell_x[er]) + abs(cell_y[mw1] - cell_y[er]) <= 1)) {
                                            if (reach_from(fc1, expected_dest, 2).life < H) continue;
                                        }
                                        bool any_e_lives = false;
                                        for (int ed1 = 0; ed1 < 5; ++ed1) {
                                            int ew1 = step_terrain(fc1, 1, er, ed1);
                                            auto [mr1, er1] = resolve_2p_step(expected_dest, mw1, er, ew1);
                                            if (reach_from(fc1, mr1, 2).life < H) { any_e_lives = true; break; }
                                            if (reach_from(fc1, er1, 2).life == H) { any_e_lives = true; break; }
                                        }
                                        if (!any_e_lives) {
                                            branch_killed = true;
                                            break;
                                        }
                                    }
                                }
                                if (branch_killed) trapped_branches++;
                            }

                            if (total_surv_branches > 0 && trapped_branches == total_surv_branches) {
                                score += 4600.0 * (alive_count == 2 ? 1.0 : 0.75);
                            } else if (trapped_branches > 0 && total_surv_branches - trapped_branches == 1) {
                                score += aggro_scale * 380.0;
                            }
                        }
                    }
                } else {
                    int e_die_k = min(H - 1, base_reach[e].life);
                    Bitboard doomed_cells = (e_die_k == 0) ? Bitboard{} : base_reach[e].at_step[e_die_k - 1];
                    if (e_die_k == 0) doomed_cells.set(ec);
                    else doomed_cells = (doomed_cells & fc.open_before[e_die_k]) | (expand_neighbors(doomed_cells & fc.open_before[e_die_k]) & fc.enterable[e_die_k]);

                    bool already_credited = !(doomed_cells.and_not(fc_base.my_flame[e_die_k]).any()) && doomed_cells.any();
                    if (place == 1 && !already_credited && self_completely_secure) {
                        bool newly_credited = !(doomed_cells.and_not(fc.my_flame[e_die_k]).any()) && doomed_cells.any();
                        bool partial_credited = (doomed_cells & fc.my_flame[e_die_k]).any() && !(doomed_cells & fc_base.my_flame[e_die_k]).any();
                        if (newly_credited) score += 920.0;
                        else if (partial_credited) score += 320.0;
                    }
                    int dist_to_doomed = abs(cell_x[expected_dest] - players[e].x) + abs(cell_y[expected_dest] - players[e].y);
                    if (dist_to_doomed <= 1) score -= 180.0;
                    else if (dist_to_doomed == 2) score -= 60.0;
                }
            }

            // 4. Bomb Economy & Crate Destruction Value
            if (place == 1) {
                double new_crate_val = crate_blast_value_at(my_c);
                int direct_plus_chain_my_crates = fc.my_destroyed_crates.and_not(fc_base.all_destroyed_crates).count();
                if (direct_plus_chain_my_crates == 0 && new_crate_val > 0) new_crate_val = 0;

                double bomb_cost = 14.0;
                if (owner_bombs[ME] >= 1) {
                    if (closest_enemy_manhattan <= 8 || closest_enemy_graph <= 8) {
                        bomb_cost = 95.0;
                    } else {
                        bomb_cost = 26.0;
                    }
                } else {
                    if (direct_plus_chain_my_crates == 0 && closest_enemy_manhattan > 6) {
                        bomb_cost = 65.0;
                    }
                }
                score += new_crate_val - bomb_cost;

                if (expected_dest == my_c && closest_enemy_manhattan <= 9) {
                    score -= 8.0;
                }
            } else if (cell_has_bomb[expected_dest] && closest_enemy_manhattan <= 9) {
                score -= 5.0;
            }

            // 5. Positional & Macro Movement Guidance
            score += 2.4 * propagated_pot[expected_dest] + 0.6 * cell_intrinsic[expected_dest];

            double best_end_pot = -1e9;
            for (int wi = 0; wi < WORDS; ++wi) {
                uint64_t bits = eff_reach.end_bb.w[wi];
                while (bits) {
                    int b = countr_zero(bits);
                    int c = (wi << 6) + b;
                    if (c < CELLS) best_end_pot = max(best_end_pot, propagated_pot[c]);
                    bits &= (bits - 1);
                }
            }
            if (best_end_pot > -1e8) score += 0.45 * best_end_pot;

            // Single-throne hold, pre-star lock, & camper-dislodge bombing (3p, 5p, 8p)!
            if (has_single_throne) {
                if (T >= star_shrink_turn - 2 && T < throne_trigger_turn && expected_dest == center_c) {
                    // Holding (center, center) once K_{1,4} star forms is an unbreakable sole-survivor win!
                    score += (T == throne_trigger_turn - 1) ? 5500.0 : 2800.0;
                } else if (T >= star_shrink_turn - 18 && T <= star_shrink_turn - 4 &&
                           center_occupant >= 0 && center_occupant != ME &&
                           place == 1 && self_completely_secure) {
                    // Check if our bomb puts flame on (center, center) to evict the early throne camper!
                    bool blasts_throne = false;
                    for (int fk = 0; fk < H; ++fk) {
                        if (fc.my_flame[fk].test(center_c) && !fc_base.my_flame[fk].test(center_c)) {
                            blasts_throne = true;
                            break;
                        }
                    }
                    if (blasts_throne) score += 680.0;
                }
            }

            // Shrink doorway gatekeeping: hold interior border cell when outsiders are about to shrink in 2..3 turns!
            if (alive_count >= 3 && turns_to_next_shrink >= 2 && turns_to_next_shrink <= 4 &&
                cell_shrink_turn[expected_dest] > next_global_shrink && self_completely_secure) {
                for (int j = 0; j < P; ++j) {
                    if (j != ME && players[j].alive && cell_shrink_turn[players[j].c] <= next_global_shrink) {
                        int md = abs(players[j].x - cell_x[expected_dest]) + abs(players[j].y - cell_y[expected_dest]);
                        if (md == 1) score += 260.0;
                    }
                }
            }

            if (!in_active_danger && place == 0) {
                score -= 2.1 * recent_visit_penalty(expected_dest);
                if (expected_dest == my_c && total_undoomed_crates > 0 && !(has_single_throne && T >= throne_trigger_turn - 5 && my_c == center_c)) {
                    score -= 0.9;
                }
            }

            score -= 0.001 * ((d + T) % 5);

            if (score > best_score) {
                best_score = score;
                best_action = {d, place};
            }
        }
    }

    // Record our actual chosen origin & terrain-valid target so we detect collision bounces next turn!
    const Forecast& chosen_fc = (best_action.second == 1) ? fc_place : fc_base;
    last_turn_orig = my_c;
    last_turn_want = step_terrain(chosen_fc, 0, my_c, best_action.first);
    for (int i = 0; i < P; ++i) prev_pos[i] = players[i].c;
    return best_action;
}

bool read_turn() {
    string word;
    if (!(cin >> word >> T)) return false;
    cin >> word;
    board_str.resize(N);
    cur_open_bb.clear();
    cur_crate_bb.clear();
    cur_wall_bb.clear();
    for (int y = 0; y < N; ++y) {
        cin >> board_str[y];
        for (int x = 0; x < N; ++x) {
            int c = cell_id(x, y);
            char ch = board_str[y][x];
            if (ch == '.') cur_open_bb.set(c);
            else if (ch == '+') cur_crate_bb.set(c);
            else cur_wall_bb.set(c);
        }
    }
    for (int i = 0; i < P; ++i) {
        int id, x, y, al;
        cin >> word >> id >> x >> y >> al;
        players[id].x = x;
        players[id].y = y;
        players[id].c = cell_id(x, y);
        players[id].alive = al;
    }
    int k = 0;
    cin >> word >> k;
    bombs.resize(k);
    for (int i = 0; i < k; ++i) {
        int ow, x, y, at;
        cin >> word >> ow >> x >> y >> at;
        bombs[i] = {ow, cell_id(x, y), at};
    }
    int f = 0;
    cin >> word >> f;
    flames.resize(f);
    for (int i = 0; i < f; ++i) {
        int x, y, end;
        cin >> word >> x >> y >> end;
        flames[i] = {cell_id(x, y), end};
    }
    sources.clear();
    while (cin >> word) {
        if (word == "END") return true;
        if (word == "STATUS") {
            int cnt = 0;
            cin >> cnt;
            for (int i = 0; i < cnt; ++i) {
                int id, dt;
                long long num, den;
                cin >> word >> id >> dt >> num >> den;
                if (id >= 0 && id < MAX_P) {
                    players[id].death_turn = dt;
                    players[id].kill_num = num;
                    players[id].kill_den = max(1LL, den);
                    players[id].kill_pts = 0.5 * double(num) / double(players[id].kill_den);
                }
            }
        } else if (word == "SOURCES") {
            int cnt = 0;
            cin >> cnt;
            sources.resize(cnt);
            for (int i = 0; i < cnt; ++i) {
                int x, y, ow, end;
                cin >> word >> x >> y >> ow >> end;
                sources[i] = {cell_id(x, y), ow, end};
            }
        } else {
            string dummy;
            getline(cin, dummy);
        }
    }
    return false;
}

int main(int argc, char** argv) {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);

    string word;
    if (!(cin >> word >> N >> P >> ME >> LIMIT >> FUSE >> RANGE >> CAP >> FIRE >> SHRINK >> EVERY)) {
        return 0;
    }
    init_geometry();

    bool forecast_check = (argc > 1 && string(argv[1]) == "--forecast-check");
    while (read_turn()) {
        if (forecast_check) {
            int h = min(7, LIMIT - T);
            Forecast fc = simulate_forecast(h, nullptr, 0);
            for (int k = 0; k < h; ++k) {
                for (int c = 0; c < CELLS; ++c) cout << (fc.safe_after[k].test(c) ? 1 : 0);
                cout << '\n';
            }
            cout.flush();
        } else {
            auto [d, b] = decide_turn();
            cout << T << ' ' << DIR_CHARS[d] << ' ' << b << '\n';
            cout.flush();
        }
    }
    return 0;
}
