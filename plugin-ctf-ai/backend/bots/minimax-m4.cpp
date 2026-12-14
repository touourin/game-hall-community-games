// 多阵营夺旗：基于势场 + 战术评估的 3 单位协同 bot。
#include <bits/stdc++.h>
using namespace std;

struct Unit { int id, team, x, y, hp, flag, respawn_at; };      // 阵亡时 x = y = -1
struct Flag { int id; string status; int x, y, holder, return_at; };
struct Event { string type; vector<int> args; };                // 各类事件的字段见 RULES.md

struct Game {
    int teams = 0, me = 0, size = 0, turns = 0, hp = 0, damage = 0, respawn = 0, flag_return = 0, flag_cooldown = 0;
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
            cin >> g.teams >> g.me >> g.size >> g.turns >> g.hp >> g.damage >> g.respawn >> g.flag_return >> g.flag_cooldown;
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
            for (auto& u : g.units) { string tag; cin >> tag >> u.id >> u.team >> u.x >> u.y >> u.hp >> u.flag >> u.respawn_at; }
        } else if (w == "FLAGS") {
            int k; cin >> k; g.flags.resize(k);
            for (auto& f : g.flags) { string tag; cin >> tag >> f.id >> f.status >> f.x >> f.y >> f.holder >> f.return_at; }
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
            return true;
        }
    }
    return false;
}

// ------------------------------ 静态地图 ------------------------------
static int N, ME, SZ, NC;
static vector<char> wallc;
static vector<int> nbrOf;            // 4 个邻居（墙为 -1）
static vector<int> baseDistAll;      // [team][cell] 到该阵营基地 3x3 的步数
static vector<int> spotDistAll;      // [spot][cell]
static vector<int> spotCell;
static vector<int> spotIdx;
static vector<vector<int> > atkList; // 从该格能打到的格
static int mdx[5] = {0, 0, -1, 1, 0}, mdy[5] = {-1, 1, 0, 0, 0};
static const char mvc[5] = {'U', 'D', 'L', 'R', 'S'};
static const int INF = 1000000000;

static inline int cid(int x, int y) { return y * SZ + x; }
static inline int manh(int a, int b) { return abs(a % SZ - b % SZ) + abs(a / SZ - b / SZ); }

static bool canAtk(int a, int b) {
    int dx = b % SZ - a % SZ, dy = b / SZ - a / SZ;
    if (abs(dx) + abs(dy) > 2) return false;
    if (abs(dx) == 2 && dy == 0) return !wallc[cid(a % SZ + dx / 2, a / SZ)];
    if (abs(dy) == 2 && dx == 0) return !wallc[cid(a % SZ, a / SZ + dy / 2)];
    if (abs(dx) == 1 && abs(dy) == 1)
        return !wallc[cid(a % SZ + dx, a / SZ)] || !wallc[cid(a % SZ, a / SZ + dy)];
    return true;
}

static vector<int> bfs(const vector<int>& src) {
    vector<int> d(NC, INF);
    queue<int> q;
    for (size_t i = 0; i < src.size(); i++) { d[src[i]] = 0; q.push(src[i]); }
    while (!q.empty()) {
        int c = q.front(); q.pop();
        for (int i = 0; i < 4; i++) {
            int n = nbrOf[4 * c + i];
            if (n >= 0 && d[n] > d[c] + 1) { d[n] = d[c] + 1; q.push(n); }
        }
    }
    return d;
}

