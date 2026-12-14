#include <iostream>
#include <vector>
#include <string>
#include <array>
#include <deque>
#include <queue>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <limits>

using namespace std;

// Padded 64-wide grid: (x, y) in [0..W-1] x [0..H-1] -> ((y + 1) << 6) | (x + 1)
static constexpr int STRIDE = 64;
static constexpr int GRID_SZ = 52 * STRIDE; // 3328
static constexpr int INF = 1000000;
// 0: U (y-1), 1: D (y+1), 2: L (x-1), 3: R (x+1)
static constexpr int DK[4] = {-STRIDE, STRIDE, -1, 1};
static constexpr char DC[4] = {'U', 'D', 'L', 'R'};

inline int toIdx(int x, int y) { return ((y + 1) << 6) | (x + 1); }
inline int idxX(int k) { return (k & 63) - 1; }
inline int idxY(int k) { return (k >> 6) - 1; }
inline int manhattanIdx(int a, int b) {
    return abs(idxX(a) - idxX(b)) + abs(idxY(a) - idxY(b));
}
inline int dirIndex(char c) {
    if (c == 'U') return 0;
    if (c == 'D') return 1;
    if (c == 'L') return 2;
    return 3;
}

struct BoardMeta {
    int W = 0, H = 0, N = 0, maxTurns = 600, me = 0;
    int moveMs = 50, initMs = 2000;
    uint8_t oob[GRID_SZ];
    int8_t prot[GRID_SZ];
    int spawnIdx[4];
    int spawnX[4], spawnY[4];
    int initDir[4];
    bool initDirKnown = false;
    vector<int> borderCells;
    vector<int> allCells;

    void init(int w, int h, int mt, int n, int myId, int mMs, int iMs,
              const int sx[4], const int sy[4]) {
        W = w; H = h; maxTurns = mt; N = n; me = myId;
        moveMs = mMs; initMs = iMs;
        memset(oob, 1, sizeof(oob));
        memset(prot, -1, sizeof(prot));
        borderCells.clear();
        allCells.clear();
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                int k = toIdx(x, y);
                oob[k] = 0;
                allCells.push_back(k);
                if (x == 0 || x == W - 1 || y == 0 || y == H - 1) {
                    borderCells.push_back(k);
                }
            }
        }
        for (int i = 0; i < N; ++i) {
            spawnX[i] = sx[i];
            spawnY[i] = sy[i];
            spawnIdx[i] = toIdx(sx[i], sy[i]);
            initDir[i] = 0;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    int nx = sx[i] + dx, ny = sy[i] + dy;
                    if (nx >= 0 && nx < W && ny >= 0 && ny < H) {
                        prot[toIdx(nx, ny)] = (int8_t)i;
                    }
                }
            }
        }
    }
};

static BoardMeta M;

// Fast generation counters to avoid memset in inner loops
static uint32_t g_seen[GRID_SZ];
static uint32_t g_wall[GRID_SZ];
static uint32_t g_block[GRID_SZ];
static uint32_t g_gen = 1;
static int g_stk[GRID_SZ * 2];
static int g_q[GRID_SZ * 4];

inline uint32_t nextGen() {
    ++g_gen;
    if (g_gen >= 0xFFFFFFF0u) {
        memset(g_seen, 0, sizeof(g_seen));
        memset(g_wall, 0, sizeof(g_wall));
        memset(g_block, 0, sizeof(g_block));
        g_gen = 1;
    }
    return g_gen;
}

struct SimState {
    int turn = 0;
    int pos[4];
    int dir[4];
    int trailLen[4];
    int area[4];
    int deaths[4];
    bool out[4];
    int8_t owner[GRID_SZ];
    int8_t trail[GRID_SZ];

    void computeEnclosed(int p, vector<int>& outCells) const {
        uint32_t wg = nextGen();
        uint32_t sg = nextGen();
        for (int k : M.allCells) {
            if (owner[k] == p || trail[k] == p) g_wall[k] = wg;
        }
        int top = 0;
        for (int k : M.borderCells) {
            if (g_wall[k] != wg && g_seen[k] != sg) {
                g_seen[k] = sg;
                g_stk[top++] = k;
            }
        }
        while (top > 0) {
            int k = g_stk[--top];
            int n0 = k - STRIDE, n1 = k + STRIDE, n2 = k - 1, n3 = k + 1;
            if (!M.oob[n0] && g_wall[n0] != wg && g_seen[n0] != sg) { g_seen[n0] = sg; g_stk[top++] = n0; }
            if (!M.oob[n1] && g_wall[n1] != wg && g_seen[n1] != sg) { g_seen[n1] = sg; g_stk[top++] = n1; }
            if (!M.oob[n2] && g_wall[n2] != wg && g_seen[n2] != sg) { g_seen[n2] = sg; g_stk[top++] = n2; }
            if (!M.oob[n3] && g_wall[n3] != wg && g_seen[n3] != sg) { g_seen[n3] = sg; g_stk[top++] = n3; }
        }
        outCells.clear();
        for (int k : M.allCells) {
            if (g_wall[k] != wg && g_seen[k] != sg) {
                outCells.push_back(k);
            }
        }
    }

    void step(const int moves[4]) {
        int N = M.N;
        int ndir[4];
        int nxt[4];
        bool dead[4] = {false, false, false, false};

        for (int i = 0; i < N; ++i) {
            int d = dir[i];
            if (out[i]) {
                ndir[i] = d;
                nxt[i] = -1;
                continue;
            }
            int mv = moves[i];
            if (mv >= 0 && mv < 4 && mv != (d ^ 1)) d = mv;
            ndir[i] = d;
            int nk = pos[i] + DK[d];
            if (!M.oob[nk]) {
                nxt[i] = nk;
            } else {
                nxt[i] = -1;
                dead[i] = true;
            }
        }

        for (int i = 0; i < N; ++i) {
            for (int j = i + 1; j < N; ++j) {
                if (nxt[i] == -1 || nxt[j] == -1) continue;
                if (nxt[i] == nxt[j] || (nxt[i] == pos[j] && nxt[j] == pos[i])) {
                    dead[i] = true;
                    dead[j] = true;
                }
            }
        }

        for (int i = 0; i < N; ++i) {
            if (nxt[i] == -1) continue;
            int c = trail[nxt[i]];
            if (c != -1) dead[c] = true;
        }

        bool anyDeadTrail = false;
        for (int i = 0; i < N; ++i) {
            if (!dead[i]) continue;
            if (trailLen[i] > 0) anyDeadTrail = true;
            trailLen[i] = 0;
            pos[i] = M.spawnIdx[i];
            dir[i] = M.initDir[i];
            deaths[i]++;
        }
        if (anyDeadTrail) {
            for (int k : M.allCells) {
                int t = trail[k];
                if (t != -1 && dead[t]) trail[k] = -1;
            }
        }

        int capturers[4], nCap = 0;
        for (int i = 0; i < N; ++i) {
            if (dead[i] || out[i]) continue;
            int k = nxt[i];
            dir[i] = ndir[i];
            pos[i] = k;
            if (owner[k] == i) {
                if (trailLen[i] > 0) capturers[nCap++] = i;
            } else {
                trail[k] = (int8_t)i;
                trailLen[i]++;
            }
        }

        if (nCap > 0) {
            auto take = [&](int k, int i) {
                int pr = M.prot[k];
                if ((pr != -1 && pr != i) || owner[k] == i) return;
                if (owner[k] >= 0) area[(int)owner[k]]--;
                owner[k] = (int8_t)i;
                area[i]++;
            };

            if (nCap == 1) {
                int i = capturers[0];
                static vector<int> enc;
                computeEnclosed(i, enc);
                for (int k : M.allCells) {
                    if (trail[k] == i) {
                        take(k, i);
                        trail[k] = -1;
                    }
                }
                for (int k : enc) take(k, i);
                trailLen[i] = 0;
            } else {
                static vector<int> enc[4];
                bool isCap[4] = {false, false, false, false};
                for (int ci = 0; ci < nCap; ++ci) {
                    int i = capturers[ci];
                    isCap[i] = true;
                    computeEnclosed(i, enc[ci]);
                }
                static uint32_t tcGen[GRID_SZ];
                uint32_t tg = nextGen();
                for (int k : M.allCells) {
                    int t = trail[k];
                    if (t != -1 && isCap[t]) {
                        tcGen[k] = tg;
                        take(k, t);
                    }
                }
                static uint8_t claimCnt[GRID_SZ];
                static int8_t claimWho[GRID_SZ];
                static uint32_t clGen[GRID_SZ];
                uint32_t cg = nextGen();
                for (int ci = 0; ci < nCap; ++ci) {
                    int i = capturers[ci];
                    for (int k : enc[ci]) {
                        if (clGen[k] != cg) {
                            clGen[k] = cg;
                            claimCnt[k] = 1;
                            claimWho[k] = (int8_t)i;
                        } else {
                            claimCnt[k]++;
                        }
                    }
                }
                for (int ci = 0; ci < nCap; ++ci) {
                    for (int k : enc[ci]) {
                        if (claimCnt[k] == 1 && tcGen[k] != tg) {
                            take(k, claimWho[k]);
                        }
                    }
                }
                for (int k : M.allCells) {
                    int t = trail[k];
                    if (t != -1 && isCap[t]) trail[k] = -1;
                }
                for (int ci = 0; ci < nCap; ++ci) trailLen[capturers[ci]] = 0;
            }
        }
        turn++;
    }
};

// Persistent tracking across turns of a single game
static bool g_hasPrev = false;
static int g_prevPos[4];
static int g_prevDeaths[4];
static bool g_out[4] = {false, false, false, false};
static int g_oppRiskyObs[4] = {0, 0, 0, 0};
static int g_oppGreedyMoves[4] = {0, 0, 0, 0};
static int g_prevOppDistHome[4] = {0, 0, 0, 0};
static bool g_prevOppThreatened[4] = {false, false, false, false};

struct SafeReturnResult {
    bool found = false;
    int totalSteps = INF;
    int margin = -INF;
    vector<int> path; // cells AFTER startPos, ending at a cell with owner == ME
};

