#include <bits/stdc++.h>
using namespace std;

// Wire move chars: U(0,-1), D(0,+1), L(-1,0), R(+1,0), S(0,0)
static constexpr int DX[5] = {0, 0, -1, 1, 0};
static constexpr int DY[5] = {-1, 1, 0, 0, 0};
static constexpr char MV_CHAR[5] = {'U', 'D', 'L', 'R', 'S'};

struct Unit {
    int id = 0, team = 0, x = -1, y = -1, hp = 0, flag = -1, respawn_at = -1;
    bool immune = false;
};

struct Flag {
    int id = 0;
    string status;
    int x = -1, y = -1, holder = -1, return_at = -1;
};

struct Event {
    string type;
    vector<int> args;
};

struct Game {
    int teams = 0, me = 0, size = 0, turns = 400, max_hp = 100, damage = 34;
    int respawn_turns = 10, flag_return = 15, flag_cooldown = 8;
    vector<string> grid;
    vector<pair<int, int>> base_centers;
    vector<pair<int, int>> spots;

    int turn = 0;
    vector<int> score;
    vector<Unit> units;
    vector<Flag> flags;
    vector<Event> events;

    bool precomputed = false;
    int NCells = 0;
    vector<uint8_t> is_wall;
    vector<vector<uint8_t>> dist_mat;
    vector<vector<uint8_t>> atk_dist_mat;
    vector<vector<uint8_t>> base_dist;
    vector<vector<uint8_t>> in_base;
    vector<int> spot_cells;
    vector<int8_t> cell_to_spot;
    vector<vector<int>> spawn_order;
    vector<vector<int>> atk_from;
    vector<vector<int>> neighbors;
    vector<uint8_t> can_atk_flat;

    int prev_pos[3] = {-1, -1, -1};
    int prev_mv[3] = {4, 4, 4};
    int stuck_cnt[3] = {0, 0, 0};
    vector<int> enemy_contest_pickups;
    vector<int> enemy_contest_attacks;

    // Reusable O(1)-cleanup scratch tables for re-entrant step simulation
    vector<int> scratch_want_cnt;
    vector<int> scratch_owner;

    inline int cell(int x, int y) const { return y * size + x; }
    inline int cx(int c) const { return c % size; }
    inline int cy(int c) const { return c / size; }
    inline bool valid(int x, int y) const { return x >= 0 && x < size && y >= 0 && y < size; }
    inline bool can_atk(int a, int b) const { return can_atk_flat[a * NCells + b] != 0; }

    bool compute_can_attack(int ax, int ay, int bx, int by) const {
        int md = abs(ax - bx) + abs(ay - by);
        if (md > 2) return false;
        int dx = bx - ax, dy = by - ay;
        if (abs(dx) == 2 && dy == 0) return grid[ay][ax + dx / 2] != '#';
        if (abs(dy) == 2 && dx == 0) return grid[ay + dy / 2][ax] != '#';
        if (abs(dx) == 1 && abs(dy) == 1) return grid[ay][ax + dx] != '#' || grid[ay + dy][ax] != '#';
        return true;
    }

    int step_along_shortest(int src, int dst, int steps) const {
        int cur = src;
        for (int s = 0; s < steps && cur != dst; ++s) {
            int best = cur;
            uint8_t bd = dist_mat[cur][dst];
            for (int nb : neighbors[cur]) {
                if (dist_mat[nb][dst] < bd) {
                    bd = dist_mat[nb][dst];
                    best = nb;
                }
            }
            if (best == cur) break;
            cur = best;
        }
        return cur;
    }

    void init_precompute() {
        if (precomputed) return;
        precomputed = true;
        NCells = size * size;
        is_wall.assign(NCells, 0);
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                if (grid[y][x] == '#') is_wall[cell(x, y)] = 1;

        neighbors.assign(NCells, {});
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                int u = cell(x, y);
                if (is_wall[u]) continue;
                for (int dir = 0; dir < 4; ++dir) {
                    int nx = x + DX[dir], ny = y + DY[dir];
                    if (valid(nx, ny) && !is_wall[cell(nx, ny)]) {
                        neighbors[u].push_back(cell(nx, ny));
                    }
                }
            }
        }

        can_atk_flat.assign(NCells * NCells, 0);
        atk_from.assign(NCells, {});
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                int u = cell(x, y);
                if (is_wall[u]) continue;
                for (int dy = -2; dy <= 2; ++dy) {
                    for (int dx = -2; dx <= 2; ++dx) {
                        if (abs(dx) + abs(dy) > 2) continue;
                        int nx = x + dx, ny = y + dy;
                        if (!valid(nx, ny)) continue;
                        int v = cell(nx, ny);
                        if (is_wall[v]) continue;
                        if (compute_can_attack(x, y, nx, ny)) {
                            can_atk_flat[u * NCells + v] = 1;
                            atk_from[u].push_back(v);
                        }
                    }
                }
            }
        }

        dist_mat.assign(NCells, vector<uint8_t>(NCells, 255));
        vector<int> q(NCells);
        for (int s = 0; s < NCells; ++s) {
            if (is_wall[s]) continue;
            auto& d = dist_mat[s];
            int qh = 0, qt = 0;
            d[s] = 0;
            q[qt++] = s;
            while (qh < qt) {
                int u = q[qh++];
                uint8_t nd = d[u] + 1;
                for (int v : neighbors[u]) {
                    if (d[v] == 255) {
                        d[v] = nd;
                        q[qt++] = v;
                    }
                }
            }
        }

        atk_dist_mat.assign(NCells, vector<uint8_t>(NCells, 255));
        for (int u = 0; u < NCells; ++u) {
            if (is_wall[u]) continue;
            for (int v = 0; v < NCells; ++v) {
                if (is_wall[v]) continue;
                uint8_t best = 255;
                for (int w : atk_from[v]) {
                    if (dist_mat[u][w] < best) best = dist_mat[u][w];
                }
                atk_dist_mat[u][v] = best;
            }
        }

        in_base.assign(teams, vector<uint8_t>(NCells, 0));
        base_dist.assign(teams, vector<uint8_t>(NCells, 255));
        spawn_order.assign(teams, {});
        int mid = size / 2;
        for (int t = 0; t < teams; ++t) {
            int bx = base_centers[t].first, by = base_centers[t].second;
            vector<pair<int, int>> bcells;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    int x = bx + dx, y = by + dy;
                    bcells.push_back({x, y});
                    in_base[t][cell(x, y)] = 1;
                }
            }
            stable_sort(bcells.begin(), bcells.end(), [&](const pair<int, int>& a, const pair<int, int>& b) {
                int da = abs(a.first - mid) + abs(a.second - mid);
                int db = abs(b.first - mid) + abs(b.second - mid);
                if (da != db) return da < db;
                int sa = abs(a.first - bx) + 2 * abs(a.second - by);
                int sb = abs(b.first - bx) + 2 * abs(b.second - by);
                return sa < sb;
            });
            for (auto& p : bcells) spawn_order[t].push_back(cell(p.first, p.second));

            for (int u = 0; u < NCells; ++u) {
                if (is_wall[u]) continue;
                uint8_t best = 255;
                for (int bc : spawn_order[t]) {
                    if (dist_mat[u][bc] < best) best = dist_mat[u][bc];
                }
                base_dist[t][u] = best;
            }
        }

        cell_to_spot.assign(NCells, -1);
        spot_cells.clear();
        for (int i = 0; i < (int)spots.size(); ++i) {
            int sc = cell(spots[i].first, spots[i].second);
            spot_cells.push_back(sc);
            cell_to_spot[sc] = (int8_t)i;
        }

        enemy_contest_pickups.assign(teams, 1);
        enemy_contest_attacks.assign(teams, 1);
        scratch_want_cnt.assign(NCells, 0);
        scratch_owner.assign(NCells, -1);
    }
};

bool read_turn(Game& g) {
    string w;
    while (cin >> w) {
        if (w == "INIT") {
            cin >> g.teams >> g.me >> g.size >> g.turns >> g.max_hp >> g.damage
                >> g.respawn_turns >> g.flag_return >> g.flag_cooldown;
        } else if (w == "MAP") {
            g.grid.assign(g.size, "");
            for (auto& row : g.grid) cin >> row;
        } else if (w == "BASES") {
            int k; cin >> k; g.base_centers.resize(k);
            for (auto& b : g.base_centers) cin >> b.first >> b.second;
        } else if (w == "SPOTS") {
            int k; cin >> k; g.spots.resize(k);
            for (auto& s : g.spots) cin >> s.first >> s.second;
        } else if (w == "TURN") {
            cin >> g.turn;
        } else if (w == "SCORE") {
            g.score.resize(g.teams);
            for (auto& s : g.score) cin >> s;
        } else if (w == "UNITS") {
            int k; cin >> k; g.units.resize(k);
            for (auto& u : g.units) {
                string tag;
                cin >> tag >> u.id >> u.team >> u.x >> u.y >> u.hp >> u.flag >> u.respawn_at;
                u.immune = false;
            }
        } else if (w == "FLAGS") {
            int k; cin >> k; g.flags.resize(k);
            for (auto& f : g.flags) {
                string tag;
                cin >> tag >> f.id >> f.status >> f.x >> f.y >> f.holder >> f.return_at;
            }
        } else if (w == "EVENTS") {
            int k; cin >> k; g.events.assign(k, {});
            string line; getline(cin, line);
            for (auto& e : g.events) {
                getline(cin, line);
                istringstream in(line);
                string tag; in >> tag >> e.type;
                for (int v; in >> v;) e.args.push_back(v);
            }
        } else if (w == "END") {
            g.init_precompute();
            return true;
        }
    }
    return false;
}

// Action: -1 = '-', -2 = 'P', -3 = 'X', >=0 = attack uid
struct Cmd {
    int mv = 4;
    int act = -1;
};

struct CarrierEscapeInfo {
    vector<double> cost;
    vector<double> exp_hits;
};

