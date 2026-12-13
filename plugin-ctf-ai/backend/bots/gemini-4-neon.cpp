#include <bits/stdc++.h>
using namespace std;

// Directions: 0=U, 1=D, 2=L, 3=R, 4=S
static constexpr int DX[5] = {0, 0, -1, 1, 0};
static constexpr int DY[5] = {-1, 1, 0, 0, 0};
static constexpr char MOVE_CHAR[5] = {'U', 'D', 'L', 'R', 'S'};

struct Unit {
    int id, team, x, y, hp, flag, respawn_at;
};

struct Flag {
    int id;
    string status; // "home", "dropped", "carried", "cooldown"
    int x, y, holder, return_at;
};

struct Event {
    string type;
    vector<int> args;
};

struct Game {
    int teams = 0, me = 0, size = 0, turns = 0, hp = 0, damage = 0;
    int respawn = 0, flag_return = 0, flag_cooldown = 0;
    vector<string> map;
    vector<pair<int, int>> bases;
    vector<pair<int, int>> spots;

    int turn = 0;
    vector<int> score;
    vector<Unit> units;
    vector<Flag> flags;
    vector<Event> events;
};

bool read_turn(Game& g) {
    string w;
    while (cin >> w) {
        if (w == "INIT") {
            cin >> g.teams >> g.me >> g.size >> g.turns >> g.hp >> g.damage
                >> g.respawn >> g.flag_return >> g.flag_cooldown;
        } else if (w == "MAP") {
            g.map.assign(g.size, "");
            for (auto& row : g.map) cin >> row;
        } else if (w == "BASES") {
            int k; cin >> k; g.bases.resize(k);
            for (auto& b : g.bases) cin >> b.first >> b.second;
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
            }
        } else if (w == "FLAGS") {
            int k; cin >> k; g.flags.resize(k);
            for (auto& f : g.flags) {
                string tag;
                cin >> tag >> f.id >> f.status >> f.x >> f.y >> f.holder >> f.return_at;
            }
        } else if (w == "EVENTS") {
            int k; cin >> k; g.events.assign(k, {});
            string line;
            getline(cin, line);
            for (auto& e : g.events) {
                getline(cin, line);
                istringstream in(line);
                string tag;
                in >> tag >> e.type;
                for (int v; in >> v;) e.args.push_back(v);
            }
        } else if (w == "END") {
            return true;
        }
    }
    return false;
}

struct PUnit {
    int id = -1, team = -1;
    int pos = -1;
    int hp = 0;
    int flag = -1;
    bool immune = false;
    bool alive() const { return pos >= 0; }
};

enum RoleType {
    ROLE_CARRY = 0,
    ROLE_ESCORT = 1,
    ROLE_FETCH = 2,
    ROLE_INTERCEPT = 3,
    ROLE_CAMP = 4,
    ROLE_HUNT = 5
};

struct MacroTask {
    RoleType type = ROLE_CAMP;
    int target_id = -1;
    int target_cell = -1;
    int aux_id = -1;
    double priority = 0.0;
};

struct BotBrain {
    bool initialized = false;
    int N = 0, ME = 0, SZ = 0, NCELL = 0;
    int CENTER = 0;
    int OWN_SPOT_DIST = 0;

    vector<uint8_t> wall;
    vector<int8_t> base_owner;
    vector<array<int, 9>> spawn_order;
    vector<int> spot_cell;
    vector<int> base_center_cell;

    vector<uint8_t> dist_all;
    vector<vector<uint8_t>> base_dist;
    vector<int> step_to;
    vector<int> static_ebase_danger;

    // Persistent memory across turns (for anti-oscillation!)
    int prev_my_pos[3] = {-1, -1, -1};
    int prev_my_flag[3] = {-1, -1, -1};
    int carrier_stall_turns[3] = {0, 0, 0};

    // Reusable scratch buffers
    vector<int> cell_count_buf;
    vector<int> cell_owner_buf;

    inline int cid(int x, int y) const { return y * SZ + x; }
    inline int dist(int a, int b) const { return dist_all[(size_t)a * NCELL + b]; }

    inline bool can_attack_cell(int a, int b) const {
        if (a < 0 || b < 0 || a == b) return false;
        int ax = a % SZ, ay = a / SZ;
        int bx = b % SZ, by = b / SZ;
        int dx = bx - ax, dy = by - ay;
        int adx = abs(dx), ady = abs(dy);
        int d = adx + ady;
        if (d > 2) return false;
        if (d == 1) return true;
        if (adx == 2) return !wall[cid(ax + dx / 2, ay)];
        if (ady == 2) return !wall[cid(ax, ay + dy / 2)];
        return !wall[cid(ax + dx, ay)] || !wall[cid(ax, ay + dy)];
    }