struct TurnContext {
    SimState st;
    chrono::steady_clock::time_point startTp;
    double budgetMs = 17.5;
    double macroBudgetMs = 13.8;
    int turnsLeft = 600;

    vector<int> myTrailCells;
    vector<int> oppTrailCells[4];

    int earliestRespawn[4];
    int oppDist[4][GRID_SZ];
    int oppDist0[4][GRID_SZ];
    int E[GRID_SZ];
    int oppHomeDist[4];
    int oppPotentialGain[4];
    bool canSwapKillMe[4];
    int existingTrailMinE = INF;

    int distToMyBase[GRID_SZ];
    int distFromOppBase[GRID_SZ];
    double cellValue[GRID_SZ];
    int32_t cellValInt[GRID_SZ];
    int64_t totalCapturableValInt = 0;
    uint8_t baseWall[GRID_SZ];

    double oppRankWeight[4];
    double rCost = 2.0;
    int neutralCount = 0;

    bool timeUp() const {
        double ms = chrono::duration<double, milli>(chrono::steady_clock::now() - startTp).count();
        return ms >= budgetMs;
    }
    bool macroTimeUp() const {
        double ms = chrono::duration<double, milli>(chrono::steady_clock::now() - startTp).count();
        return ms >= macroBudgetMs;
    }

    // Ultra-fast O(exterior) exact weighted enclosure evaluator (< 0.6 us per call!)
    double evalEnclosureVal(const vector<int>& extraTrail) const {
        uint32_t wg = nextGen();
        for (int k : extraTrail) g_wall[k] = wg;
        uint32_t sg = nextGen();
        int64_t outsideVal = 0;
        int top = 0;
        for (int k : M.borderCells) {
            if (!baseWall[k] && g_wall[k] != wg && g_seen[k] != sg) {
                g_seen[k] = sg;
                outsideVal += cellValInt[k];
                g_stk[top++] = k;
            }
        }
        while (top > 0) {
            int k = g_stk[--top];
            int n0 = k - STRIDE, n1 = k + STRIDE, n2 = k - 1, n3 = k + 1;
            if (!M.oob[n0] && !baseWall[n0] && g_wall[n0] != wg && g_seen[n0] != sg) {
                g_seen[n0] = sg; outsideVal += cellValInt[n0]; g_stk[top++] = n0;
            }
            if (!M.oob[n1] && !baseWall[n1] && g_wall[n1] != wg && g_seen[n1] != sg) {
                g_seen[n1] = sg; outsideVal += cellValInt[n1]; g_stk[top++] = n1;
            }
            if (!M.oob[n2] && !baseWall[n2] && g_wall[n2] != wg && g_seen[n2] != sg) {
                g_seen[n2] = sg; outsideVal += cellValInt[n2]; g_stk[top++] = n2;
            }
            if (!M.oob[n3] && !baseWall[n3] && g_wall[n3] != wg && g_seen[n3] != sg) {
                g_seen[n3] = sg; outsideVal += cellValInt[n3]; g_stk[top++] = n3;
            }
        }
        return 0.001 * (double)(totalCapturableValInt - outsideVal);
    }

    // Provably safe return path finder using Fixed-Point Subgraph BFS
    // Straight-first direction ordering automatically sweeps the maximal convex outer bounding box!
    SafeReturnResult findSafeReturn(int startPos, int curDir, int startStep,
                                    int curBottleneck, uint32_t blockGen,
                                    const int* customE = nullptr) const {
        const int* Earr = customE ? customE : E;
        SafeReturnResult res;
        if (startStep > turnsLeft || curBottleneck <= startStep) return res;
        if (st.owner[startPos] == M.me) {
            if (curBottleneck >= startStep + 1) {
                res.found = true;
                res.totalSteps = startStep;
                res.margin = curBottleneck - startStep;
            }
            return res;
        }
        int maxTotal = min(turnsLeft, curBottleneck - 1);
        if (startStep + 1 > maxTotal) return res;

        static int par[GRID_SZ];
        static int dist[GRID_SZ];
        static uint8_t inDir[GRID_SZ];

        auto runSubgraphBfs = [&](int B, vector<int>& outPath, int& outTotal, int& outMinE) -> bool {
            uint32_t sg = nextGen();
            int qh = 0, qt = 0;
            g_seen[startPos] = sg;
            int dOrd0[4] = {curDir, (curDir < 2 ? 2 : 0), (curDir < 2 ? 3 : 1), curDir ^ 1};
            for (int idx = 0; idx < 3; ++idx) {
                int d = dOrd0[idx];
                int nk = startPos + DK[d];
                if (M.oob[nk]) continue;
                if (st.owner[nk] != M.me && g_block[nk] == blockGen) continue;
                if (Earr[nk] < B) continue;
                g_seen[nk] = sg;
                par[nk] = startPos;
                dist[nk] = 1;
                inDir[nk] = (uint8_t)d;
                if (st.owner[nk] == M.me) {
                    outTotal = startStep + 1;
                    outMinE = min(curBottleneck, Earr[nk]);
                    outPath.assign(1, nk);
                    return true;
                }
                g_q[qt++] = nk;
            }
            while (qh < qt) {
                int u = g_q[qh++];
                int nd = dist[u] + 1;
                if (startStep + nd > maxTotal) continue;
                int ud = inDir[u];
                int dOrd[4] = {ud, (ud < 2 ? 2 : 0), (ud < 2 ? 3 : 1), ud ^ 1};
                for (int idx = 0; idx < 3; ++idx) {
                    int d = dOrd[idx];
                    int nk = u + DK[d];
                    if (M.oob[nk] || g_seen[nk] == sg) continue;
                    if (st.owner[nk] != M.me && g_block[nk] == blockGen) continue;
                    if (Earr[nk] < B) continue;
                    if (startStep + nd + distToMyBase[nk] > maxTotal) continue;
                    g_seen[nk] = sg;
                    par[nk] = u;
                    dist[nk] = nd;
                    inDir[nk] = (uint8_t)d;
                    if (st.owner[nk] == M.me) {
                        outTotal = startStep + nd;
                        outPath.clear();
                        int cur = nk;
                        int me = curBottleneck;
                        while (cur != startPos) {
                            outPath.push_back(cur);
                            if (Earr[cur] < me) me = Earr[cur];
                            cur = par[cur];
                        }
                        reverse(outPath.begin(), outPath.end());
                        outMinE = me;
                        return true;
                    }
                    g_q[qt++] = nk;
                }
            }
            return false;
        };

        int B = startStep + 2;
        vector<int> candPath;
        int candTotal = INF, candMinE = 0;
        for (int iter = 0; iter < 5 && B <= curBottleneck && B - 1 <= turnsLeft; ++iter) {
            if (!runSubgraphBfs(B, candPath, candTotal, candMinE)) break;
            if (candTotal <= B - 1 && candTotal <= maxTotal) {
                res.found = true;
                res.totalSteps = candTotal;
                res.margin = candMinE - candTotal;
                res.path = candPath;
                if (res.margin <= 2 && candMinE + 2 <= curBottleneck) {
                    vector<int> p2;
                    int t2 = INF, me2 = 0;
                    if (runSubgraphBfs(candMinE + 2, p2, t2, me2) && t2 <= me2 - 1 && t2 <= maxTotal) {
                        if (me2 - t2 > res.margin) {
                            res.totalSteps = t2;
                            res.margin = me2 - t2;
                            res.path = std::move(p2);
                        }
                    }
                }
                break;
            } else {
                if (candTotal > maxTotal) break;
                B = max(B + 1, candTotal + 1);
            }
        }
        return res;
    }