static void init(const Game& g) {
    N = g.teams; ME = g.me; SZ = g.size; NC = SZ * SZ;
    wallc.assign(NC, 0);
    for (int y = 0; y < SZ; y++) for (int x = 0; x < SZ; x++) wallc[cid(x, y)] = (g.map[y][x] == '#');
    nbrOf.assign(4 * NC, -1);
    for (int y = 0; y < SZ; y++) for (int x = 0; x < SZ; x++) {
        int c = cid(x, y);
        if (wallc[c]) continue;
        for (int i = 0; i < 4; i++) {
            int nx = x + mdx[i], ny = y + mdy[i];
            if (nx >= 0 && ny >= 0 && nx < SZ && ny < SZ && !wallc[cid(nx, ny)]) nbrOf[4 * c + i] = cid(nx, ny);
        }
    }
    atkList.assign(NC, vector<int>());
    for (int a = 0; a < NC; a++) {
        if (wallc[a]) continue;
        int x = a % SZ, y = a / SZ;
        for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) {
            int nx = x + dx, ny = y + dy;
            if (nx < 0 || ny < 0 || nx >= SZ || ny >= SZ) continue;
            int b = cid(nx, ny);
            if (!wallc[b] && canAtk(a, b)) atkList[a].push_back(b);
        }
    }
    baseDistAll.assign(N * NC, INF);
    for (int t = 0; t < N; t++) {
        vector<int> src;
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) src.push_back(cid(g.bases[t].first + dx, g.bases[t].second + dy));
        vector<int> d = bfs(src);
        for (int c = 0; c < NC; c++) baseDistAll[t * NC + c] = d[c];
    }
    spotCell.resize(g.spots.size());
    spotIdx.assign(NC, -1);
    spotDistAll.assign(g.spots.size() * NC, INF);
    for (size_t s = 0; s < g.spots.size(); s++) {
        spotCell[s] = cid(g.spots[s].first, g.spots[s].second);
        vector<int> d = bfs(vector<int>(1, spotCell[s]));
        for (int c = 0; c < NC; c++) spotDistAll[s * NC + c] = d[c];
    }
}

// ------------------------------ 每回合 ------------------------------
struct EN { int id, team, cell, hp, flag, pred; };
static vector<int> prevCell;   // 上一回合各角色所在格，用来估计移动方向
static int bfsBudget = 0;