    void init(const Game& g) {
        if (initialized) return;
        initialized = true;
        N = g.teams;
        ME = g.me;
        SZ = g.size;
        NCELL = SZ * SZ;
        CENTER = cid(SZ / 2, SZ / 2);

        wall.assign(NCELL, 0);
        for (int y = 0; y < SZ; y++)
            for (int x = 0; x < SZ; x++)
                if (g.map[y][x] == '#') wall[cid(x, y)] = 1;

        base_owner.assign(NCELL, -1);
        base_center_cell.resize(N);
        spawn_order.resize(N);
        int cent_x = SZ / 2, cent_y = SZ / 2;
        for (int t = 0; t < N; t++) {
            int bx = g.bases[t].first, by = g.bases[t].second;
            base_center_cell[t] = cid(bx, by);
            vector<pair<int, int>> cells;
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    int x = bx + dx, y = by + dy;
                    base_owner[cid(x, y)] = (int8_t)t;
                    cells.push_back({x, y});
                }
            }
            stable_sort(cells.begin(), cells.end(), [&](const pair<int, int>& a, const pair<int, int>& b) {
                int da = abs(a.first - cent_x) + abs(a.second - cent_y);
                int db = abs(b.first - cent_x) + abs(b.second - cent_y);
                if (da != db) return da < db;
                int ta = abs(a.first - bx) + 2 * abs(a.second - by);
                int tb = abs(b.first - bx) + 2 * abs(b.second - by);
                return ta < tb;
            });
            for (int i = 0; i < 9; i++) spawn_order[t][i] = cid(cells[i].first, cells[i].second);
        }

        spot_cell.resize(g.spots.size());
        for (size_t i = 0; i < g.spots.size(); i++)
            spot_cell[i] = cid(g.spots[i].first, g.spots[i].second);

        step_to.assign(NCELL * 5, 0);
        for (int c = 0; c < NCELL; c++) {
            int x = c % SZ, y = c / SZ;
            for (int m = 0; m < 5; m++) {
                int nx = x + DX[m], ny = y + DY[m];
                if (nx >= 0 && nx < SZ && ny >= 0 && ny < SZ && !wall[cid(nx, ny)])
                    step_to[c * 5 + m] = cid(nx, ny);
                else
                    step_to[c * 5 + m] = c;
            }
        }

        dist_all.assign((size_t)NCELL * NCELL, 250);
        vector<int> q(NCELL);
        for (int src = 0; src < NCELL; src++) {
            if (wall[src]) continue;
            uint8_t* drow = &dist_all[(size_t)src * NCELL];
            int head = 0, tail = 0;
            drow[src] = 0;
            q[tail++] = src;
            while (head < tail) {
                int u = q[head++];
                uint8_t nd = drow[u] + 1;
                int x = u % SZ, y = u / SZ;
                if (y > 0) { int v = u - SZ; if (!wall[v] && drow[v] > nd) { drow[v] = nd; q[tail++] = v; } }
                if (y + 1 < SZ) { int v = u + SZ; if (!wall[v] && drow[v] > nd) { drow[v] = nd; q[tail++] = v; } }
                if (x > 0) { int v = u - 1; if (!wall[v] && drow[v] > nd) { drow[v] = nd; q[tail++] = v; } }
                if (x + 1 < SZ) { int v = u + 1; if (!wall[v] && drow[v] > nd) { drow[v] = nd; q[tail++] = v; } }
            }
        }

        base_dist.assign(N, vector<uint8_t>(NCELL, 250));
        for (int t = 0; t < N; t++) {
            int head = 0, tail = 0;
            for (int i = 0; i < 9; i++) {
                int bc = spawn_order[t][i];
                if (!wall[bc]) {
                    base_dist[t][bc] = 0;
                    q[tail++] = bc;
                }
            }
            while (head < tail) {
                int u = q[head++];
                uint8_t nd = base_dist[t][u] + 1;
                for (int m = 0; m < 4; m++) {
                    int v = step_to[u * 5 + m];
                    if (v != u && base_dist[t][v] > nd) {
                        base_dist[t][v] = nd;
                        q[tail++] = v;
                    }
                }
            }
        }

        OWN_SPOT_DIST = base_dist[ME][spot_cell[ME]];

        static_ebase_danger.assign(NCELL, 0);
        for (int c = 0; c < NCELL; c++) {
            if (wall[c]) continue;
            for (int t = 0; t < N; t++) {
                if (t == ME) continue;
                int db = base_dist[t][c];
                if (db == 0) static_ebase_danger[c] += 32;
                else if (db == 1) static_ebase_danger[c] += 22;
                else if (db == 2) static_ebase_danger[c] += 11;
            }
        }

        cell_count_buf.assign(NCELL, 0);
        cell_owner_buf.assign(NCELL, -1);
    }

    static void resolve_moves(int m, const int* start_pos, const int* want_pos, const int* team,
                              int* out_pos, uint8_t* out_blocked,
                              int* cell_count, int* cell_owner) {
        for (int i = 0; i < m; i++) {
            cell_count[want_pos[i]]++;
            cell_owner[start_pos[i]] = i;
            out_blocked[i] = 0;
        }
        for (int i = 0; i < m; i++) {
            if (cell_count[want_pos[i]] > 1) out_blocked[i] = 1;
        }
        for (int i = 0; i < m; i++) {
            int j = cell_owner[want_pos[i]];
            if (j >= 0 && j != i && want_pos[j] == start_pos[i] && team[i] != team[j]) {
                out_blocked[i] = 1;
                out_blocked[j] = 1;
            }
        }
        bool changed = true;
        while (changed) {
            changed = false;
            for (int i = 0; i < m; i++) {
                if (out_blocked[i] || want_pos[i] == start_pos[i]) continue;
                int j = cell_owner[want_pos[i]];
                if (j >= 0 && (out_blocked[j] || want_pos[j] == start_pos[j])) {
                    out_blocked[i] = 1;
                    changed = true;
                }
            }
        }
        for (int i = 0; i < m; i++) {
            out_pos[i] = out_blocked[i] ? start_pos[i] : want_pos[i];
        }
        for (int i = 0; i < m; i++) {
            cell_count[want_pos[i]] = 0;
            cell_owner[start_pos[i]] = -1;
        }
    }

    void compute_safe_base_dist(const vector<int>& cell_threat_1,
                                const vector<int>& cell_threat_2,
                                const vector<int>& respawn_danger,
                                int w1, int w2, vector<int>& d) const {
        const int INF = 1e9;
        d.assign(NCELL, INF);
        using P = pair<int, int>;
        priority_queue<P, vector<P>, greater<P>> pq;
        for (int i = 0; i < 9; i++) {
            int bc = spawn_order[ME][i];
            if (!wall[bc]) {
                int c0 = cell_threat_1[bc] * (w1 / 2);
                d[bc] = c0;
                pq.push({c0, bc});
            }
        }
        while (!pq.empty()) {
            int du = pq.top().first;
            int u = pq.top().second;
            pq.pop();
            if (du > d[u]) continue;
            for (int m = 0; m < 4; m++) {
                int v = step_to[u * 5 + m];
                if (v == u) continue;
                int step_cost = 100 + cell_threat_1[v] * w1 + cell_threat_2[v] * w2
                                + static_ebase_danger[v] + respawn_danger[v];
                int nd = du + step_cost;
                if (nd < d[v]) {
                    d[v] = nd;
                    pq.push({nd, v});
                }
            }
        }
    }

    string decide(const Game& g) {
        auto t_start = chrono::steady_clock::now();
        init(g);
        const int UCNT = (int)g.units.size();
        const int REM = g.turns - g.turn + 1;

        // 1. Exact Pre-Step-1 Projection
        vector<PUnit> pu(UCNT);
        vector<uint8_t> occ(NCELL, 0);
        for (int i = 0; i < UCNT; i++) {
            const auto& u = g.units[i];
            pu[i].id = u.id;
            pu[i].team = u.team;
            pu[i].hp = u.hp;
            pu[i].flag = u.flag;
            if (u.x >= 0) {
                pu[i].pos = cid(u.x, u.y);
                occ[pu[i].pos] = 1;
            }
        }
        for (int i = 0; i < UCNT; i++) {
            const auto& u = g.units[i];
            if (u.x < 0 && u.respawn_at != -1 && u.respawn_at <= g.turn) {
                for (int k = 0; k < 9; k++) {
                    int sc = spawn_order[u.team][k];
                    if (!occ[sc]) {
                        pu[i].pos = sc;
                        pu[i].hp = g.hp;
                        pu[i].flag = -1;
                        pu[i].immune = true;
                        occ[sc] = 1;
                        break;
                    }
                }
            }
        }

        int my_ids[3] = {3 * ME, 3 * ME + 1, 3 * ME + 2};
        vector<int> alive_my;
        for (int k = 0; k < 3; k++) {
            int uid = my_ids[k];
            if (pu[uid].alive()) {
                alive_my.push_back(k);
                if (pu[uid].flag >= 0 && pu[uid].flag == prev_my_flag[k] && prev_my_pos[k] >= 0) {
                    if (base_dist[ME][pu[uid].pos] >= base_dist[ME][prev_my_pos[k]])
                        carrier_stall_turns[k]++;
                    else
                        carrier_stall_turns[k] = 0;
                } else {
                    carrier_stall_turns[k] = 0;
                }
            } else {
                carrier_stall_turns[k] = 0;
            }
        }

        // Dynamic enemy respawn danger (enemies spawning within 5 turns)
        vector<int> respawn_danger(NCELL, 0);
        for (int i = 0; i < UCNT; i++) {
            const auto& u = g.units[i];
            if (u.team == ME) continue;
            if (u.x < 0 && u.respawn_at != -1) {
                int in_t = u.respawn_at - g.turn;
                if (in_t >= 1 && in_t <= 5) {
                    int sc = spawn_order[u.team][0];
                    int sx = sc % SZ, sy = sc / SZ;
                    int pen = (in_t <= 2) ? 55 : 28;
                    for (int dy = -3; dy <= 3; dy++) {
                        int ny = sy + dy;
                        if (ny < 0 || ny >= SZ) continue;
                        for (int dx = -3; dx <= 3; dx++) {
                            int nx = sx + dx;
                            if (nx < 0 || nx >= SZ) continue;
                            int ad = abs(dx) + abs(dy);
                            if (ad <= 3) {
                                int c = cid(nx, ny);
                                if (!wall[c]) respawn_danger[c] += pen / (ad == 0 ? 1 : ad);
                            }
                        }
                    }
                }
            }
        }

        // Flag status after Step 1
        struct PFlag {
            int id;
            int status; // 0=home, 1=dropped, 2=carried, 3=cooldown/returning_now
            int pos;
            int holder;
            int return_at;
        };
        vector<PFlag> pf(g.flags.size());
        vector<uint8_t> spot_taken(spot_cell.size(), 0);
        vector<int> cell_flag(NCELL, -1);
        int returning_now = 0;
        int min_return_in = 999;

        for (size_t i = 0; i < g.flags.size(); i++) {
            const auto& f = g.flags[i];
            pf[i].id = f.id;
            pf[i].holder = f.holder;
            pf[i].return_at = f.return_at;
            if (f.status == "home") {
                pf[i].status = 0;
                pf[i].pos = cid(f.x, f.y);
                if (cell_flag[pf[i].pos] == -1) cell_flag[pf[i].pos] = f.id;
                for (size_t s = 0; s < spot_cell.size(); s++)
                    if (spot_cell[s] == pf[i].pos) spot_taken[s] = 1;
            } else if (f.status == "dropped") {
                if (f.return_at != -1 && f.return_at <= g.turn) {
                    pf[i].status = 3;
                    pf[i].pos = -1;
                    returning_now++;
                    min_return_in = 0;
                } else {
                    pf[i].status = 1;
                    pf[i].pos = cid(f.x, f.y);
                    if (cell_flag[pf[i].pos] == -1) cell_flag[pf[i].pos] = f.id;
                    if (f.return_at != -1) min_return_in = min(min_return_in, f.return_at - g.turn);
                }
            } else if (f.status == "carried") {
                pf[i].status = 2;
                pf[i].pos = (f.holder >= 0 && pu[f.holder].alive()) ? pu[f.holder].pos : -1;
            } else {
                pf[i].status = 3;
                pf[i].pos = -1;
                if (f.return_at != -1) {
                    if (f.return_at <= g.turn) {
                        returning_now++;
                        min_return_in = 0;
                    } else {
                        min_return_in = min(min_return_in, f.return_at - g.turn);
                    }
                }
            }
        }

        int num_free_spots = 0;
        vector<uint8_t> is_free_spot_cell(NCELL, 0);
        for (size_t s = 0; s < spot_cell.size(); s++) {
            if (!spot_taken[s]) {
                num_free_spots++;
                is_free_spot_cell[spot_cell[s]] = 1;
            }
        }
        double spawn_prob_now = (returning_now > 0 && num_free_spots > 0)
                                    ? min(1.0, (double)returning_now / num_free_spots)
                                    : 0.0;

        // 2. Exact Gaussian Bradley-Terry Marginal Pairwise Rival Weights!
        vector<double> rival_w(N, 0.0);
        int my_score = g.score[ME];
        double sigma = max(1.10, sqrt(REM / 22.0) * (N <= 5 ? 1.25 : 0.95));
        for (int t = 0; t < N; t++) {
            if (t == ME) continue;
            if (N == 2) {
                rival_w[t] = 1.15;
                if (g.turn > 300) {
                    if (my_score > g.score[t]) rival_w[t] = 1.65;
                    else if (my_score < g.score[t]) rival_w[t] = 0.92;
                }
            } else {
                double base_w = 1.0 / (N - 1);
                double diff = (double)(g.score[t] - my_score);
                double gauss = exp(-0.5 * (diff / sigma) * (diff / sigma));
                double late_boost = (g.turn > 220) ? (1.0 + 1.45 * (g.turn - 220) / 180.0) : 1.0;
                if (REM <= 22 && abs(diff) <= 2.0) late_boost *= 1.80;
                rival_w[t] = min(0.95, base_w * (0.24 + 2.40 * gauss) * late_boost);
            }
        }

        // 3. Threat fields
        vector<int> threat1(NCELL, 0), threat2(NCELL, 0);
        for (int i = 0; i < UCNT; i++) {
            if (!pu[i].alive() || pu[i].team == ME) continue;
            if (pu[i].flag >= 0 || pu[i].immune) continue;
            int ep = pu[i].pos;
            int ex = ep % SZ, ey = ep / SZ;
            for (int dy = -3; dy <= 3; dy++) {
                int ny = ey + dy;
                if (ny < 0 || ny >= SZ) continue;
                for (int dx = -3; dx <= 3; dx++) {
                    int nx = ex + dx;
                    if (nx < 0 || nx >= SZ) continue;
                    int ad = abs(dx) + abs(dy);
                    if (ad > 3) continue;
                    int c = cid(nx, ny);
                    if (wall[c]) continue;
                    bool hit1 = false;
                    for (int m = 0; m < 5; m++) {
                        int nep = step_to[ep * 5 + m];
                        if (can_attack_cell(nep, c)) { hit1 = true; break; }
                    }
                    if (hit1) threat1[c]++;
                    else threat2[c]++;
                }
            }
        }

        // Lazy Dijkstra: only compute tiers actually needed this turn!
        vector<int> safe_base_tier[3]; // 0=full, 1=mid, 2=low
        bool need_tier[3] = {true, false, false}; // tier 0 always used for fetch evaluation
        for (int k : alive_my) {
            int hp = pu[my_ids[k]].hp;
            if (hp <= g.damage) need_tier[2] = true;
            else if (hp <= 2 * g.damage) need_tier[1] = true;
        }
        if (need_tier[0]) compute_safe_base_dist(threat1, threat2, respawn_danger, 55, 12, safe_base_tier[0]);
        if (need_tier[1]) compute_safe_base_dist(threat1, threat2, respawn_danger, 95, 20, safe_base_tier[1]);
        if (need_tier[2]) compute_safe_base_dist(threat1, threat2, respawn_danger, 155, 30, safe_base_tier[2]);

        auto get_safe_base = [&](int hp, int c) -> int {
            if (hp <= g.damage && need_tier[2]) return safe_base_tier[2][c];
            if (hp <= 2 * g.damage && need_tier[1]) return safe_base_tier[1][c];
            return safe_base_tier[0][c];
        };

        // Precompute each enemy's nearest pickable flag
        vector<int> enemy_nearest_flag(UCNT, -1);
        for (int e = 0; e < UCNT; e++) {
            if (!pu[e].alive() || pu[e].team == ME || pu[e].flag >= 0) continue;
            int best_f = -1, best_d = 999;
            for (const auto& f : pf) {
                if (f.status == 0 || f.status == 1) {
                    int d = dist(pu[e].pos, f.pos);
                    if (d < best_d) { best_d = d; best_f = f.id; }
                }
            }
            enemy_nearest_flag[e] = best_f;
        }

        // 4. Macro Task Generation
        vector<MacroTask> tasks;
        vector<int> my_carriers;
        for (int k : alive_my) {
            if (pu[my_ids[k]].flag >= 0) my_carriers.push_back(k);
        }

        // 4a. ESCORT tasks
        for (int ck : my_carriers) {
            int cuid = my_ids[ck];
            int cpos = pu[cuid].pos;
            int d_home = base_dist[ME][cpos];
            if (d_home > REM) continue;
            if (d_home <= 1 && threat1[cpos] == 0) continue;

            vector<pair<double, int>> threats;
            for (int e = 0; e < UCNT; e++) {
                if (!pu[e].alive() || pu[e].team == ME || pu[e].flag >= 0) continue;
                int de = dist(pu[e].pos, cpos);
                int deb = base_dist[ME][pu[e].pos];
                if (de <= min(11, d_home + 4)) {
                    double danger = 15.0 / (de + 1.0);
                    if (deb <= d_home) danger *= 1.95; // Enemy ahead of carrier!
                    else if (de <= 3) danger *= 1.50;
                    else if (deb > d_home + 3 && de > 5) continue;
                    threats.push_back({danger, e});
                }
            }
            sort(threats.rbegin(), threats.rend());

            if (!threats.empty() || (pu[cuid].hp <= g.damage && d_home >= 3)) {
                int main_e = threats.empty() ? -1 : threats[0].second;
                MacroTask mt;
                mt.type = ROLE_ESCORT;
                mt.target_id = cuid;
                mt.aux_id = main_e;
                if (main_e >= 0) {
                    int epos = pu[main_e].pos;
                    int best_sc = epos, best_sc_val = -1e9;
                    int ex0 = epos % SZ, ey0 = epos / SZ;
                    for (int dy = -2; dy <= 2; dy++) {
                        for (int dx = -2; dx <= 2; dx++) {
                            int nx = ex0 + dx, ny = ey0 + dy;
                            if (nx < 0 || nx >= SZ || ny < 0 || ny >= SZ) continue;
                            int sc = cid(nx, ny);
                            if (wall[sc] || sc == cpos || dist(sc, epos) > 2) continue;
                            int val = 0;
                            if (can_attack_cell(sc, epos)) val += 38;
                            if (dist(sc, epos) + dist(sc, cpos) == dist(epos, cpos)) val += 55;
                            val -= dist(sc, cpos) * 5 + dist(sc, epos) * 8;
                            if (val > best_sc_val) { best_sc_val = val; best_sc = sc; }
                        }
                    }
                    mt.target_cell = best_sc;
                } else {
                    mt.target_cell = cpos;
                }
                double hp_urg = (pu[cuid].hp <= g.damage) ? 1.85 : (pu[cuid].hp <= 2 * g.damage ? 1.42 : 1.15);
                double n_bonus = (N >= 6) ? 1.38 : 1.08;
                mt.priority = (2.55 + 0.45 * min(2, (int)threats.size())) * hp_urg * n_bonus;
                tasks.push_back(mt);

                if (threats.size() >= 1 && d_home >= 2) {
                    MacroTask mt2 = mt;
                    int idx2 = (threats.size() >= 2) ? 1 : 0;
                    mt2.aux_id = threats[idx2].second;
                    mt2.target_cell = pu[threats[idx2].second].pos;
                    mt2.priority *= 0.64;
                    tasks.push_back(mt2);
                }
            }
        }

        // 4b. FETCH tasks
        for (const auto& f : pf) {
            if (f.status != 0 && f.status != 1) continue;
            int fpos = f.pos;
            int d_ret = base_dist[ME][fpos];
            if (d_ret > REM) continue;

            int near_e = 0;
            for (int e = 0; e < UCNT; e++) {
                if (!pu[e].alive() || pu[e].team == ME || pu[e].flag >= 0) continue;
                if (dist(pu[e].pos, fpos) <= 5) near_e++;
            }

            MacroTask mt;
            mt.type = ROLE_FETCH;
            mt.target_id = f.id;
            mt.target_cell = fpos;
            mt.priority = 1.0;
            tasks.push_back(mt);

            if (d_ret <= OWN_SPOT_DIST + 5 && near_e >= 1) {
                MacroTask mt2 = mt;
                mt2.priority = 0.64;
                tasks.push_back(mt2);
            }
        }

        // 4c. INTERCEPT tasks (FAST bounding-box scan!)
        vector<int> path_cells;
        path_cells.reserve(128);
        for (int e = 0; e < UCNT; e++) {
            if (!pu[e].alive() || pu[e].team == ME || pu[e].flag < 0) continue;
            int epos = pu[e].pos;
            int et = pu[e].team;
            int d_eb = base_dist[et][epos];
            if (d_eb == 0 || d_eb > REM) continue;
            int needed_hits = (pu[e].hp + g.damage - 1) / g.damage;

            int third_party = 0;
            for (int o = 0; o < UCNT; o++) {
                if (!pu[o].alive() || pu[o].team == ME || pu[o].team == et || pu[o].flag >= 0) continue;
                if (dist(pu[o].pos, epos) <= 3) third_party++;
            }

            int ex = epos % SZ, ey = epos / SZ;
            int bx = g.bases[et].first, by = g.bases[et].second;
            int x0 = max(1, min(ex, bx) - 2), x1 = min(SZ - 2, max(ex, bx) + 2);
            int y0 = max(1, min(ey, by) - 2), y1 = min(SZ - 2, max(ey, by) + 2);
            path_cells.clear();
            for (int y = y0; y <= y1; y++) {
                for (int x = x0; x <= x1; x++) {
                    int c = cid(x, y);
                    if (wall[c]) continue;
                    int de = dist(epos, c);
                    int db = base_dist[et][c];
                    if (de <= d_eb && de + db <= d_eb + 1) path_cells.push_back(c);
                }
            }

            int best_ic = epos;
            double best_ic_score = -1e9;
            int total_our_hits = third_party;

            for (int k : alive_my) {
                int uid = my_ids[k];
                if (pu[uid].flag >= 0) continue;
                int upos = pu[uid].pos;
                int u_best_hits = 0, u_best_c = epos, u_best_k = 999;
                for (int pc : path_cells) {
                    int k_arr = dist(epos, pc);
                    int du = dist(upos, pc);
                    if (max(0, du - 2) <= k_arr) {
                        int rem_after = d_eb - k_arr;
                        int block_bonus = (du <= k_arr && k_arr >= 1) ? 1 : 0;
                        int hits = 1 + rem_after + block_bonus;
                        if (hits > u_best_hits || (hits == u_best_hits && k_arr < u_best_k)) {
                            u_best_hits = hits;
                            u_best_c = pc;
                            u_best_k = k_arr;
                        }
                    }
                }
                if (u_best_hits > 0) {
                    total_our_hits += u_best_hits;
                    double sc = u_best_hits * 10.0 - u_best_k * 2.0 - base_dist[ME][u_best_c] * 0.5;
                    if (sc > best_ic_score) {
                        best_ic_score = sc;
                        best_ic = u_best_c;
                    }
                }
            }

            if (total_our_hits >= needed_hits) {
                int d_steal = base_dist[ME][best_ic];
                double steal_ev = 0.0;
                int est_k = max(1, dist(epos, best_ic));
                if (est_k + d_steal + 1 <= REM) {
                    double p_steal = (N == 2) ? 0.72 : max(0.08, 0.85 - 0.032 * d_steal);
                    if (d_steal <= OWN_SPOT_DIST + 2) p_steal = max(p_steal, 0.84);
                    steal_ev = p_steal / (est_k + d_steal + 4.0);
                }
                double deny_ev = (d_eb <= REM) ? (rival_w[et] / max(3.5, (double)d_eb + 3.0)) : 0.0;
                if (steal_ev + deny_ev > 0.024) {
                    MacroTask mt;
                    mt.type = ROLE_INTERCEPT;
                    mt.target_id = e;
                    mt.target_cell = best_ic;
                    mt.priority = (N == 2) ? ((steal_ev + deny_ev + 0.05) * 24.5) : ((N <= 12) ? ((steal_ev + deny_ev + 0.06) * 26.0) : ((steal_ev + deny_ev) * 15.5));
                    tasks.push_back(mt);
                    if (needed_hits >= 2 && (N <= 5 || d_steal <= OWN_SPOT_DIST + 3)) {
                        MacroTask mt2 = mt;
                        mt2.priority *= 0.76;
                        tasks.push_back(mt2);
                    }
                }
            }
        }

        // 4d. CAMP tasks on top free spots
        {
            vector<pair<double, int>> spot_scores;
            for (size_t s = 0; s < spot_cell.size(); s++) {
                if (spot_taken[s]) continue;
                int sc = spot_cell[s];
                int d_home = base_dist[ME][sc];
                if (d_home + 1 > REM) continue;
                double val = 1.0 / (d_home + 3.5);
                if ((int)s == ME) val *= 1.65;
                else if ((int)s == N) val *= 1.25;
                else if (d_home <= OWN_SPOT_DIST + 4) val *= 1.20;
                if (min_return_in <= 8) val *= (1.0 + 1.0 / (min_return_in + 1.0));
                val /= (1.0 + 0.18 * threat1[sc]);
                spot_scores.push_back({val, (int)s});
            }
            sort(spot_scores.rbegin(), spot_scores.rend());
            int keep = min((int)spot_scores.size(), 4);
            for (int i = 0; i < keep; i++) {
                int s = spot_scores[i].second;
                MacroTask mt;
                mt.type = ROLE_CAMP;
                mt.target_id = s;
                mt.target_cell = spot_cell[s];
                mt.priority = spot_scores[i].first * 4.5;
                tasks.push_back(mt);
            }
        }

        // 4e. TERRITORIAL BORDER DEFENSE & 2p HUNT tasks!
        // Defend our home sector ruthlessly so aggressive neighbors can't bully us off our own turf!
        for (int e = 0; e < UCNT; e++) {
            if (!pu[e].alive() || pu[e].team == ME || pu[e].flag >= 0 || pu[e].immune) continue;
            int epos = pu[e].pos;
            int min_my_d = 999;
            for (int k : alive_my)
                if (pu[my_ids[k]].flag < 0) min_my_d = min(min_my_d, dist(pu[my_ids[k]].pos, epos));
            if (min_my_d > 5) continue;
            int d_my_base = base_dist[ME][epos];
            bool in_home_turf = (d_my_base <= OWN_SPOT_DIST + 1);
            if (N <= 12 || pu[e].hp <= g.damage || in_home_turf) {
                MacroTask mt;
                mt.type = ROLE_HUNT;
                mt.target_id = e;
                mt.target_cell = epos;
                double w = rival_w[pu[e].team];
                double hp_mul = (pu[e].hp <= g.damage) ? 2.4 : (pu[e].hp <= 2 * g.damage ? 1.35 : 0.85);
                double turf_w = in_home_turf ? (d_my_base <= OWN_SPOT_DIST - 2 ? 0.35 : 0.22) : 0.0;
                mt.priority = (0.30 * w + turf_w) * hp_mul;
                tasks.push_back(mt);
            }
        }

        // Unified task pruning happens below after computing true per-unit utility!

        auto task_unit_score = [&](int k, const MacroTask& mt) -> double {
            int uid = my_ids[k];
            int upos = pu[uid].pos;
            int uhp = pu[uid].hp;
            if (mt.type == ROLE_ESCORT) {
                int cpos = pu[mt.target_id].pos;
                int d = dist(upos, mt.target_cell);
                int dc = dist(upos, cpos);
                if (dc > base_dist[ME][cpos] + 6 && d > 8) return -1e6;
                double hp_bonus = (uhp >= g.hp) ? 1.22 : (uhp > g.damage ? 1.0 : 0.72);
                return mt.priority * hp_bonus * 12.5 / (d + 3.5);
            } else if (mt.type == ROLE_FETCH) {
                int fid = mt.target_id;
                const auto& f = pf[fid];
                int fpos = f.pos;
                int d_pick = dist(upos, fpos);
                int d_ret = base_dist[ME][fpos];
                if (d_pick + d_ret > REM) return -1e6;
                if (f.status == 1 && f.return_at != -1 && g.turn + d_pick >= f.return_at) return -1e6;

                int min_ed = 999, close_e = 0;
                for (int e = 0; e < UCNT; e++) {
                    if (!pu[e].alive() || pu[e].team == ME || pu[e].flag >= 0) continue;
                    int de = dist(pu[e].pos, fpos);
                    if (de <= d_pick + 2) close_e++;
                    if (enemy_nearest_flag[e] == fid || de <= 3) {
                        if (de < min_ed) min_ed = de;
                    }
                }
                double p_win = 0.95;
                if (d_pick > min_ed + 3) p_win = 0.08;
                else if (d_pick == min_ed + 3) p_win = 0.16;
                else if (d_pick == min_ed + 2) p_win = 0.28;
                else if (d_pick == min_ed + 1) p_win = 0.44;
                else if (d_pick == min_ed) p_win = (uhp >= g.hp - g.damage ? 0.68 : 0.50);
                else if (d_pick + 1 == min_ed) p_win = 0.88;

                int safe_ret = get_safe_base(uhp, fpos);
                double ret_turns = safe_ret / 100.0;
                double hp_factor = (uhp >= g.hp) ? 1.0 : (uhp > g.damage ? 0.86 : 0.62);
                if (close_e == 0 && d_ret <= OWN_SPOT_DIST + 2) hp_factor = max(hp_factor, 0.92);
                double p_surv = hp_factor * exp(-0.04 * max(0.0, ret_turns - d_ret));

                double home_mul = 1.0;
                if (d_ret <= OWN_SPOT_DIST + 2) home_mul = 1.40;
                else if (N >= 6 && d_ret > OWN_SPOT_DIST + 8) home_mul = 0.52;
                if (f.status == 1 && d_ret <= OWN_SPOT_DIST) home_mul *= 1.25;

                return mt.priority * home_mul * 22.0 * p_win * p_surv / (d_pick + 0.90 * ret_turns + 3.0);
            } else if (mt.type == ROLE_INTERCEPT) {
                int eid = mt.target_id;
                int epos = pu[eid].pos;
                int et = pu[eid].team;
                int d_eb = base_dist[et][epos];
                int d_to_ic = dist(upos, mt.target_cell);
                int k_arr = dist(epos, mt.target_cell);
                if (max(0, d_to_ic - 2) > k_arr && dist(upos, epos) > d_eb + 1) return -1e6;
                double hp_f = (uhp > g.damage) ? 1.08 : 0.85;
                return mt.priority * hp_f * 12.5 / (d_to_ic + 3.5);
            } else if (mt.type == ROLE_CAMP) {
                int d = dist(upos, mt.target_cell);
                return mt.priority * 8.5 / (d + 3.5);
            } else {
                int d = dist(upos, mt.target_cell);
                double hp_f = (uhp <= g.damage && pu[mt.target_id].hp > g.damage) ? 0.30 : 1.0;
                return mt.priority * hp_f * 9.0 / (d + 2.5);
            }
        };

        MacroTask unit_task[3];
        vector<int> free_my;
        for (int k = 0; k < 3; k++) {
            int uid = my_ids[k];
            if (!pu[uid].alive()) {
                unit_task[k] = {ROLE_CAMP, ME, spot_cell[ME], -1, 0.0};
            } else if (pu[uid].flag >= 0) {
                unit_task[k] = {ROLE_CARRY, pu[uid].flag, base_center_cell[ME], -1, 100.0};
            } else {
                free_my.push_back(k);
            }
        }

        if (!free_my.empty() && !tasks.empty()) {
            int NF = (int)free_my.size();
            // Prune tasks using TRUE max per-unit utility (fixes dropping home-spot FETCH/CAMP in N=10..15!)
            if (tasks.size() > 16) {
                vector<pair<double, int>> ranked;
                ranked.reserve(tasks.size());
                for (int ti = 0; ti < (int)tasks.size(); ti++) {
                    double best_u = -1e9;
                    for (int fi = 0; fi < NF; fi++) best_u = max(best_u, task_unit_score(free_my[fi], tasks[ti]));
                    ranked.push_back({best_u, ti});
                }
                partial_sort(ranked.begin(), ranked.begin() + 16, ranked.end(),
                             [](const pair<double, int>& a, const pair<double, int>& b) { return a.first > b.first; });
                vector<MacroTask> kept;
                kept.reserve(16);
                for (int i = 0; i < 16; i++) kept.push_back(tasks[ranked[i].second]);
                tasks.swap(kept);
            }
            int NT = (int)tasks.size();
            vector<vector<double>> ut_val(NF, vector<double>(NT, -1e6));
            for (int fi = 0; fi < NF; fi++)
                for (int ti = 0; ti < NT; ti++)
                    ut_val[fi][ti] = task_unit_score(free_my[fi], tasks[ti]);

            double best_assign_score = -1e18;
            int best_choice[3] = {0, 0, 0};

            auto eval_assign = [&](int* ch) {
                double sc = 0.0;
                for (int fi = 0; fi < NF; fi++) {
                    if (ut_val[fi][ch[fi]] < -1e5) return;
                    sc += ut_val[fi][ch[fi]];
                }
                for (int i = 0; i < NF; i++) {
                    for (int j = i + 1; j < NF; j++) {
                        if (ch[i] == ch[j]) return;
                        if (tasks[ch[i]].type == ROLE_CAMP && tasks[ch[j]].type == ROLE_CAMP &&
                            tasks[ch[i]].target_id == tasks[ch[j]].target_id) sc -= 6.0;
                        if (tasks[ch[i]].type == ROLE_INTERCEPT && tasks[ch[j]].type == ROLE_INTERCEPT &&
                            tasks[ch[i]].target_id == tasks[ch[j]].target_id &&
                            pu[tasks[ch[i]].target_id].hp > g.damage) sc += 1.4;
                    }
                }
                if (sc > best_assign_score) {
                    best_assign_score = sc;
                    for (int fi = 0; fi < NF; fi++) best_choice[fi] = ch[fi];
                }
            };

            int ch[3] = {0, 0, 0};
            if (NF == 1) {
                for (int a = 0; a < NT; a++) { ch[0] = a; eval_assign(ch); }
            } else if (NF == 2) {
                for (int a = 0; a < NT; a++) {
                    if (ut_val[0][a] < -1e5) continue;
                    for (int b = 0; b < NT; b++) {
                        if (a == b || ut_val[1][b] < -1e5) continue;
                        ch[0] = a; ch[1] = b; eval_assign(ch);
                    }
                }
            } else {
                for (int a = 0; a < NT; a++) {
                    if (ut_val[0][a] < -1e5) continue;
                    for (int b = 0; b < NT; b++) {
                        if (a == b || ut_val[1][b] < -1e5) continue;
                        for (int c = 0; c < NT; c++) {
                            if (c == a || c == b || ut_val[2][c] < -1e5) continue;
                            ch[0] = a; ch[1] = b; ch[2] = c; eval_assign(ch);
                        }
                    }
                }
            }

            if (best_assign_score > -1e17) {
                for (int fi = 0; fi < NF; fi++) unit_task[free_my[fi]] = tasks[best_choice[fi]];
            } else {
                for (int fi = 0; fi < NF; fi++) {
                    int best_t = -1; double bv = -1e18;
                    for (int ti = 0; ti < NT; ti++) {
                        if (ut_val[fi][ti] > bv) { bv = ut_val[fi][ti]; best_t = ti; }
                    }
                    if (best_t >= 0) unit_task[free_my[fi]] = tasks[best_t];
                    else unit_task[free_my[fi]] = {ROLE_CAMP, ME, spot_cell[ME], -1, 0.0};
                }
            }
        }

        // Refine intercept target cell per unit (bounding box!)
        for (int k : alive_my) {
            if (unit_task[k].type == ROLE_INTERCEPT) {
                int uid = my_ids[k];
                int upos = pu[uid].pos;
                int eid = unit_task[k].target_id;
                int epos = pu[eid].pos;
                int et = pu[eid].team;
                int d_eb = base_dist[et][epos];
                int ex = epos % SZ, ey = epos / SZ;
                int bx = g.bases[et].first, by = g.bases[et].second;
                int x0 = max(1, min(ex, bx) - 2), x1 = min(SZ - 2, max(ex, bx) + 2);
                int y0 = max(1, min(ey, by) - 2), y1 = min(SZ - 2, max(ey, by) + 2);
                int best_c = epos;
                double best_v = -1e9;
                for (int y = y0; y <= y1; y++) {
                    for (int x = x0; x <= x1; x++) {
                        int c = cid(x, y);
                        if (wall[c]) continue;
                        int de = dist(epos, c);
                        int db = base_dist[et][c];
                        if (de > d_eb || de + db > d_eb + 1) continue;
                        int du = dist(upos, c);
                        if (max(0, du - 2) <= de) {
                            double v = (du <= de && de >= 1) ? 34.0 : 0.0;
                            v -= de * 4.0 + du * 1.5;
                            v += (d_eb - de) * 2.0;
                            if (v > best_v) { best_v = v; best_c = c; }
                        }
                    }
                }
                unit_task[k].target_cell = best_c;
            }
        }

        // 5. All-Team-Aware 5-Move Probabilistic Enemy Predictor
        vector<int> local_enemies;
        local_enemies.reserve(24);
        for (int e = 0; e < UCNT; e++) {
            if (!pu[e].alive() || pu[e].team == ME) continue;
            int min_d = 999;
            for (int k : alive_my) min_d = min(min_d, dist(pu[e].pos, pu[my_ids[k]].pos));
            if (min_d <= 5) local_enemies.push_back(e);
        }

        const int NE = (int)local_enemies.size();
        vector<int> e_want0(NE), e_want1(NE);
        vector<array<double, 5>> e_move_prob(NE);
        vector<array<int, 5>> e_move_dest(NE);
        vector<uint8_t> e_likely_pickup(NE, 0);
        vector<int> e_foes;
        e_foes.reserve(16);

        for (int ei = 0; ei < NE; ei++) {
            int e = local_enemies[ei];
            int ep = pu[e].pos;
            int et = pu[e].team;

            e_foes.clear();
            for (int o = 0; o < UCNT; o++) {
                if (!pu[o].alive() || pu[o].team == et || pu[o].immune) continue;
                if (dist(pu[o].pos, ep) <= 5) e_foes.push_back(o);
            }

            int best_fpos = -1, best_fd0 = 999;
            for (const auto& f : pf) {
                if (f.status == 0 || f.status == 1) {
                    int d = dist(ep, f.pos);
                    if (d < best_fd0) { best_fd0 = d; best_fpos = f.pos; }
                }
            }

            double logit[5], aggr_score[5];
            for (int m = 0; m < 5; m++) {
                int np = step_to[ep * 5 + m];
                e_move_dest[ei][m] = np;
                if (m < 4 && np == ep) { logit[m] = -1e9; aggr_score[m] = -1e9; continue; }
                double v = 0.0, va = 0.0;
                if (pu[e].flag >= 0) {
                    int db0 = base_dist[et][ep], db1 = base_dist[et][np];
                    v += (db0 - db1) * 6.5;
                    va += (db0 - db1) * 5.2;
                    int hits = 0;
                    for (int o : e_foes)
                        if (pu[o].flag < 0 && can_attack_cell(pu[o].pos, np)) hits++;
                    v -= hits * 1.35;
                    va -= hits * 2.2;
                    if (m == 4) { v -= 1.3; va -= 1.3; }
                } else {
                    if (cell_flag[np] >= 0) { v += 6.5; va += 3.8; }
                    if (best_fpos >= 0) {
                        int d0 = dist(ep, best_fpos), d1 = dist(np, best_fpos);
                        v += (d0 - d1) * 2.3;
                        va += (d0 - d1) * 0.9;
                    }
                    double best_foe_v = 0.0, best_my_v = 0.0;
                    for (int o : e_foes) {
                        int op = pu[o].pos;
                        int d0 = dist(ep, op), d1 = dist(np, op);
                        double fv = 0.0;
                        if (can_attack_cell(np, op)) {
                            fv = (pu[o].flag >= 0) ? 6.0 : (pu[o].hp <= g.damage ? 4.4 : 2.5);
                        } else if (d1 < d0 && d0 <= 4) {
                            fv = (pu[o].flag >= 0) ? 3.4 : 1.1;
                        }
                        if (fv > best_foe_v) best_foe_v = fv;
                        if (pu[o].team == ME && fv > best_my_v) best_my_v = fv;
                    }
                    v += best_foe_v;
                    va += best_foe_v + best_my_v * 1.7;
                    if (pu[e].hp <= g.damage) {
                        int threats = 0;
                        for (int o : e_foes)
                            if (pu[o].flag < 0 && can_attack_cell(pu[o].pos, np)) threats++;
                        v -= threats * 1.1;
                    }
                    if (m == 4) v -= 0.4;
                }
                logit[m] = v;
                aggr_score[m] = va;
            }

            double mx = -1e18, best_va = -1e18;
            int best_m0 = 4, best_ma = 4;
            for (int m = 0; m < 5; m++) {
                if (logit[m] > mx) { mx = logit[m]; best_m0 = m; }
                if (aggr_score[m] > best_va) { best_va = aggr_score[m]; best_ma = m; }
            }
            double sum_w = 0.0;
            for (int m = 0; m < 5; m++) {
                if (logit[m] < -1e8) { e_move_prob[ei][m] = 0.0; continue; }
                double w = exp(max(-12.0, (logit[m] - mx) * 0.90));
                e_move_prob[ei][m] = w;
                sum_w += w;
            }
            for (int m = 0; m < 5; m++) e_move_prob[ei][m] /= max(1e-9, sum_w);

            e_want0[ei] = e_move_dest[ei][best_m0];
            if (e_move_dest[ei][best_ma] != e_want0[ei]) {
                e_want1[ei] = e_move_dest[ei][best_ma];
            } else {
                int best_m2 = best_m0;
                double mx2 = -1e18;
                for (int m = 0; m < 5; m++) {
                    if (m != best_m0 && logit[m] > mx2 && logit[m] >= mx - 3.0) {
                        mx2 = logit[m]; best_m2 = m;
                    }
                }
                e_want1[ei] = e_move_dest[ei][best_m2];
            }
            if (pu[e].flag < 0 && cell_flag[e_want0[ei]] >= 0 && e_move_prob[ei][best_m0] >= 0.48)
                e_likely_pickup[ei] = 1;
        }

        // 6. Exact Joint 3-Unit 1-Ply Search (retaining Top-K candidates for 2-Ply refinement!)
        vector<int> f_moves[3];
        for (int k = 0; k < 3; k++) {
            int uid = my_ids[k];
            if (!pu[uid].alive()) {
                f_moves[k].push_back(4);
            } else {
                int p = pu[uid].pos;
                for (int m = 0; m < 5; m++) {
                    if (m < 4 && step_to[p * 5 + m] == p) continue;
                    f_moves[k].push_back(m);
                }
            }
        }

        const int SIM_MAX = 3 + NE;
        vector<int> sim_start(SIM_MAX), sim_want(SIM_MAX), sim_team(SIM_MAX);
        vector<int> sim_pos0(SIM_MAX), sim_pos1(SIM_MAX);
        vector<uint8_t> sim_blk0(SIM_MAX), sim_blk1(SIM_MAX);

        int sim_my_idx[3] = {-1, -1, -1};
        int NF_ALIVE = 0;
        for (int k = 0; k < 3; k++) {
            int uid = my_ids[k];
            if (pu[uid].alive()) {
                sim_my_idx[k] = NF_ALIVE;
                sim_start[NF_ALIVE] = pu[uid].pos;
                sim_team[NF_ALIVE] = ME;
                NF_ALIVE++;
            }
        }
        for (int ei = 0; ei < NE; ei++) {
            int e = local_enemies[ei];
            sim_start[NF_ALIVE + ei] = pu[e].pos;
            sim_team[NF_ALIVE + ei] = pu[e].team;
        }
        const int SIM_N = NF_ALIVE + NE;

        int carrier_pref_cell[3] = {-1, -1, -1};
        for (int ck : my_carriers) {
            int cp = pu[my_ids[ck]].pos;
            int best_nc = cp, best_sd = 1e9;
            for (int m = 0; m < 4; m++) {
                int nc = step_to[cp * 5 + m];
                if (nc == cp) continue;
                int sd = base_dist[ME][nc] * 100 + get_safe_base(pu[my_ids[ck]].hp, nc);
                if (sd < best_sd) { best_sd = sd; best_nc = nc; }
            }
            carrier_pref_cell[ck] = best_nc;
        }

        auto calc_hit_prob = [&](int my_start, int my_after, int ei) -> double {
            int e = local_enemies[ei];
            int ep = pu[e].pos;
            double prob = 0.0;
            for (int m = 0; m < 5; m++) {
                double pm = e_move_prob[ei][m];
                if (pm < 1e-4) continue;
                int edest = e_move_dest[ei][m];
                int e_after = edest;
                if (edest == my_after || (edest == my_start && my_after == ep)) e_after = ep;
                if (can_attack_cell(my_after, e_after)) prob += pm;
            }
            return prob;
        };

        auto eval_positional_unit = [&](int k, int npos, uint8_t blocked, const int* e_pos, const uint8_t* e_blk) -> double {
            int uid = my_ids[k];
            if (!pu[uid].alive()) return 0.0;
            const auto& mt = unit_task[k];
            double val = 0.0;

            if (pu[uid].flag >= 0) {
                if (base_dist[ME][pu[uid].pos] > REM && (N >= 3 || my_score >= g.score[1 - ME])) {
                    int min_ed = 99;
                    for (int ei = 0; ei < NE; ei++) min_ed = min(min_ed, dist(npos, e_pos[ei]));
                    val += min_ed * 45.0;
                } else if (base_owner[npos] == ME) {
                    val += 2600.0;
                } else {
                    int db0 = base_dist[ME][pu[uid].pos];
                    int db1 = base_dist[ME][npos];
                    int dprog = db0 - db1;
                    // Anti-oscillation boost if carrier stalled last turn!
                    double stall_push = min(90.0, carrier_stall_turns[k] * 45.0);
                    if (dprog > 0) val += 230.0 + stall_push;
                    else if (dprog == 0) val -= 22.0 + stall_push * 0.5;
                    else val -= 265.0 + stall_push;

                    // Direct anti-ping-pong penalty for stepping back onto prev_my_pos!
                    if (npos == prev_my_pos[k] && npos != pu[uid].pos && pu[uid].flag == prev_my_flag[k])
                        val -= 140.0;

                    int sd0 = get_safe_base(pu[uid].hp, pu[uid].pos);
                    int sd1 = get_safe_base(pu[uid].hp, npos);
                    val += (sd0 - sd1) * 0.78;

                    val -= (static_ebase_danger[npos] + respawn_danger[npos]) * 0.65;
                }
            } else {
                if (mt.type == ROLE_FETCH) {
                    int tpos = mt.target_cell;
                    int d0 = dist(pu[uid].pos, tpos);
                    int d1 = dist(npos, tpos);
                    val += (d0 - d1) * 125.0;
                    if (npos == tpos) val += 58.0;
                } else if (mt.type == ROLE_ESCORT) {
                    int cuid = mt.target_id;
                    int tpos = mt.target_cell;
                    int d0 = dist(pu[uid].pos, tpos);
                    int d1 = dist(npos, tpos);
                    val += (d0 - d1) * 95.0;
                    for (int ei = 0; ei < NE; ei++) {
                        int e = local_enemies[ei];
                        if (pu[e].flag >= 0 || pu[e].immune) continue;
                        if (e == mt.aux_id || dist(e_pos[ei], pu[cuid].pos) <= 4) {
                            if (can_attack_cell(npos, e_pos[ei])) val += 46.0;
                            if (e_blk[ei]) val += 125.0;
                        }
                    }
                    for (int ck : my_carriers) {
                        if (my_ids[ck] == cuid && npos == carrier_pref_cell[ck] && pu[uid].pos != npos)
                            val -= 28.0;
                    }
                } else if (mt.type == ROLE_INTERCEPT) {
                    int eid = mt.target_id;
                    int tpos = mt.target_cell;
                    int d0 = dist(pu[uid].pos, tpos);
                    int d1 = dist(npos, tpos);
                    val += (d0 - d1) * 102.0;
                    for (int ei = 0; ei < NE; ei++) {
                        if (local_enemies[ei] == eid) {
                            int ep_new = e_pos[ei];
                            if (can_attack_cell(npos, ep_new)) val += 68.0;
                            if (e_blk[ei]) val += 165.0;
                            int et = pu[eid].team;
                            if (dist(npos, ep_new) <= 2 && base_dist[et][npos] < base_dist[et][ep_new])
                                val += 48.0;
                        }
                    }
                } else if (mt.type == ROLE_CAMP) {
                    int tpos = mt.target_cell;
                    int d0 = dist(pu[uid].pos, tpos);
                    int d1 = dist(npos, tpos);
                    val += (d0 - d1) * 65.0;
                    if (npos == tpos) val += 24.0;
                } else {
                    int eid = mt.target_id;
                    int d0 = dist(pu[uid].pos, mt.target_cell);
                    int d1 = dist(npos, mt.target_cell);
                    val += (d0 - d1) * 75.0;
                    for (int ei = 0; ei < NE; ei++) {
                        if (local_enemies[ei] == eid && can_attack_cell(npos, e_pos[ei])) val += 48.0;
                    }
                }
                if (spawn_prob_now > 0.0 && is_free_spot_cell[npos]) {
                    val += spawn_prob_now * 95.0 / (1.0 + 0.04 * base_dist[ME][npos]);
                }
            }

            if (blocked && pu[uid].flag >= 0) val -= 115.0;
            return val;
        };

        // Precompute per-enemy flag-contest status once before the 125-move search
        uint8_t e_contests_flag[64] = {};
        for (int ei = 0; ei < NE; ei++) {
            for (const auto& f : pf) {
                if ((f.status == 0 || f.status == 1) && dist(e_want0[ei], f.pos) <= 2) {
                    e_contests_flag[ei] = 1;
                    break;
                }
            }
        }
        struct Candidate {
            int mv[3];
            int act[3];
            int my_pos0[3];
            int inc_dmg0[3];
            double score1;
        };
        vector<Candidate> cands;
        cands.reserve(125);

        for (int m0 : f_moves[0]) {
            for (int m1 : f_moves[1]) {
                for (int m2 : f_moves[2]) {
                    int mv[3] = {m0, m1, m2};

                    int fwant[3] = {-1, -1, -1};
                    bool self_collide = false;
                    for (int k = 0; k < 3; k++) {
                        int uid = my_ids[k];
                        if (!pu[uid].alive()) continue;
                        fwant[k] = step_to[pu[uid].pos * 5 + mv[k]];
                        for (int j = 0; j < k; j++) {
                            if (fwant[j] >= 0 && fwant[j] == fwant[k]) self_collide = true;
                        }
                    }
                    if (self_collide) continue;

                    for (int k = 0; k < 3; k++)
                        if (sim_my_idx[k] >= 0) sim_want[sim_my_idx[k]] = fwant[k];
                    for (int ei = 0; ei < NE; ei++) sim_want[NF_ALIVE + ei] = e_want0[ei];
                    resolve_moves(SIM_N, sim_start.data(), sim_want.data(), sim_team.data(),
                                  sim_pos0.data(), sim_blk0.data(), cell_count_buf.data(), cell_owner_buf.data());

                    for (int ei = 0; ei < NE; ei++) sim_want[NF_ALIVE + ei] = e_want1[ei];
                    resolve_moves(SIM_N, sim_start.data(), sim_want.data(), sim_team.data(),
                                  sim_pos1.data(), sim_blk1.data(), cell_count_buf.data(), cell_owner_buf.data());

                    int my_pos0[3], my_pos1[3];
                    uint8_t my_blk0[3] = {}, my_blk1[3] = {};
                    for (int k = 0; k < 3; k++) {
                        int si = sim_my_idx[k];
                        if (si >= 0) {
                            my_pos0[k] = sim_pos0[si]; my_blk0[k] = sim_blk0[si];
                            my_pos1[k] = sim_pos1[si]; my_blk1[k] = sim_blk1[si];
                        } else {
                            my_pos0[k] = my_pos1[k] = -1;
                        }
                    }
                    const int* ep0 = sim_pos0.data() + NF_ALIVE;
                    const int* ep1 = sim_pos1.data() + NF_ALIVE;
                    const uint8_t* eb0 = sim_blk0.data() + NF_ALIVE;
                    const uint8_t* eb1 = sim_blk1.data() + NF_ALIVE;

                    double pos_score = 0.0;
                    for (int k = 0; k < 3; k++) {
                        if (!pu[my_ids[k]].alive()) continue;
                        pos_score += 0.65 * eval_positional_unit(k, my_pos0[k], my_blk0[k], ep0, eb0);
                        pos_score += 0.35 * eval_positional_unit(k, my_pos1[k], my_blk1[k], ep1, eb1);
                    }
                    for (int ei = 0; ei < NE; ei++) {
                        int e = local_enemies[ei];
                        if (pu[e].flag >= 0) {
                            int d_eb = base_dist[pu[e].team][pu[e].pos];
                            bool decisive = (d_eb <= 3 && pu[e].hp > g.damage * d_eb);
                            double bw = (decisive ? 370.0 : 120.0) * (0.4 + rival_w[pu[e].team]);
                            if (eb0[ei]) pos_score += 0.65 * bw;
                            if (eb1[ei]) pos_score += 0.35 * bw;
                        }
                    }

                    // Survival-Horizon-Aware Incoming Damage Penalty!
                    double surv_penalty = 0.0;
                    int inc_dmg0[3] = {0, 0, 0}, inc_dmg1[3] = {0, 0, 0};
                    int inc_cnt0[3] = {0, 0, 0}, inc_cnt1[3] = {0, 0, 0};
                    for (int k = 0; k < 3; k++) {
                        int uid = my_ids[k];
                        if (!pu[uid].alive() || pu[uid].immune) continue;
                        for (int ei = 0; ei < NE; ei++) {
                            int e = local_enemies[ei];
                            if (pu[e].flag >= 0 || pu[e].immune) continue;
                            if (can_attack_cell(ep0[ei], my_pos0[k]) && !e_likely_pickup[ei]) {
                                inc_dmg0[k] += g.damage;
                                inc_cnt0[k]++;
                            }
                            if (can_attack_cell(ep1[ei], my_pos1[k])) {
                                inc_dmg1[k] += g.damage;
                                inc_cnt1[k]++;
                            }
                        }
                        bool is_carrier = (pu[uid].flag >= 0);
                        bool scoring0 = is_carrier && (base_owner[my_pos0[k]] == ME);
                        bool scoring1 = is_carrier && (base_owner[my_pos1[k]] == ME);
                        int db_after0 = base_dist[ME][my_pos0[k]];

                        auto dmg_cost = [&](int dmg, int cnt, bool scoring, int db_rem) -> double {
                            if (dmg == 0) return 0.0;
                            bool dies = (dmg >= pu[uid].hp);
                            if (is_carrier) {
                                if (dies) return scoring ? 3000.0 : 1350.0;
                                if (scoring) return 8.0 * cnt;
                                int rem_hp = pu[uid].hp - dmg;
                                // If 1 step from base and survive 1 more hit -> sprint right in!
                                if (db_rem == 1 && rem_hp > g.damage) return 45.0 * cnt;
                                // Walking into 2+ attackers when far from base is near-certain death!
                                if (cnt >= 2 && db_rem >= 2) return 385.0;
                                // Single hit dropping to 32 HP when >=2 steps from base
                                if (rem_hp <= g.damage && db_rem >= 2) return 225.0;
                                // Single hit on 100 HP -> 66 HP: keep moving forward if no 0-hit forward path,
                                // but ALWAYS prefer a 0-hit forward path!
                                return 135.0;
                            } else {
                                // Balanced survival cost: don't feed kills, but don't run scared from 1v1 border defense!
                                if (dies) return (N == 2 ? 310.0 : (N <= 12 ? 290.0 : 390.0));
                                int rem_hp = pu[uid].hp - dmg;
                                return (rem_hp <= g.damage) ? 105.0 : 52.0;
                            }
                        };
                        surv_penalty += 0.62 * dmg_cost(inc_dmg0[k], inc_cnt0[k], scoring0, db_after0);
                        surv_penalty += 0.38 * dmg_cost(inc_dmg1[k], inc_cnt1[k], scoring1, base_dist[ME][my_pos1[k]]);
                    }

                    double hit_p[3][64];
                    int act_opts[3][10];
                    int act_cnt[3] = {0, 0, 0};

                    for (int k = 0; k < 3; k++) {
                        int uid = my_ids[k];
                        if (!pu[uid].alive()) {
                            act_opts[k][act_cnt[k]++] = -1;
                            continue;
                        }
                        if (pu[uid].flag >= 0) {
                            act_opts[k][act_cnt[k]++] = -1;
                            if (base_owner[my_pos0[k]] != ME) {
                                bool can_relay = false;
                                if (pu[uid].hp <= g.damage && base_dist[ME][my_pos0[k]] >= 2 &&
                                    (inc_dmg0[k] > 0 || inc_dmg1[k] > 0)) {
                                    bool enemy_adj = false;
                                    for (int ei = 0; ei < NE; ei++) {
                                        if (pu[local_enemies[ei]].flag < 0 && dist(ep0[ei], my_pos0[k]) <= 1)
                                            enemy_adj = true;
                                    }
                                    if (!enemy_adj) {
                                        for (int j = 0; j < 3; j++) {
                                            if (j == k || !pu[my_ids[j]].alive() || pu[my_ids[j]].flag >= 0) continue;
                                            if (pu[my_ids[j]].hp >= 2 * g.damage && dist(my_pos0[j], my_pos0[k]) <= 1)
                                                can_relay = true;
                                        }
                                    }
                                }
                                bool can_selfdef = false;
                                if (pu[uid].hp >= 2 * g.damage && base_dist[ME][my_pos0[k]] >= 5 &&
                                    inc_cnt0[k] == 1 && inc_cnt1[k] <= 1) {
                                    int near_all_e = 0, lone_e = -1;
                                    for (int ei = 0; ei < NE; ei++) {
                                        int e = local_enemies[ei];
                                        if (pu[e].flag < 0 && !pu[e].immune && dist(ep0[ei], my_pos0[k]) <= 4) {
                                            near_all_e++;
                                            if (can_attack_cell(ep0[ei], my_pos0[k])) lone_e = e;
                                        }
                                    }
                                    if (near_all_e == 1 && lone_e >= 0 && pu[lone_e].hp <= g.damage)
                                        can_selfdef = true;
                                }
                                if (can_relay || can_selfdef) act_opts[k][act_cnt[k]++] = -3;
                            }
                        } else {
                            bool can_pick_real = (cell_flag[my_pos0[k]] >= 0 || cell_flag[my_pos1[k]] >= 0);
                            bool can_pick_lotto = (spawn_prob_now > 0.0 &&
                                                   (is_free_spot_cell[my_pos0[k]] || is_free_spot_cell[my_pos1[k]]));
                            if (can_pick_real || can_pick_lotto) act_opts[k][act_cnt[k]++] = -2;

                            if (!pu[uid].immune) {
                                pair<double, int> acands[64];
                                int nc = 0;
                                for (int ei = 0; ei < NE; ei++) {
                                    int e = local_enemies[ei];
                                    if (pu[e].immune || dist(my_pos0[k], pu[e].pos) > 3) continue;
                                    double hp_prob = calc_hit_prob(pu[uid].pos, my_pos0[k], ei);
                                    hit_p[k][ei] = hp_prob;
                                    if (hp_prob >= 0.25 || can_attack_cell(my_pos0[k], ep0[ei]) || can_attack_cell(my_pos1[k], ep1[ei])) {
                                        double pri = hp_prob * (pu[e].flag >= 0 ? 4.5 : (pu[e].hp <= g.damage ? 2.8 : 1.0));
                                        acands[nc++] = {pri, ei};
                                    }
                                }
                                if (nc > 5) {
                                    partial_sort(acands, acands + 5, acands + nc, [](auto& a, auto& b) { return a.first > b.first; });
                                    nc = 5;
                                }
                                for (int ci = 0; ci < nc && act_cnt[k] < 9; ci++)
                                    act_opts[k][act_cnt[k]++] = acands[ci].second;
                            }
                            if (act_cnt[k] == 0) act_opts[k][act_cnt[k]++] = -1;
                        }
                    }

                    double best_act_val = -1e18;
                    int best_act[3] = {-1, -1, -1};
                    double e_exp_dmg[64];
                    int e_hit0[64], e_hit1[64];
                    int touched[6];

                    for (int i0 = 0; i0 < act_cnt[0]; i0++) {
                        int a0 = act_opts[0][i0];
                        for (int i1 = 0; i1 < act_cnt[1]; i1++) {
                            int a1 = act_opts[1][i1];
                            for (int i2 = 0; i2 < act_cnt[2]; i2++) {
                                int a2 = act_opts[2][i2];
                                int acts[3] = {a0, a1, a2};
                                int nt = 0;
                                double aval = 0.0;

                                for (int k = 0; k < 3; k++) {
                                    int uid = my_ids[k];
                                    if (!pu[uid].alive()) continue;
                                    int a = acts[k];
                                    if (a >= 0) {
                                        int ei = a;
                                        bool found = false;
                                        for (int t = 0; t < nt; t++) if (touched[t] == ei) { found = true; break; }
                                        if (!found) {
                                            touched[nt++] = ei;
                                            e_exp_dmg[ei] = 0.0;
                                            e_hit0[ei] = 0;
                                            e_hit1[ei] = 0;
                                        }
                                        e_exp_dmg[ei] += hit_p[k][ei] * g.damage;
                                        if (can_attack_cell(my_pos0[k], ep0[ei])) e_hit0[ei] += g.damage;
                                        if (can_attack_cell(my_pos1[k], ep1[ei])) e_hit1[ei] += g.damage;
                                    } else if (a == -2) {
                                        auto pick_val = [&](int p, int inc_dmg) -> double {
                                            if (inc_dmg >= pu[uid].hp) return 0.0;
                                            if (cell_flag[p] >= 0) {
                                                int d_ret = base_dist[ME][p];
                                                if (d_ret > REM - 1) return 10.0;
                                                if (base_owner[p] == ME) return 2800.0;
                                                int rem_hp = pu[uid].hp - inc_dmg;
                                                double v = 740.0 / (1.0 + 0.035 * d_ret);
                                                if (rem_hp <= g.damage && inc_dmg > 0 && d_ret >= 5) v *= 0.48;
                                                return v;
                                            }
                                            if (spawn_prob_now > 0.0 && is_free_spot_cell[p]) {
                                                int d_ret = base_dist[ME][p];
                                                return spawn_prob_now * 700.0 / (1.0 + 0.035 * d_ret);
                                            }
                                            return 0.0;
                                        };
                                        aval += 0.65 * pick_val(my_pos0[k], inc_dmg0[k]);
                                        aval += 0.35 * pick_val(my_pos1[k], inc_dmg1[k]);
                                    } else if (a == -3) {
                                        if (inc_dmg0[k] < pu[uid].hp) {
                                            if (pu[uid].hp <= g.damage) aval += 280.0;
                                            else aval += 175.0;
                                        }
                                    }
                                }

                                for (int t = 0; t < nt; t++) {
                                    int ei = touched[t];
                                    int e = local_enemies[ei];
                                    int ehp = pu[e].hp;
                                    bool e_car = (pu[e].flag >= 0);
                                    double rw = rival_w[pu[e].team];

                                    bool threatens_my_car = false;
                                    for (int ck : my_carriers)
                                        if (dist(ep0[ei], my_pos0[ck]) <= 3) threatens_my_car = true;

                                    bool contests_flag = (e_contests_flag[ei] != 0);

                                    bool in_home_turf = (base_dist[ME][ep0[ei]] <= OWN_SPOT_DIST + 1);

                                    double exp_eff = min(e_exp_dmg[ei], (double)ehp);
                                    double reliability = min(1.0, e_exp_dmg[ei] / max(1.0, (double)g.damage));

                                    if (e_car) {
                                        int d_steal = base_dist[ME][ep0[ei]];
                                        double steal_w = (d_steal <= REM - 2) ? max(0.20, 1.08 - 0.028 * d_steal) : 0.0;
                                        if (d_steal <= OWN_SPOT_DIST) steal_w = max(steal_w, 0.90);
                                        double car_val = 650.0 * (rw + steal_w);
                                        double p_kill = 0.0;
                                        if (e_hit0[ei] >= ehp) p_kill += 0.65;
                                        if (e_hit1[ei] >= ehp) p_kill += 0.35;
                                        if (p_kill > 0.0) {
                                            double base_stop = (base_owner[ep0[ei]] == pu[e].team) ? 400.0 * rw : 0.0;
                                            aval += p_kill * (car_val + base_stop) * min(1.0, exp_eff / ehp + 0.15);
                                        }
                                        aval += (1.0 - p_kill) * car_val * 0.35 * (exp_eff / ehp);
                                    } else {
                                        // Territorial border dominance: strong combat value in 2p, home turf, escort, flag contest;
                                        // restrained ONLY against distant healthy bystanders in crowded FFA!
                                        double base_kill = (N == 2) ? 470.0 : (N <= 5 ? (260.0 + 220.0 * rw) : (N <= 12 ? (210.0 + 190.0 * rw) : (95.0 + 155.0 * rw)));
                                        if (in_home_turf) base_kill += (N >= 4 ? 215.0 : 120.0); // DEFEND OUR TURF!
                                        if (threatens_my_car) base_kill += 410.0;
                                        if (contests_flag) base_kill += 155.0;

                                        double p_kill = 0.0;
                                        if (e_hit0[ei] >= ehp) p_kill += 0.65;
                                        if (e_hit1[ei] >= ehp) p_kill += 0.35;
                                        if (p_kill > 0.0) {
                                            aval += p_kill * base_kill * min(1.0, exp_eff / ehp + 0.15);
                                        }
                                        double frac = (ehp - exp_eff <= g.damage) ? 0.42 : 0.28;
                                        aval += (1.0 - p_kill) * base_kill * frac * (exp_eff / g.damage) * (0.45 + 0.55 * reliability);
                                    }
                                }

                                if (aval > best_act_val) {
                                    best_act_val = aval;
                                    best_act[0] = a0; best_act[1] = a1; best_act[2] = a2;
                                }
                            }
                        }
                    }

                    Candidate cnd;
                    for (int k = 0; k < 3; k++) {
                        cnd.mv[k] = mv[k];
                        cnd.act[k] = best_act[k];
                        cnd.my_pos0[k] = my_pos0[k];
                        cnd.inc_dmg0[k] = inc_dmg0[k];
                    }
                    cnd.score1 = pos_score - surv_penalty + best_act_val;
                    cands.push_back(cnd);
                }
            }
        }

        // Sort candidates by 1-ply score
        sort(cands.begin(), cands.end(), [](const Candidate& a, const Candidate& b) {
            return a.score1 > b.score1;
        });

        int best_idx = 0;

        // 7. SELECTIVE 2-PLY TACTICAL LOOKAHEAD (when close tactical combat/carriers exist AND within time budget!)
        bool has_close_enemy = false;
        for (int ei = 0; ei < NE; ei++) {
            int e = local_enemies[ei];
            for (int k : alive_my)
                if (dist(pu[e].pos, pu[my_ids[k]].pos) <= 4) { has_close_enemy = true; break; }
            if (has_close_enemy) break;
        }

        auto elapsed_ms = [&]() -> double {
            return chrono::duration<double, milli>(chrono::steady_clock::now() - t_start).count();
        };

        if (has_close_enemy && cands.size() > 1 && REM >= 2 && elapsed_ms() < 7.0) {
            int TOP_K = min((int)cands.size(), 10);
            double best_total = -1e18;

            // Pre-allocate ply-2 state arrays
            vector<int> p2_start(SIM_MAX), p2_want(SIM_MAX), p2_team(SIM_MAX), p2_pos(SIM_MAX);
            vector<uint8_t> p2_blk(SIM_MAX);

            for (int ci = 0; ci < TOP_K; ci++) {
                if (ci >= 3 && elapsed_ms() > 9.0) break;
                const auto& cnd = cands[ci];

                // Simulate exact end-of-turn-1 state under primary scenario (Scenario 0)!
                for (int k = 0; k < 3; k++)
                    if (sim_my_idx[k] >= 0) sim_want[sim_my_idx[k]] = step_to[pu[my_ids[k]].pos * 5 + cnd.mv[k]];
                for (int ei = 0; ei < NE; ei++) sim_want[NF_ALIVE + ei] = e_want0[ei];
                resolve_moves(SIM_N, sim_start.data(), sim_want.data(), sim_team.data(),
                              sim_pos0.data(), sim_blk0.data(), cell_count_buf.data(), cell_owner_buf.data());

                int my_p1[3], my_hp1[3], my_fl1[3];
                for (int k = 0; k < 3; k++) {
                    int uid = my_ids[k];
                    if (sim_my_idx[k] >= 0) {
                        my_p1[k] = sim_pos0[sim_my_idx[k]];
                        my_hp1[k] = pu[uid].hp;
                        my_fl1[k] = pu[uid].flag;
                    } else {
                        my_p1[k] = -1; my_hp1[k] = 0; my_fl1[k] = -1;
                    }
                }
                vector<int> e_p1(NE), e_hp1(NE), e_fl1(NE);
                for (int ei = 0; ei < NE; ei++) {
                    int e = local_enemies[ei];
                    e_p1[ei] = sim_pos0[NF_ALIVE + ei];
                    e_hp1[ei] = pu[e].hp;
                    e_fl1[ei] = pu[e].flag;
                }

                // Apply Turn-1 attacks (our chosen attacks + enemy attacks on our highest-priority unit in range!)
                for (int k = 0; k < 3; k++) {
                    int a = cnd.act[k];
                    if (my_p1[k] >= 0 && a >= 0 && !pu[my_ids[k]].immune && my_fl1[k] < 0) {
                        if (!pu[local_enemies[a]].immune && can_attack_cell(my_p1[k], e_p1[a]))
                            e_hp1[a] -= g.damage;
                    }
                }
                for (int ei = 0; ei < NE; ei++) {
                    int e = local_enemies[ei];
                    if (e_fl1[ei] >= 0 || pu[e].immune || e_likely_pickup[ei]) continue;
                    // Enemy shoots our most vulnerable unit in range (carrier > lowest HP)
                    int tgt = -1;
                    double best_tp = -1.0;
                    for (int k = 0; k < 3; k++) {
                        if (my_p1[k] < 0 || my_hp1[k] <= 0 || pu[my_ids[k]].immune) continue;
                        if (can_attack_cell(e_p1[ei], my_p1[k])) {
                            double tp = (my_fl1[k] >= 0 ? 200.0 : 0.0) + (200 - my_hp1[k]);
                            if (tp > best_tp) { best_tp = tp; tgt = k; }
                        }
                    }
                    if (tgt >= 0) my_hp1[tgt] -= g.damage;
                }

                // Track newly dropped flags on turn 1!
                vector<int> new_drop_cells;
                for (int k = 0; k < 3; k++) {
                    if (my_p1[k] >= 0 && my_hp1[k] <= 0) {
                        if (my_fl1[k] >= 0) new_drop_cells.push_back(my_p1[k]);
                        my_p1[k] = -1; my_fl1[k] = -1;
                    }
                }
                for (int ei = 0; ei < NE; ei++) {
                    if (e_hp1[ei] <= 0) {
                        if (e_fl1[ei] >= 0) new_drop_cells.push_back(e_p1[ei]);
                        e_p1[ei] = -1; e_fl1[ei] = -1;
                    }
                }
                // Apply Turn-1 pickup/drop/capture
                for (int k = 0; k < 3; k++) {
                    if (my_p1[k] < 0) continue;
                    if (cnd.act[k] == -2 && my_fl1[k] < 0 && cell_flag[my_p1[k]] >= 0) my_fl1[k] = cell_flag[my_p1[k]];
                    if (cnd.act[k] == -3 && my_fl1[k] >= 0) { new_drop_cells.push_back(my_p1[k]); my_fl1[k] = -1; }
                    if (my_fl1[k] >= 0 && base_owner[my_p1[k]] == ME) my_fl1[k] = -1;
                }
                for (int ei = 0; ei < NE; ei++) {
                    if (e_p1[ei] < 0) continue;
                    if (e_fl1[ei] < 0 && e_likely_pickup[ei] && cell_flag[e_p1[ei]] >= 0) e_fl1[ei] = cell_flag[e_p1[ei]];
                    if (e_fl1[ei] >= 0 && base_owner[e_p1[ei]] == pu[local_enemies[ei]].team) e_fl1[ei] = -1;
                }

                // Predict Turn-2 greedy enemy moves (1 move per surviving local enemy)
                vector<int> e_want2(NE, -1);
                for (int ei = 0; ei < NE; ei++) {
                    if (e_p1[ei] < 0) continue;
                    int ep = e_p1[ei];
                    int et = pu[local_enemies[ei]].team;
                    int best_np = ep;
                    double bv = -1e9;
                    for (int m = 0; m < 5; m++) {
                        int np = step_to[ep * 5 + m];
                        if (m < 4 && np == ep) continue;
                        double v = 0.0;
                        if (e_fl1[ei] >= 0) {
                            v += (base_dist[et][ep] - base_dist[et][np]) * 100.0;
                            for (int k = 0; k < 3; k++)
                                if (my_p1[k] >= 0 && my_fl1[k] < 0 && can_attack_cell(my_p1[k], np)) v -= 25.0;
                        } else {
                            // Chase our carrier, grab dropped flag, or attack our closest unit
                            for (int dc : new_drop_cells)
                                if (np == dc) v += 95.0;
                            for (int k = 0; k < 3; k++) {
                                if (my_p1[k] < 0) continue;
                                int d0 = dist(ep, my_p1[k]), d1 = dist(np, my_p1[k]);
                                if (can_attack_cell(np, my_p1[k]))
                                    v += (my_fl1[k] >= 0 ? 85.0 : (my_hp1[k] <= g.damage ? 65.0 : 30.0));
                                else if (d1 < d0)
                                    v += (my_fl1[k] >= 0 ? 40.0 : 10.0);
                            }
                        }
                        if (m == 4) v -= 3.0;
                        if (v > bv) { bv = v; best_np = np; }
                    }
                    e_want2[ei] = best_np;
                }

                // Evaluate our best Turn-2 response (per-unit top-2 moves -> at most 2*2*2 = 8 joint combos, ultra-fast!)
                vector<int> m2_opts[3];
                for (int k = 0; k < 3; k++) {
                    if (my_p1[k] < 0) { m2_opts[k].push_back(4); continue; }
                    int p = my_p1[k];
                    double msc[5];
                    bool mval[5] = {};
                    for (int m = 0; m < 5; m++) {
                        int np = step_to[p * 5 + m];
                        if (m < 4 && np == p) continue;
                        mval[m] = true;
                        double v = 0.0;
                        if (my_fl1[k] >= 0) {
                            v = (base_dist[ME][p] - base_dist[ME][np]) * 105.0 - get_safe_base(my_hp1[k], np) * 0.28;
                            if (base_owner[np] == ME) v += 650.0;
                        } else {
                            for (int dc : new_drop_cells)
                                if (np == dc) v += 185.0;
                            int tc = unit_task[k].target_cell;
                            v += (dist(p, tc) - dist(np, tc)) * 35.0;
                            for (int ei = 0; ei < NE; ei++) {
                                if (e_p1[ei] < 0) continue;
                                if (can_attack_cell(np, e_want2[ei]))
                                    v += (e_fl1[ei] >= 0 ? 98.0 : (e_hp1[ei] <= g.damage ? 72.0 : 20.0));
                            }
                        }
                        msc[m] = v;
                    }
                    int keep = (my_fl1[k] >= 0) ? 3 : 2;
                    for (int pick = 0; pick < keep; pick++) {
                        int bm = -1; double bv = -1e18;
                        for (int m = 0; m < 5; m++) if (mval[m] && msc[m] > bv) { bv = msc[m]; bm = m; }
                        if (bm >= 0) { m2_opts[k].push_back(bm); mval[bm] = false; }
                    }
                    if (m2_opts[k].empty()) m2_opts[k].push_back(4);
                }

                // Pack Turn-2 alive units for resolve_moves
                int p2_n = 0;
                int p2_my_idx[3] = {-1, -1, -1};
                vector<int> p2_e_idx(NE, -1);
                for (int k = 0; k < 3; k++) {
                    if (my_p1[k] >= 0) {
                        p2_my_idx[k] = p2_n;
                        p2_start[p2_n] = my_p1[k];
                        p2_team[p2_n] = ME;
                        p2_n++;
                    }
                }
                for (int ei = 0; ei < NE; ei++) {
                    if (e_p1[ei] >= 0) {
                        p2_e_idx[ei] = p2_n;
                        p2_start[p2_n] = e_p1[ei];
                        p2_team[p2_n] = pu[local_enemies[ei]].team;
                        p2_want[p2_n] = e_want2[ei];
                        p2_n++;
                    }
                }

                double best_ply2 = -1e18;
                for (int r0 : m2_opts[0]) {
                    for (int r1 : m2_opts[1]) {
                        for (int r2 : m2_opts[2]) {
                            int r[3] = {r0, r1, r2};
                            bool scoll = false;
                            int rw[3] = {-1, -1, -1};
                            for (int k = 0; k < 3; k++) {
                                if (p2_my_idx[k] < 0) continue;
                                rw[k] = step_to[my_p1[k] * 5 + r[k]];
                                p2_want[p2_my_idx[k]] = rw[k];
                                for (int j = 0; j < k; j++)
                                    if (rw[j] >= 0 && rw[j] == rw[k]) scoll = true;
                            }
                            if (scoll) continue;

                            resolve_moves(p2_n, p2_start.data(), p2_want.data(), p2_team.data(),
                                          p2_pos.data(), p2_blk.data(), cell_count_buf.data(), cell_owner_buf.data());

                            double v2 = 0.0;
                            // Evaluate Turn-2 outcomes: captures, survival, follow-up carrier kills, newly dropped flag pickups!
                            int e_dmg2[64] = {};
                            for (int k = 0; k < 3; k++) {
                                if (p2_my_idx[k] < 0) continue;
                                int np = p2_pos[p2_my_idx[k]];
                                // Incoming enemy damage on Turn 2
                                int inc2 = 0;
                                for (int ei = 0; ei < NE; ei++) {
                                    if (p2_e_idx[ei] < 0 || e_fl1[ei] >= 0) continue;
                                    if (can_attack_cell(p2_pos[p2_e_idx[ei]], np)) inc2 += g.damage;
                                }
                                bool dies2 = (inc2 >= my_hp1[k]);
                                if (my_fl1[k] >= 0) {
                                    if (dies2) {
                                        v2 -= 950.0;
                                    } else if (base_owner[np] == ME) {
                                        v2 += 1200.0; // Turn-2 CAPTURE!!
                                    } else {
                                        v2 += (base_dist[ME][my_p1[k]] - base_dist[ME][np]) * 110.0;
                                        v2 -= inc2 * 2.2;
                                    }
                                } else {
                                    if (dies2) v2 -= 240.0;
                                    else v2 -= inc2 * 1.1;

                                    // Pickup newly dropped flag on Turn 2 (e.g. relay handoff or fresh carrier kill!)
                                    bool picked2 = false;
                                    if (!dies2) {
                                        for (int dc : new_drop_cells) {
                                            if (np == dc) {
                                                v2 += 560.0 / (1.0 + 0.035 * base_dist[ME][np]);
                                                picked2 = true;
                                                break;
                                            }
                                        }
                                    }
                                    if (!picked2) {
                                        // Best single attack target on Turn 2 (greedy focus fire)
                                        int best_ei = -1;
                                        double bv_t = 0.0;
                                        for (int ei = 0; ei < NE; ei++) {
                                            if (p2_e_idx[ei] < 0) continue;
                                            if (can_attack_cell(np, p2_pos[p2_e_idx[ei]])) {
                                                int rem_ehp = e_hp1[ei] - e_dmg2[ei];
                                                if (rem_ehp <= 0) continue;
                                                double tv = (e_fl1[ei] >= 0 ? 485.0 * (rival_w[pu[local_enemies[ei]].team] + 0.75) : (N == 2 ? 210.0 : (N <= 5 ? 160.0 : 125.0)));
                                                if (rem_ehp <= g.damage) tv *= 2.1; // Turn-2 KILL!
                                                if (tv > bv_t) { bv_t = tv; best_ei = ei; }
                                            }
                                        }
                                        if (best_ei >= 0) {
                                            e_dmg2[best_ei] += g.damage;
                                            v2 += bv_t * 0.55;
                                        }
                                    }
                                }
                            }
                            if (v2 > best_ply2) best_ply2 = v2;
                        }
                    }
                }
                if (best_ply2 < -1e17) best_ply2 = 0.0;

                double combined = cnd.score1 + 0.36 * best_ply2;
                if (combined > best_total) {
                    best_total = combined;
                    best_idx = ci;
                }
            }
        }

        // 8. Final Decision + ZERO-COST SPECULATIVE ATTACK / FREE BACKUP PICKUP UPGRADE!
        int final_mv[3], final_act[3];
        for (int k = 0; k < 3; k++) {
            final_mv[k] = cands.empty() ? 4 : cands[best_idx].mv[k];
            final_act[k] = cands.empty() ? -1 : cands[best_idx].act[k];
        }

        if (!cands.empty()) {
            const auto& chosen = cands[best_idx];
            for (int k = 0; k < 3; k++) {
                int uid = my_ids[k];
                if (!pu[uid].alive() || pu[uid].flag >= 0 || final_act[k] != -1) continue;
                int mp = chosen.my_pos0[k];
                // Free backup pickup if on flag or free returning spot (or if blocked onto start cell with flag)
                if (cell_flag[mp] >= 0 || cell_flag[pu[uid].pos] >= 0 ||
                    (spawn_prob_now > 0.0 && (is_free_spot_cell[mp] || is_free_spot_cell[pu[uid].pos]))) {
                    final_act[k] = -2;
                    continue;
                }
                // Free speculative shot if any enemy within dist<=3 can step into attack range!
                if (!pu[uid].immune) {
                    int best_spec = -1;
                    double best_sp = 0.0;
                    for (int ei = 0; ei < NE; ei++) {
                        int e = local_enemies[ei];
                        if (pu[e].immune || dist(mp, pu[e].pos) > 3) continue;
                        double p = calc_hit_prob(pu[uid].pos, mp, ei);
                        if (p > 0.0) {
                            double sp = p * (pu[e].flag >= 0 ? 5.0 : (pu[e].hp <= g.damage ? 2.5 : 1.0));
                            if (sp > best_sp) { best_sp = sp; best_spec = ei; }
                        }
                    }
                    if (best_spec < 0 && mp != pu[uid].pos) {
                        for (int ei = 0; ei < NE; ei++) {
                            int e = local_enemies[ei];
                            if (pu[e].immune || dist(pu[uid].pos, pu[e].pos) > 3) continue;
                            double p = calc_hit_prob(pu[uid].pos, pu[uid].pos, ei);
                            if (p > 0.0) {
                                double sp = p * (pu[e].flag >= 0 ? 5.0 : (pu[e].hp <= g.damage ? 2.5 : 1.0));
                                if (sp > best_sp) { best_sp = sp; best_spec = ei; }
                            }
                        }
                    }
                    if (best_spec >= 0) final_act[k] = best_spec;
                }
            }
        }

        // Update persistent memory for next turn
        for (int k = 0; k < 3; k++) {
            int uid = my_ids[k];
            prev_my_pos[k] = pu[uid].pos;
            prev_my_flag[k] = pu[uid].flag;
        }

        // Format output safely
        string out = to_string(g.turn);
        for (int k = 0; k < 3; k++) {
            out += ' ';
            out += MOVE_CHAR[final_mv[k]];
            out += ' ';
            int a = final_act[k];
            if (a == -1) out += '-';
            else if (a == -2) out += 'P';
            else if (a == -3) out += 'X';
            else if (a >= 0 && a < NE) out += to_string(local_enemies[a]);
            else out += '-';
        }
        return out;
    }
};

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    Game g;
    BotBrain brain;
    while (read_turn(g)) {
        cout << brain.decide(g) << endl;
    }
    return 0;
}