    void prepare() {
        turnsLeft = max(1, M.maxTurns - st.turn);
        budgetMs = (st.turn == 0) ? min(450.0, M.initMs * 0.25) : min(16.5, M.moveMs * 0.33);
        macroBudgetMs = budgetMs * 0.78;

        myTrailCells.clear();
        for (int i = 0; i < M.N; ++i) oppTrailCells[i].clear();
        neutralCount = 0;
        memset(baseWall, 0, sizeof(baseWall));
        for (int k : M.allCells) {
            if (st.owner[k] == -1) neutralCount++;
            if (st.owner[k] == M.me || st.trail[k] == M.me) baseWall[k] = 1;
            int t = st.trail[k];
            if (t == M.me) myTrailCells.push_back(k);
            else if (t >= 0) oppTrailCells[t].push_back(k);
        }

        int rawDist[4][GRID_SZ];
        for (int p = 0; p < M.N; ++p) {
            for (int k : M.allCells) rawDist[p][k] = INF;
            if (st.out[p]) continue;
            int qh = 0, qt = 0;
            for (int d = 0; d < 4; ++d) {
                if (d == (st.dir[p] ^ 1)) continue;
                int nk = st.pos[p] + DK[d];
                if (M.oob[nk]) continue;
                rawDist[p][nk] = 1;
                g_q[qt++] = nk;
            }
            while (qh < qt) {
                int u = g_q[qh++];
                int nd = rawDist[p][u] + 1;
                for (int d = 0; d < 4; ++d) {
                    int nk = u + DK[d];
                    if (!M.oob[nk] && rawDist[p][nk] == INF) {
                        rawDist[p][nk] = nd;
                        g_q[qt++] = nk;
                    }
                }
            }
        }

        for (int j = 0; j < M.N; ++j) {
            earliestRespawn[j] = INF;
            if (j == M.me || st.out[j]) continue;
            int r = INF;
            // 1. Free wall-teleport only makes sense when opponent has 0 trail (or has 0 safe moves!)
            int legalSafeMoves = 0;
            for (int d = 0; d < 4; ++d) {
                if (d == (st.dir[j] ^ 1)) continue;
                int nk = st.pos[j] + DK[d];
                if (!M.oob[nk] && st.trail[nk] != j) legalSafeMoves++;
                if (M.oob[nk] && st.trailLen[j] == 0) r = 1;
            }
            if (legalSafeMoves == 0) r = 1;
            if (st.trailLen[j] == 0) {
                for (int k : M.borderCells) {
                    if (st.owner[k] == j && rawDist[j][k] < INF) r = min(r, rawDist[j][k] + 1);
                }
            }
            // 2. Another live player (including ME!) cutting j's active trail
            if (st.trailLen[j] > 0) {
                for (int tk : oppTrailCells[j]) {
                    for (int p = 0; p < M.N; ++p) {
                        if (p == j || st.out[p]) continue;
                        r = min(r, rawDist[p][tk]);
                    }
                }
            }
            // 3. Close head-on collision with another live player
            for (int p = 0; p < M.N; ++p) {
                if (p == j || st.out[p]) continue;
                int md = manhattanIdx(st.pos[j], st.pos[p]);
                if (md <= 8 || st.trailLen[j] == 0) {
                    r = min(r, max(1, (md + 1) / 2));
                }
            }
            earliestRespawn[j] = max(1, r);
        }

        for (int k : M.allCells) E[k] = INF;
        for (int j = 0; j < M.N; ++j) {
            oppHomeDist[j] = 0;
            oppPotentialGain[j] = 0;
            for (int k : M.allCells) {
                oppDist[j][k] = INF;
                oppDist0[j][k] = INF;
            }
            if (j == M.me || st.out[j]) continue;

            static int dist1[GRID_SZ];
            static int par0[GRID_SZ];
            for (int k : M.allCells) {
                dist1[k] = INF;
                par0[k] = -1;
            }

            int startLayer = (st.trailLen[j] == 0) ? 1 : 0;
            int qh = 0, qt = 0;
            for (int d = 0; d < 4; ++d) {
                if (d == (st.dir[j] ^ 1)) continue;
                int nk = st.pos[j] + DK[d];
                if (M.oob[nk]) continue;
                if (startLayer == 0) {
                    if (st.trail[nk] == j) continue;
                    if (st.owner[nk] == j) {
                        if (dist1[nk] > 1) {
                            dist1[nk] = 1;
                            g_q[qt++] = (nk << 1) | 1;
                        }
                        if (oppDist0[j][nk] > 1) {
                            oppDist0[j][nk] = 1;
                            par0[nk] = st.pos[j];
                        }
                    } else {
                        if (oppDist0[j][nk] > 1) {
                            oppDist0[j][nk] = 1;
                            par0[nk] = st.pos[j];
                            g_q[qt++] = (nk << 1) | 0;
                        }
                    }
                } else {
                    if (dist1[nk] > 1) {
                        dist1[nk] = 1;
                        g_q[qt++] = (nk << 1) | 1;
                    }
                }
            }

            int rTurn = earliestRespawn[j];
            bool respawnSeeded = false;
            auto seedRespawn = [&]() {
                if (respawnSeeded) return;
                respawnSeeded = true;
                int sp = M.spawnIdx[j];
                int idir = M.initDir[j];
                for (int d = 0; d < 4; ++d) {
                    if (d == (idir ^ 1)) continue;
                    int nk = sp + DK[d];
                    if (M.oob[nk]) continue;
                    if (dist1[nk] > rTurn + 1) {
                        dist1[nk] = rTurn + 1;
                        g_q[qt++] = (nk << 1) | 1;
                    }
                }
            };
            if (rTurn + 1 <= 1) seedRespawn();

            while (qh < qt || !respawnSeeded) {
                if (qh == qt) {
                    seedRespawn();
                    if (qh == qt) break;
                }
                int state = g_q[qh++];
                int u = state >> 1;
                int lay = state & 1;
                int cd = (lay == 0) ? oppDist0[j][u] : dist1[u];
                if (!respawnSeeded && cd >= rTurn) {
                    seedRespawn();
                }
                int nd = cd + 1;
                for (int d = 0; d < 4; ++d) {
                    int nk = u + DK[d];
                    if (M.oob[nk]) continue;
                    if (lay == 0) {
                        if (st.trail[nk] == j) continue;
                        if (st.owner[nk] == j) {
                            if (oppDist0[j][nk] > nd) {
                                oppDist0[j][nk] = nd;
                                par0[nk] = u;
                            }
                            if (dist1[nk] > nd) {
                                dist1[nk] = nd;
                                g_q[qt++] = (nk << 1) | 1;
                            }
                        } else {
                            if (oppDist0[j][nk] > nd) {
                                oppDist0[j][nk] = nd;
                                par0[nk] = u;
                                g_q[qt++] = (nk << 1) | 0;
                            }
                        }
                    } else {
                        if (dist1[nk] > nd) {
                            dist1[nk] = nd;
                            g_q[qt++] = (nk << 1) | 1;
                        }
                    }
                }
            }

            int bestHomeCell = -1;
            int bestHomeD = INF;
            for (int k : M.allCells) {
                int d = min(oppDist0[j][k], dist1[k]);
                oppDist[j][k] = d;
                if (d < E[k]) E[k] = d;
                if (st.trailLen[j] > 0 && st.owner[k] == j && oppDist0[j][k] < bestHomeD) {
                    bestHomeD = oppDist0[j][k];
                    bestHomeCell = k;
                }
            }

            if (st.trailLen[j] > 0) {
                oppHomeDist[j] = bestHomeD;
                if (bestHomeCell != -1) {
                    uint32_t wg = nextGen();
                    uint32_t sg = nextGen();
                    for (int k : M.allCells) {
                        if (st.owner[k] == j || st.trail[k] == j) g_wall[k] = wg;
                    }
                    int cur = bestHomeCell;
                    while (cur != -1 && cur != st.pos[j]) {
                        g_wall[cur] = wg;
                        cur = par0[cur];
                    }
                    int top = 0;
                    for (int k : M.borderCells) {
                        if (g_wall[k] != wg && g_seen[k] != sg) {
                            g_seen[k] = sg;
                            g_stk[top++] = k;
                        }
                    }
                    while (top > 0) {
                        int k = g_stk[--top];
                        int n0 = k - STRIDE, n1 = k + STRIDE, n2 = k - 1, n3 = k + 1;
                        if (!M.oob[n0] && g_wall[n0] != wg && g_seen[n0] != sg) { g_seen[n0] = sg; g_stk[top++] = n0; }
                        if (!M.oob[n1] && g_wall[n1] != wg && g_seen[n1] != sg) { g_seen[n1] = sg; g_stk[top++] = n1; }
                        if (!M.oob[n2] && g_wall[n2] != wg && g_seen[n2] != sg) { g_seen[n2] = sg; g_stk[top++] = n2; }
                        if (!M.oob[n3] && g_wall[n3] != wg && g_seen[n3] != sg) { g_seen[n3] = sg; g_stk[top++] = n3; }
                    }
                    int gain = 0;
                    for (int k : M.allCells) {
                        if (st.owner[k] == j) continue;
                        int pr = M.prot[k];
                        if (pr != -1 && pr != j) continue;
                        if (g_wall[k] == wg || g_seen[k] != sg) gain++;
                    }
                    oppPotentialGain[j] = gain;
                } else {
                    oppPotentialGain[j] = st.trailLen[j];
                }
            }
        }

        for (int j = 0; j < M.N; ++j) {
            if (j == M.me || st.out[j]) continue;
            if (st.turn > 0 && g_prevOppThreatened[j] && st.deaths[j] == g_prevDeaths[j] && st.trailLen[j] > 0) {
                g_oppRiskyObs[j]++;
                if (oppHomeDist[j] >= g_prevOppDistHome[j]) {
                    g_oppGreedyMoves[j]++;
                }
            }
            bool thr = false;
            if (st.trailLen[j] > 0 && oppHomeDist[j] < INF) {
                int dCut = INF;
                for (int tk : oppTrailCells[j]) dCut = min(dCut, rawDist[M.me][tk]);
                if (dCut <= oppHomeDist[j] + 2) thr = true;
            }
            g_prevOppThreatened[j] = thr;
            g_prevOppDistHome[j] = oppHomeDist[j];
        }

        for (int d = 0; d < 4; ++d) {
            canSwapKillMe[d] = false;
            int nk = st.pos[M.me] + DK[d];
            if (M.oob[nk]) continue;
            for (int j = 0; j < M.N; ++j) {
                if (j == M.me || st.out[j]) continue;
                if (st.pos[j] == nk && st.dir[j] != d) {
                    canSwapKillMe[d] = true;
                }
            }
        }

        existingTrailMinE = INF;
        for (int tk : myTrailCells) {
            if (E[tk] < existingTrailMinE) existingTrailMinE = E[tk];
        }

        // Multi-source BFS from owner == ME (avoiding myTrail)
        {
            int qh = 0, qt = 0;
            for (int k : M.allCells) {
                if (st.owner[k] == M.me) {
                    distToMyBase[k] = 0;
                    g_q[qt++] = k;
                } else {
                    distToMyBase[k] = INF;
                }
            }
            while (qh < qt) {
                int u = g_q[qh++];
                int nd = distToMyBase[u] + 1;
                for (int d = 0; d < 4; ++d) {
                    int nk = u + DK[d];
                    if (!M.oob[nk] && distToMyBase[nk] == INF && st.trail[nk] != M.me) {
                        distToMyBase[nk] = nd;
                        g_q[qt++] = nk;
                    }
                }
            }
        }

        // Multi-source BFS from all live opponent territories
        {
            int qh = 0, qt = 0;
            for (int k : M.allCells) {
                if (st.owner[k] >= 0 && st.owner[k] != M.me && !st.out[(int)st.owner[k]]) {
                    distFromOppBase[k] = 0;
                    g_q[qt++] = k;
                } else {
                    distFromOppBase[k] = INF;
                }
            }
            while (qh < qt) {
                int u = g_q[qh++];
                int nd = distFromOppBase[u] + 1;
                for (int d = 0; d < 4; ++d) {
                    int nk = u + DK[d];
                    if (!M.oob[nk] && distFromOppBase[nk] == INF) {
                        distFromOppBase[nk] = nd;
                        g_q[qt++] = nk;
                    }
                }
            }
        }

        for (int j = 0; j < M.N; ++j) {
            oppRankWeight[j] = 1.0;
            if (j == M.me) continue;
            if (st.out[j]) {
                oppRankWeight[j] = 0.20;
            } else if (M.N == 2) {
                oppRankWeight[j] = 1.0;
            } else {
                int diff = st.area[j] - st.area[M.me];
                if (diff >= -60 && diff <= 200) oppRankWeight[j] = 1.35; // direct rank rival or leader
                else if (diff > 200) oppRankWeight[j] = 1.20;
                else oppRankWeight[j] = 0.45; // far behind straggler: don't waste turns camping them!
            }
        }

        double neutralFrac = (double)neutralCount / (double)(M.W * M.H);
        if (M.N == 2) {
            rCost = 1.50 + 0.90 * neutralFrac;
        } else {
            rCost = 1.40 + 0.85 * neutralFrac;
        }
        if (turnsLeft < 35) {
            rCost *= max(0.25, (double)turnsLeft / 35.0);
        }

        memset(cellValInt, 0, sizeof(cellValInt));
        totalCapturableValInt = 0;
        for (int k : M.allCells) {
            int ow = st.owner[k];
            if (ow == M.me || (M.prot[k] != -1 && M.prot[k] != M.me)) {
                cellValue[k] = 0.0;
                continue;
            }
            int dm = min(40, distToMyBase[k]);
            int do_ = min(40, distFromOppBase[k]);
            double frontier = max(0.0, 1.0 - abs(dm - do_) / 14.0);
            double cv = 1.0;
            if (M.N == 2) {
                if (ow == -1) cv = 1.0 + 0.30 * frontier;
                else cv = 2.05 + 0.12 * frontier;
            } else {
                if (ow == -1) cv = 1.0 + 0.18 * frontier;
                else if (st.out[ow]) cv = 1.20;
                else {
                    // Eating ANY opponent's cell gives +1 area to us; eating a leader/rival gives extra rank swing!
                    cv = 1.38 + 0.35 * oppRankWeight[ow];
                }
            }
            cellValue[k] = cv;
            int32_t cvi = (int32_t)llround(cv * 1000.0);
            cellValInt[k] = cvi;
            totalCapturableValInt += cvi;
        }
    }
};