CarrierEscapeInfo compute_carrier_escape(const Game& g, int start_cell, int hits_left, const vector<Unit>& units) {
    CarrierEscapeInfo info;
    int N = g.NCells;
    info.cost.assign(N, 1e18);
    info.exp_hits.assign(N, 99.0);

    int start_d_base = (start_cell >= 0) ? (int)g.base_dist[g.me][start_cell] : 12;

    vector<double> cell_threat(N, 0.0);
    for (const auto& e : units) {
        if (e.team == g.me || e.flag != -1) continue;
        int ec = -1;
        int delay = 0;
        if (e.x != -1) {
            ec = g.cell(e.x, e.y);
            delay = e.immune ? 1 : 0;
        } else if (e.respawn_at != -1) {
            int rdelay = e.respawn_at - g.turn;
            if (rdelay > 0 && rdelay <= 2 && g.teams <= 4) {
                ec = g.spawn_order[e.team][0];
                delay = rdelay + 1;
            }
        }
        if (ec == -1) continue;

        int d_to_carrier = (start_cell >= 0) ? (int)g.dist_mat[ec][start_cell] : 999;
        int d_to_my_base = (int)g.base_dist[g.me][ec];
        if (start_cell >= 0 && d_to_carrier > 5 && d_to_my_base > min(start_d_base, 4)) continue;

        double intent_mult = (g.teams == 2) ? 0.90 : (d_to_carrier <= 2 ? 0.85 : (d_to_my_base <= 3 ? 0.75 : 0.35));
        for (int k = 0; k < 3; ++k) {
            const auto& ally = units[3 * g.me + k];
            if (ally.x == -1 || ally.flag != -1) continue;
            int ac = g.cell(ally.x, ally.y);
            if (ac == start_cell) continue;
            if (g.dist_mat[ac][ec] <= 2) {
                intent_mult *= 0.45;
                break;
            }
        }

        int ex = g.cx(ec), ey = g.cy(ec);
        for (int dy = -5; dy <= 5; ++dy) {
            int ny = ey + dy;
            if (ny < 0 || ny >= g.size) continue;
            for (int dx = -5; dx <= 5; ++dx) {
                int nx = ex + dx;
                if (nx < 0 || nx >= g.size) continue;
                int c = g.cell(nx, ny);
                if (g.is_wall[c]) continue;
                int dc_e = g.atk_dist_mat[ec][c];
                if (dc_e > 3) continue;
                int t_arr = (start_cell >= 0 && g.dist_mat[start_cell][c] < 255) ? max(1, (int)g.dist_mat[start_cell][c]) : 1;
                if (max(delay, dc_e) <= t_arr) {
                    double dist_decay = (dc_e <= 1) ? 0.90 : (dc_e == 2 ? 0.55 : 0.25);
                    cell_threat[c] += intent_mult * dist_decay;
                }
            }
        }
    }

    using P = pair<double, int>;
    priority_queue<P, vector<P>, greater<P>> pq;
    double hit_weight = (hits_left == 1) ? 4.2 : (hits_left == 2 ? 2.3 : 1.3);

    for (int bc : g.spawn_order[g.me]) {
        double h0 = (bc == start_cell) ? 0.0 : min(2.0, cell_threat[bc]);
        double base_lethal = (h0 >= hits_left - 0.15) ? 5.5 : 0.0;
        info.cost[bc] = h0 * hit_weight + base_lethal;
        info.exp_hits[bc] = h0;
        pq.push({info.cost[bc], bc});
    }

    while (!pq.empty()) {
        auto [d, u] = pq.top();
        pq.pop();
        if (d > info.cost[u] + 1e-9) continue;
        for (int v : g.neighbors[u]) {
            if (g.in_base[g.me][v]) continue;
            double step_h = (v == start_cell) ? 0.0 : min(1.8, cell_threat[v]);
            double nc = d + 1.0 + step_h * hit_weight;
            if (nc + 1e-9 < info.cost[v]) {
                info.cost[v] = nc;
                info.exp_hits[v] = info.exp_hits[u] + step_h;
                pq.push({nc, v});
            }
        }
    }
    return info;
}

// Compact stack-allocated local tactical state (zero heap allocations inside 1-ply & 2-ply search!)
static constexpr int MAX_LOCAL_U = 45;
static constexpr int MAX_SIM_F = 16;

struct SimFlag {
    int id;
    int cell;
    bool on_ground;
};

struct LocalState {
    int L = 0;
    int pos[MAX_LOCAL_U];
    int hp[MAX_LOCAL_U];
    int flag[MAX_LOCAL_U];
    uint8_t alive[MAX_LOCAL_U];
    uint8_t immune[MAX_LOCAL_U];

    int nf = 0;
    SimFlag flags[MAX_SIM_F];
};