static string decide(const Game& g) {
    static bool inited = false;
    if (!inited) { init(g); inited = true; }

    vector<EN> en;
    int mcell[3], mhp[3], mflag[3]; bool malive[3];
    for (int k = 0; k < 3; k++) {
        const Unit& u = g.units[3 * ME + k];
        malive[k] = u.x >= 0;
        mcell[k] = malive[k] ? cid(u.x, u.y) : -1;
        mhp[k] = u.hp; mflag[k] = u.flag;
    }
    for (size_t i = 0; i < g.units.size(); i++) {
        const Unit& u = g.units[i];
        if (u.team != ME && u.x >= 0) {
            EN e; e.id = u.id; e.team = u.team; e.cell = cid(u.x, u.y); e.hp = u.hp; e.flag = u.flag;
            e.pred = e.cell;
            if (prevCell.size() == g.units.size()) {
                int pc = prevCell[u.id];
                if (pc >= 0 && pc != e.cell && manh(pc, e.cell) == 1) {
                    int nx = e.cell % SZ + (e.cell % SZ - pc % SZ), ny = e.cell / SZ + (e.cell / SZ - pc / SZ);
                    if (nx >= 0 && ny >= 0 && nx < SZ && ny < SZ && !wallc[cid(nx, ny)]) e.pred = cid(nx, ny);
                }
            }
            en.push_back(e);
        }
    }
    vector<int> ground;
    for (size_t i = 0; i < g.flags.size(); i++) {
        const Flag& f = g.flags[i];
        if ((f.status == "home" || f.status == "dropped") && f.x >= 0) ground.push_back(cid(f.x, f.y));
    }
    map<int, vector<int> > dcache;
    bfsBudget = 150;
    struct DistTo {
        map<int, vector<int> >* c;
        const vector<int>& operator()(int cell) {
            map<int, vector<int> >::iterator it = c->find(cell);
            if (it != c->end()) return it->second;
            if (bfsBudget > 0) { bfsBudget--; return (*c)[cell] = bfs(vector<int>(1, cell)); }
            // 预算用完：退化为曼哈顿距离
            vector<int> d(NC);
            for (int i = 0; i < NC; i++) d[i] = manh(i, cell);
            return (*c)[cell] = d;
        }
    } distTo{&dcache};

    // 敌方携旗者的回家路线
    vector<int> cidx;
    vector<vector<int> > cpath;
    for (size_t i = 0; i < en.size(); i++) if (en[i].flag >= 0) {
        vector<int> p; int c = en[i].cell; p.push_back(c);
        while (baseDistAll[en[i].team * NC + c] > 0 && (int)p.size() < 90) {
            int best = -1, bd = baseDistAll[en[i].team * NC + c];
            for (int j = 0; j < 4; j++) {
                int n = nbrOf[4 * c + j];
                if (n >= 0 && baseDistAll[en[i].team * NC + n] < bd) { bd = baseDistAll[en[i].team * NC + n]; best = n; }
            }
            if (best < 0) break;
            c = best; p.push_back(c);
        }
        cidx.push_back((int)i); cpath.push_back(p);
    }

    // 我方携旗者的安全路径（Dijkstra，避开敌方威胁）
    bool haveCarrier = false;
    for (int k = 0; k < 3; k++) if (malive[k] && mflag[k] >= 0) haveCarrier = true;
    vector<double> safeDist;
    if (haveCarrier) {
        vector<double> threat(NC, 0.0);
        for (size_t i = 0; i < en.size(); i++) {
            if (en[i].flag >= 0) continue;
            int c = en[i].cell;
            for (size_t j = 0; j < atkList[c].size(); j++) threat[atkList[c][j]] += 1.0;
            for (int q = 0; q < 4; q++) {
                int n = nbrOf[4 * c + q];
                if (n < 0) continue;
                for (size_t j = 0; j < atkList[n].size(); j++) threat[atkList[n][j]] += 0.5;
            }
            for (int dy = -4; dy <= 4; dy++) for (int dx = -4; dx <= 4; dx++) {
                if (abs(dx) + abs(dy) > 4) continue;
                int nx = c % SZ + dx, ny = c / SZ + dy;
                if (nx < 0 || ny < 0 || nx >= SZ || ny >= SZ) continue;
                threat[cid(nx, ny)] += 0.12;
            }
        }
        safeDist.assign(NC, 1e18);
        priority_queue<pair<double, int>, vector<pair<double, int> >, greater<pair<double, int> > > pq;
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
            int c = cid(g.bases[ME].first + dx, g.bases[ME].second + dy);
            safeDist[c] = 0; pq.push(make_pair(0.0, c));
        }
        while (!pq.empty()) {
            pair<double, int> t = pq.top(); pq.pop();
            if (t.first > safeDist[t.second]) continue;
            int c = t.second;
            for (int i = 0; i < 4; i++) {
                int n = nbrOf[4 * c + i];
                if (n < 0) continue;
                double w = 1.0 + 0.5 * min(threat[n], 3.0);
                if (safeDist[n] > t.first + w) { safeDist[n] = t.first + w; pq.push(make_pair(safeDist[n], n)); }
            }
        }
    }

    // 敌方下一回合打到我方位于 d 的概率（结合其上一步的方向）
    auto pReach = [&](const EN& e, int d) -> double {
        int m = manh(e.cell, d);
        if (m == 1) return 1.0;
        bool moved = e.pred != e.cell;
        double p = canAtk(e.cell, d) ? (moved ? 0.4 : 0.7) : 0.0;
        if (moved && canAtk(e.pred, d)) p += 0.5;
        for (int i = 0; i < 4; i++) {
            int n = nbrOf[4 * e.cell + i];
            if (n >= 0 && n != e.pred && canAtk(n, d)) p += 0.12;
        }
        return p > 0.92 ? 0.92 : p;
    };
    // 我方从 d 打中该敌人的概率
    auto pHit = [&](int d, const EN& e) -> double {
        if (manh(d, e.cell) == 1) return 1.0;
        bool moved = e.pred != e.cell;
        double p = canAtk(d, e.cell) ? (moved ? 0.35 : 0.6) : 0.0;
        if (moved && canAtk(d, e.pred)) p += 0.45;
        for (int i = 0; i < 4; i++) {
            int n = nbrOf[4 * e.cell + i];
            if (n >= 0 && n != e.pred && canAtk(d, n)) p += 0.08;
        }
        return p > 0.92 ? 0.92 : p;
    };
    auto pHitCarrier = [&](int d, size_t ci) -> double {
        const vector<int>& p = cpath[ci];
        if (manh(d, p[0]) == 1) return 1.0;
        if (p.size() > 1 && canAtk(d, p[1])) return 0.85;
        if (canAtk(d, p[0])) return 0.15;
        return 0.05;
    };
    auto teamW = [&](int t) -> double {
        if (g.score[t] > g.score[ME]) return 1.2;
        if (g.score[t] < g.score[ME]) return 0.85;
        return 1.0;
    };
    // 能同时集火 e 的我方其他单位数
    auto focus = [&](const EN& e, int self) -> int {
        int cnt = 0;
        for (int k = 0; k < 3; k++) if (k != self && malive[k] && mflag[k] < 0 && pHit(mcell[k], e) >= 0.5) cnt++;
        return cnt;
    };
    auto nearMyCarrier = [&](int ecell) -> bool {
        for (int k = 0; k < 3; k++) if (malive[k] && mflag[k] >= 0 && manh(mcell[k], ecell) <= 3) return true;
        return false;
    };
    auto targetVal = [&](const EN& e, int self) -> double {
        double v = 50.0;
        int fc = focus(e, self);
        if (e.hp <= 34 * (1 + fc)) v += 220.0;
        if (e.flag >= 0) v += 420.0;
        v += 55.0 * fc;
        if (nearMyCarrier(e.cell)) v += 60.0;
        return v * teamW(e.team);
    };

    // ---------- 势场：任务 ----------
    int idleSpot[3];
    bool isGuard[3] = {false, false, false};
    {
        // 离自家旗点最近的单位守自家旗点，其余的去中心；大局里全员游走
        int bestk = -1, bd = INF;
        for (int k = 0; k < 3; k++) if (malive[k] && mflag[k] < 0) {
            int dd = spotDistAll[ME * NC + mcell[k]];
            if (dd < bd) { bd = dd; bestk = k; }
        }
        for (int k = 0; k < 3; k++) {
            if (N <= 5) idleSpot[k] = (k == bestk) ? ME : N;
            else { idleSpot[k] = ME; }   // 大局：全员游走，没活干时回自家旗点
        }
    }
    const bool big = N >= 6;
    const int homeSpot = spotCell[ME];
    // 时间保险：超时风险时放弃可选的远距离拦截，并让还没评估的单位原地不动
    chrono::steady_clock::time_point t0 = chrono::steady_clock::now();
    auto timeUp = [&]() -> bool {
        return chrono::duration_cast<chrono::milliseconds>(chrono::steady_clock::now() - t0).count() > 28;
    };
    auto potential = [&](int k, int d) -> double {
        double best = -1e18;
        if (mflag[k] >= 0) {
            double s = min(safeDist[d], 1.3 * baseDistAll[ME * NC + d] + 1.0);
            return 900.0 - 80.0 * s;
        }
        const bool camper = isGuard[k];
        // 取旗
        for (size_t i = 0; i < ground.size(); i++) {
            int p = ground[i];
            if (camper && distTo(p)[homeSpot] > 2) continue;
            const vector<int>& D = distTo(p);
            int myEta = D[d];
            bool friendCloser = false;
            for (int o = 0; o < 3; o++) if (o != k && malive[o] && mflag[o] < 0) {
                if (D[mcell[o]] < myEta || (D[mcell[o]] == myEta && o < k)) friendCloser = true;
            }
            int enemyEta = INF;
            for (size_t j = 0; j < en.size(); j++) enemyEta = min(enemyEta, D[en[j].cell]);
            double val = friendCloser ? (big ? 600.0 : 400.0) : 900.0;
            if (big && spotIdx[p] >= 0 && spotIdx[p] != ME && spotIdx[p] != N) {
                if (enemyEta < myEta) continue;
                val -= 150.0;
            }
            if (big) {
                if (enemyEta < myEta - 1) val -= 50.0; else if (enemyEta < myEta) val -= 20.0;
            } else {
                if (enemyEta < myEta - 1) val *= 0.3; else if (enemyEta < myEta) val *= 0.7;
            }
            val -= 45.0 * myEta + (big ? 6.0 : 18.0) * baseDistAll[ME * NC + p];
            best = max(best, val);
        }
        // 拦截敌方携旗者
        for (size_t ci = 0; ci < cidx.size(); ci++) {
            if (camper || timeUp()) break;
            const vector<int>& p = cpath[ci];
            int L = (int)p.size();
            if (big && baseDistAll[ME * NC + p[0]] > 24) continue;
            int kb = -1;
            for (int j = 0; j < L; j++) if (distTo(p[j])[d] <= j) { kb = j; break; }
            if (camper && kb >= 0 && distTo(p[kb])[homeSpot] > 4) kb = -1;
            double val;
            if (kb < 0) {
                int bd = INF;
                for (int j = 0; j < L; j++) { int dd = distTo(p[j])[d]; if (dd < bd) bd = dd; }
                val = 30.0 - 45.0 * bd;
            } else {
                int allies = 0;
                for (int o = 0; o < 3; o++) if (o != k && malive[o] && mflag[o] < 0 && distTo(p[kb])[mcell[o]] <= kb) allies++;
                int need = allies >= 1 ? 2 : 3;
                int hits = L - kb;
                double pk = hits >= need ? 0.85 : (hits == need - 1 ? 0.35 : 0.1);
                val = 650.0 * pk * teamW(en[cidx[ci]].team) - 45.0 * distTo(p[kb])[d];
            }
            best = max(best, val);
        }
        // 护送己方携旗者
        for (int o = 0; o < 3; o++) if (o != k && malive[o] && mflag[o] >= 0) {
            int p = mcell[o];
            int thr = 0;
            for (size_t j = 0; j < en.size(); j++) if (en[j].flag < 0 && manh(en[j].cell, p) <= 5) thr++;
            double val = (thr ? (big ? 330.0 : 250.0) + 40.0 * min(thr, 2) : 110.0) - 35.0 * manh(d, p);
            best = max(best, val);
        }
        // 局部占优时清剿落单的敌人（旗点周围、携旗者周围）
        for (size_t j = 0; j < en.size(); j++) if (en[j].flag < 0) {
            int hd = manh(en[j].cell, homeSpot);
            if (hd <= 4) continue;   // 自家旗点附近交给"回防"
            if (big && (camper || !nearMyCarrier(en[j].cell))) continue;
            int mine = 0, theirs = 0;
            for (int o = 0; o < 3; o++) if (malive[o] && mflag[o] < 0 && manh(mcell[o], en[j].cell) <= 3) mine++;
            for (size_t q = 0; q < en.size(); q++) if (manh(en[q].cell, en[j].cell) <= 3) theirs++;
            if (mine > theirs)
                best = max(best, 140.0 + 25.0 * min(mine - theirs, 2) - 30.0 * manh(d, en[j].cell));
        }
        // 回防：敌人靠近自家旗点
        for (size_t j = 0; j < en.size(); j++) {
            if (manh(en[j].cell, homeSpot) <= (big ? 1 : 4))
                best = max(best, (big ? 300.0 : 240.0) - 28.0 * manh(d, en[j].cell));
        }
        // 待命
        best = max(best, (big && !camper ? 90.0 : 110.0) - 22.0 * distTo(spotCell[idleSpot[k]])[d]);        return best;
    };

    auto danger = [&](int k, int d) -> double {
        vector<double> ps;
        double sum = 0;
        for (size_t j = 0; j < en.size(); j++) if (en[j].flag < 0) {
            double p = pReach(en[j], d);
            if (p > 0) { ps.push_back(p); sum += p; }
        }
        int need = (mhp[k] + 33) / 34;
        double p0 = 1, p1 = 0, p2 = 0;
        for (size_t i = 0; i < ps.size(); i++) {
            double p = ps[i];
            p2 = p2 * (1 - p) + p1 * p;
            p1 = p1 * (1 - p) + p0 * p;
            p0 *= (1 - p);
        }
        double pd = need == 1 ? 1 - p0 : (need == 2 ? 1 - p0 - p1 : 1 - p0 - p1 - p2);
        double dc = mflag[k] >= 0 ? 1100.0 : (big ? 450.0 : 330.0) * (0.35 + 0.65 * mhp[k] / 100.0);
        if (mflag[k] >= 0) {
            if (pd > 0.7) pd = 0.7;   // 携旗者：横竖是死，不如往家跑
            return 25.0 * sum + dc * pd;
        }
        return 50.0 * sum + dc * pd;
    };

    double V[3][5]; int dest[3][5]; int atkT[3][5]; double atkV[3][5];
    for (int k = 0; k < 3; k++) {
        for (int m = 0; m < 5; m++) {
            if (!malive[k]) { dest[k][m] = -1; V[k][m] = 0; atkV[k][m] = 0; atkT[k][m] = -1; continue; }
            if (m != 4 && timeUp()) { dest[k][m] = mcell[k]; V[k][m] = -1e9; atkV[k][m] = 0; atkT[k][m] = -1; continue; }
            int d = mcell[k];
            if (m < 4) { int n = nbrOf[4 * mcell[k] + m]; if (n >= 0) d = n; }
            dest[k][m] = d;
            V[k][m] = potential(k, d) - danger(k, d);
            if (m != 4) V[k][m] -= 0.3;
            // 拾旗风险：拿到旗后到回家之前会被打几下
            if (mflag[k] < 0 && find(ground.begin(), ground.end(), d) != ground.end()) {
                int L = baseDistAll[ME * NC + d];
                int threats = 0, allies = 0;
                for (size_t j = 0; j < en.size(); j++) if (en[j].flag < 0 && pReach(en[j], d) >= 0.5) threats++;
                for (int o = 0; o < 3; o++) if (o != k && malive[o] && mflag[o] < 0 && manh(mcell[o], d) <= 3) allies++;
                threats = max(0, threats - allies);
                int hits = 0;
                for (int t = 0; t < L; t++) hits += (t == 0 ? threats : min(threats, 2));
                int need = (mhp[k] + 33) / 34;
                double P = hits >= need ? 0.9 : 0.5 * hits / need;
                V[k][m] -= (need == 1 ? 1400.0 : 1100.0) * P;
            }
            atkV[k][m] = 0; atkT[k][m] = -1;
            if (mflag[k] < 0) {
                for (size_t j = 0; j < en.size(); j++) {
                    double p = en[j].flag >= 0 ? pHitCarrier(d, find(cidx.begin(), cidx.end(), (int)j) - cidx.begin())
                                               : pHit(d, en[j]);
                    if (p <= 0) continue;
                    double v = p * targetVal(en[j], k);
                    if (v > atkV[k][m]) { atkV[k][m] = v; atkT[k][m] = (int)j; }
                }
                V[k][m] += atkV[k][m];
            }
        }
    }
    // 走进敌人当前所在的格子：对方不走就被挡住
    for (int k = 0; k < 3; k++) if (malive[k]) for (int m = 0; m < 4; m++) {
        int d = dest[k][m];
        if (d == mcell[k]) continue;
        for (size_t j = 0; j < en.size(); j++) if (en[j].cell == d) {
            V[k][m] = 0.45 * V[k][m] + 0.55 * V[k][4] - 20.0;
            break;
        }
    }
    // 踩到即将被击杀的敌方携旗者所在格
    for (int k = 0; k < 3; k++) if (malive[k] && mflag[k] < 0) for (int m = 0; m < 5; m++) {
        int d = dest[k][m];
        for (size_t j = 0; j < en.size(); j++) if (en[j].cell == d && en[j].flag >= 0) {
            int att = 0;
            for (int o = 0; o < 3; o++) if (o != k && malive[o] && mflag[o] < 0 && pHit(mcell[o], en[j]) >= 0.5) att++;
            if (en[j].hp <= 34 * (1 + att)) V[k][m] += 350.0;
        }
    }

    int bestM[3] = {4, 4, 4}; double bestTot = -1e18;
    for (int a = 0; a < 5; a++) for (int b = 0; b < 5; b++) for (int c = 0; c < 5; c++) {
        int mm[3] = {a, b, c};
        double tot = 0;
        for (int k = 0; k < 3; k++) {
            if (!malive[k]) continue;
            bool blocked = false;
            for (int o = 0; o < 3; o++) if (o != k && malive[o] && dest[o][mm[o]] == dest[k][mm[k]]) blocked = true;
            tot += blocked ? V[k][4] : V[k][mm[k]];
        }
        if (tot > bestTot) { bestTot = tot; bestM[0] = a; bestM[1] = b; bestM[2] = c; }
    }

    string out = to_string(g.turn);
    for (int k = 0; k < 3; k++) {
        if (!malive[k]) { out += " S -"; continue; }
        int m = bestM[k], d = dest[k][m];
        string act = "-";
        bool flagHere = find(ground.begin(), ground.end(), d) != ground.end();
        if (mflag[k] < 0) {
            if (flagHere) act = "P";
            else if (atkT[k][m] >= 0 && atkV[k][m] > 0) act = to_string(en[atkT[k][m]].id);
        }
        out += string(" ") + mvc[m] + " " + act;
    }
    // 记录本回合位置，供下一回合估计敌方移动方向
    prevCell.assign(g.units.size(), -1);
    for (size_t i = 0; i < g.units.size(); i++) if (g.units[i].x >= 0) prevCell[i] = cid(g.units[i].x, g.units[i].y);
    return out;
}

int main() {
    ios::sync_with_stdio(false);
    Game g;
    while (read_turn(g)) {
        cout << decide(g) << endl;
    }
}