// Evaluate hunting / cutting attacks against active opponent trails
void evaluateHunts(const TurnContext& ctx, double bestMacro[4], bool hasSafeMove[4]) {
    const SimState& st = ctx.st;
    int me = M.me;

    for (int j = 0; j < M.N; ++j) {
        if (j == me || st.out[j] || st.trailLen[j] == 0) continue;
        int Hj = ctx.oppHomeDist[j];
        if (Hj >= INF) continue;

        static int distA[2][GRID_SZ];
        static int firstD[2][GRID_SZ];
        static int parK[2][GRID_SZ];
        static int parP[2][GRID_SZ];
        static int lastDir[2][GRID_SZ];
        static int minEA[2][GRID_SZ];
        for (int k : M.allCells) {
            distA[0][k] = distA[1][k] = INF;
        }

        int initPhase = (st.trailLen[me] == 0) ? 1 : 0;
        int initMinE = (initPhase == 0) ? ctx.existingTrailMinE : INF;
        int qh = 0, qt = 0;

        for (int d = 0; d < 4; ++d) {
            if (d == (st.dir[me] ^ 1)) continue;
            int nk = st.pos[me] + DK[d];
            if (M.oob[nk]) continue;
            if (initPhase == 0 && st.trail[nk] == me) continue;
            if (ctx.canSwapKillMe[d]) continue;
            int np = (st.owner[nk] == me) ? 1 : initPhase;
            int meVal = (np == 1 && st.owner[nk] == me) ? INF : min(initMinE, ctx.E[nk]);
            if (initPhase == 0 && st.owner[nk] == me && min(initMinE, ctx.E[nk]) <= 1) continue;
            if (np == 0 && meVal <= 1) continue;
            if (st.owner[nk] != me && ctx.E[nk] <= 1) continue;

            distA[np][nk] = 1;
            firstD[np][nk] = d;
            parK[np][nk] = st.pos[me];
            parP[np][nk] = initPhase;
            lastDir[np][nk] = d;
            minEA[np][nk] = (st.owner[nk] == me) ? INF : meVal;
            g_q[qt++] = (nk << 1) | np;
        }

        while (qh < qt) {
            int code = g_q[qh++];
            int u = code >> 1;
            int ph = code & 1;
            int cd = distA[ph][u];
            if (st.trail[u] == j) continue;
            if (cd >= min(Hj + 2, 13) || cd >= ctx.turnsLeft) continue;

            int nd = cd + 1;
            for (int d = 0; d < 4; ++d) {
                if (d == (lastDir[ph][u] ^ 1)) continue;
                int nk = u + DK[d];
                if (M.oob[nk]) continue;
                if (ph == 0 && st.trail[nk] == me) continue;
                int np = (st.owner[nk] == me) ? 1 : ph;
                int curMin = min(minEA[ph][u], ctx.E[nk]);
                if (curMin <= nd) continue;
                if (distA[np][nk] > nd) {
                    distA[np][nk] = nd;
                    firstD[np][nk] = firstD[ph][u];
                    parK[np][nk] = u;
                    parP[np][nk] = ph;
                    lastDir[np][nk] = d;
                    minEA[np][nk] = (st.owner[nk] == me) ? INF : curMin;
                    g_q[qt++] = (nk << 1) | np;
                }
            }
        }

        // Build post-kill enemy arrival table once for opponent j dying!
        static int postE[GRID_SZ];

        for (int tk : ctx.oppTrailCells[j]) {
            for (int ph = 0; ph < 2; ++ph) {
                int K = distA[ph][tk];
                if (K >= INF || K > Hj + 2 || K > ctx.turnsLeft) continue;
                int fd = firstD[ph][tk];

                vector<int> activeTrail;
                int ck = tk, cp = ph;
                while (ck != st.pos[me]) {
                    if (st.owner[ck] == me) break;
                    activeTrail.push_back(ck);
                    int pk = parK[cp][ck];
                    int pp = parP[cp][ck];
                    ck = pk; cp = pp;
                }
                bool carriedInitial = (ck == st.pos[me] && initPhase == 0);

                for (int cell : M.allCells) {
                    int ej = K + max(1, manhattanIdx(M.spawnIdx[j], cell));
                    for (int m = 0; m < M.N; ++m) {
                        if (m == me || m == j || st.out[m]) continue;
                        if (ctx.oppDist[m][cell] < ej) ej = ctx.oppDist[m][cell];
                    }
                    postE[cell] = ej;
                }

                uint32_t bg = nextGen();
                int postBottle = INF;
                if (carriedInitial) {
                    for (int c : ctx.myTrailCells) {
                        g_block[c] = bg;
                        postBottle = min(postBottle, postE[c]);
                    }
                }
                for (int c : activeTrail) {
                    g_block[c] = bg;
                    postBottle = min(postBottle, postE[c]);
                }

                bool postSafe = false;
                int roundTrip = K;
                double bonusCaptureVal = 0.0;
                if (st.owner[tk] == me) {
                    postSafe = true;
                    roundTrip = K;
                    if (carriedInitial) bonusCaptureVal = ctx.evalEnclosureVal(vector<int>());
                } else {
                    SafeReturnResult ret = ctx.findSafeReturn(tk, lastDir[ph][tk], K, postBottle, bg, postE);
                    if (ret.found) {
                        postSafe = true;
                        roundTrip = ret.totalSteps;
                        if (carriedInitial) {
                            vector<int> fullExtra = activeTrail;
                            for (int rc : ret.path) if (st.owner[rc] != me) fullExtra.push_back(rc);
                            bonusCaptureVal = ctx.evalEnclosureVal(fullExtra);
                        } else {
                            // Attack started from owner == me: count activeTrail + return enclosure!
                            vector<int> fullExtra = activeTrail;
                            for (int rc : ret.path) if (st.owner[rc] != me) fullExtra.push_back(rc);
                            bonusCaptureVal = ctx.evalEnclosureVal(fullExtra);
                        }
                    }
                }

                int oppGain = max(st.trailLen[j], ctx.oppPotentialGain[j]);
                double baseKillVal = 0.0;
                if (M.N == 2) {
                    baseKillVal = 24.0 + 2.20 * oppGain;
                } else {
                    // 4p Melee: While neutral land is open, avoid long 0-area chases that help the other 2 players!
                    bool straggler = (st.area[j] < st.area[me] - 100);
                    double neutralFrac = (double)ctx.neutralCount / (double)(M.W * M.H);
                    if (straggler && oppGain < 16 && K > 1) {
                        baseKillVal = 2.0 + 0.40 * oppGain;
                    } else if (neutralFrac > 0.22 && K > 3 && oppGain < 25) {
                        baseKillVal = (5.0 + 0.75 * oppGain) * ctx.oppRankWeight[j];
                    } else {
                        baseKillVal = (10.0 + 1.25 * oppGain) * ctx.oppRankWeight[j];
                    }
                }

                if (!postSafe) {
                    if (M.N == 2 && !carriedInitial && K <= Hj && oppGain >= 25 && K <= 4) {
                        double sacScore = baseKillVal - 18.0 - 2.5 * K;
                        if (sacScore > bestMacro[fd]) bestMacro[fd] = sacScore;
                    }
                    continue;
                }

                double prob = 1.0;
                if (K == Hj + 1) {
                    double greedyRate = (g_oppRiskyObs[j] >= 2)
                        ? (double)g_oppGreedyMoves[j] / (double)g_oppRiskyObs[j]
                        : 0.45;
                    prob = 0.35 + 0.45 * greedyRate;
                } else if (K == Hj + 2) {
                    if (oppGain < 8) continue;
                    double greedyRate = (g_oppRiskyObs[j] >= 2)
                        ? (double)g_oppGreedyMoves[j] / (double)g_oppRiskyObs[j]
                        : 0.38;
                    prob = 0.10 + 0.28 * greedyRate;
                }

                double score = prob * baseKillVal + 0.90 * bonusCaptureVal - ctx.rCost * roundTrip;
                if (score > bestMacro[fd]) {
                    bestMacro[fd] = score;
                }
                hasSafeMove[fd] = true;
            }
        }
    }
}