string decide(Game& g) {
    const auto t_start = chrono::steady_clock::now();
    auto elapsed_ms = [&]() -> double {
        return chrono::duration<double, milli>(chrono::steady_clock::now() - t_start).count();
    };
    const double ply1_budget_ms = (g.turn == 1) ? 1200.0 : 30.0;
    const double ply2_budget_ms = (g.turn == 1) ? 1500.0 : 22.0;

    const int me = g.me;
    const int teams = g.teams;
    const int rem_turns = g.turns - g.turn + 1;

    for (const auto& ev : g.events) {
        if (ev.type == "pickup" && !ev.args.empty()) {
            int t = ev.args[0] / 3;
            if (t != me && t >= 0 && t < teams) g.enemy_contest_pickups[t]++;
        } else if (ev.type == "attack" && !ev.args.empty()) {
            int t = ev.args[0] / 3;
            if (t != me && t >= 0 && t < teams) g.enemy_contest_attacks[t]++;
        }
    }

    // 1. Exact Step-1 Respawn Reconstruction
    vector<Unit> sim_units = g.units;
    vector<uint8_t> occupied(g.NCells, 0);
    for (const auto& u : sim_units) {
        if (u.x != -1) occupied[g.cell(u.x, u.y)] = 1;
    }
    for (auto& u : sim_units) {
        u.immune = false;
        if (u.x == -1 && u.respawn_at != -1 && g.turn >= u.respawn_at) {
            for (int sc : g.spawn_order[u.team]) {
                if (!occupied[sc]) {
                    u.x = g.cx(sc);
                    u.y = g.cy(sc);
                    u.hp = g.max_hp;
                    u.respawn_at = -1;
                    u.immune = true;
                    occupied[sc] = 1;
                    break;
                }
            }
        }
    }

    for (int k = 0; k < 3; ++k) {
        const auto& u = sim_units[3 * me + k];
        if (u.x == -1 || u.immune) {
            g.stuck_cnt[k] = 0;
        } else {
            int cur_c = g.cell(u.x, u.y);
            if (g.prev_pos[k] == cur_c && g.prev_mv[k] != 4) g.stuck_cnt[k]++;
            else g.stuck_cnt[k] = 0;
        }
    }

    int returning_flags = 0;
    int T_next_spawn = 999;
    struct ActiveFlag { int id, cell, is_dropped, turns_left; };
    vector<ActiveFlag> ground_flags;
    vector<uint8_t> spot_has_home_flag(g.spots.size(), 0);

    for (const auto& f : g.flags) {
        if ((f.status == "dropped" || f.status == "cooldown") && f.return_at != -1 && g.turn >= f.return_at) {
            returning_flags++;
            T_next_spawn = 0;
        } else if (f.status == "home") {
            int fc = g.cell(f.x, f.y);
            ground_flags.push_back({f.id, fc, 0, 9999});
            int si = g.cell_to_spot[fc];
            if (si >= 0) spot_has_home_flag[si] = 1;
        } else if (f.status == "dropped") {
            int fc = g.cell(f.x, f.y);
            int tleft = (f.return_at != -1) ? (f.return_at - g.turn) : 9999;
            ground_flags.push_back({f.id, fc, 1, tleft});
            T_next_spawn = min(T_next_spawn, max(1, tleft));
        } else if (f.status == "cooldown") {
            int tleft = (f.return_at != -1) ? (f.return_at - g.turn) : g.flag_cooldown;
            T_next_spawn = min(T_next_spawn, max(1, tleft));
        } else if (f.status == "carried" && f.holder >= 0) {
            const auto& h = sim_units[f.holder];
            if (h.x != -1) {
                int est = (int)g.base_dist[h.team][g.cell(h.x, h.y)] + g.flag_cooldown;
                T_next_spawn = min(T_next_spawn, max(1, est));
            }
        }
    }

    vector<int> empty_spots;
    for (int i = 0; i < (int)g.spots.size(); ++i) {
        if (!spot_has_home_flag[i]) empty_spots.push_back(i);
    }
    double p_spot_spawn_now = (returning_flags > 0 && !empty_spots.empty())
                              ? min(1.0, (double)returning_flags / (double)empty_spots.size())
                              : 0.0;

    // 2. Bradley-Terry Score-Aware Enemy Denial Weights
    vector<double> denial_w(teams, 0.0);
    if (teams == 2) {
        denial_w[1 - me] = 1.0;
    } else {
        double rem_ratio = max(0.05, (double)rem_turns / (double)g.turns);
        double sigma = max(1.1, 4.2 * sqrt(rem_ratio) * sqrt(2.0 / teams));
        for (int t = 0; t < teams; ++t) {
            if (t == me) continue;
            double diff = (double)(g.score[t] - g.score[me]);
            double close = exp(-(diff * diff) / (2.0 * sigma * sigma));
            double leader_boost = (g.score[t] >= g.score[me] && g.score[t] - g.score[me] <= 3) ? 1.18 : 1.0;
            denial_w[t] = (1.0 / (teams - 1)) * (0.42 + 1.35 * close) * leader_boost;
        }
    }

    // 3. Carrier Escape Tables
    CarrierEscapeInfo escape_info[3];
    bool has_escape[3] = {false, false, false};
    for (int k = 0; k < 3; ++k) {
        const auto& u = sim_units[3 * me + k];
        if (u.x != -1 && u.flag != -1) {
            int hits_left = (u.hp + g.damage - 1) / g.damage;
            escape_info[k] = compute_carrier_escape(g, g.cell(u.x, u.y), hits_left, sim_units);
            has_escape[k] = true;
        }
    }
    CarrierEscapeInfo generic_escape = compute_carrier_escape(g, -1, 3, sim_units);

    int my_alive_cnt = 0;
    int healthy_free_allies = 0;
    for (int k = 0; k < 3; ++k) {
        const auto& u = sim_units[3 * me + k];
        if (u.x != -1) {
            my_alive_cnt++;
            if (u.flag == -1 && u.hp > g.damage) healthy_free_allies++;
        }
    }
    int enemy0_alive = 0;
    if (teams == 2) {
        int et = 1 - me;
        for (int k = 0; k < 3; ++k) if (sim_units[3 * et + k].x != -1) enemy0_alive++;
    }

    // 4. Strategic Tasks & 3-Unit Joint Role Assignment
    struct Task {
        int type; // 0: ground flag, 1: escort ally carrier, 2: intercept enemy carrier, 3: spot staging, 4: clear base camper
        int target_cell;
        int ref_id;
        double base_val;
        bool allow_multi;
    };
    vector<Task> tasks;

    for (const auto& gf : ground_flags) {
        int d_home = g.base_dist[me][gf.cell];
        int min_e_dist = 999;
        int closest_e_team = -1;
        int enemy_crowd = 0;
        for (const auto& e : sim_units) {
            if (e.team == me || e.x == -1 || e.flag != -1) continue;
            int d = g.dist_mat[g.cell(e.x, e.y)][gf.cell];
            if (d <= 3) enemy_crowd++;
            if (d < min_e_dist) {
                min_e_dist = d;
                closest_e_team = e.team;
            }
        }
        double v = 905.0 - 9.5 * d_home;
        if (closest_e_team != -1) v += 115.0 * denial_w[closest_e_team];
        bool allow_pair = (d_home <= 16 && enemy_crowd >= 1);
        tasks.push_back({0, gf.cell, gf.id, v, allow_pair});
    }

    for (int k = 0; k < 3; ++k) {
        const auto& c = sim_units[3 * me + k];
        if (c.x == -1 || c.flag == -1) continue;
        int cc = g.cell(c.x, c.y);
        int d_c_home = g.base_dist[me][cc];
        if (d_c_home <= 1) continue;
        int hits_left = (c.hp + g.damage - 1) / g.damage;
        int best_threat_cell = -1;
        int best_score_threat = 999;
        for (const auto& e : sim_units) {
            if (e.team == me || e.x == -1 || e.flag != -1) continue;
            int ec = g.cell(e.x, e.y);
            int d_ec = g.dist_mat[ec][cc];
            int d_eb = g.base_dist[me][ec];
            if (d_ec <= 5 || d_eb <= d_c_home + 1) {
                int sc = d_ec * 2 + d_eb;
                if (sc < best_score_threat) {
                    best_score_threat = sc;
                    best_threat_cell = ec;
                }
            }
        }
        if (best_threat_cell != -1 && (escape_info[k].exp_hits[cc] >= hits_left - 1.1 || hits_left <= 2 || (teams >= 6 && d_c_home >= 7))) {
            int screen_cell = best_threat_cell;
            int best_interpose = 9999;
            for (int nc : g.neighbors[cc]) {
                int val = (int)g.dist_mat[nc][best_threat_cell] * 2 + (int)g.base_dist[me][nc];
                if (val < best_interpose) {
                    best_interpose = val;
                    screen_cell = nc;
                }
            }
            double urgency = (hits_left == 1 || escape_info[k].exp_hits[cc] >= hits_left - 0.25) ? 1070.0 : 780.0;
            tasks.push_back({1, screen_cell, k, urgency, false});
        }
    }

    for (const auto& e : sim_units) {
        if (e.team == me || e.x == -1 || e.flag == -1) continue;
        int ec = g.cell(e.x, e.y);
        int d_ehome = g.base_dist[e.team][ec];
        if (d_ehome > rem_turns) continue;

        int best_b = g.spawn_order[e.team][0];
        for (int bc : g.spawn_order[e.team]) {
            if (g.dist_mat[ec][bc] < g.dist_mat[ec][best_b]) best_b = bc;
        }
        int anchor = g.step_along_shortest(ec, best_b, max(0, d_ehome - 2));

        int d_our_home = g.base_dist[me][anchor];
        int d_their_home = g.base_dist[e.team][anchor];
        int ec_hits = (e.hp + g.damage - 1) / g.damage;
        bool late_rival = (rem_turns <= 55 && abs(g.score[e.team] - g.score[me]) <= 1);
        if (teams >= 3 && !late_rival && d_their_home <= 4 && d_our_home >= 15) {
            bool someone_adjacent = false;
            for (int k = 0; k < 3; ++k) {
                const auto& mu = sim_units[3 * me + k];
                if (mu.x != -1 && mu.flag == -1 && g.atk_dist_mat[g.cell(mu.x, mu.y)][ec] <= 1)
                    someone_adjacent = true;
            }
            if (!someone_adjacent) continue;
        }

        int third_party_near = 0;
        for (const auto& o : sim_units) {
            if (o.team == me || o.team == e.team || o.x == -1 || o.flag != -1) continue;
            if (g.dist_mat[g.cell(o.x, o.y)][ec] <= 5) third_party_near++;
        }
        double steal_prob = max(0.08, min(0.90, 1.08 - (double)d_our_home / (double)(d_our_home + 9.5)));
        if (d_their_home <= 3) steal_prob *= 0.42;
        steal_prob *= 1.0 / (1.0 + 0.30 * third_party_near);
        double low_hp_bonus = (ec_hits == 1 && d_our_home <= 16) ? 185.0 : (ec_hits == 2 && d_our_home <= 13 ? 90.0 : 0.0);
        double v_kill = 1000.0 * denial_w[e.team] + 870.0 * steal_prob + low_hp_bonus;
        tasks.push_back({2, ec, e.id, v_kill, teams <= 5});
    }

    int center_c = g.spot_cells[teams];
    int my_spot_c = g.spot_cells[me];
    for (int si : empty_spots) {
        int sc = g.spot_cells[si];
        int d_home = g.base_dist[me][sc];

        bool is_enemy_home_spot = (si != me && si != teams);
        bool is_neighbor = (teams >= 3 && (si == (me + 1) % teams || si == (me + teams - 1) % teams));
        if (teams >= 3 && is_enemy_home_spot && !is_neighbor && teams >= 5) continue;
        if (teams >= 3 && is_enemy_home_spot && !is_neighbor && T_next_spawn >= 3) continue;

        int enemy_crowd = 0;
        for (const auto& e : sim_units) {
            if (e.team != me && e.x != -1 && e.flag == -1 && g.dist_mat[g.cell(e.x, e.y)][sc] <= 2) enemy_crowd++;
        }

        int stage_cell = sc;
        if (teams >= 4 && si != me && T_next_spawn >= 3 && enemy_crowd >= 2) {
            stage_cell = g.step_along_shortest(sc, my_spot_c, 2);
        } else if (T_next_spawn >= 2 && si == me && teams <= 5 && enemy_crowd == 0) {
            stage_cell = g.step_along_shortest(my_spot_c, center_c, (teams == 2) ? 2 : 1);
        }

        double spawn_urgency = (T_next_spawn == 0) ? (0.60 + 0.85 * p_spot_spawn_now)
                               : (T_next_spawn <= 2) ? 0.52
                               : max(0.24, 0.50 - 0.035 * min(8, T_next_spawn));
        double loc_bonus = 0.0;
        if (si == me) loc_bonus = (teams == 2) ? 62.0 : ((teams <= 5) ? 70.0 : 100.0);
        else if (si == teams) loc_bonus = (teams == 2) ? 105.0 : ((teams <= 5) ? 92.0 : 48.0);
        else if (teams == 2) loc_bonus = (my_alive_cnt > enemy0_alive) ? 98.0 : 58.0;
        else if (is_neighbor) loc_bonus = 54.0;
        else loc_bonus = 20.0;

        if (teams >= 4 && T_next_spawn >= 2) {
            loc_bonus -= 20.0 * max(0, enemy_crowd - 1);
        }

        double v = spawn_urgency * (790.0 - 10.5 * d_home) + loc_bonus;
        bool allow_pack = (teams == 2 && (si == teams || (si != me && my_alive_cnt > enemy0_alive)));
        tasks.push_back({3, stage_cell, si, v, allow_pack});
    }

    for (const auto& e : sim_units) {
        if (e.team == me || e.x == -1 || e.flag != -1 || e.immune) continue;
        int ec = g.cell(e.x, e.y);
        if (g.base_dist[me][ec] <= 3) {
            double v = (teams == 2 ? 430.0 : 250.0);
            for (int k = 0; k < 3; ++k)
                if (sim_units[3 * me + k].x != -1 && sim_units[3 * me + k].flag != -1)
                    v += 340.0;
            tasks.push_back({4, ec, e.id, v, false});
        }
    }

    if (tasks.empty()) {
        tasks.push_back({3, my_spot_c, me, 100.0, true});
    }

    int num_existing_carriers = 0;
    int max_carrier_d_home = 0;
    for (int k = 0; k < 3; ++k) {
        const auto& u = sim_units[3 * me + k];
        if (u.x != -1 && u.flag != -1) {
            num_existing_carriers++;
            max_carrier_d_home = max(max_carrier_d_home, (int)g.base_dist[me][g.cell(u.x, u.y)]);
        }
    }

    auto unit_task_score = [&](int k, int ti) -> double {
        const auto& u = sim_units[3 * me + k];
        int uc = g.cell(u.x, u.y);
        const auto& tk = tasks[ti];
        int d = g.dist_mat[uc][tk.target_cell];
        if (d == 255) return -1e9;
        int hits_u = (u.hp + g.damage - 1) / g.damage;

        if (tk.type == 0) {
            int tleft = 9999;
            for (const auto& gf : ground_flags) if (gf.id == tk.ref_id) tleft = gf.turns_left;
            if (d >= tleft) return -1e8;
            int d_home = g.base_dist[me][tk.target_cell];
            int total_t = max(1, d) + d_home;
            if (total_t > rem_turns) return -1e8;

            double triple_disarm_pen = (teams >= 5 && num_existing_carriers >= 2 && max_carrier_d_home >= 6 && d_home >= 7) ? 380.0 : 0.0;

            // Local healthy-ally handoff: only defer 32-HP assignment when a >=66 HP free ally is actually close to THIS flag!
            bool healthy_ally_close_to_flag = false;
            if (hits_u == 1 && d_home >= 7) {
                for (int ak = 0; ak < 3; ++ak) {
                    if (ak == k) continue;
                    const auto& au = sim_units[3 * me + ak];
                    if (au.x != -1 && au.flag == -1 && au.hp > g.damage) {
                        int dak = g.dist_mat[g.cell(au.x, au.y)][tk.target_cell];
                        if (dak <= d + 3 && dak <= 6) healthy_ally_close_to_flag = true;
                    }
                }
            }
            double fragile_long_pen = healthy_ally_close_to_flag ? 135.0 : 0.0;

            int min_ed = 999;
            int e_hits = 3;
            for (const auto& e : sim_units) {
                if (e.team == me || e.x == -1 || e.flag != -1) continue;
                int ed = g.dist_mat[g.cell(e.x, e.y)][tk.target_cell];
                if (ed < min_ed) {
                    min_ed = ed;
                    e_hits = (e.hp + g.damage - 1) / g.damage;
                }
            }
            double race_mult = 1.0;
            if (d < min_ed) {
                race_mult = 1.0;
            } else if (d == min_ed) {
                race_mult = (hits_u > e_hits) ? 0.90 : (hits_u == e_hits ? 0.72 : 0.32);
            } else {
                int gap = d - min_ed;
                if (gap <= 3 && d_home <= 12 && hits_u >= 2) race_mult = 0.50 - 0.08 * gap;
                else race_mult = max(0.04, 0.20 - 0.05 * gap);
            }
            double hp_role_bonus = (d_home >= 5) ? (52.0 * (hits_u - 2)) : (16.0 * (hits_u - 2));
            return tk.base_val * race_mult - 18.0 * d + hp_role_bonus - triple_disarm_pen - fragile_long_pen;
        } else if (tk.type == 1) {
            if (tk.ref_id == k) return -1e9;
            return tk.base_val - 26.0 * d + 8.0 * hits_u;
        } else if (tk.type == 2) {
            const auto& ec_u = sim_units[tk.ref_id];
            int ec = g.cell(ec_u.x, ec_u.y);
            int d_ehome = g.base_dist[ec_u.team][ec];
            int best_b = g.spawn_order[ec_u.team][0];
            for (int bc : g.spawn_order[ec_u.team])
                if (g.dist_mat[ec][bc] < g.dist_mat[ec][best_b]) best_b = bc;
            int ad_door = g.atk_dist_mat[uc][best_b] + (u.immune ? 1 : 0);
            int ec_hits = (ec_u.hp + g.damage - 1) / g.damage;
            int possible_hits = max(0, max(1, d_ehome) - max(1, (int)g.atk_dist_mat[uc][ec]) + 1);
            if (ad_door <= max(1, d_ehome)) possible_hits = max(possible_hits, max(1, d_ehome - ad_door + 1));
            if (possible_hits <= 0) return -500.0 - 10.0 * d;
            double solo_ratio = min(1.0, (double)possible_hits / (double)ec_hits);
            return tk.base_val * (0.35 + 0.65 * solo_ratio) - 17.0 * g.atk_dist_mat[uc][ec] + 8.0 * hits_u;
        } else if (tk.type == 3) {
            int total_t = d + g.base_dist[me][tk.target_cell];
            if (total_t > rem_turns && teams > 2) return -200.0 - 5.0 * d;
            return tk.base_val - 14.5 * d + 18.0 * (hits_u - 2);
        } else {
            return tk.base_val - 20.0 * d + 10.0 * hits_u;
        }
    };

    vector<int> free_k;
    for (int k = 0; k < 3; ++k) {
        const auto& u = sim_units[3 * me + k];
        if (u.x != -1 && u.flag == -1) free_k.push_back(k);
    }

    int assigned_task[3] = {-1, -1, -1};
    int nav_target[3] = {-1, -1, -1};

    if (!free_k.empty()) {
        int T = (int)tasks.size();
        double best_total = -1e18;
        vector<int> best_assign(free_k.size(), 0);

        auto eval_tuple = [&](const vector<int>& cur) {
            double sum = 0.0;
            for (size_t i = 0; i < cur.size(); ++i) {
                sum += unit_task_score(free_k[i], cur[i]);
                for (size_t j = 0; j < i; ++j) {
                    if (cur[i] == cur[j]) {
                        const auto& tk = tasks[cur[i]];
                        if (!tk.allow_multi) sum -= 650.0;
                        else if (tk.type == 0) sum -= 250.0;
                        else if (tk.type == 3) sum -= 140.0;
                        else if (tk.type == 2) {
                            const auto& ec_u = sim_units[tk.ref_id];
                            int ec_hits = (ec_u.hp + g.damage - 1) / g.damage;
                            if (ec_hits >= 2) sum += 0.24 * tk.base_val;
                            else sum -= 450.0;
                        }
                    }
                }
            }
            if (sum > best_total) {
                best_total = sum;
                best_assign = cur;
            }
        };

        vector<int> cur(free_k.size(), 0);
        if (free_k.size() == 1) {
            for (int a = 0; a < T; ++a) { cur[0] = a; eval_tuple(cur); }
        } else if (free_k.size() == 2) {
            for (int a = 0; a < T; ++a)
                for (int b = 0; b < T; ++b) { cur[0] = a; cur[1] = b; eval_tuple(cur); }
        } else {
            for (int a = 0; a < T; ++a)
                for (int b = 0; b < T; ++b)
                    for (int c = 0; c < T; ++c) { cur[0] = a; cur[1] = b; cur[2] = c; eval_tuple(cur); }
        }

        for (size_t i = 0; i < free_k.size(); ++i) {
            int k = free_k[i];
            int ti = best_assign[i];
            assigned_task[k] = ti;
            const auto& tk = tasks[ti];
            if (tk.type == 2) {
                const auto& ec_u = sim_units[tk.ref_id];
                int ec = g.cell(ec_u.x, ec_u.y);
                int uc = g.cell(sim_units[3 * me + k].x, sim_units[3 * me + k].y);
                if (g.dist_mat[uc][ec] <= 2) {
                    nav_target[k] = ec;
                } else {
                    int best_b = g.spawn_order[ec_u.team][0];
                    for (int bc : g.spawn_order[ec_u.team])
                        if (g.dist_mat[ec][bc] < g.dist_mat[ec][best_b]) best_b = bc;
                    int cur_c = ec, best_c = best_b, steps_ec = 0;
                    int max_steps = g.dist_mat[ec][best_b];
                    while (cur_c != best_b && steps_ec < max_steps) {
                        if (g.dist_mat[uc][cur_c] <= steps_ec + 1) { best_c = cur_c; break; }
                        cur_c = g.step_along_shortest(cur_c, best_b, 1);
                        steps_ec++;
                    }
                    nav_target[k] = best_c;
                }
            } else {
                nav_target[k] = tk.target_cell;
            }
        }
    }

    // 5. Build Local Tactical Subgroup & Initial LocalState
    vector<int> local_uids;
    vector<int> uid_to_local(sim_units.size(), -1);
    for (int k = 0; k < 3; ++k) {
        int id = 3 * me + k;
        uid_to_local[id] = (int)local_uids.size();
        local_uids.push_back(id);
    }
    for (const auto& u : sim_units) {
        if (u.team == me || u.x == -1) continue;
        int uc = g.cell(u.x, u.y);
        bool near = false;
        for (int k = 0; k < 3; ++k) {
            const auto& mu = sim_units[3 * me + k];
            if (mu.x == -1) continue;
            int mc = g.cell(mu.x, mu.y);
            if (abs(u.x - mu.x) + abs(u.y - mu.y) <= 5 || g.dist_mat[uc][mc] <= 5) {
                near = true;
                break;
            }
        }
        if (near && (int)local_uids.size() < MAX_LOCAL_U) {
            uid_to_local[u.id] = (int)local_uids.size();
            local_uids.push_back(u.id);
        }
    }

    int L = (int)local_uids.size();
    LocalState root_st;
    root_st.L = L;
    for (int li = 0; li < L; ++li) {
        const auto& u = sim_units[local_uids[li]];
        root_st.pos[li] = (u.x != -1) ? g.cell(u.x, u.y) : -1;
        root_st.hp[li] = u.hp;
        root_st.flag[li] = u.flag;
        root_st.alive[li] = (u.x != -1) ? 1 : 0;
        root_st.immune[li] = u.immune ? 1 : 0;
    }
    root_st.nf = 0;
    for (const auto& gf : ground_flags) {
        if (root_st.nf < MAX_SIM_F) {
            root_st.flags[root_st.nf++] = {gf.id, gf.cell, true};
        }
    }

    // Helper: Generate enemy commands for any LocalState & policy world w
    auto gen_enemy_cmds = [&](const LocalState& st, int w, Cmd out_ecmds[MAX_LOCAL_U]) {
        for (int li = 3; li < L; ++li) {
            if (!st.alive[li]) { out_ecmds[li] = {4, -1}; continue; }
            int uid = local_uids[li];
            int eteam = sim_units[uid].team;
            int ec = st.pos[li];
            int ex = g.cx(ec), ey = g.cy(ec);
            Cmd cmd{4, -1};

            if (st.flag[li] != -1) {
                int best_mv = 4;
                double best_sc = -1e18;
                for (int mv = 0; mv < 5; ++mv) {
                    int nx = ex + DX[mv], ny = ey + DY[mv];
                    int nc = (g.valid(nx, ny) && !g.is_wall[g.cell(nx, ny)]) ? g.cell(nx, ny) : ec;
                    double sc = -20.0 * g.base_dist[eteam][nc];
                    if (g.in_base[eteam][nc]) sc += 50.0;
                    if (w == 2 || w == 3) {
                        for (int k = 0; k < 3; ++k) {
                            if (st.alive[k] && st.flag[k] == -1 && !st.immune[k]) {
                                if (g.atk_dist_mat[st.pos[k]][nc] <= 1) sc -= 14.0;
                            }
                        }
                    }
                    if (w == 4 && (mv == 2 || mv == 3)) sc += 0.5;
                    else if (mv == 0 || mv == 1) sc += 0.2;
                    if (sc > best_sc) { best_sc = sc; best_mv = mv; }
                }
                cmd.mv = best_mv;
                cmd.act = -1;
            } else {
                int near_flag_c = -1, min_fd = 999;
                for (int fi = 0; fi < st.nf; ++fi) {
                    if (!st.flags[fi].on_ground) continue;
                    int fd = g.dist_mat[ec][st.flags[fi].cell];
                    if (fd < min_fd) { min_fd = fd; near_flag_c = st.flags[fi].cell; }
                }
                int chase_li = -1;
                double best_tval = -1e9;
                for (int oli = 0; oli < L; ++oli) {
                    if (!st.alive[oli]) continue;
                    int oteam = sim_units[local_uids[oli]].team;
                    if (oteam == eteam) continue;
                    int d = g.dist_mat[ec][st.pos[oli]];
                    if (d > 6) continue;
                    double tv = -8.0 * d + (100 - st.hp[oli]) * 0.5;
                    if (st.flag[oli] != -1) tv += 80.0;
                    if (st.immune[oli]) tv -= 60.0;
                    if (w == 1 && oteam == me) tv += 25.0;
                    if (tv > best_tval) { best_tval = tv; chase_li = oli; }
                }

                int goal_c = ec;
                bool going_for_flag = false;
                if (near_flag_c != -1 && (min_fd <= 1 || (w != 1 && min_fd <= 4 && (chase_li == -1 || st.flag[chase_li] == -1)))) {
                    goal_c = near_flag_c;
                    going_for_flag = true;
                } else if (chase_li != -1) {
                    goal_c = st.pos[chase_li];
                    if (w == 3 && st.flag[chase_li] != -1) {
                        int cteam = sim_units[local_uids[chase_li]].team;
                        int best_b = g.spawn_order[cteam][0];
                        for (int bc : g.spawn_order[cteam])
                            if (g.dist_mat[goal_c][bc] < g.dist_mat[goal_c][best_b]) best_b = bc;
                        if (g.dist_mat[ec][best_b] <= g.dist_mat[goal_c][best_b] + 1) goal_c = best_b;
                    }
                }

                if (w == 5 && chase_li != -1 && !st.immune[li] && g.can_atk(ec, st.pos[chase_li])) {
                    cmd.mv = 4;
                } else {
                    int best_mv = 4;
                    double best_sc = -1e18;
                    for (int mv = 0; mv < 5; ++mv) {
                        int nx = ex + DX[mv], ny = ey + DY[mv];
                        int nc = (g.valid(nx, ny) && !g.is_wall[g.cell(nx, ny)]) ? g.cell(nx, ny) : ec;
                        double sc = -10.0 * g.dist_mat[nc][goal_c];
                        if (w == 4 && (mv == 2 || mv == 3)) sc += 0.3;
                        if (mv == 4 && nc != goal_c) sc -= 0.2;
                        if (sc > best_sc) { best_sc = sc; best_mv = mv; }
                    }
                    cmd.mv = best_mv;
                }

                int px = ex + DX[cmd.mv], py = ey + DY[cmd.mv];
                int post_c = (g.valid(px, py) && !g.is_wall[g.cell(px, py)]) ? g.cell(px, py) : ec;

                bool flag_at_post = false;
                for (int fi = 0; fi < st.nf; ++fi)
                    if (st.flags[fi].on_ground && st.flags[fi].cell == post_c) flag_at_post = true;

                double p_atk_tendency = (double)g.enemy_contest_attacks[eteam]
                                        / (double)(g.enemy_contest_attacks[eteam] + g.enemy_contest_pickups[eteam]);

                int best_atk_target = -1;
                double best_atk_sc = -1e9;
                if (!st.immune[li]) {
                    for (int oli = 0; oli < L; ++oli) {
                        if (!st.alive[oli] || st.immune[oli]) continue;
                        int ouid = local_uids[oli];
                        if (sim_units[ouid].team == eteam) continue;
                        int uc = st.pos[oli];
                        if (g.can_atk(post_c, uc) || g.atk_dist_mat[post_c][uc] <= 1 || g.can_atk(ec, uc)) {
                            double asc = (st.flag[oli] != -1 ? 100.0 : 40.0) + (100 - st.hp[oli]);
                            if (g.can_atk(post_c, uc)) asc += 30.0;
                            if (asc > best_atk_sc) { best_atk_sc = asc; best_atk_target = ouid; }
                        }
                    }
                }

                if (flag_at_post && going_for_flag) {
                    // Adaptive opponent model: against aggressive/smart AIs (high attack ratio), predict bounce-attacks in Worlds 1, 2, 3!
                    bool predict_bounce_atk = (w == 1)
                                              || (w == 3 && p_atk_tendency > 0.52)
                                              || (w == 2 && p_atk_tendency > 0.64);
                    if (predict_bounce_atk && best_atk_target != -1) cmd.act = best_atk_target;
                    else cmd.act = -2;
                } else if (best_atk_target != -1) {
                    cmd.act = best_atk_target;
                } else if (flag_at_post) {
                    cmd.act = -2;
                } else {
                    cmd.act = -1;
                }
            }
            out_ecmds[li] = cmd;
        }
    };

    static constexpr int NWORLDS = 6;
    static constexpr double WORLD_W[NWORLDS] = {0.30, 0.22, 0.18, 0.12, 0.10, 0.08};
    Cmd root_enemy_worlds[NWORLDS][MAX_LOCAL_U];
    for (int w = 0; w < NWORLDS; ++w) gen_enemy_cmds(root_st, w, root_enemy_worlds[w]);

    // Helper: Generate smart candidate commands for unit k in any LocalState
    auto build_unit_cands = [&](const LocalState& st, int k, bool allow_spawn_pick, vector<Cmd>& out) {
        out.clear();
        if (!st.alive[k]) {
            out.push_back({4, -1});
            return;
        }
        int uc = st.pos[k];
        int ux = g.cx(uc), uy = g.cy(uc);
        for (int mv = 0; mv < 5; ++mv) {
            int nx = ux + DX[mv], ny = uy + DY[mv];
            if (mv != 4 && (!g.valid(nx, ny) || g.is_wall[g.cell(nx, ny)])) continue;
            int nc = (mv == 4) ? uc : g.cell(nx, ny);

            if (st.flag[k] != -1) {
                out.push_back({mv, -1});
                int hits_c = (st.hp[k] + g.damage - 1) / g.damage;
                int d_home_nc = g.base_dist[me][nc];
                if (!g.in_base[me][nc] && d_home_nc > hits_c) {
                    bool has_ally_escort = false;
                    for (int ak = 0; ak < 3; ++ak) {
                        if (ak != k && st.alive[ak] && st.flag[ak] == -1 && g.dist_mat[st.pos[ak]][nc] <= 3) {
                            has_ally_escort = true;
                            break;
                        }
                    }
                    if (!has_ally_escort) {
                        int locked_enemies = 0, near_enemies = 0, locked_ehits = 99;
                        bool hit_this_turn = false;
                        for (int li = 3; li < L; ++li) {
                            if (!st.alive[li] || st.flag[li] != -1 || st.immune[li]) continue;
                            int ec = st.pos[li];
                            if (g.dist_mat[ec][nc] <= 4) near_enemies++;
                            if (g.atk_dist_mat[ec][nc] <= 1) {
                                locked_enemies++;
                                locked_ehits = (st.hp[li] + g.damage - 1) / g.damage;
                                hit_this_turn = true;
                            }
                        }
                        int hits_after_drop = hits_c - (hit_this_turn ? 1 : 0);
                        if (locked_enemies == 1 && near_enemies == 1 && hits_after_drop >= 1 && hits_after_drop >= locked_ehits) {
                            out.push_back({mv, -3});
                        }
                    }
                }
            } else if (st.immune[k]) {
                bool can_pick = false;
                for (int fi = 0; fi < st.nf; ++fi)
                    if (st.flags[fi].on_ground && (st.flags[fi].cell == nc || st.flags[fi].cell == uc)) can_pick = true;
                if (allow_spawn_pick && p_spot_spawn_now > 0.0 && (g.cell_to_spot[nc] >= 0 || g.cell_to_spot[uc] >= 0)) can_pick = true;
                out.push_back({mv, can_pick ? -2 : -1});
            } else {
                bool can_pick = false;
                for (int fi = 0; fi < st.nf; ++fi)
                    if (st.flags[fi].on_ground && (st.flags[fi].cell == nc || st.flags[fi].cell == uc)) can_pick = true;
                if (allow_spawn_pick && p_spot_spawn_now > 0.0) {
                    int s1 = g.cell_to_spot[nc], s2 = g.cell_to_spot[uc];
                    if ((s1 >= 0 && !spot_has_home_flag[s1]) || (s2 >= 0 && !spot_has_home_flag[s2])) can_pick = true;
                }

                int targets[3];
                int nt = 0;
                for (int li = 3; li < L; ++li) {
                    if (!st.alive[li] || st.immune[li]) continue;
                    int ec = st.pos[li];
                    if (g.atk_dist_mat[ec][nc] <= 1 || g.atk_dist_mat[ec][uc] <= 1) {
                        int uid = local_uids[li];
                        if (nt < 3) {
                            targets[nt++] = uid;
                        } else {
                            // Replace lowest priority if better
                            int worst_i = 0;
                            int worst_sc = 999999;
                            for (int i = 0; i < 3; ++i) {
                                int l_idx = uid_to_local[targets[i]];
                                int sc_i = (st.flag[l_idx] != -1 ? 1000 : 0) - st.hp[l_idx];
                                if (sc_i < worst_sc) { worst_sc = sc_i; worst_i = i; }
                            }
                            int sc_new = (st.flag[li] != -1 ? 1000 : 0) - st.hp[li];
                            if (sc_new > worst_sc) targets[worst_i] = uid;
                        }
                    }
                }

                if (can_pick) out.push_back({mv, -2});
                for (int i = 0; i < nt; ++i) out.push_back({mv, targets[i]});
                if (nt == 0) out.push_back({mv, -1});
            }
        }
    };

    // Re-entrant exact 1-turn step simulator + state evaluator (works identically for Ply 1 and Ply 2!)
    auto sim_and_eval = [&](const LocalState& st, const Cmd my_cmds[3], const Cmd e_cmds[MAX_LOCAL_U],
                            int turn_offset, LocalState& nxt, double* out_step_reward = nullptr) -> double {
        nxt = st;
        int want_c[MAX_LOCAL_U];
        uint8_t blk[MAX_LOCAL_U];
        int dmg[MAX_LOCAL_U];

        // --- Step 2: Simultaneous Movement ---
        for (int li = 0; li < L; ++li) {
            if (!st.alive[li]) {
                want_c[li] = -1;
                blk[li] = 0;
                continue;
            }
            blk[li] = 0;
            g.scratch_owner[st.pos[li]] = li;
            int mv = (li < 3) ? my_cmds[li].mv : e_cmds[li].mv;
            if (mv == 4) {
                want_c[li] = st.pos[li];
            } else {
                int sx = g.cx(st.pos[li]) + DX[mv], sy = g.cy(st.pos[li]) + DY[mv];
                want_c[li] = (g.valid(sx, sy) && !g.is_wall[g.cell(sx, sy)]) ? g.cell(sx, sy) : st.pos[li];
            }
            g.scratch_want_cnt[want_c[li]]++;
        }

        for (int li = 0; li < L; ++li) {
            if (!st.alive[li]) continue;
            int wc = want_c[li];
            if (g.scratch_want_cnt[wc] > 1) blk[li] = 1;
            int j = g.scratch_owner[wc];
            if (j != -1 && j != li && want_c[j] == st.pos[li]) {
                if (sim_units[local_uids[li]].team != sim_units[local_uids[j]].team) {
                    blk[li] = 1;
                    blk[j] = 1;
                }
            }
        }

        while (true) {
            bool changed = false;
            for (int li = 0; li < L; ++li) {
                if (!st.alive[li] || blk[li]) continue;
                int wc = want_c[li];
                if (wc == st.pos[li]) continue;
                int j = g.scratch_owner[wc];
                if (j != -1 && (blk[j] || want_c[j] == st.pos[j])) {
                    blk[li] = 1;
                    changed = true;
                }
            }
            if (!changed) break;
        }

        // Clean scratch tables immediately so sim_and_eval is 100% re-entrant!
        for (int li = 0; li < L; ++li) {
            if (!st.alive[li]) continue;
            g.scratch_owner[st.pos[li]] = -1;
            g.scratch_want_cnt[want_c[li]] = 0;
            nxt.pos[li] = blk[li] ? st.pos[li] : want_c[li];
            dmg[li] = 0;
        }

        // --- Step 3: Simultaneous Attack & Death ---
        for (int li = 0; li < L; ++li) {
            if (!nxt.alive[li]) continue;
            int act = (li < 3) ? my_cmds[li].act : e_cmds[li].act;
            if (act < 0 || nxt.flag[li] != -1 || nxt.immune[li]) continue;
            if (act >= (int)uid_to_local.size()) continue;
            int tl = uid_to_local[act];
            if (tl == -1 || !nxt.alive[tl] || nxt.immune[tl]) continue;
            if (sim_units[act].team != sim_units[local_uids[li]].team && g.can_atk(nxt.pos[li], nxt.pos[tl])) {
                dmg[tl] += g.damage;
            }
        }

        double step_reward = 0.0;

        for (int li = 0; li < L; ++li) {
            if (!nxt.alive[li]) continue;
            int hits_before = (nxt.hp[li] + g.damage - 1) / g.damage;
            int hits_landed = dmg[li] / g.damage;
            int eff_hits = min(hits_before, hits_landed);
            int was_flag = nxt.flag[li];
            nxt.hp[li] -= dmg[li];

            if (li < 3) {
                if (eff_hits > 0) step_reward -= eff_hits * ((was_flag != -1) ? 72.0 : 52.0);
                if (nxt.hp[li] <= 0) {
                    nxt.alive[li] = 0;
                    step_reward -= (was_flag != -1) ? 190.0 : 122.0;
                    if (was_flag != -1 && nxt.nf < MAX_SIM_F) {
                        nxt.flags[nxt.nf++] = {was_flag, nxt.pos[li], true};
                        nxt.flag[li] = -1;
                    }
                }
            } else {
                if (eff_hits > 0) {
                    int eteam = sim_units[local_uids[li]].team;
                    double dw = denial_w[eteam];
                    int ep = nxt.pos[li];
                    // Scoped near_important: ONLY reward full combat value for enemies near OUR base, OUR carrier,
                    // or a flag that ONE OF OUR UNITS IS ACTIVELY CONTESTING within dist <= 3 (prevents 15p over-brawling!)
                    bool near_important = (teams == 2) || (g.base_dist[me][ep] <= 4);
                    if (!near_important) {
                        for (int k = 0; k < 3; ++k) {
                            if (nxt.alive[k] && nxt.flag[k] != -1 && g.dist_mat[ep][nxt.pos[k]] <= 4) {
                                near_important = true;
                                break;
                            }
                        }
                    }
                    if (!near_important) {
                        for (int fi = 0; fi < nxt.nf; ++fi) {
                            if (!nxt.flags[fi].on_ground) continue;
                            int fc = nxt.flags[fi].cell;
                            if (g.dist_mat[ep][fc] <= 2) {
                                for (int k = 0; k < 3; ++k) {
                                    if (nxt.alive[k] && nxt.flag[k] == -1 && g.dist_mat[nxt.pos[k]][fc] <= 3) {
                                        near_important = true;
                                        break;
                                    }
                                }
                            }
                            if (near_important) break;
                        }
                    }

                    double per_hit = 0.0;
                    if (was_flag != -1) per_hit = 100.0 + 145.0 * dw;
                    else if (near_important) per_hit = 56.0 + 48.0 * dw;
                    else per_hit = 10.0 + 42.0 * dw;

                    step_reward += eff_hits * per_hit;

                    if (nxt.hp[li] <= 0) {
                        nxt.alive[li] = 0;
                        if (was_flag != -1) step_reward += 195.0 + 245.0 * dw;
                        else if (near_important) step_reward += 96.0 + 85.0 * dw;
                        else step_reward += 24.0 + 80.0 * dw;

                        if (was_flag != -1 && nxt.nf < MAX_SIM_F) {
                            nxt.flags[nxt.nf++] = {was_flag, ep, true};
                            nxt.flag[li] = -1;
                        }
                    }
                }
            }
        }

        // --- Step 4: Pickup ---
        for (int li = 0; li < L; ++li) {
            if (!nxt.alive[li] || nxt.flag[li] != -1) continue;
            int act = (li < 3) ? my_cmds[li].act : e_cmds[li].act;
            if (act != -2) continue;
            int best_idx = -1, best_fid = 999999;
            for (int fi = 0; fi < nxt.nf; ++fi) {
                if (nxt.flags[fi].on_ground && nxt.flags[fi].cell == nxt.pos[li] && nxt.flags[fi].id < best_fid) {
                    best_fid = nxt.flags[fi].id;
                    best_idx = fi;
                }
            }
            if (best_idx != -1) {
                nxt.flag[li] = best_fid;
                nxt.flags[best_idx].on_ground = false;
            } else if (turn_offset == 0 && li < 3 && p_spot_spawn_now > 0.0) {
                int si = g.cell_to_spot[nxt.pos[li]];
                if (si >= 0 && !spot_has_home_flag[si]) step_reward += p_spot_spawn_now * 260.0;
            }
        }

        // --- Step 5: Drop ---
        for (int li = 0; li < L; ++li) {
            if (!nxt.alive[li] || nxt.flag[li] == -1) continue;
            int act = (li < 3) ? my_cmds[li].act : e_cmds[li].act;
            if (act == -3) {
                if (nxt.nf < MAX_SIM_F) nxt.flags[nxt.nf++] = {nxt.flag[li], nxt.pos[li], true};
                nxt.flag[li] = -1;
            }
        }

        // --- Step 6: Capture ---
        for (int li = 0; li < L; ++li) {
            if (!nxt.alive[li] || nxt.flag[li] == -1) continue;
            int t = sim_units[local_uids[li]].team;
            if (g.in_base[t][nxt.pos[li]]) {
                if (t == me) step_reward += 1000.0;
                else step_reward -= 1000.0 * denial_w[t];
                nxt.flag[li] = -1;
            }
        }

        // --- Post-Step-6 State Evaluation ---
        double state_val = 0.0;
        int rem_after = g.turns - (g.turn + turn_offset);

        int total_my_carriers_after = 0;
        for (int ak = 0; ak < 3; ++ak) if (nxt.alive[ak] && nxt.flag[ak] != -1) total_my_carriers_after++;

        for (int li = 0; li < L; ++li) {
            if (!nxt.alive[li] || nxt.flag[li] == -1) continue;
            int t = sim_units[local_uids[li]].team;
            int pos = nxt.pos[li];
            int hits_left = (nxt.hp[li] + g.damage - 1) / g.damage;

            if (t == me) {
                int d_raw = g.base_dist[me][pos];
                if (d_raw > rem_after) {
                    state_val += 35.0;
                    continue;
                }
                bool was_carrying = (st.flag[li] != -1);
                const auto& esc = has_escape[li] ? escape_info[li] : generic_escape;
                double path_cost = min(75.0, esc.cost[pos]);

                int best_next = pos;
                int best_next_score = 999;
                for (int nc : g.neighbors[pos]) {
                    if (g.base_dist[me][nc] < d_raw || (d_raw >= 2 && g.base_dist[me][nc] == d_raw)) {
                        int atkers = 0;
                        for (int eli = 3; eli < L; ++eli) {
                            if (!nxt.alive[eli] || nxt.flag[eli] != -1) continue;
                            if (g.atk_dist_mat[nxt.pos[eli]][nc] <= 1) atkers++;
                        }
                        int sc_n = atkers * 10 + (int)g.base_dist[me][nc];
                        if (sc_n < best_next_score) {
                            best_next_score = sc_n;
                            best_next = nc;
                        }
                    }
                }
                int best_b = g.spawn_order[me][0];
                for (int bc : g.spawn_order[me])
                    if (g.dist_mat[pos][bc] < g.dist_mat[pos][best_b]) best_b = bc;

                double future_hits = 0.0;
                int immediate_t1_hits = 0;
                for (int eli = 3; eli < L; ++eli) {
                    if (!nxt.alive[eli] || nxt.flag[eli] != -1) continue;
                    int ep = nxt.pos[eli];
                    int ehits = (nxt.hp[eli] + g.damage - 1) / g.damage;
                    bool screened = false;
                    for (int ak = 0; ak < 3; ++ak) {
                        if (ak != li && nxt.alive[ak] && nxt.flag[ak] == -1 && g.dist_mat[nxt.pos[ak]][ep] <= 1) {
                            screened = true;
                            break;
                        }
                    }
                    if (g.atk_dist_mat[ep][best_next] <= 1) {
                        if (!screened) immediate_t1_hits++;
                        double h_e = 0.0;
                        if (d_raw >= 1) h_e += 0.92;
                        if (d_raw >= 2) h_e += (ehits == 1 ? 0.45 : 0.68);
                        if (d_raw >= 3) h_e += 0.18 * min(4, d_raw - 2);
                        future_hits += screened ? (h_e * 0.35) : h_e;
                    } else {
                        int ad_b = g.atk_dist_mat[ep][best_b];
                        if (ad_b <= d_raw && ad_b <= 4) {
                            double cut_hits = min(1.5, (double)(d_raw - ad_b + 1) * 0.50) * (screened ? 0.35 : 1.0);
                            future_hits += cut_hits;
                        }
                    }
                }

                if (was_carrying) {
                    // Scale-consistent Bellman transition penalty in step_reward:
                    // Forward step (d_raw < d_start) adds 0.0 (already rewarded by -16.5*d_raw in state_val, avoiding Ply-2 pickup inflation!),
                    // while stalling (d_raw == d_start) or retreating (d_raw > d_start) incurs non-positive step_reward penalty
                    // so Ply 2 can NEVER erase a Ply-1 backward oscillation!
                    int d_start = st.alive[li] ? (int)g.base_dist[me][st.pos[li]] : d_raw;
                    double progress_pen = 0.0;
                    if (d_raw == d_start) progress_pen = -115.0;
                    else if (d_raw > d_start) progress_pen = -245.0 * (d_raw - d_start);

                    if (d_raw >= 1 && my_cmds[li].mv == 4) progress_pen -= 42.0;
                    step_reward += progress_pen;

                    double t1_danger_pen = (d_raw >= 1 && immediate_t1_hits >= hits_left)
                                           ? 148.0
                                           : (18.0 * immediate_t1_hits);

                    double cval = 895.0 - 16.5 * d_raw - 3.2 * path_cost + 36.0 * hits_left - t1_danger_pen;
                    state_val += cval;
                } else {
                    double surv_mult = 1.0;
                    if (d_raw >= 1) {
                        if (immediate_t1_hits >= hits_left) {
                            surv_mult = 0.22;
                        } else {
                            double risk = future_hits / (double)hits_left;
                            surv_mult = max(0.30, min(1.0, 1.14 - 0.52 * risk));
                        }
                    }
                    // Local healthy-ally handoff: ONLY defer 32-HP pickup when a >=66 HP free ally is within 3 steps
                    // and closer than enemies, so we NEVER leave an uncontested flag sitting on the ground!
                    if (hits_left == 1 && d_raw >= 7) {
                        bool healthy_ally_ready = false;
                        for (int ak = 0; ak < 3; ++ak) {
                            if (ak != li && nxt.alive[ak] && nxt.flag[ak] == -1 && nxt.hp[ak] > g.damage
                                && g.dist_mat[nxt.pos[ak]][pos] <= 2) {
                                healthy_ally_ready = true;
                            }
                        }
                        int closest_en = 999;
                        for (int eli = 3; eli < L; ++eli) {
                            if (nxt.alive[eli] && nxt.flag[eli] == -1)
                                closest_en = min(closest_en, (int)g.dist_mat[nxt.pos[eli]][pos]);
                        }
                        if (healthy_ally_ready && closest_en >= 3) surv_mult *= 0.48;
                    }

                    double hp_bonus = ((d_raw >= 5) ? 54.0 : (18.0 + 6.5 * d_raw)) * (hits_left - 1);
                    double triple_pen = (total_my_carriers_after >= 3 && teams >= 5 && d_raw >= 7) ? 260.0 : 0.0;
                    double base_worth = 890.0 - 11.5 * d_raw - 2.5 * path_cost + hp_bonus;
                    state_val += surv_mult * base_worth - triple_pen;
                }
            } else {
                int de = g.base_dist[t][pos];
                if (de > rem_after) continue;
                double our_hits_on_ec = 0.0;
                for (int k = 0; k < 3; ++k) {
                    if (!nxt.alive[k] || nxt.flag[k] != -1) continue;
                    int mp = nxt.pos[k];
                    int ad = g.atk_dist_mat[mp][pos];
                    if (ad == 0) our_hits_on_ec += min((double)de, 2.5);
                    else if (ad <= de) our_hits_on_ec += max(0.4, (double)(de - ad + 1) * 0.8);
                }
                double esurv = 1.0;
                if (our_hits_on_ec >= hits_left + 0.3) esurv = 0.18;
                else if (our_hits_on_ec >= hits_left - 0.3) esurv = 0.48;
                else esurv = max(0.75, 1.0 - 0.10 * our_hits_on_ec);

                double ec_val = esurv * max(250.0, 835.0 - 21.0 * de) + 22.0 * hits_left;
                state_val -= denial_w[t] * ec_val;
            }
        }

        // Ground flags control
        for (int fi = 0; fi < nxt.nf; ++fi) {
            if (!nxt.flags[fi].on_ground) continue;
            int fc = nxt.flags[fi].cell;
            int d_our_home = g.base_dist[me][fc];
            if (d_our_home + 1 > rem_after) continue;

            int min_my_d = 999, best_my_hits = 1, healthy_ally_d = 999;
            for (int k = 0; k < 3; ++k) {
                if (!nxt.alive[k] || nxt.flag[k] != -1) continue;
                int d = g.dist_mat[nxt.pos[k]][fc];
                int h = (nxt.hp[k] + g.damage - 1) / g.damage;
                if (d < min_my_d || (d == min_my_d && h > best_my_hits)) { min_my_d = d; best_my_hits = h; }
                if (h >= 2 && d < healthy_ally_d) healthy_ally_d = d;
            }
            int min_en_d = 999, best_en_hits = 1;
            for (int li = 3; li < L; ++li) {
                if (!nxt.alive[li] || nxt.flag[li] != -1) continue;
                int d = g.dist_mat[nxt.pos[li]][fc];
                int h = (nxt.hp[li] + g.damage - 1) / g.damage;
                if (d < min_en_d || (d == min_en_d && h > best_en_hits)) { min_en_d = d; best_en_hits = h; }
            }

            if (min_my_d < 999) {
                double f_full = max(250.0, 635.0 - 10.5 * d_our_home);
                double ctrl = 0.0;
                if (min_my_d == 0) ctrl = (min_en_d >= 2) ? 0.88 : (best_my_hits >= best_en_hits ? 0.80 : 0.45);
                else if (min_my_d < min_en_d) ctrl = max(0.15, 0.78 - 0.07 * min_my_d);
                else if (min_my_d == min_en_d) {
                    double duel = (best_my_hits > best_en_hits) ? 0.64 : (best_my_hits == best_en_hits ? 0.46 : 0.22);
                    ctrl = duel * max(0.2, 1.0 - 0.08 * min_my_d);
                } else ctrl = max(0.02, 0.18 - 0.04 * (min_my_d - min_en_d));

                state_val += f_full * ctrl;
                if (d_our_home >= 6 && healthy_ally_d <= 1 && min_en_d >= healthy_ally_d + 2) {
                    state_val += 85.0;
                }
            }
        }

        // Macro navigation & zone safety
        for (int k = 0; k < 3; ++k) {
            if (!nxt.alive[k]) continue;
            int pos = nxt.pos[k];

            if (turn_offset == 0 && g.stuck_cnt[k] > 0 && my_cmds[k].mv == g.prev_mv[k] && pos == st.pos[k]) {
                bool dealt_dmg = false;
                int act = my_cmds[k].act;
                if (act >= 0 && nxt.flag[k] == -1 && !st.immune[k]) {
                    int tl = (act < (int)uid_to_local.size()) ? uid_to_local[act] : -1;
                    if (tl != -1 && g.can_atk(pos, nxt.pos[tl])) dealt_dmg = true;
                }
                if (!dealt_dmg) state_val -= 28.0 * g.stuck_cnt[k];
            }

            if (nxt.flag[k] != -1) continue;

            int ti = assigned_task[k];
            int target_c = nav_target[k];
            int d_to_target = 999;
            if (target_c != -1) {
                d_to_target = g.dist_mat[pos][target_c];
                double nav_w = 15.0;
                if (ti >= 0 && tasks[ti].type == 1) nav_w = 22.0;
                else if (ti >= 0 && tasks[ti].type == 2) nav_w = 18.5;
                state_val -= nav_w * d_to_target;

                if (ti >= 0 && tasks[ti].type == 2) {
                    int e_uid = tasks[ti].ref_id;
                    int eli = uid_to_local[e_uid];
                    if (eli != -1 && nxt.alive[eli] && nxt.flag[eli] != -1) {
                        int ep = nxt.pos[eli];
                        state_val -= 12.0 * g.atk_dist_mat[pos][ep];
                        int et = sim_units[e_uid].team;
                        int d_et_pos = g.base_dist[et][pos];
                        int d_et_ep = g.base_dist[et][ep];
                        if (d_et_pos < d_et_ep) {
                            state_val += 24.0;
                            // Extra bonus for standing directly on enemy carrier's shortest-path corridor to base!
                            if (g.dist_mat[ep][pos] + d_et_pos == d_et_ep) state_val += 14.0;
                        }
                    }
                }

                if (ti >= 0 && tasks[ti].type == 1) {
                    int ck = tasks[ti].ref_id;
                    if (nxt.alive[ck] && nxt.flag[ck] != -1) {
                        int cp = nxt.pos[ck];
                        if (g.dist_mat[pos][cp] <= 3) state_val += 15.0;
                    }
                }
            }

            int enemy_guns = 0;
            for (int eli = 3; eli < L; ++eli) {
                if (!nxt.alive[eli] || nxt.flag[eli] != -1) continue;
                if (g.can_atk(nxt.pos[eli], pos)) enemy_guns++;
            }
            int hits_k = (nxt.hp[k] + g.damage - 1) / g.damage;
            int ally_support = 0;
            for (int ak = 0; ak < 3; ++ak) {
                if (ak != k && nxt.alive[ak] && nxt.flag[ak] == -1 && g.dist_mat[nxt.pos[ak]][pos] <= 3)
                    ally_support++;
            }

            bool high_sacrifice_duty = (ti >= 0 && (tasks[ti].type == 1 || tasks[ti].type == 2));
            if (!high_sacrifice_duty && enemy_guns >= hits_k && enemy_guns > ally_support + 1) {
                state_val -= 58.0 + 20.0 * (enemy_guns - hits_k);
            } else if (hits_k == 1 || (teams >= 3 && !high_sacrifice_duty && d_to_target >= 3)) {
                if (enemy_guns > 0) {
                    double pen = (hits_k == 1) ? 26.0 : 16.0;
                    state_val -= pen * enemy_guns;
                }
            }
        }

        if (out_step_reward) *out_step_reward = step_reward;
        return step_reward + state_val;
    };

    // 6. Ply-1 Enumeration across all 6 Enemy Scenario Worlds
    vector<Cmd> cand[3];
    for (int k = 0; k < 3; ++k) build_unit_cands(root_st, k, true, cand[k]);

    struct ScoredJoint {
        double score1;
        Cmd cmds[3];
    };
    static constexpr int TOP_K = 10;
    ScoredJoint top_joints[TOP_K];
    int n_top = 0;

    Cmd try_cmds[3];
    LocalState dummy_nxt;

    for (const auto& c0 : cand[0]) {
        if (n_top > 0 && elapsed_ms() > ply1_budget_ms) break;
        try_cmds[0] = c0;
        for (const auto& c1 : cand[1]) {
            try_cmds[1] = c1;
            for (const auto& c2 : cand[2]) {
                try_cmds[2] = c2;
                double ev = 0.0;
                double worst_v = 1e18;
                for (int w = 0; w < NWORLDS; ++w) {
                    double wv = sim_and_eval(root_st, try_cmds, root_enemy_worlds[w], 0, dummy_nxt);
                    ev += WORLD_W[w] * wv;
                    if (wv < worst_v) worst_v = wv;
                }
                double sc1 = 0.88 * ev + 0.12 * worst_v;

                if (n_top < TOP_K) {
                    top_joints[n_top++] = {sc1, {c0, c1, c2}};
                    for (int i = n_top - 1; i > 0 && top_joints[i].score1 > top_joints[i - 1].score1; --i)
                        swap(top_joints[i], top_joints[i - 1]);
                } else if (sc1 > top_joints[TOP_K - 1].score1) {
                    top_joints[TOP_K - 1] = {sc1, {c0, c1, c2}};
                    for (int i = TOP_K - 1; i > 0 && top_joints[i].score1 > top_joints[i - 1].score1; --i)
                        swap(top_joints[i], top_joints[i - 1]);
                }
            }
        }
    }

    // 7. Selective 2-Ply Tactical Lookahead on Top-K candidates when local enemies exist!
    Cmd best_cmds[3] = {top_joints[0].cmds[0], top_joints[0].cmds[1], top_joints[0].cmds[2]};

    if (L > 3 && g.turn < g.turns && n_top > 1) {
        static constexpr int PLY2_WORLDS = 2;
        static constexpr double PLY2_WW[2] = {0.58, 0.42}; // World 0 (standard greedy) + World 1 (aggressive hunter)
        double best_combined = -1e18;
        vector<Cmd> p2_cand[3];

        for (int ti = 0; ti < n_top; ++ti) {
            if (ti > 0 && elapsed_ms() > ply2_budget_ms) break;
            double ply2_ev = 0.0;
            for (int pw = 0; pw < PLY2_WORLDS; ++pw) {
                LocalState st1;
                double r1_step = 0.0;
                sim_and_eval(root_st, top_joints[ti].cmds, root_enemy_worlds[pw], 0, st1, &r1_step);

                // At start of Turn t+1, all Turn-t respawn immunities expire!
                for (int li = 0; li < L; ++li) st1.immune[li] = 0;

                Cmd e_cmds2[MAX_LOCAL_U];
                gen_enemy_cmds(st1, pw, e_cmds2);

                // Pick top-2 single-unit moves per unit for Turn t+1 -> at most 2x2x2 = 8 joint Ply-2 rollouts!
                Cmd best2_u[3][2];
                int n2_u[3] = {0, 0, 0};
                Cmd probe_cmds[3] = {{4, -1}, {4, -1}, {4, -1}};
                LocalState st2;

                for (int k = 0; k < 3; ++k) {
                    build_unit_cands(st1, k, false, p2_cand[k]);
                    double bsc0 = -1e18, bsc1 = -1e18;
                    for (const auto& ck : p2_cand[k]) {
                        probe_cmds[0] = {4, -1}; probe_cmds[1] = {4, -1}; probe_cmds[2] = {4, -1};
                        probe_cmds[k] = ck;
                        double v = sim_and_eval(st1, probe_cmds, e_cmds2, 1, st2);
                        if (v > bsc0) {
                            bsc1 = bsc0; best2_u[k][1] = best2_u[k][0];
                            bsc0 = v;    best2_u[k][0] = ck;
                            n2_u[k] = min(2, n2_u[k] + 1);
                        } else if (v > bsc1) {
                            bsc1 = v;    best2_u[k][1] = ck;
                            n2_u[k] = 2;
                        }
                    }
                    if (n2_u[k] == 0) { best2_u[k][0] = {4, -1}; n2_u[k] = 1; }
                }

                double best_p2 = -1e18;
                Cmd p2_try[3];
                for (int i0 = 0; i0 < n2_u[0]; ++i0) {
                    p2_try[0] = best2_u[0][i0];
                    for (int i1 = 0; i1 < n2_u[1]; ++i1) {
                        p2_try[1] = best2_u[1][i1];
                        for (int i2 = 0; i2 < n2_u[2]; ++i2) {
                            p2_try[2] = best2_u[2][i2];
                            double v2 = sim_and_eval(st1, p2_try, e_cmds2, 1, st2);
                            if (v2 > best_p2) best_p2 = v2;
                        }
                    }
                }
                // Exact 2-step discounted Bellman return: R_1 + gamma * (R_2 + Phi(s_2))!
                double traj_val = r1_step + 0.97 * best_p2;
                ply2_ev += PLY2_WW[pw] * traj_val;
            }
            double combined = 0.58 * top_joints[ti].score1 + 0.42 * ply2_ev;
            if (combined > best_combined) {
                best_combined = combined;
                best_cmds[0] = top_joints[ti].cmds[0];
                best_cmds[1] = top_joints[ti].cmds[1];
                best_cmds[2] = top_joints[ti].cmds[2];
            }
        }
    }

    for (int k = 0; k < 3; ++k) {
        const auto& u = sim_units[3 * me + k];
        g.prev_pos[k] = (u.x != -1) ? g.cell(u.x, u.y) : -1;
        g.prev_mv[k] = best_cmds[k].mv;
    }

    string out = to_string(g.turn);
    for (int k = 0; k < 3; ++k) {
        out += ' ';
        out += MV_CHAR[best_cmds[k].mv];
        out += ' ';
        int act = best_cmds[k].act;
        if (act == -1) out += '-';
        else if (act == -2) out += 'P';
        else if (act == -3) out += 'X';
        else out += to_string(act);
    }
    return out;
}

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    Game g;
    while (read_turn(g)) {
        cout << decide(g) << endl;
    }
    return 0;
}