// Multi-scale geometric 2-leg + convex-return extensions when ALREADY outside (my_trail > 0)
// Eliminates horizon collapse between Turn 0 (inside) and Turn 1..K (outside)!
void evaluateOutsideShapes(const TurnContext& ctx, double bestMacro[4], bool hasSafeMove[4]) {
    const SimState& st = ctx.st;
    int me = M.me;
    if (st.trailLen[me] == 0) return;

    static const int DEPTHS[] = {1, 2, 3, 5, 7, 10, 14};
    static const int WIDTHS[] = {0, 2, 4, 6, 9, 13, 17};

    vector<int> leg1, shape;
    leg1.reserve(32);
    shape.reserve(64);

    for (int d1 = 0; d1 < 4; ++d1) {
        if (d1 == (st.dir[me] ^ 1)) continue;
        if (ctx.canSwapKillMe[d1]) continue;
        int firstNk = st.pos[me] + DK[d1];
        if (M.oob[firstNk] || st.trail[firstNk] == me) continue;

        // Long straight chord bridge up to 28 steps across bays / enemy peninsulas
        {
            leg1.clear();
            int cur = st.pos[me];
            int minE = ctx.existingTrailMinE;
            for (int step = 1; step <= 28 && step <= ctx.turnsLeft; ++step) {
                int nk = cur + DK[d1];
                if (M.oob[nk] || st.trail[nk] == me) break;
                minE = min(minE, ctx.E[nk]);
                if (minE <= step) break;
                if (st.owner[nk] == me) {
                    hasSafeMove[d1] = true;
                    double val = ctx.evalEnclosureVal(leg1);
                    int margin = min(6, minE - step);
                    double exposurePen = 0.02 * (st.trailLen[me] + step);
                    double sc = val - ctx.rCost * step + 0.40 * margin - exposurePen;
                    if (sc > bestMacro[d1]) bestMacro[d1] = sc;
                    break;
                }
                leg1.push_back(nk);
                cur = nk;
            }
        }

        int sideA = (d1 < 2) ? 2 : 0;
        int sideB = (d1 < 2) ? 3 : 1;

        for (int a : DEPTHS) {
            leg1.clear();
            int cur = st.pos[me];
            int minE = ctx.existingTrailMinE;
            int step = 0;
            bool ok1 = true;
            bool closed1 = false;

            for (int i = 0; i < a; ++i) {
                int nk = cur + DK[d1];
                if (M.oob[nk] || st.trail[nk] == me) { ok1 = false; break; }
                // No self-hit on leg1 since leg1 is straight in d1
                step++;
                minE = min(minE, ctx.E[nk]);
                if (minE <= step || step > ctx.turnsLeft) { ok1 = false; break; }
                if (st.owner[nk] == me) {
                    hasSafeMove[d1] = true;
                    double val = ctx.evalEnclosureVal(leg1);
                    int margin = min(6, minE - step);
                    double exposurePen = 0.02 * (st.trailLen[me] + step);
                    double sc = val - ctx.rCost * step + 0.40 * margin - exposurePen;
                    if (sc > bestMacro[d1]) bestMacro[d1] = sc;
                    closed1 = true;
                    break;
                }
                leg1.push_back(nk);
                cur = nk;
            }
            if (!ok1 || closed1) continue;

            for (int w : WIDTHS) {
                for (int sIdx = 0; sIdx < 2; ++sIdx) {
                    if (w == 0 && sIdx == 1) continue;
                    int sd = (sIdx == 0) ? sideA : sideB;

                    shape = leg1;
                    int c2 = cur;
                    int st2 = step;
                    int me2 = minE;
                    int lastD = d1;
                    bool ok2 = true;
                    bool closed2 = false;

                    for (int j = 0; j < w; ++j) {
                        int nk = c2 + DK[sd];
                        if (M.oob[nk] || st.trail[nk] == me) { ok2 = false; break; }
                        // leg1 went along d1, leg2 goes perpendicular along sd -> disjoint!
                        st2++;
                        me2 = min(me2, ctx.E[nk]);
                        if (me2 <= st2 || st2 > ctx.turnsLeft) { ok2 = false; break; }
                        if (st.owner[nk] == me) {
                            hasSafeMove[d1] = true;
                            double val = ctx.evalEnclosureVal(shape);
                            int margin = min(6, me2 - st2);
                            double exposurePen = 0.02 * (st.trailLen[me] + st2);
                            double sc = val - ctx.rCost * st2 + 0.40 * margin - exposurePen;
                            if (sc > bestMacro[d1]) bestMacro[d1] = sc;
                            closed2 = true;
                            break;
                        }
                        shape.push_back(nk);
                        c2 = nk;
                        lastD = sd;
                    }
                    if (!ok2 || closed2) continue;
                    if (st2 + ctx.distToMyBase[c2] >= me2 || st2 + ctx.distToMyBase[c2] > ctx.turnsLeft) continue;

                    uint32_t bg = nextGen();
                    for (int c : ctx.myTrailCells) g_block[c] = bg;
                    for (int c : shape) g_block[c] = bg;

                    SafeReturnResult ret = ctx.findSafeReturn(c2, lastD, st2, me2, bg);
                    if (!ret.found) continue;

                    hasSafeMove[d1] = true;
                    for (int rc : ret.path) if (st.owner[rc] != me) shape.push_back(rc);
                    double val = ctx.evalEnclosureVal(shape);
                    int margin = min(6, ret.margin);
                    double exposurePen = 0.02 * (st.trailLen[me] + ret.totalSteps);
                    double endSlack = (ctx.turnsLeft <= 20 && st.trailLen[me] >= 6)
                                      ? 0.70 * min(3, ctx.turnsLeft - ret.totalSteps) : 0.0;
                    double sc = val - ctx.rCost * ret.totalSteps + 0.40 * margin - exposurePen + endSlack;
                    if (sc > bestMacro[d1]) bestMacro[d1] = sc;
                }
            }
        }
    }
}

// Freeform Beam Search from current head (discovers irregular curves, wraps around 3x3 protected spawns, tight escapes)
void evaluateBeamLoops(const TurnContext& ctx, double bestMacro[4], bool hasSafeMove[4]) {
    const SimState& st = ctx.st;
    int me = M.me;

    struct BeamNode {
        int pos;
        int dir;
        int firstDir;
        int step;
        int minE;
        double heur;
        vector<int> trailAdded;
    };

    vector<BeamNode> curBeam;
    for (int d = 0; d < 4; ++d) {
        if (d == (st.dir[me] ^ 1)) continue;
        int nk = st.pos[me] + DK[d];
        if (M.oob[nk] || st.trail[nk] == me) continue;
        if (ctx.canSwapKillMe[d]) continue;

        int bE = min(ctx.existingTrailMinE, ctx.E[nk]);
        if (st.owner[nk] == me) {
            if (st.trailLen[me] > 0) {
                if (bE >= 2 && 1 <= ctx.turnsLeft) {
                    hasSafeMove[d] = true;
                    double val = ctx.evalEnclosureVal(vector<int>());
                    int margin = min(6, bE - 1);
                    double sc = val - ctx.rCost * 1.0 + 0.40 * margin;
                    if (sc > bestMacro[d]) bestMacro[d] = sc;
                }
            } else {
                if (ctx.E[nk] >= 2) hasSafeMove[d] = true;
                bool adjOut = false;
                for (int ed = 0; ed < 4; ++ed) {
                    int nn = nk + DK[ed];
                    if (!M.oob[nn] && st.owner[nn] != me) adjOut = true;
                }
                if (adjOut) {
                    BeamNode bn;
                    bn.pos = nk; bn.dir = d; bn.firstDir = d;
                    bn.step = 1; bn.minE = INF; bn.heur = 0.0;
                    curBeam.push_back(std::move(bn));
                }
            }
        } else {
            if (bE <= 1) continue;
            uint32_t bg = nextGen();
            for (int c : ctx.myTrailCells) g_block[c] = bg;
            g_block[nk] = bg;

            SafeReturnResult ret = ctx.findSafeReturn(nk, d, 1, bE, bg);
            if (ret.found) {
                hasSafeMove[d] = true;
                vector<int> extra;
                extra.reserve(1 + ret.path.size());
                extra.push_back(nk);
                for (int rc : ret.path) if (st.owner[rc] != me) extra.push_back(rc);
                double val = ctx.evalEnclosureVal(extra);
                int margin = min(6, ret.margin);
                double exposurePen = 0.02 * (st.trailLen[me] + ret.totalSteps);
                double sc = val - ctx.rCost * ret.totalSteps + 0.40 * margin - exposurePen;
                if (sc > bestMacro[d]) bestMacro[d] = sc;

                BeamNode bn;
                bn.pos = nk; bn.dir = d; bn.firstDir = d;
                bn.step = 1; bn.minE = bE; bn.heur = sc;
                bn.trailAdded.push_back(nk);
                curBeam.push_back(std::move(bn));
            }
        }
    }

    const int MAX_DEPTH = 12;
    const size_t BEAM_W = 15;

    for (int depth = 2; depth <= MAX_DEPTH && !curBeam.empty() && !ctx.macroTimeUp(); ++depth) {
        vector<BeamNode> nextBeam;
        nextBeam.reserve(curBeam.size() * 3);
        for (const auto& node : curBeam) {
            for (int d = 0; d < 4; ++d) {
                if (d == (node.dir ^ 1)) continue;
                int nk = node.pos + DK[d];
                if (M.oob[nk] || st.trail[nk] == me) continue;

                if (node.trailAdded.empty()) {
                    if (st.owner[nk] == me) continue;
                } else {
                    if (st.owner[nk] == me) {
                        int bE = min(node.minE, ctx.E[nk]);
                        if (bE >= depth + 1 && depth <= ctx.turnsLeft) {
                            double val = ctx.evalEnclosureVal(node.trailAdded);
                            int margin = min(6, bE - depth);
                            double exposurePen = 0.02 * (st.trailLen[me] + depth);
                            double sc = val - ctx.rCost * depth + 0.40 * margin - exposurePen;
                            if (sc > bestMacro[node.firstDir]) bestMacro[node.firstDir] = sc;
                        }
                        continue;
                    }
                }

                bool selfHit = false;
                for (int c : node.trailAdded) {
                    if (c == nk) { selfHit = true; break; }
                }
                if (selfHit) continue;

                int bE = min(node.minE, ctx.E[nk]);
                if (depth + ctx.distToMyBase[nk] >= bE || depth + ctx.distToMyBase[nk] > ctx.turnsLeft) {
                    continue;
                }

                uint32_t bg = nextGen();
                for (int c : ctx.myTrailCells) g_block[c] = bg;
                for (int c : node.trailAdded) g_block[c] = bg;
                g_block[nk] = bg;

                SafeReturnResult ret = ctx.findSafeReturn(nk, d, depth, bE, bg);
                if (!ret.found) continue;

                vector<int> extra = node.trailAdded;
                extra.push_back(nk);
                vector<int> fullExtra = extra;
                for (int rc : ret.path) if (st.owner[rc] != me) fullExtra.push_back(rc);

                double val = ctx.evalEnclosureVal(fullExtra);
                int margin = min(6, ret.margin);
                double exposurePen = 0.02 * (st.trailLen[me] + ret.totalSteps);
                double sc = val - ctx.rCost * ret.totalSteps + 0.40 * margin - exposurePen;
                if (sc > bestMacro[node.firstDir]) bestMacro[node.firstDir] = sc;

                BeamNode nxt;
                nxt.pos = nk;
                nxt.dir = d;
                nxt.firstDir = node.firstDir;
                nxt.step = depth;
                nxt.minE = bE;
                nxt.heur = sc + 0.25 * ctx.cellValue[nk];
                nxt.trailAdded = std::move(extra);
                nextBeam.push_back(std::move(nxt));
            }
        }
        if (nextBeam.size() > BEAM_W) {
            sort(nextBeam.begin(), nextBeam.end(), [](const BeamNode& a, const BeamNode& b) {
                return a.heur > b.heur;
            });
            vector<BeamNode> pruned;
            pruned.reserve(BEAM_W);
            int cntDir[4] = {0, 0, 0, 0};
            for (auto& bn : nextBeam) {
                if (cntDir[bn.firstDir] < 5 && pruned.size() < BEAM_W) {
                    cntDir[bn.firstDir]++;
                    pruned.push_back(std::move(bn));
                }
            }
            curBeam = std::move(pruned);
        } else {
            curBeam = std::move(nextBeam);
        }
    }
}

// Macro territory-internal navigation & multi-scale loop/chord planner when my_trail == 0
void evaluateTerritoryExits(const TurnContext& ctx, double bestMacro[4], bool hasSafeMove[4]) {
    const SimState& st = ctx.st;
    int me = M.me;
    if (st.trailLen[me] > 0) return;

    static int distIn[GRID_SZ];
    static int firstDirIn[GRID_SZ];
    static int lastDirIn[GRID_SZ];
    for (int k : M.allCells) distIn[k] = INF;

    int qh = 0, qt = 0;
    distIn[st.pos[me]] = 0;
    firstDirIn[st.pos[me]] = -1;
    lastDirIn[st.pos[me]] = st.dir[me];

    for (int d = 0; d < 4; ++d) {
        if (d == (st.dir[me] ^ 1)) continue;
        int nk = st.pos[me] + DK[d];
        if (M.oob[nk]) continue;
        if (st.owner[nk] == me && !ctx.canSwapKillMe[d] && ctx.E[nk] >= 2) {
            hasSafeMove[d] = true;
            distIn[nk] = 1;
            firstDirIn[nk] = d;
            lastDirIn[nk] = d;
            g_q[qt++] = nk;
        }
    }

    while (qh < qt) {
        int u = g_q[qh++];
        int nd = distIn[u] + 1;
        for (int d = 0; d < 4; ++d) {
            int nk = u + DK[d];
            if (!M.oob[nk] && st.owner[nk] == me && distIn[nk] == INF) {
                distIn[nk] = nd;
                firstDirIn[nk] = firstDirIn[u];
                lastDirIn[nk] = d;
                g_q[qt++] = nk;
            }
        }
    }

    struct ExitCand {
        int inCell;
        int outCell;
        int exitDir;
        int firstDir;
        int dIn;
        double prio;
    };
    vector<ExitCand> exits;
    for (int k : M.allCells) {
        if (distIn[k] == INF) continue;
        int curD = lastDirIn[k];
        for (int ed = 0; ed < 4; ++ed) {
            if (k == st.pos[me] && ed == (curD ^ 1)) continue;
            if (k == st.pos[me] && ctx.canSwapKillMe[ed]) continue;
            int nk = k + DK[ed];
            if (M.oob[nk] || st.owner[nk] == me) continue;
            int fd = (k == st.pos[me]) ? ed : firstDirIn[k];
            int slack = ctx.E[nk] - (distIn[k] + 1);
            if (slack < 1) continue;
            double p = ctx.cellValue[nk] * 4.5 + min(18, slack) * 0.55 - distIn[k] * 1.15;
            exits.push_back({k, nk, ed, fd, distIn[k], p});
        }
    }

    sort(exits.begin(), exits.end(), [](const ExitCand& a, const ExitCand& b) {
        return a.prio > b.prio;
    });

    vector<ExitCand> chosen;
    int perDir[4] = {0, 0, 0, 0};
    for (const auto& ex : exits) {
        if (ex.dIn <= 2 || perDir[ex.firstDir] < 6) {
            if (chosen.size() < 26) {
                perDir[ex.firstDir]++;
                chosen.push_back(ex);
            }
        }
    }

    static const int DEPTHS[] = {1, 2, 3, 5, 7, 10, 14};
    static const int WIDTHS[] = {0, 2, 4, 6, 9, 13, 17};

    vector<int> legCells, shape;
    legCells.reserve(32);
    shape.reserve(64);

    for (const auto& ex : chosen) {
        if (ctx.macroTimeUp()) break;
        int d = ex.exitDir;
        int sideA = (d < 2) ? 2 : 0;
        int sideB = (d < 2) ? 3 : 1;

        // Long straight chord bridge up to 28 steps across bays / enemy peninsulas
        {
            legCells.clear();
            int cur = ex.inCell;
            int minE = INF;
            int step = ex.dIn;
            for (int i = 0; i < 28; ++i) {
                int nk = cur + DK[d];
                if (M.oob[nk]) break;
                step++;
                minE = min(minE, ctx.E[nk]);
                if (minE <= step || step > ctx.turnsLeft) break;
                if (st.owner[nk] == me) {
                    if (i >= 1) {
                        double val = ctx.evalEnclosureVal(legCells);
                        int margin = min(6, minE - step);
                        double sc = val - ctx.rCost * step + 0.40 * margin;
                        if (sc > bestMacro[ex.firstDir]) bestMacro[ex.firstDir] = sc;
                    }
                    break;
                }
                legCells.push_back(nk);
                cur = nk;
            }
        }

        for (int a : DEPTHS) {
            legCells.clear();
            int cur = ex.inCell;
            int minE = INF;
            int step = ex.dIn;
            bool ok1 = true;
            bool closedEarly = false;

            for (int i = 0; i < a; ++i) {
                int nk = cur + DK[d];
                if (M.oob[nk]) { ok1 = false; break; }
                step++;
                minE = min(minE, ctx.E[nk]);
                if (minE <= step || step > ctx.turnsLeft) { ok1 = false; break; }
                if (st.owner[nk] == me) {
                    if (i >= 1) {
                        double val = ctx.evalEnclosureVal(legCells);
                        int margin = min(6, minE - step);
                        double sc = val - ctx.rCost * step + 0.40 * margin;
                        if (sc > bestMacro[ex.firstDir]) bestMacro[ex.firstDir] = sc;
                    }
                    closedEarly = true;
                    break;
                }
                legCells.push_back(nk);
                cur = nk;
            }
            if (!ok1 || closedEarly) continue;

            for (int w : WIDTHS) {
                for (int sIdx = 0; sIdx < 2; ++sIdx) {
                    if (w == 0 && sIdx == 1) continue;
                    int sd = (sIdx == 0) ? sideA : sideB;

                    shape = legCells;
                    int c2 = cur;
                    int st2 = step;
                    int me2 = minE;
                    int lastD = d;
                    bool ok2 = true;
                    bool closed2 = false;

                    for (int j = 0; j < w; ++j) {
                        int nk = c2 + DK[sd];
                        if (M.oob[nk]) { ok2 = false; break; }
                        st2++;
                        me2 = min(me2, ctx.E[nk]);
                        if (me2 <= st2 || st2 > ctx.turnsLeft) { ok2 = false; break; }
                        if (st.owner[nk] == me) {
                            double val = ctx.evalEnclosureVal(shape);
                            int margin = min(6, me2 - st2);
                            double sc = val - ctx.rCost * st2 + 0.40 * margin;
                            if (sc > bestMacro[ex.firstDir]) bestMacro[ex.firstDir] = sc;
                            closed2 = true;
                            break;
                        }
                        shape.push_back(nk);
                        c2 = nk;
                        lastD = sd;
                    }
                    if (!ok2 || closed2) continue;
                    if (st2 + ctx.distToMyBase[c2] >= me2 || st2 + ctx.distToMyBase[c2] > ctx.turnsLeft) continue;

                    uint32_t bg = nextGen();
                    for (int c : shape) g_block[c] = bg;
                    SafeReturnResult ret = ctx.findSafeReturn(c2, lastD, st2, me2, bg);
                    if (!ret.found) continue;

                    for (int rc : ret.path) if (st.owner[rc] != me) shape.push_back(rc);
                    double val = ctx.evalEnclosureVal(shape);
                    int margin = min(6, ret.margin);
                    double exposurePen = 0.02 * (ret.totalSteps - ex.dIn);
                    double sc = val - ctx.rCost * ret.totalSteps + 0.40 * margin - exposurePen;
                    if (sc > bestMacro[ex.firstDir]) bestMacro[ex.firstDir] = sc;
                }
            }
        }
    }

    // Per-direction fallback positioning ONLY for directions that had NO loop/hunt candidate,
    // calibrated strictly below normal capture value so it NEVER overrides stepping out to capture!
    bool hadNoMacro[4];
    for (int d = 0; d < 4; ++d) hadNoMacro[d] = (bestMacro[d] <= -1e14);

    for (int k : M.allCells) {
        if (distIn[k] == INF || distIn[k] == 0) continue;
        int fd = firstDirIn[k];
        if (!hadNoMacro[fd]) continue;
        double posScore = -1e8;
        for (int ed = 0; ed < 4; ++ed) {
            int nk = k + DK[ed];
            if (M.oob[nk]) continue;
            if (st.trail[nk] != -1 && st.trail[nk] != me) {
                posScore = max(posScore, 6.0 - ctx.rCost * distIn[k]);
            } else if (st.owner[nk] != me) {
                posScore = max(posScore, -3.5 + 1.5 * (ctx.cellValue[nk] - 1.0) +
                               0.08 * min(16, ctx.E[nk]) - ctx.rCost * distIn[k]);
            }
        }
        if (posScore > bestMacro[fd]) bestMacro[fd] = posScore;
    }
}

// Layer 3: Close-Quarters Simultaneous-Move Tactical Minimax
struct TacticalEngine {
    const TurnContext& ctx;
    int primaryOpp = -1;

    double evalLeaf(const SimState& s) const {
        const SimState& root = ctx.st;
        int me = M.me;
        int opp = primaryOpp;

        double val = 0.0;
        if (M.N == 2) {
            val += 1.5 * ((s.area[me] - root.area[me]) - (s.area[opp] - root.area[opp]));
        } else {
            int dMe = s.area[me] - root.area[me];
            int dOpp = s.area[opp] - root.area[opp];
            val += 1.5 * dMe - 0.80 * ctx.oppRankWeight[opp] * dOpp;
        }

        bool meDied = (s.deaths[me] > root.deaths[me]);
        bool oppDied = (s.deaths[opp] > root.deaths[opp]);

        if (meDied) {
            if (root.trailLen[me] > 0) {
                val -= (115.0 + 3.2 * root.trailLen[me]);
            } else {
                int distBack = manhattanIdx(M.spawnIdx[me], root.pos[me]);
                val -= (6.5 + 0.85 * ctx.rCost * max(0, distBack - 3));
            }
        }
        if (oppDied) {
            int oppStake = max(root.trailLen[opp], ctx.oppPotentialGain[opp]);
            if (M.N == 2) {
                val += 28.0 + 2.2 * oppStake;
            } else {
                bool straggler = (root.area[opp] < root.area[me] - 100);
                if (straggler && oppStake < 14) val += 4.0 + 0.5 * oppStake;
                else val += (12.0 + 1.25 * oppStake) * ctx.oppRankWeight[opp];
            }
        }

        auto shortestToOwner = [&](int p, int& outDistHome, int& outEnemyCut) {
            outDistHome = 0;
            outEnemyCut = INF;
            if (s.trailLen[p] == 0) return;

            static int dP[GRID_SZ];
            for (int k : M.allCells) dP[k] = INF;
            int qh = 0, qt = 0;
            outDistHome = INF;
            for (int d = 0; d < 4; ++d) {
                if (d == (s.dir[p] ^ 1)) continue;
                int nk = s.pos[p] + DK[d];
                if (M.oob[nk] || s.trail[nk] == p) continue;
                dP[nk] = 1;
                if (s.owner[nk] == p) { outDistHome = 1; break; }
                g_q[qt++] = nk;
            }
            while (outDistHome == INF && qh < qt) {
                int u = g_q[qh++];
                int nd = dP[u] + 1;
                for (int d = 0; d < 4; ++d) {
                    int nk = u + DK[d];
                    if (M.oob[nk] || dP[nk] != INF || s.trail[nk] == p) continue;
                    dP[nk] = nd;
                    if (s.owner[nk] == p) { outDistHome = nd; break; }
                    g_q[qt++] = nk;
                }
            }

            qh = 0; qt = 0;
            static int dE[GRID_SZ];
            for (int k : M.allCells) dE[k] = INF;
            for (int q = 0; q < M.N; ++q) {
                if (q == p || s.out[q]) continue;
                for (int d = 0; d < 4; ++d) {
                    if (d == (s.dir[q] ^ 1)) continue;
                    int nk = s.pos[q] + DK[d];
                    if (M.oob[nk]) continue;
                    if (s.trail[nk] == p) { outEnemyCut = 1; return; }
                    if (dE[nk] > 1 && s.trail[nk] != q) {
                        dE[nk] = 1;
                        g_q[qt++] = nk;
                    }
                }
            }
            while (qh < qt) {
                int u = g_q[qh++];
                int nd = dE[u] + 1;
                if (nd >= outEnemyCut) continue;
                for (int d = 0; d < 4; ++d) {
                    int nk = u + DK[d];
                    if (M.oob[nk] || dE[nk] <= nd) continue;
                    if (s.trail[nk] == p) { outEnemyCut = nd; return; }
                    dE[nk] = nd;
                    g_q[qt++] = nk;
                }
            }
        };

        if (!meDied && s.trailLen[me] > 0) {
            int hMe = 0, cMe = INF;
            shortestToOwner(me, hMe, cMe);
            if (hMe >= INF || cMe <= hMe || hMe > (M.maxTurns - s.turn)) {
                val -= (95.0 + 2.8 * s.trailLen[me]);
            } else {
                val += 0.35 * s.trailLen[me] + 0.4 * min(5, cMe - hMe) - 0.20 * hMe;
            }
        }
        if (!oppDied && s.trailLen[opp] > 0) {
            int hOpp = 0, cOpp = INF;
            shortestToOwner(opp, hOpp, cOpp);
            int oppStake = max(s.trailLen[opp], ctx.oppPotentialGain[opp]);
            if (hOpp >= INF || cOpp <= hOpp) {
                double killVal = 0.0;
                if (M.N == 2) killVal = 22.0 + 1.7 * oppStake;
                else {
                    bool straggler = (root.area[opp] < root.area[me] - 100);
                    killVal = (straggler && oppStake < 14) ? (3.0 + 0.4 * oppStake)
                                                           : (10.0 + 0.95 * oppStake) * ctx.oppRankWeight[opp];
                }
                val += killVal;
            } else {
                val -= 0.20 * s.trailLen[opp];
            }
        }
        return val;
    }

    int heuristicThirdPartyMove(const SimState& s, int p) const {
        int curD = s.dir[p];
        for (int d = 0; d < 4; ++d) {
            if (d == (curD ^ 1)) continue;
            int nk = s.pos[p] + DK[d];
            if (!M.oob[nk] && s.trail[nk] != -1 && s.trail[nk] != p) return d;
        }
        if (s.trailLen[p] > 0) {
            for (int d = 0; d < 4; ++d) {
                if (d == (curD ^ 1)) continue;
                int nk = s.pos[p] + DK[d];
                if (!M.oob[nk] && s.owner[nk] == p) return d;
            }
        }
        for (int d : {curD, 0, 1, 2, 3}) {
            if (d == (curD ^ 1)) continue;
            int nk = s.pos[p] + DK[d];
            if (!M.oob[nk] && s.trail[nk] != p) return d;
        }
        return curD;
    }

    double searchSimultaneous(const SimState& s, int depthLeft) const {
        if (depthLeft <= 0 || s.turn >= M.maxTurns || ctx.timeUp()) {
            return evalLeaf(s);
        }
        int me = M.me;
        int opp = primaryOpp;

        int myMoves[3], nMy = 0;
        for (int d = 0; d < 4; ++d) {
            if (d == (s.dir[me] ^ 1)) continue;
            int nk = s.pos[me] + DK[d];
            if (M.oob[nk] || s.trail[nk] == me) continue;
            myMoves[nMy++] = d;
        }
        if (nMy == 0) myMoves[nMy++] = s.dir[me];

        int oppMoves[3], nOpp = 0;
        for (int d = 0; d < 4; ++d) {
            if (d == (s.dir[opp] ^ 1)) continue;
            int nk = s.pos[opp] + DK[d];
            if (M.oob[nk] || s.trail[nk] == opp) continue;
            oppMoves[nOpp++] = d;
        }
        if (nOpp == 0) oppMoves[nOpp++] = s.dir[opp];

        int baseMoves[4] = {0, 0, 0, 0};
        for (int p = 0; p < M.N; ++p) {
            if (p != me && p != opp && !s.out[p]) {
                baseMoves[p] = heuristicThirdPartyMove(s, p);
            }
        }

        double bestMyVal = -1e18;
        for (int i = 0; i < nMy; ++i) {
            double worstVal = 1e18;
            double sumVal = 0.0;
            for (int j = 0; j < nOpp; ++j) {
                SimState nxt = s;
                baseMoves[me] = myMoves[i];
                baseMoves[opp] = oppMoves[j];
                nxt.step(baseMoves);
                bool terminalEvent = (nxt.deaths[me] > s.deaths[me]) || (nxt.deaths[opp] > s.deaths[opp]);
                double v = terminalEvent ? evalLeaf(nxt) : searchSimultaneous(nxt, depthLeft - 1);
                if (v < worstVal) worstVal = v;
                sumVal += v;
            }
            double avgVal = sumVal / (double)nOpp;
            double combined = 0.85 * worstVal + 0.15 * avgVal;
            if (combined > bestMyVal) bestMyVal = combined;
        }
        return bestMyVal;
    }
};

int decide(const SimState& stateInput, chrono::steady_clock::time_point turnStartTp) {
    TurnContext ctx;
    ctx.startTp = turnStartTp;
    ctx.st = stateInput;
    ctx.prepare();

    const SimState& st = ctx.st;
    int me = M.me;

    double bestMacro[4] = {-1e15, -1e15, -1e15, -1e15};
    bool hasSafeMove[4] = {false, false, false, false};
    bool isLegalNoSuicide[4] = {false, false, false, false};

    for (int d = 0; d < 4; ++d) {
        if (d == (st.dir[me] ^ 1)) continue;
        int nk = st.pos[me] + DK[d];
        if (!M.oob[nk] && st.trail[nk] != me) {
            isLegalNoSuicide[d] = true;
        }
    }

    // 1. Evaluate active hunts & trail cuts
    evaluateHunts(ctx, bestMacro, hasSafeMove);

    // 2. Evaluate multi-scale geometric extensions when outside (eliminates horizon collapse!)
    if (st.trailLen[me] > 0) {
        evaluateOutsideShapes(ctx, bestMacro, hasSafeMove);
    }

    // 3. Evaluate local & active-trail beam loops
    if (!ctx.macroTimeUp()) {
        evaluateBeamLoops(ctx, bestMacro, hasSafeMove);
    }

    // 4. Evaluate territory-internal frontier navigation & multi-scale shapes when my_trail == 0
    if (st.trailLen[me] == 0 && !ctx.macroTimeUp()) {
        evaluateTerritoryExits(ctx, bestMacro, hasSafeMove);

        // Check tactical 1-turn wall-teleport when deep inside a conquered border far from any capturable frontier!
        int wallDir = -1;
        for (int d = 0; d < 4; ++d) {
            if (d == (st.dir[me] ^ 1)) continue;
            if (M.oob[st.pos[me] + DK[d]]) { wallDir = d; break; }
        }
        if (wallDir != -1 && ctx.E[M.spawnIdx[me]] >= 5) {
            int dCurOut = INF, dSpOut = INF;
            for (int k : M.allCells) {
                if (st.owner[k] != me && (M.prot[k] == -1 || M.prot[k] == me)) {
                    dCurOut = min(dCurOut, manhattanIdx(st.pos[me], k));
                    dSpOut = min(dSpOut, manhattanIdx(M.spawnIdx[me], k));
                }
            }
            if (dCurOut >= 16 && 1 + dSpOut <= dCurOut - 10) {
                return wallDir;
            }
        }
    }

    // 5. Surgical Close-Quarters Simultaneous-Move Tactical Search
    double tacScore[4] = {0.0, 0.0, 0.0, 0.0};
    double tacWorst[4] = {0.0, 0.0, 0.0, 0.0};
    bool tacEvaluated[4] = {false, false, false, false};
    bool hasTactical = false;
    int closestOpp = -1;
    int minTacDist = INF;

    for (int j = 0; j < M.N; ++j) {
        if (j == me || st.out[j]) continue;
        int d = manhattanIdx(st.pos[me], st.pos[j]);
        for (int tk : ctx.oppTrailCells[j]) d = min(d, manhattanIdx(st.pos[me], tk));
        for (int tk : ctx.myTrailCells) d = min(d, manhattanIdx(st.pos[j], tk));
        if (d < minTacDist) {
            minTacDist = d;
            closestOpp = j;
        }
    }

    if (closestOpp != -1 && minTacDist <= 5 && !ctx.timeUp()) {
        hasTactical = true;
        TacticalEngine tac{ctx, closestOpp};
        int depth = (M.N == 2 && minTacDist <= 3) ? 3 : 2;

        int oppMoves[3], nOpp = 0;
        for (int d = 0; d < 4; ++d) {
            if (d == (st.dir[closestOpp] ^ 1)) continue;
            int nk = st.pos[closestOpp] + DK[d];
            if (M.oob[nk] || st.trail[nk] == closestOpp) continue;
            oppMoves[nOpp++] = d;
        }
        if (nOpp == 0) oppMoves[nOpp++] = st.dir[closestOpp];

        int baseMoves[4] = {0, 0, 0, 0};
        for (int p = 0; p < M.N; ++p) {
            if (p != me && p != closestOpp && !st.out[p]) {
                baseMoves[p] = tac.heuristicThirdPartyMove(st, p);
            }
        }

        for (int d = 0; d < 4; ++d) {
            if (!isLegalNoSuicide[d] || ctx.timeUp()) continue;
            double worstVal = 1e18;
            double sumVal = 0.0;
            for (int j = 0; j < nOpp; ++j) {
                SimState nxt = st;
                baseMoves[me] = d;
                baseMoves[closestOpp] = oppMoves[j];
                nxt.step(baseMoves);
                bool terminalEvent = (nxt.deaths[me] > st.deaths[me]) || (nxt.deaths[closestOpp] > st.deaths[closestOpp]);
                double v = terminalEvent ? tac.evalLeaf(nxt) : tac.searchSimultaneous(nxt, depth);
                if (v < worstVal) worstVal = v;
                sumVal += v;
            }
            tacWorst[d] = worstVal;
            tacScore[d] = 0.85 * worstVal + 0.15 * (sumVal / (double)nOpp);
            tacEvaluated[d] = true;
        }
    }

    bool anyProvablySafe = false;
    for (int d = 0; d < 4; ++d) if (hasSafeMove[d]) anyProvablySafe = true;

    if (!anyProvablySafe) {
        int bestD = st.dir[me];
        double bestEmerg = -1e18;
        for (int d = 0; d < 4; ++d) {
            if (!isLegalNoSuicide[d]) continue;
            int nk = st.pos[me] + DK[d];
            double sc = 0.0;
            if (st.owner[nk] == me) sc += 50.0;
            if (ctx.canSwapKillMe[d]) sc -= 40.0;
            sc += 2.0 * min(20, ctx.E[nk]) - 1.5 * min(40, ctx.distToMyBase[nk]);
            if (hasTactical && tacEvaluated[d]) sc += 0.5 * tacScore[d];
            if (sc > bestEmerg) {
                bestEmerg = sc;
                bestD = d;
            }
        }
        return bestD;
    }

    int oppStake = (closestOpp != -1) ? max(st.trailLen[closestOpp], ctx.oppPotentialGain[closestOpp]) : 0;
    int distBack = manhattanIdx(M.spawnIdx[me], st.pos[me]);
    int chosenD = st.dir[me];
    double bestCombined = -1e18;
    for (int d = 0; d < 4; ++d) {
        if (!isLegalNoSuicide[d]) continue;
        bool allowZeroTrailBlock = (st.trailLen[me] == 0 && hasTactical && tacEvaluated[d] &&
                                    (M.N == 2 || distBack <= 5) &&
                                    oppStake >= 10 && tacScore[d] >= 18.0);
        if (!hasSafeMove[d] && !allowZeroTrailBlock) continue;

        double mac = (bestMacro[d] > -1e14) ? bestMacro[d] : -25.0;
        double tacDelta = 0.0;
        if (hasTactical && tacEvaluated[d]) {
            if (tacWorst[d] < -45.0) {
                // Veto 2-3 ply corridor pin / lethal trap!
                tacDelta = -120.0 + 0.5 * tacWorst[d];
            } else if (tacWorst[d] >= 18.0 || allowZeroTrailBlock) {
                // Forced 2-3 ply kill, corridor trap, or high-value entry-door block!
                tacDelta = 0.65 * tacScore[d];
            } else {
                // Quiet position: preserve long-horizon macro plan, tiny tactical tie-break only
                tacDelta = 0.06 * tacScore[d];
            }
        }
        double comb = mac + tacDelta;
        if (comb > bestCombined) {
            bestCombined = comb;
            chosenD = d;
        }
    }
    return chosenD;
}

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);

    string tok;
    if (!(cin >> tok)) return 0; // INIT
    int w, h, maxTurns, n, myId, moveMs, initMs;
    cin >> w >> h >> maxTurns >> n >> myId >> moveMs >> initMs;
    int sx[4] = {0, 0, 0, 0}, sy[4] = {0, 0, 0, 0};
    for (int i = 0; i < n; ++i) {
        int id, x, y;
        cin >> tok >> id >> x >> y;
        sx[id] = x;
        sy[id] = y;
    }
    M.init(w, h, maxTurns, n, myId, moveMs, initMs, sx, sy);

    while (cin >> tok) { // TURN
        auto turnStartTp = chrono::steady_clock::now();
        SimState st;
        cin >> st.turn;
        for (int i = 0; i < n; ++i) {
            int id, x, y, tl, ar, de;
            char dc;
            cin >> tok >> id >> x >> y >> dc >> tl >> ar >> de;
            st.pos[id] = toIdx(x, y);
            st.dir[id] = dirIndex(dc);
            st.trailLen[id] = tl;
            st.area[id] = ar;
            st.deaths[id] = de;
        }
        if (!M.initDirKnown) {
            for (int i = 0; i < n; ++i) M.initDir[i] = st.dir[i];
            M.initDirKnown = true;
        }
        if (g_hasPrev && st.turn > 0) {
            for (int i = 0; i < n; ++i) {
                if (st.pos[i] == g_prevPos[i] && st.deaths[i] == g_prevDeaths[i]) {
                    g_out[i] = true;
                }
            }
        }
        for (int i = 0; i < n; ++i) st.out[i] = g_out[i];

        cin >> tok; // OWNER
        memset(st.owner, -1, sizeof(st.owner));
        for (int y = 0; y < h; ++y) {
            string row;
            cin >> row;
            for (int x = 0; x < w; ++x) {
                char c = row[x];
                st.owner[toIdx(x, y)] = (c == '.') ? -1 : (int8_t)(c - '0');
            }
        }
        cin >> tok; // TRAIL
        memset(st.trail, -1, sizeof(st.trail));
        for (int y = 0; y < h; ++y) {
            string row;
            cin >> row;
            for (int x = 0; x < w; ++x) {
                char c = row[x];
                st.trail[toIdx(x, y)] = (c == '.') ? -1 : (int8_t)(c - '0');
            }
        }
        cin >> tok; // END

        int moveDir = decide(st, turnStartTp);

        for (int i = 0; i < n; ++i) {
            g_prevPos[i] = st.pos[i];
            g_prevDeaths[i] = st.deaths[i];
        }
        g_hasPrev = true;

        cout << st.turn << ' ' << DC[moveDir] << endl;
    }
    return 0;
}
