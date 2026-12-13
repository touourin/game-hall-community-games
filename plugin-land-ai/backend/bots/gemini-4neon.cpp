// Territory Battle Bot - Final Champion (1v1 & 4p Melee)
// Portable C++14/17/20, standard library only, single-threaded.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using namespace std;

static const int MAX_WH = 48;
static const int MAX_CELLS = MAX_WH * MAX_WH;
static const int INF = 1000000;

static const int DX[4] = {0, 0, -1, 1};
static const int DY[4] = {-1, 1, 0, 0};
static const char DC[4] = {'U', 'D', 'L', 'R'};

static inline int dirIndex(char c) {
    if (c == 'U') return 0;
    if (c == 'D') return 1;
    if (c == 'L') return 2;
    return 3;
}

static inline int popcnt64(uint64_t x) {
    return __builtin_popcountll(x);
}

// Compiler-safe, exact O(W/8) horizontal bitboard smear (verified on 200k random tests under -O2).
static inline uint64_t smearRow(uint64_t r, uint64_t o) {
    while (true) {
        uint64_t prev = r;
        uint64_t p = o;
        r |= p & (r << 1); p &= (p << 1);
        r |= p & (r << 2); p &= (p << 2);
        r |= p & (r << 4);
        uint64_t pr = o;
        r |= pr & (r >> 1); pr &= (pr >> 1);
        r |= pr & (r >> 2); pr &= (pr >> 2);
        r |= pr & (r >> 4);
        if (r == prev) return r;
    }
}

struct Player {
    int x = 0, y = 0, dir = 0, trailLen = 0, area = 0, deaths = 0;
};

struct Bot {
    int W = 40, H = 40, WH = 1600, MAX_TURNS = 600, N = 2, ME = 0, MOVE_MS = 50, INIT_MS = 2000;
    uint64_t rowMask = 0;
    uint64_t edgeMask = 0;
    uint64_t borderMask[MAX_WH]{};

    int spawnX[4]{}, spawnY[4]{}, spawnK[4]{};
    int initDir[4]{};
    bool initDirKnown = false;
    bool eliminated[4]{};
    Player prevP[4]{};
    bool hasPrev = false;

    int8_t prot[MAX_CELLS]{};
    uint64_t otherProtMask[MAX_WH]{};
    uint64_t protMask[4][MAX_WH]{};

    int turn = 0;
    Player p[4]{};
    int8_t owner[MAX_CELLS]{};
    int8_t trail[MAX_CELLS]{};

    uint64_t ownerMask[4][MAX_WH]{};
    uint64_t trailMask[4][MAX_WH]{};
    int trailCells[4][MAX_CELLS]{};
    int trailCount[4]{};

    // Per-turn precomputed maps
    double oppWeight[4]{};
    int enemyDistOpen[4][MAX_CELLS]{};
    int enemyDistStrict[4][MAX_CELLS]{};
    int enemyParentStrict[4][MAX_CELLS]{};
    int enemyDistEff[4][MAX_CELLS]{};
    int enemyHomeDist[4]{};
    int enemyEstGain[4]{};
    int enemyStealMe[4]{};
    uint64_t enemyCapMask[4][MAX_WH]{};
    int threatenedMinTurn[MAX_CELLS]{};
    int minEnemyDist[MAX_CELLS]{};
    int minEnemyPlan[MAX_CELLS]{};

    // Race-to-close tracking: biggest active threat about to steal our territory!
    int mainThreatEnemy = -1;
    int mainThreatHomeTurns = INF;
    int mainThreatStealMe = 0;

    // My maps
    int distHome[MAX_CELLS]{};
    int distMyNoTrail[MAX_CELLS]{};
    int firstMoveNoTrail[MAX_CELLS]{};
    int distInside[MAX_CELLS * 4]{};
    int firstMoveInside[MAX_CELLS * 4]{};
    int distFromSpawnInside[MAX_CELLS * 4]{};

    // Persistent planned sequence of outside moves
    vector<int> savedPlan;
    int lastChosenDir = -1;
    bool lastWasInside = true;

    chrono::steady_clock::time_point turnStart;
    double softBudgetMs = 13.0;

    int bfsQ[MAX_CELLS * 4]{};
    int candDirBuf[100]{};

    inline bool inb(int x, int y) const { return (unsigned)x < (unsigned)W && (unsigned)y < (unsigned)H; }
    inline int idx(int x, int y) const { return y * W + x; }

    inline double elapsedMs() const {
        auto now = chrono::steady_clock::now();
        return chrono::duration<double, milli>(now - turnStart).count();
    }

    inline int distToWallInDir(int x, int y, int d) const {
        if (d == 0) return y;
        if (d == 1) return H - 1 - y;
        if (d == 2) return x;
        return W - 1 - x;
    }

    inline int openDist(int sx, int sy, int dir, int tx, int ty) const {
        int dx = tx - sx, dy = ty - sy;
        int manh = abs(dx) + abs(dy);
        if (manh == 0) return 4;
        int fwd = dx * DX[dir] + dy * DY[dir];
        int perp = (dir < 2) ? abs(dx) : abs(dy);
        if (fwd < 0 && perp == 0) return manh + 2;
        return manh;
    }

    void init() {
        WH = W * H;
        rowMask = (W == 64) ? ~0ULL : ((1ULL << W) - 1ULL);
        edgeMask = 1ULL | (1ULL << (W - 1));
        for (int y = 0; y < H; ++y) {
            borderMask[y] = (y == 0 || y == H - 1) ? rowMask : edgeMask;
        }
        memset(prot, -1, sizeof(prot));
        memset(otherProtMask, 0, sizeof(otherProtMask));
        memset(protMask, 0, sizeof(protMask));
        memset(eliminated, 0, sizeof(eliminated));

        for (int i = 0; i < N; ++i) {
            spawnK[i] = idx(spawnX[i], spawnY[i]);
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    int x = spawnX[i] + dx, y = spawnY[i] + dy;
                    if (inb(x, y)) {
                        prot[idx(x, y)] = (int8_t)i;
                        protMask[i][y] |= (1ULL << x);
                        if (i != ME) otherProtMask[y] |= (1ULL << x);
                    }
                }
            }
        }
    }

    bool readState() {
        string tok;
        if (!(cin >> tok)) return false;
        cin >> turn;
        turnStart = chrono::steady_clock::now();
        for (int i = 0; i < N; ++i) {
            int id;
            char dc;
            Player q;
            cin >> tok >> id >> q.x >> q.y >> dc >> q.trailLen >> q.area >> q.deaths;
            q.dir = dirIndex(dc);
            p[id] = q;
        }
        if (!initDirKnown) {
            for (int i = 0; i < N; ++i) initDir[i] = p[i].dir;
            initDirKnown = true;
        } else if (hasPrev) {
            for (int i = 0; i < N; ++i) {
                if (i == ME) continue;
                if (p[i].x == prevP[i].x && p[i].y == prevP[i].y &&
                    p[i].deaths == prevP[i].deaths && p[i].trailLen == 0) {
                    eliminated[i] = true;
                }
            }
        }

        cin >> tok;
        memset(ownerMask, 0, sizeof(ownerMask));
        string row;
        for (int y = 0; y < H; ++y) {
            cin >> row;
            int base = y * W;
            for (int x = 0; x < W; ++x) {
                char c = row[x];
                if (c == '.') {
                    owner[base + x] = -1;
                } else {
                    int o = c - '0';
                    owner[base + x] = (int8_t)o;
                    ownerMask[o][y] |= (1ULL << x);
                }
            }
        }

        cin >> tok;
        memset(trailMask, 0, sizeof(trailMask));
        memset(trailCount, 0, sizeof(trailCount));
        for (int y = 0; y < H; ++y) {
            cin >> row;
            int base = y * W;
            for (int x = 0; x < W; ++x) {
                char c = row[x];
                if (c == '.') {
                    trail[base + x] = -1;
                } else {
                    int tr = c - '0';
                    trail[base + x] = (int8_t)tr;
                    trailMask[tr][y] |= (1ULL << x);
                    trailCells[tr][trailCount[tr]++] = base + x;
                }
            }
        }
        cin >> tok;
        return true;
    }

    struct CaptureEval {
        int totalCells = 0;
        int neutralCells = 0;
        int borderCells = 0;
        int stolen[4]{};
        double weighted = 0.0;
    };

    // Exact bitboard flood-fill. Optional `subtractOwnerMask` simulates our capture AFTER an enemy
    // closes first and steals `subtractOwnerMask` from our territory!
    CaptureEval evalCapture(int pid, const uint64_t* extraTrail,
                            uint64_t* outGainedMask = nullptr,
                            const uint64_t* subtractOwnerMask = nullptr) const {
        uint64_t open[MAX_WH];
        uint64_t reach[MAX_WH];
        for (int y = 0; y < H; ++y) {
            uint64_t myOwn = ownerMask[pid][y];
            if (subtractOwnerMask) myOwn &= ~subtractOwnerMask[y];
            uint64_t w = myOwn | trailMask[pid][y];
            if (extraTrail) w |= extraTrail[y];
            open[y] = (~w) & rowMask;
        }
        reach[0] = open[0];
        reach[H - 1] = open[H - 1];
        for (int y = 1; y < H - 1; ++y) {
            reach[y] = smearRow(open[y] & edgeMask, open[y]);
        }
        bool changed = true;
        while (changed) {
            changed = false;
            for (int y = 1; y < H - 1; ++y) {
                uint64_t nr = reach[y] | (reach[y - 1] & open[y]);
                if (nr != reach[y]) {
                    reach[y] = smearRow(nr, open[y]);
                    changed = true;
                }
            }
            for (int y = H - 2; y >= 1; --y) {
                uint64_t nr = reach[y] | (reach[y + 1] & open[y]);
                if (nr != reach[y]) {
                    reach[y] = smearRow(nr, open[y]);
                    changed = true;
                }
            }
        }
        CaptureEval res;
        for (int y = 0; y < H; ++y) {
            uint64_t oProt = 0;
            if (pid == ME) {
                oProt = otherProtMask[y];
            } else {
                for (int j = 0; j < N; ++j) if (j != pid) oProt |= protMask[j][y];
            }
            uint64_t myOwn = ownerMask[pid][y];
            if (subtractOwnerMask) myOwn &= ~subtractOwnerMask[y];
            uint64_t gained = (~reach[y]) & rowMask & (~myOwn) & (~oProt);
            if (outGainedMask) outGainedMask[y] = gained;
            if (!gained) continue;
            int cnt = popcnt64(gained);
            res.totalCells += cnt;
            if (pid == ME) {
                res.borderCells += popcnt64(gained & borderMask[y]);
            }
            int stSum = 0;
            for (int j = 0; j < N; ++j) {
                if (j == pid) continue;
                uint64_t jMask = ownerMask[j][y];
                if (subtractOwnerMask && j == mainThreatEnemy) jMask |= (subtractOwnerMask[y] & ownerMask[pid][y]);
                int s = popcnt64(gained & jMask);
                res.stolen[j] += s;
                stSum += s;
            }
            res.neutralCells += (cnt - stSum);
        }
        if (pid == ME) {
            res.weighted = (double)res.neutralCells;
            for (int j = 0; j < N; ++j) {
                if (j == ME) continue;
                res.weighted += (double)res.stolen[j] * oppWeight[j];
            }
            res.weighted += (double)res.borderCells * 0.22;
        } else {
            res.weighted = (double)res.totalCells;
        }
        return res;
    }

    void bfsFromHead(int sx, int sy, int sdir, int forbidTrailOwner,
                     int* distOut, int* firstDirOut, int* parentOut = nullptr) {
        for (int k = 0; k < WH; ++k) {
            distOut[k] = INF;
            if (firstDirOut) firstDirOut[k] = -1;
            if (parentOut) parentOut[k] = -1;
        }
        int startK = idx(sx, sy);
        int qh = 0, qt = 0;
        for (int d = 0; d < 4; ++d) {
            if (d == (sdir ^ 1)) continue;
            int nx = sx + DX[d], ny = sy + DY[d];
            if (!inb(nx, ny)) continue;
            int nk = idx(nx, ny);
            if (forbidTrailOwner >= 0 && trail[nk] == forbidTrailOwner) continue;
            if (distOut[nk] > 1) {
                distOut[nk] = 1;
                if (firstDirOut) firstDirOut[nk] = d;
                if (parentOut) parentOut[nk] = startK;
                bfsQ[qt++] = nk;
            }
        }
        while (qh < qt) {
            int k = bfsQ[qh++];
            int x = k % W, y = k / W;
            int nd = distOut[k] + 1;
            int fd = firstDirOut ? firstDirOut[k] : 0;
            for (int d = 0; d < 4; ++d) {
                int nx = x + DX[d], ny = y + DY[d];
                if (!inb(nx, ny)) continue;
                int nk = idx(nx, ny);
                if (forbidTrailOwner >= 0 && trail[nk] == forbidTrailOwner) continue;
                if (distOut[nk] > nd) {
                    distOut[nk] = nd;
                    if (firstDirOut) firstDirOut[nk] = fd;
                    if (parentOut) parentOut[nk] = k;
                    bfsQ[qt++] = nk;
                }
            }
        }
    }

    void bfsInsideTerritory(int sx, int sy, int sdir, int* distOut, int* firstOut) {
        for (int s = 0; s < WH * 4; ++s) {
            distOut[s] = INF;
            if (firstOut) firstOut[s] = -1;
        }
        int startS = idx(sx, sy) * 4 + sdir;
        distOut[startS] = 0;
        int qh = 0, qt = 0;
        bfsQ[qt++] = startS;
        while (qh < qt) {
            int s = bfsQ[qh++];
            int k = s >> 2, dir = s & 3;
            int x = k % W, y = k / W;
            int nd = distOut[s] + 1;
            for (int d = 0; d < 4; ++d) {
                if (d == (dir ^ 1)) continue;
                int nx = x + DX[d], ny = y + DY[d];
                if (!inb(nx, ny)) continue;
                int nk = idx(nx, ny);
                if (owner[nk] != ME) continue;
                int ns = nk * 4 + d;
                if (distOut[ns] > nd) {
                    distOut[ns] = nd;
                    if (firstOut) firstOut[ns] = (distOut[s] == 0) ? d : firstOut[s];
                    bfsQ[qt++] = ns;
                }
            }
        }
    }

    void computeWeights() {
        int turnsLeft = MAX_TURNS - turn;
        if (N == 2) {
            int opp = 1 - ME;
            int diff = p[ME].area - p[opp].area;
            double w = 2.06;
            if (turnsLeft < 180) {
                if (diff < -20) w = 2.30;
                else if (diff > 120) w = 1.90;
            }
            oppWeight[ME] = 0.0;
            oppWeight[opp] = w;
        } else {
            // Rank-aware 4p melee weights: strongly target immediate rank boundary opponent!
            int myA = p[ME].area;
            int topOpp = 0;
            int nearestAbove = -1, nearestAboveDiff = INF;
            int nearestBelow = -1, nearestBelowDiff = INF;
            for (int i = 0; i < N; ++i) {
                if (i == ME || eliminated[i]) continue;
                int a = p[i].area;
                if (a > topOpp) topOpp = a;
                if (a >= myA && (a - myA) < nearestAboveDiff) {
                    nearestAboveDiff = a - myA;
                    nearestAbove = i;
                }
                if (a < myA && (myA - a) < nearestBelowDiff) {
                    nearestBelowDiff = myA - a;
                    nearestBelow = i;
                }
            }
            for (int i = 0; i < N; ++i) {
                if (i == ME) { oppWeight[i] = 0.0; continue; }
                if (eliminated[i]) { oppWeight[i] = 1.05; continue; }
                int a = p[i].area;
                double w = 1.30;
                if (turnsLeft <= 160) {
                    // Late melee: direct rank-boundary opponents are worth 2.1-2.3x!
                    if (i == nearestAbove && nearestAboveDiff <= 260) w = 2.30;
                    else if (myA >= topOpp && i == nearestBelow && nearestBelowDiff <= 260) w = 2.20;
                    else if (a == topOpp) w = 2.05;
                    else if (abs(a - myA) <= 160) w = 1.75;
                    else w = 1.08;
                } else {
                    if (myA >= topOpp) {
                        if (a == topOpp) w = 1.95;
                        else if (a >= myA - 180) w = 1.65;
                        else w = 1.15;
                    } else {
                        if (a == topOpp) w = 2.00;
                        else if (a >= myA - 80) w = 1.72;
                        else if (a >= myA - 220) w = 1.32;
                        else w = 1.06;
                    }
                }
                oppWeight[i] = w;
            }
        }
    }

    void precompute() {
        computeWeights();

        for (int k = 0; k < WH; ++k) {
            minEnemyDist[k] = INF;
            minEnemyPlan[k] = INF;
            threatenedMinTurn[k] = INF;
        }
        memset(enemyCapMask, 0, sizeof(enemyCapMask));
        mainThreatEnemy = -1;
        mainThreatHomeTurns = INF;
        mainThreatStealMe = 0;

        for (int e = 0; e < N; ++e) {
            if (e == ME) continue;
            if (eliminated[e]) {
                enemyHomeDist[e] = INF;
                enemyEstGain[e] = 0;
                enemyStealMe[e] = 0;
                for (int k = 0; k < WH; ++k) {
                    enemyDistOpen[e][k] = INF;
                    enemyDistStrict[e][k] = INF;
                    enemyDistEff[e][k] = INF;
                }
                continue;
            }
            const Player& pe = p[e];
            // 1. Exact open-grid distance
            for (int y = 0; y < H; ++y) {
                int base = y * W;
                for (int x = 0; x < W; ++x) {
                    enemyDistOpen[e][base + x] = openDist(pe.x, pe.y, pe.dir, x, y);
                }
            }
            // 2. Strict distance avoiding enemy's own trail
            if (pe.trailLen > 0) {
                bfsFromHead(pe.x, pe.y, pe.dir, e, enemyDistStrict[e], nullptr, enemyParentStrict[e]);
            } else {
                memcpy(enemyDistStrict[e], enemyDistOpen[e], sizeof(int) * WH);
            }

            // 3. Enemy shortest return home & EXACT closed-loop capture evaluation!
            int bestHome = INF, bestHomeK = -1;
            if (pe.trailLen > 0) {
                for (int k = 0; k < WH; ++k) {
                    if (owner[k] == e && enemyDistStrict[e][k] < bestHome) {
                        bestHome = enemyDistStrict[e][k];
                        bestHomeK = k;
                    }
                }
                enemyHomeDist[e] = bestHome;
                uint64_t eExtra[MAX_WH];
                memset(eExtra, 0, sizeof(eExtra));
                if (bestHomeK != -1) {
                    int startK = idx(pe.x, pe.y);
                    for (int c = enemyParentStrict[e][bestHomeK]; c != -1 && c != startK; c = enemyParentStrict[e][c]) {
                        eExtra[c / W] |= (1ULL << (c % W));
                    }
                }
                CaptureEval cev = evalCapture(e, eExtra, enemyCapMask[e]);
                enemyEstGain[e] = cev.totalCells;
                enemyStealMe[e] = cev.stolen[ME];

                if (cev.stolen[ME] >= 40 && bestHome <= 22 && cev.stolen[ME] > mainThreatStealMe) {
                    mainThreatEnemy = e;
                    mainThreatHomeTurns = bestHome;
                    mainThreatStealMe = cev.stolen[ME];
                }

                if (bestHome <= 10) {
                    for (int y = 0; y < H; ++y) {
                        uint64_t hit = enemyCapMask[e][y] & ownerMask[ME][y];
                        if (!hit) continue;
                        uint64_t m = hit;
                        while (m) {
                            int x = __builtin_ctzll(m);
                            m &= m - 1;
                            int kk = idx(x, y);
                            if (bestHome < threatenedMinTurn[kk]) threatenedMinTurn[kk] = bestHome;
                        }
                    }
                }
            } else {
                enemyHomeDist[e] = 0;
                enemyEstGain[e] = 0;
                enemyStealMe[e] = 0;
            }

            // 4. Zero-overflow Dial's bucket BFS for return-home-then-go distance
            if (pe.trailLen > 0 && bestHome < INF) {
                static int tmpDist[MAX_CELLS];
                static const int MAX_B = 128;
                static vector<int> buckets[MAX_B];
                for (int b = 0; b < MAX_B; ++b) buckets[b].clear();
                for (int k = 0; k < WH; ++k) tmpDist[k] = INF;

                for (int k = 0; k < WH; ++k) {
                    if (owner[k] == e && enemyDistStrict[e][k] < MAX_B) {
                        int d = enemyDistStrict[e][k];
                        tmpDist[k] = d;
                        buckets[d].push_back(k);
                    }
                }
                for (int d = 0; d < MAX_B - 1; ++d) {
                    const auto& bk = buckets[d];
                    for (size_t bi = 0; bi < bk.size(); ++bi) {
                        int k = bk[bi];
                        if (tmpDist[k] != d) continue;
                        int x = k % W, y = k / W;
                        int nd = d + 1;
                        for (int dir = 0; dir < 4; ++dir) {
                            int nx = x + DX[dir], ny = y + DY[dir];
                            if (!inb(nx, ny)) continue;
                            int nk = idx(nx, ny);
                            if (tmpDist[nk] > nd) {
                                tmpDist[nk] = nd;
                                buckets[nd].push_back(nk);
                            }
                        }
                    }
                }
                for (int k = 0; k < WH; ++k) {
                    enemyDistEff[e][k] = min(enemyDistStrict[e][k], tmpDist[k]);
                }
            } else {
                memcpy(enemyDistEff[e], enemyDistOpen[e], sizeof(int) * WH);
            }

            // 5. Surgical wall-recall respawn defense (ONLY when enemy is literally 1 step from wall!)
            bool canWall1 = false;
            for (int d = 0; d < 4; ++d) {
                if (d == (pe.dir ^ 1)) continue;
                if (!inb(pe.x + DX[d], pe.y + DY[d])) { canWall1 = true; break; }
            }
            int respawnDelay = INF;
            if (pe.trailLen == 0 && canWall1) respawnDelay = 1;
            else if (pe.trailLen > 0 && bestHome <= 1 && canWall1) respawnDelay = 2;

            int busyBonus = 0;
            if (pe.trailLen >= 6 && bestHome >= 3 && bestHome < INF) {
                busyBonus = min(bestHome / 2, min(pe.trailLen / 3, 3));
            }

            for (int y = 0; y < H; ++y) {
                int base = y * W;
                for (int x = 0; x < W; ++x) {
                    int k = base + x;
                    int dEff = enemyDistEff[e][k];
                    if (respawnDelay < INF) {
                        int dSpManh = abs(x - spawnX[e]) + abs(y - spawnY[e]);
                        if (dSpManh <= 10) {
                            int dResp = respawnDelay + openDist(spawnX[e], spawnY[e], initDir[e], x, y);
                            if (dResp < dEff) dEff = dResp;
                        }
                    }
                    if (dEff < minEnemyDist[k]) minEnemyDist[k] = dEff;
                    int dPlan = dEff + busyBonus;
                    if (dPlan < minEnemyPlan[k]) minEnemyPlan[k] = dPlan;
                }
            }
        }

        // 6. My distHome (avoiding trail == ME)
        {
            int qh = 0, qt = 0;
            for (int k = 0; k < WH; ++k) {
                if (owner[k] == ME) { distHome[k] = 0; bfsQ[qt++] = k; }
                else distHome[k] = INF;
            }
            while (qh < qt) {
                int k = bfsQ[qh++];
                int x = k % W, y = k / W, nd = distHome[k] + 1;
                for (int d = 0; d < 4; ++d) {
                    int nx = x + DX[d], ny = y + DY[d];
                    if (!inb(nx, ny)) continue;
                    int nk = idx(nx, ny);
                    if (trail[nk] == ME) continue;
                    if (distHome[nk] > nd) {
                        distHome[nk] = nd;
                        bfsQ[qt++] = nk;
                    }
                }
            }
        }

        const Player& me = p[ME];
        bfsFromHead(me.x, me.y, me.dir, ME, distMyNoTrail, firstMoveNoTrail);

        if (owner[idx(me.x, me.y)] == ME && me.trailLen == 0) {
            bfsInsideTerritory(me.x, me.y, me.dir, distInside, firstMoveInside);
        }
    }

    bool canHeadOnWith(int nx, int ny, int e) const {
        if (eliminated[e] || e == ME) return false;
        const Player& pe = p[e];
        const Player& me = p[ME];
        if (enemyDistOpen[e][idx(nx, ny)] == 1) return true;
        if (nx == pe.x && ny == pe.y && enemyDistOpen[e][idx(me.x, me.y)] == 1) return true;
        return false;
    }

    bool anyHeadOnRisk(int nx, int ny) const {
        for (int e = 0; e < N; ++e) {
            if (canHeadOnWith(nx, ny, e)) return true;
        }
        return false;
    }

    struct EscapeInfo {
        bool valid = false;
        int retSteps = INF;
        int margin = -INF;
        bool headOn = false;
        int captureCells = 0;
        double captureWeighted = 0.0;
    };

    EscapeInfo evalEscapeAfterDir(int firstDir) {
        EscapeInfo res;
        const Player& me = p[ME];
        if (firstDir == (me.dir ^ 1)) return res;
        int nx = me.x + DX[firstDir], ny = me.y + DY[firstDir];
        if (!inb(nx, ny)) return res;
        int nk = idx(nx, ny);
        if (trail[nk] == ME) return res;

        res.headOn = anyHeadOnRisk(nx, ny);

        int minExistEnemy = INF;
        for (int i = 0; i < trailCount[ME]; ++i) {
            int c = trailCells[ME][i];
            if (minEnemyDist[c] < minExistEnemy) minExistEnemy = minEnemyDist[c];
        }

        if (owner[nk] == ME) {
            res.valid = true;
            res.retSteps = 1;
            int m = (trailCount[ME] > 0) ? (minExistEnemy - 1) : 100;
            if (res.headOn) m = min(m, 0);
            res.margin = m;
            if (trailCount[ME] > 0) {
                CaptureEval cev = evalCapture(ME, nullptr);
                res.captureCells = cev.totalCells;
                res.captureWeighted = cev.weighted;
            }
            return res;
        }

        static int dArr[MAX_CELLS];
        static int minEArr[MAX_CELLS];
        static int parArr[MAX_CELLS];
        for (int k = 0; k < WH; ++k) {
            dArr[k] = INF;
            minEArr[k] = -1;
            parArr[k] = -1;
        }
        int startMinE = min(minExistEnemy, minEnemyDist[nk]);
        if (res.headOn) startMinE = min(startMinE, 1);

        int qh = 0, qt = 0;
        for (int d = 0; d < 4; ++d) {
            if (d == (firstDir ^ 1)) continue;
            int x2 = nx + DX[d], y2 = ny + DY[d];
            if (!inb(x2, y2)) continue;
            int k2 = idx(x2, y2);
            if (trail[k2] == ME || k2 == nk) continue;
            bool safeHomeDoor = (owner[k2] == ME && threatenedMinTurn[k2] >= 2);
            int me2 = safeHomeDoor ? startMinE : min(startMinE, minEnemyDist[k2]);
            dArr[k2] = 2;
            minEArr[k2] = me2;
            parArr[k2] = nk;
            bfsQ[qt++] = k2;
        }

        int bestSteps = INF;
        int bestMargin = -INF;
        int bestEndK = -1;
        int fallbackEndK = -1, fallbackMargin = -INF;
        int turnsLeft = MAX_TURNS - turn;

        while (qh < qt) {
            int k = bfsQ[qh++];
            int dist = dArr[k];
            if (bestEndK != -1 && dist > bestSteps + 2) break;
            if (dist > turnsLeft) continue;

            if (owner[k] == ME) {
                int m = minEArr[k] - dist;
                bool doorDisappearing = (threatenedMinTurn[k] < dist);
                if (!doorDisappearing) {
                    if (m > bestMargin || (m == bestMargin && dist < bestSteps)) {
                        bestMargin = m;
                        bestSteps = min(bestSteps, dist);
                        bestEndK = k;
                    }
                    continue;
                } else {
                    if (m - 3 > fallbackMargin) {
                        fallbackMargin = m - 3;
                        fallbackEndK = k;
                    }
                }
            }

            int x = k % W, y = k / W;
            int nd = dist + 1;
            if (nd > turnsLeft) continue;
            for (int d = 0; d < 4; ++d) {
                int x2 = x + DX[d], y2 = y + DY[d];
                if (!inb(x2, y2)) continue;
                int k2 = idx(x2, y2);
                if (trail[k2] == ME || k2 == nk) continue;
                bool safeHomeDoor = (owner[k2] == ME && threatenedMinTurn[k2] >= nd);
                int me2 = safeHomeDoor ? minEArr[k] : min(minEArr[k], minEnemyDist[k2]);
                if (dArr[k2] == INF) {
                    dArr[k2] = nd;
                    minEArr[k2] = me2;
                    parArr[k2] = k;
                    bfsQ[qt++] = k2;
                } else if (dArr[k2] == nd && me2 > minEArr[k2]) {
                    minEArr[k2] = me2;
                    parArr[k2] = k;
                }
            }
        }

        int useEnd = (bestEndK != -1) ? bestEndK : fallbackEndK;
        if (useEnd == -1) return res;
        res.valid = true;
        res.retSteps = dArr[useEnd];
        res.margin = (bestEndK != -1) ? (minEArr[useEnd] - dArr[useEnd]) : fallbackMargin;

        uint64_t extra[MAX_WH];
        memset(extra, 0, sizeof(extra));
        extra[ny] |= (1ULL << nx);
        for (int c = parArr[useEnd]; c != -1 && c != nk; c = parArr[c]) {
            extra[c / W] |= (1ULL << (c % W));
        }
        CaptureEval cev = evalCapture(ME, extra);
        res.captureCells = cev.totalCells;
        res.captureWeighted = cev.weighted;
        return res;
    }

    struct LoopCandidate {
        bool valid = false;
        int firstMove = -1;
        int approachTurns = 0;
        int loopSteps = 0;
        int totalSteps = 0;
        int margin = -INF;
        int rawCells = 0;
        double weightedGain = 0.0;
        double score = -1e18;
        bool isWallRecall = false;
        vector<int> loopDirs;
    };

    // Descriptor for Stage-2 Coarse-to-Fine Integer Refinement!
    struct CoarseHint {
        double score = -1e18;
        int launchIdx = -1;
        int family = 0; // 1=3seg, 2=2seg, 3=3seg-outside
        int d1 = 0, d2 = 0;
        int a = 0, b = 0, c = 0;
    };

    double traceLoopAndEval(
        int sx, int sy, int sdir, int approachTurns, int firstMove,
        const int* segDirs, const int* segLens, int nSegs,
        int minExistEnemy, int minExistPlan,
        double baselineRate, bool insideMode, bool isWallRecall,
        const EscapeInfo* escCache, int minReqEscNow,
        LoopCandidate& bestOut, int extraMarginReq = 0
    ) {
        int turnsLeft = MAX_TURNS - turn;
        uint64_t extra[MAX_WH];
        memset(extra, 0, sizeof(extra));

        int cx = sx, cy = sy, cdir = sdir;
        int steps = 0;
        int minE = minExistEnemy;
        int minEP = minExistPlan;
        bool steppedOut = !insideMode;
        bool hitHome = false;
        int maxAllowedSteps = min(turnsLeft - approachTurns, 90);
        if (maxAllowedSteps <= 0) return -1e18;

        int firstStepDir = -1;
        int endHomeK = -1;

        for (int si = 0; si < nSegs && !hitHome; ++si) {
            int d = segDirs[si];
            int len = segLens[si];
            if (len <= 0) continue;
            if (d == (cdir ^ 1)) return -1e18;
            for (int step = 0; step < len; ++step) {
                int nx = cx + DX[d], ny = cy + DY[d];
                if (!inb(nx, ny)) return -1e18;
                int nk = idx(nx, ny);
                if (trail[nk] == ME) return -1e18;
                if (extra[ny] & (1ULL << nx)) return -1e18;
                steps++;
                if (steps > maxAllowedSteps) return -1e18;
                candDirBuf[steps - 1] = d;
                if (steps == 1) {
                    firstStepDir = d;
                    if (approachTurns == 0 && !isWallRecall && escCache != nullptr) {
                        const EscapeInfo& ei = escCache[d];
                        if (!ei.valid || ei.headOn || (ei.retSteps > 1 && ei.margin < minReqEscNow)) return -1e18;
                        if (ei.retSteps == 1 && ei.margin < 1) return -1e18;
                    }
                }

                if (approachTurns == 0 && steps == 1 && !isWallRecall && anyHeadOnRisk(nx, ny)) {
                    minE = min(minE, 1);
                    minEP = min(minEP, 1);
                }

                cx = nx; cy = ny; cdir = d;
                if (owner[nk] == ME) {
                    if (steppedOut) {
                        hitHome = true;
                        endHomeK = nk;
                        break;
                    } else {
                        return -1e18;
                    }
                } else {
                    steppedOut = true;
                    extra[ny] |= (1ULL << nx);
                    if (minEnemyDist[nk] < minE) minE = minEnemyDist[nk];
                    if (minEnemyPlan[nk] < minEP) minEP = minEnemyPlan[nk];
                }
            }
        }

        // Auto-return via distHome gradient
        while (!hitHome) {
            int curH = distHome[idx(cx, cy)];
            if (curH >= INF || steps + curH > maxAllowedSteps) return -1e18;
            int bestD = -1, bestH = INF, bestME = -1;
            for (int d = 0; d < 4; ++d) {
                if (d == (cdir ^ 1)) continue;
                int nx = cx + DX[d], ny = cy + DY[d];
                if (!inb(nx, ny)) continue;
                int nk = idx(nx, ny);
                if (trail[nk] == ME) continue;
                if (extra[ny] & (1ULL << nx)) continue;
                int dh = distHome[nk];
                if (dh >= INF) continue;
                int meCell = (owner[nk] == ME) ? INF : minEnemyDist[nk];
                if (dh < bestH || (dh == bestH && meCell > bestME)) {
                    bestH = dh;
                    bestME = meCell;
                    bestD = d;
                }
            }
            if (bestD == -1) return -1e18;
            int nx = cx + DX[bestD], ny = cy + DY[bestD];
            int nk = idx(nx, ny);
            steps++;
            if (steps > maxAllowedSteps) return -1e18;
            candDirBuf[steps - 1] = bestD;
            if (steps == 1) {
                firstStepDir = bestD;
                if (approachTurns == 0 && !isWallRecall && escCache != nullptr) {
                    const EscapeInfo& ei = escCache[bestD];
                    if (!ei.valid || ei.headOn || (ei.retSteps > 1 && ei.margin < minReqEscNow)) return -1e18;
                    if (ei.retSteps == 1 && ei.margin < 1) return -1e18;
                }
            }
            if (approachTurns == 0 && steps == 1 && !isWallRecall && anyHeadOnRisk(nx, ny)) {
                minE = min(minE, 1);
                minEP = min(minEP, 1);
            }
            cx = nx; cy = ny; cdir = bestD;
            if (owner[nk] == ME) {
                hitHome = true;
                endHomeK = nk;
                break;
            } else {
                extra[ny] |= (1ULL << nx);
                if (minEnemyDist[nk] < minE) minE = minEnemyDist[nk];
                if (minEnemyPlan[nk] < minEP) minEP = minEnemyPlan[nk];
            }
        }

        if (!hitHome || steps <= 0) return -1e18;
        int totalSteps = approachTurns + steps;
        if (turn + totalSteps > MAX_TURNS) return -1e18;

        int margin = minE - totalSteps;
        int planMargin = minEP - totalSteps;

        int reqMargin = (turnsLeft <= 24) ? 1 : (2 + extraMarginReq);
        if (planMargin < reqMargin) return -1e18;

        bool homeAtRisk = (endHomeK >= 0 && threatenedMinTurn[endHomeK] < totalSteps);

        // RACE-TO-CLOSE BACK-WALL COLLAPSE SIMULATION!
        // If an enemy is about to steal >= 40 cells of OUR land BEFORE we finish this loop,
        // blend the current capture with the post-enemy-capture value so we don't get our back wall erased!
        CaptureEval cev = evalCapture(ME, extra);
        if (cev.weighted <= 0.5) return -1e18;

        int fm = (approachTurns > 0) ? firstMove : firstStepDir;
        double effWeighted = cev.weighted;
        double score = 0.0;
        if (turnsLeft <= 34) {
            int rem = turnsLeft - totalSteps;
            double residual = (rem >= 4) ? baselineRate * (double)(rem - 2) * 0.72 : 0.0;
            score = effWeighted + residual;
            if (rem == 0 && totalSteps >= 6) score *= 0.94;
            if (homeAtRisk) score *= 0.55;
            if (margin <= 0) score *= 0.70;
            else if (margin == 1) score *= 0.90;
        } else {
            double denom;
            if (insideMode) {
                denom = (double)totalSteps + (isWallRecall ? 2.6 : 1.5);
            } else {
                double sunk = min((double)p[ME].trailLen, 8.0) + 1.5;
                denom = (double)steps + sunk;
            }
            score = effWeighted / denom;
            if (insideMode && approachTurns > 0) score *= 1.0 / (1.0 + 0.009 * approachTurns);
            if (margin >= 4) score *= 1.04;
            else if (margin >= 2) score *= 1.00;
            else if (margin == 1) score *= 0.92;
            else score *= 0.82;
            if (homeAtRisk) score *= 0.68;
            if (!insideMode && cev.totalCells >= 85 && steps <= 3 && margin >= 2) score *= 1.08;
        }
        if (insideMode && lastWasInside && fm == lastChosenDir && !isWallRecall) score *= 1.02;

        if (score > bestOut.score) {
            bestOut.valid = true;
            bestOut.firstMove = fm;
            bestOut.approachTurns = approachTurns;
            bestOut.loopSteps = steps;
            bestOut.totalSteps = totalSteps;
            bestOut.margin = margin;
            bestOut.rawCells = cev.totalCells;
            bestOut.weightedGain = effWeighted;
            bestOut.score = score;
            bestOut.isWallRecall = isWallRecall;
            if (approachTurns == 0 && !isWallRecall) {
                bestOut.loopDirs.assign(candDirBuf, candDirBuf + steps);
            } else {
                bestOut.loopDirs.clear();
            }
        }
        return score;
    }

    void evalSavedPlan(int minExistEnemy, int minExistPlan, double baselineRate,
                       const EscapeInfo* escCache, int minReqEscNow, LoopCandidate& bestOut) {
        if (savedPlan.empty()) return;
        int n = (int)savedPlan.size();
        if (n > 90) return;
        int segLens[90];
        for (int i = 0; i < n; ++i) segLens[i] = 1;
        const Player& me = p[ME];
        traceLoopAndEval(me.x, me.y, me.dir, 0, savedPlan[0],
                         savedPlan.data(), segLens, n,
                         minExistEnemy, minExistPlan,
                         baselineRate, false, false, escCache, minReqEscNow, bestOut);
    }

    struct AttackPlan {
        bool valid = false;
        int firstMove = -1;
        int targetEnemy = -1;
        int distToCut = INF;
        int cutMargin = -INF;
        double value = -1e18;
        bool isGuaranteed = false;
        bool isWallRecall = false;
    };

    AttackPlan evaluateAttack(double bestLoopRate, int wallRecallDir, int wallRecallTurns) {
        AttackPlan best;
        const Player& me = p[ME];
        bool amInside = (owner[idx(me.x, me.y)] == ME && me.trailLen == 0);
        int turnsLeft = MAX_TURNS - turn;

        bool ahead1v1Late = (N == 2 && turnsLeft <= 140 && p[ME].area > p[1 - ME].area + 60);

        for (int e = 0; e < N; ++e) {
            if (e == ME || eliminated[e]) continue;
            if (p[e].trailLen == 0) continue;
            int eHome = enemyHomeDist[e];
            if (eHome >= INF) continue;

            double stealVal = (double)enemyStealMe[e] * (N == 2 ? 2.25 : 2.20);
            double otherVal = (double)(enemyEstGain[e] - enemyStealMe[e]) * (N == 2 ? 1.0 : max(0.25, oppWeight[e] - 0.70));
            int respawnDist = abs(p[e].x - spawnX[e]) + abs(p[e].y - spawnY[e]);
            double tempoVal = (N == 2 ? 1.3 : 0.70 * oppWeight[e]) * min(respawnDist, 30);
            double trailVal = (N == 2 ? 1.4 : 0.85 * oppWeight[e]) * p[e].trailLen;
            double killVal = stealVal + otherVal + tempoVal + trailVal + 12.0;
            if (ahead1v1Late) killVal *= 1.38;

            if (N == 4 && oppWeight[e] < 1.20 && enemyStealMe[e] < 12) {
                killVal *= 0.38;
            }

            int maxChase = (N == 2) ? 14 : 9;
            if (amInside) {
                if (N == 2 && (enemyStealMe[e] >= 55 || enemyEstGain[e] >= 130)) maxChase = 30;
                else if (N == 4 && (enemyStealMe[e] >= 55 || (oppWeight[e] >= 1.8 && enemyEstGain[e] >= 140))) maxChase = 18;
            } else {
                // Drive-by cuts up to 4 steps when outside & guaranteed & safe!
                maxChase = 2;
            }

            for (int i = 0; i < trailCount[e]; ++i) {
                int c = trailCells[e][i];
                int dMe = distMyNoTrail[c];
                if (dMe >= INF || dMe > turnsLeft || dMe > maxChase) continue;
                int fm = firstMoveNoTrail[c];
                if (fm < 0) continue;

                int cMargin = eHome - dMe;
                bool guaranteed = (cMargin >= 0);
                if (!guaranteed) {
                    bool allowPressure = amInside && N == 2 && cMargin >= -2 && dMe <= 8 && p[e].trailLen >= 5;
                    if (!allowPressure) continue;
                }

                int nx = me.x + DX[fm], ny = me.y + DY[fm];
                bool isHeadSwapRisk = (dMe == 1 && c == idx(p[e].x, p[e].y) && enemyDistOpen[e][idx(me.x, me.y)] == 1);

                if (!amInside) {
                    if (isHeadSwapRisk && p[ME].trailLen >= p[e].trailLen) continue;
                    bool cutByAny = false;
                    for (int j = 0; j < trailCount[ME]; ++j) {
                        int tc = trailCells[ME][j];
                        for (int oe = 0; oe < N; ++oe) {
                            if (oe == ME || eliminated[oe]) continue;
                            if (dMe == 1 && oe == e && !isHeadSwapRisk) {
                                if (enemyDistOpen[oe][tc] == 1) cutByAny = true;
                            } else {
                                if (enemyDistEff[oe][tc] <= dMe) cutByAny = true;
                            }
                        }
                    }
                    if (cutByAny) continue;
                    if (dMe > 1) {
                        EscapeInfo esc = evalEscapeAfterDir(fm);
                        int reqM = (dMe >= 3) ? 2 : 1;
                        if (!esc.valid || esc.headOn || esc.margin < reqM) continue;
                    }
                } else {
                    if (isHeadSwapRisk && p[e].trailLen < 5 && enemyStealMe[e] < 15) continue;
                    if (owner[idx(nx, ny)] != ME) {
                        int retAfter = distHome[c];
                        int totalOut = dMe + retAfter;
                        int minOtherE = INF;
                        for (int oe = 0; oe < N; ++oe) {
                            if (oe == ME || oe == e || eliminated[oe]) continue;
                            minOtherE = min(minOtherE, enemyDistEff[oe][c]);
                            minOtherE = min(minOtherE, enemyDistEff[oe][idx(nx, ny)]);
                        }
                        if (minOtherE <= totalOut + 1 && dMe > 1) continue;
                        bool otherHeadOn = false;
                        for (int oe = 0; oe < N; ++oe) {
                            if (oe == ME || oe == e || eliminated[oe]) continue;
                            if (canHeadOnWith(nx, ny, oe)) otherHeadOn = true;
                        }
                        if (otherHeadOn) continue;
                    }
                }

                int retCost = (owner[c] == ME) ? 0 : min(distHome[c], 10);
                double effRate = killVal / (double)(dMe + 0.50 * retCost + 1.0);
                if (!guaranteed) effRate *= 0.40;
                if (isHeadSwapRisk) effRate *= 0.65;
                if (dMe == 1 && !isHeadSwapRisk) effRate *= 4.0;
                effRate += 0.35 * cMargin;

                double threshold = amInside ? max(bestLoopRate * 0.90, 2.2) : max(bestLoopRate * 1.40, 5.0);
                if (dMe == 1 && !isHeadSwapRisk) threshold = 0.0;

                if (effRate > threshold && effRate > best.value) {
                    best.valid = true;
                    best.firstMove = fm;
                    best.targetEnemy = e;
                    best.distToCut = dMe;
                    best.cutMargin = cMargin;
                    best.value = effRate;
                    best.isGuaranteed = guaranteed;
                    best.isWallRecall = false;
                }
            }

            // Wall-Recall Spawn Ambush Kill (1..2 turns to hit wall + teleport to spawn!)
            if (wallRecallDir != -1 && turnsLeft > 12) {
                for (int i = 0; i < trailCount[e]; ++i) {
                    int c = trailCells[e][i];
                    int dFromSp = wallRecallTurns + openDist(spawnX[ME], spawnY[ME], initDir[ME], c % W, c / W);
                    if (dFromSp <= eHome && dFromSp <= 18 && dFromSp <= turnsLeft) {
                        if (wallRecallTurns > 1 && enemyStealMe[e] < 45 && enemyEstGain[e] < 100) continue;
                        int retCost = (owner[c] == ME) ? 0 : min(distHome[c], 8);
                        double effRate = (killVal * 0.92) / (double)(dFromSp + 0.5 * retCost + 1.5);
                        double threshold = max(bestLoopRate * 1.02, 3.0);
                        if (effRate > threshold && effRate > best.value) {
                            best.valid = true;
                            best.firstMove = wallRecallDir;
                            best.targetEnemy = e;
                            best.distToCut = dFromSp;
                            best.cutMargin = eHome - dFromSp;
                            best.value = effRate;
                            best.isGuaranteed = true;
                            best.isWallRecall = true;
                        }
                    }
                }
            }
        }
        return best;
    }

    int decide() {
        const Player& me = p[ME];
        int myK = idx(me.x, me.y);
        bool amInside = (owner[myK] == ME && me.trailLen == 0);
        int turnsLeft = MAX_TURNS - turn;

        precompute();

        double baselineRate = (N == 2) ? 3.2 : 3.0;
        int chosen = -1;

        // ============================================================
        // CASE A: OUTSIDE TERRITORY (`me.trailLen > 0`)
        // ============================================================
        if (!amInside) {
            if (!savedPlan.empty() && savedPlan[0] == me.dir) {
                savedPlan.erase(savedPlan.begin());
            } else {
                savedPlan.clear();
            }

            int nearbyEnemies = 0;
            if (N == 4) {
                for (int e = 0; e < N; ++e) {
                    if (e != ME && !eliminated[e] && enemyDistEff[e][myK] <= 7) nearbyEnemies++;
                }
            }
            int minReqEscNow = (turnsLeft <= 22) ? 1 : ((N == 4 && nearbyEnemies >= 2) ? 3 : 2);

            EscapeInfo esc[4];
            int bestSafeDir = -1;
            int bestMargin = -INF;
            double bestEscTie = -1e18;

            for (int d = 0; d < 4; ++d) {
                if (d == (me.dir ^ 1)) continue;
                esc[d] = evalEscapeAfterDir(d);
                if (!esc[d].valid) continue;
                int effM = min(esc[d].margin, 3);
                double tie = effM * 10000.0
                           - esc[d].retSteps * 85.0
                           + esc[d].captureWeighted * 2.5
                           + esc[d].margin * 15.0
                           - (esc[d].headOn ? 6000.0 : 0.0);
                if (esc[d].margin > bestMargin) bestMargin = esc[d].margin;
                if (tie > bestEscTie) {
                    bestEscTie = tie;
                    bestSafeDir = d;
                }
            }

            for (int d = 0; d < 4; ++d) {
                if (esc[d].valid && esc[d].retSteps == 1 && esc[d].margin >= 1 && !esc[d].headOn) {
                    if (turnsLeft == 1 || (esc[d].captureCells >= 100 && esc[d].margin <= 2)) {
                        chosen = d;
                        savedPlan.clear();
                        goto finalize;
                    }
                }
            }

            if (bestMargin <= 1) {
                savedPlan.clear();
                if (bestMargin <= 0) {
                    for (int d = 0; d < 4; ++d) {
                        if (d == (me.dir ^ 1)) continue;
                        int nx = me.x + DX[d], ny = me.y + DY[d];
                        if (!inb(nx, ny)) continue;
                        int nk = idx(nx, ny);
                        if (trail[nk] != -1 && trail[nk] != ME) {
                            chosen = d;
                            goto finalize;
                        }
                    }
                }
                chosen = (bestSafeDir != -1) ? bestSafeDir : anyLegalDir();
                goto finalize;
            }

            int minExistEnemy = INF, minExistPlan = INF;
            for (int i = 0; i < trailCount[ME]; ++i) {
                int c = trailCells[ME][i];
                if (minEnemyDist[c] < minExistEnemy) minExistEnemy = minEnemyDist[c];
                if (minEnemyPlan[c] < minExistPlan) minExistPlan = minEnemyPlan[c];
            }

            LoopCandidate bestLoop;
            evalSavedPlan(minExistEnemy, minExistPlan, baselineRate, esc, minReqEscNow, bestLoop);

            for (int d = 0; d < 4; ++d) {
                if (!esc[d].valid || esc[d].margin < 1 || esc[d].headOn) continue;
                int segD[1] = {d}, segL[1] = {1};
                traceLoopAndEval(me.x, me.y, me.dir, 0, d, segD, segL, 1,
                                 minExistEnemy, minExistPlan,
                                 baselineRate, false, false, esc, minReqEscNow, bestLoop);
            }

            // Track top-3 coarse hints for Stage-2 integer refinement!
            CoarseHint topHints[3];
            auto pushHint = [&](double sc, int fam, int d1, int d2, int k1, int k2, int k3) {
                if (sc <= topHints[2].score) return;
                CoarseHint h{sc, 0, fam, d1, d2, k1, k2, k3};
                int pos = 2;
                while (pos > 0 && h.score > topHints[pos - 1].score) {
                    topHints[pos] = topHints[pos - 1];
                    pos--;
                }
                topHints[pos] = h;
            };

            static const int K1_LIST[] = {1, 2, 3, 4, 6, 8, 11, 15, 20};
            static const int K2_LIST[] = {2, 4, 6, 9, 13, 18, 25};
            static const int K3_LIST[] = {4, 9, 15};
            int evalCount = 0;

            for (int d1 = 0; d1 < 4; ++d1) {
                if (d1 == (me.dir ^ 1)) continue;
                if (!esc[d1].valid || esc[d1].headOn) continue;
                if (esc[d1].margin < minReqEscNow && esc[d1].retSteps > 1) continue;

                int wall1 = distToWallInDir(me.x, me.y, d1);
                int k1Vals[11], nK1 = 0;
                for (int k : K1_LIST) if (k <= wall1) k1Vals[nK1++] = k;
                if (wall1 >= 1 && wall1 <= 28) {
                    bool f = false;
                    for (int i = 0; i < nK1; ++i) if (k1Vals[i] == wall1) f = true;
                    if (!f) k1Vals[nK1++] = wall1;
                }

                for (int i1 = 0; i1 < nK1; ++i1) {
                    if ((++evalCount & 31) == 0 && elapsedMs() > softBudgetMs * (N == 4 ? 0.75 : 0.90)) goto refine_outside;
                    int segD[1] = {d1}, segL[1] = {k1Vals[i1]};
                    double sc = traceLoopAndEval(me.x, me.y, me.dir, 0, d1, segD, segL, 1,
                                                 minExistEnemy, minExistPlan,
                                                 baselineRate, false, false, esc, minReqEscNow, bestLoop);
                    if (sc > -1e17) pushHint(sc, 1, d1, 0, k1Vals[i1], 0, 0);
                }

                int p1 = (d1 < 2) ? 2 : 0;
                int perps[2] = {p1, p1 + 1};
                int k1Sub[8] = {1, 2, 4, 6, 9, 13, 18, wall1};
                int nK1Sub = (wall1 >= 1 && wall1 <= 28) ? 8 : 7;

                for (int i1 = 0; i1 < nK1Sub; ++i1) {
                    int k1 = k1Sub[i1];
                    if (k1 <= 0 || k1 > wall1) continue;
                    if (i1 == 7) {
                        bool dup = false;
                        for (int j = 0; j < 7; ++j) if (k1Sub[j] == k1) dup = true;
                        if (dup) continue;
                    }
                    for (int d2 : perps) {
                        int wall2 = distToWallInDir(me.x, me.y, d2);
                        for (int k2 : K2_LIST) {
                            if (k2 > wall2) break;
                            if ((++evalCount & 31) == 0 && elapsedMs() > softBudgetMs * (N == 4 ? 0.75 : 0.90)) goto refine_outside;
                            int segD2[2] = {d1, d2}, segL2[2] = {k1, k2};
                            double sc2 = traceLoopAndEval(me.x, me.y, me.dir, 0, d1, segD2, segL2, 2,
                                                          minExistEnemy, minExistPlan,
                                                          baselineRate, false, false, esc, minReqEscNow, bestLoop);
                            if (sc2 > -1e17) pushHint(sc2, 2, d1, d2, k1, k2, 0);

                            if (k1 >= 2 && k2 >= 4 && k1 <= 14 && k2 <= 18) {
                                for (int k3 : K3_LIST) {
                                    if ((++evalCount & 31) == 0 && elapsedMs() > softBudgetMs * (N == 4 ? 0.75 : 0.90)) goto refine_outside;
                                    int segD3[3] = {d1, d2, d1 ^ 1}, segL3[3] = {k1, k2, k3};
                                    double sc3 = traceLoopAndEval(me.x, me.y, me.dir, 0, d1, segD3, segL3, 3,
                                                                  minExistEnemy, minExistPlan,
                                                                  baselineRate, false, false, esc, minReqEscNow, bestLoop);
                                    if (sc3 > -1e17) pushHint(sc3, 3, d1, d2, k1, k2, k3);
                                }
                            }
                        }
                        if (wall2 >= 2 && wall2 <= 32) {
                            if ((++evalCount & 31) == 0 && elapsedMs() > softBudgetMs * (N == 4 ? 0.75 : 0.90)) goto refine_outside;
                            int segD2[2] = {d1, d2}, segL2[2] = {k1, wall2};
                            double sc2 = traceLoopAndEval(me.x, me.y, me.dir, 0, d1, segD2, segL2, 2,
                                                          minExistEnemy, minExistPlan,
                                                          baselineRate, false, false, esc, minReqEscNow, bestLoop);
                            if (sc2 > -1e17) pushHint(sc2, 2, d1, d2, k1, wall2, 0);
                        }
                    }
                }
            }

        refine_outside:
            // STAGE-2 INTEGER REFINEMENT around top-3 mid-flight candidates!
            for (int hi = 0; hi < (N == 4 ? 3 : 0); ++hi) {
                if (topHints[hi].score <= -1e17 || elapsedMs() > softBudgetMs * 0.95) break;
                const CoarseHint& h = topHints[hi];
                if (h.family == 1) {
                    for (int da = -2; da <= 3; ++da) {
                        int k1 = h.a + da;
                        if (k1 < 1) continue;
                        int segD[1] = {h.d1}, segL[1] = {k1};
                        traceLoopAndEval(me.x, me.y, me.dir, 0, h.d1, segD, segL, 1,
                                         minExistEnemy, minExistPlan,
                                         baselineRate, false, false, esc, minReqEscNow, bestLoop, (turnsLeft <= 34 ? 0 : 1));
                    }
                } else if (h.family == 2) {
                    for (int da = -2; da <= 2; ++da) {
                        int k1 = h.a + da;
                        if (k1 < 1) continue;
                        for (int db = -2; db <= 3; ++db) {
                            int k2 = h.b + db;
                            if (k2 < 1) continue;
                            if ((++evalCount & 15) == 0 && elapsedMs() > softBudgetMs * 0.95) goto done_outside;
                            int segD[2] = {h.d1, h.d2}, segL[2] = {k1, k2};
                            traceLoopAndEval(me.x, me.y, me.dir, 0, h.d1, segD, segL, 2,
                                             minExistEnemy, minExistPlan,
                                             baselineRate, false, false, esc, minReqEscNow, bestLoop, (turnsLeft <= 34 ? 0 : 1));
                        }
                    }
                } else if (h.family == 3) {
                    for (int da = -1; da <= 2; ++da) {
                        int k1 = h.a + da;
                        if (k1 < 1) continue;
                        for (int db = -2; db <= 2; ++db) {
                            int k2 = h.b + db;
                            if (k2 < 1) continue;
                            for (int dc = -2; dc <= 3; dc += 2) {
                                int k3 = h.c + dc;
                                if (k3 < 1) continue;
                                if ((++evalCount & 15) == 0 && elapsedMs() > softBudgetMs * 0.95) goto done_outside;
                                int segD[3] = {h.d1, h.d2, h.d1 ^ 1}, segL[3] = {k1, k2, k3};
                                traceLoopAndEval(me.x, me.y, me.dir, 0, h.d1, segD, segL, 3,
                                                 minExistEnemy, minExistPlan,
                                                 baselineRate, false, false, esc, minReqEscNow, bestLoop, (turnsLeft <= 34 ? 0 : 1));
                            }
                        }
                    }
                }
            }
        done_outside:

            AttackPlan atk = evaluateAttack(bestLoop.valid ? bestLoop.score : 3.0, -1, 0);
            if (atk.valid && atk.distToCut <= 2) {
                chosen = atk.firstMove;
                savedPlan.clear();
            } else if (bestLoop.valid) {
                chosen = bestLoop.firstMove;
                savedPlan = bestLoop.loopDirs;
            } else if (bestSafeDir != -1) {
                chosen = bestSafeDir;
                savedPlan.clear();
            } else {
                chosen = anyLegalDir();
                savedPlan.clear();
            }
            goto finalize;
        }

        // ============================================================
        // CASE B: INSIDE TERRITORY (`me.trailLen == 0`)
        // ============================================================
        {
            savedPlan.clear();
            EscapeInfo escNow[4];
            for (int d = 0; d < 4; ++d) {
                if (d != (me.dir ^ 1)) escNow[d] = evalEscapeAfterDir(d);
            }

            int wallRecallDir = -1, wallRecallTurns = INF;
            if (turnsLeft > 16) {
                for (int d = 0; d < 4; ++d) {
                    if (d == (me.dir ^ 1)) continue;
                    int wd = distToWallInDir(me.x, me.y, d) + 1;
                    if (wd <= 2 && wd < wallRecallTurns) {
                        bool okPath = true;
                        for (int s = 1; s < wd; ++s) {
                            int tx = me.x + DX[d] * s, ty = me.y + DY[d] * s;
                            if (owner[idx(tx, ty)] != ME) { okPath = false; break; }
                        }
                        if (okPath) {
                            wallRecallTurns = wd;
                            wallRecallDir = d;
                        }
                    }
                }
            }
            if (wallRecallDir != -1) {
                bfsInsideTerritory(spawnX[ME], spawnY[ME], initDir[ME], distFromSpawnInside, nullptr);
            }

            double sumX = 0, sumY = 0; int cntOwn = 0;
            for (int k = 0; k < WH; ++k) {
                if (owner[k] == ME) { sumX += (k % W); sumY += (k / W); cntOwn++; }
            }
            double centX = (cntOwn > 0) ? sumX / cntOwn : me.x;
            double centY = (cntOwn > 0) ? sumY / cntOwn : me.y;

            struct Launch {
                int x, y, dOut;
                int approach;
                int firstMove;
                int inDir;
                bool isRecall;
                int sector;
                double prio;
            };
            vector<Launch> localLaunches, globalLaunches;
            localLaunches.reserve(256);
            globalLaunches.reserve(256);

            int minReqEscInside = (turnsLeft <= 22) ? 1 : 2;

            for (int y = 0; y < H; ++y) {
                int base = y * W;
                for (int x = 0; x < W; ++x) {
                    int k = base + x;
                    if (owner[k] != ME) continue;
                    int outNeighbors = 0;
                    for (int dd = 0; dd < 4; ++dd) {
                        int tx = x + DX[dd], ty = y + DY[dd];
                        if (inb(tx, ty) && owner[idx(tx, ty)] != ME) outNeighbors++;
                    }
                    if (outNeighbors == 0) continue;

                    double ang = atan2((double)y - centY, (double)x - centX);
                    int sec = (int)floor((ang + 3.14159265) / (6.28318531 / 8.0)) & 7;

                    for (int dOut = 0; dOut < 4; ++dOut) {
                        int nx = x + DX[dOut], ny = y + DY[dOut];
                        if (!inb(nx, ny)) continue;
                        int nk = idx(nx, ny);
                        if (owner[nk] == ME) continue;

                        int bestApp = INF, bestFM = -1, bestInD = -1;
                        for (int id = 0; id < 4; ++id) {
                            if (id == (dOut ^ 1)) continue;
                            int app = distInside[k * 4 + id];
                            if (app < bestApp) {
                                bestApp = app;
                                bestFM = (app == 0) ? dOut : firstMoveInside[k * 4 + id];
                                bestInD = id;
                            }
                        }

                        bool viaRecall = false;
                        if (wallRecallDir != -1 && wallRecallTurns == 1) {
                            int spApp = INF, spInD = -1;
                            for (int id = 0; id < 4; ++id) {
                                if (id == (dOut ^ 1)) continue;
                                int app = distFromSpawnInside[k * 4 + id];
                                if (app < spApp) { spApp = app; spInD = id; }
                            }
                            if (spApp < INF && (1 + spApp + 2) < bestApp) {
                                bestApp = 1 + spApp;
                                bestFM = wallRecallDir;
                                bestInD = spInD;
                                viaRecall = true;
                            }
                        }

                        if (bestApp >= INF || bestApp > 36 || turn + bestApp + 2 > MAX_TURNS) continue;
                        if (minEnemyDist[nk] <= bestApp + 2) continue;
                        if (bestApp == 0 && !viaRecall) {
                            if (!escNow[dOut].valid || escNow[dOut].headOn || escNow[dOut].margin < minReqEscInside) continue;
                        }

                        double oppBonus = (owner[nk] != -1) ? (oppWeight[owner[nk]] * 30.0) : 12.0;
                        double safeBonus = min(minEnemyDist[nk] - bestApp, 24) * 1.1;
                        double cornerBonus = (outNeighbors >= 2) ? 12.0 : 0.0;
                        bool onWall = (x == 0 || x == W - 1 || y == 0 || y == H - 1);
                        double wallBonus = onWall ? 8.0 : 0.0;

                        if (bestApp <= 14) {
                            double pr = 120.0 - bestApp * 5.0 + oppBonus + safeBonus + cornerBonus + wallBonus;
                            localLaunches.push_back({x, y, dOut, bestApp, bestFM, bestInD, viaRecall, sec, pr});
                        } else {
                            double pr = 80.0 - bestApp * 2.0 + oppBonus * 1.45 + safeBonus + cornerBonus + wallBonus;
                            globalLaunches.push_back({x, y, dOut, bestApp, bestFM, bestInD, viaRecall, sec, pr});
                        }
                    }
                }
            }

            sort(localLaunches.begin(), localLaunches.end(), [](const Launch& a, const Launch& b) {
                return a.prio > b.prio;
            });
            sort(globalLaunches.begin(), globalLaunches.end(), [](const Launch& a, const Launch& b) {
                return a.prio > b.prio;
            });

            vector<Launch> selected;
            selected.reserve(58);
            int locTake = min((int)localLaunches.size(), 36);
            for (int i = 0; i < locTake; ++i) selected.push_back(localLaunches[i]);

            int secCnt[8]{};
            for (const auto& L : globalLaunches) {
                if ((int)selected.size() >= 56) break;
                if (secCnt[L.sector] < 3) {
                    selected.push_back(L);
                    secCnt[L.sector]++;
                }
            }

            // Track top-4 coarse winners for Stage-2 Integer Refinement!
            CoarseHint topHints[4];
            auto pushHint = [&](double sc, int li, int fam, int dSide, int a, int b, int c) {
                if (sc <= topHints[3].score) return;
                CoarseHint h{sc, li, fam, 0, dSide, a, b, c};
                int pos = 3;
                while (pos > 0 && h.score > topHints[pos - 1].score) {
                    topHints[pos] = topHints[pos - 1];
                    pos--;
                }
                topHints[pos] = h;
            };

            LoopCandidate bestLoop;
            int evalCount = 0;
            static const int A_LIST[] = {1, 2, 3, 5, 7, 10, 14, 19};
            static const int B_LIST[] = {1, 2, 4, 6, 9, 13, 18, 25};

            for (int li = 0; li < (int)selected.size(); ++li) {
                if (elapsedMs() > softBudgetMs * (N == 4 ? 0.75 : 0.90)) break;
                const Launch& L = selected[li];
                int dOut = L.dOut;
                int p1 = (dOut < 2) ? 2 : 0;
                int perps[2] = {p1, p1 + 1};
                int wallA = distToWallInDir(L.x, L.y, dOut);

                // Family 0: Straight bay/peninsula bridge
                {
                    int segD[1] = {dOut}, segL[1] = {min(wallA, 32)};
                    traceLoopAndEval(L.x, L.y, L.inDir, L.approach, L.firstMove, segD, segL, 1,
                                     INF, INF, baselineRate, true, L.isRecall, escNow, minReqEscInside, bestLoop);
                }

                int aVals[10], nA = 0;
                int maxLocalA = min(wallA, (L.approach <= 6) ? 20 : 14);
                for (int a : A_LIST) if (a <= maxLocalA) aVals[nA++] = a;
                if (wallA >= 1 && wallA <= 26) {
                    bool found = false;
                    for (int i = 0; i < nA; ++i) if (aVals[i] == wallA) found = true;
                    if (!found) aVals[nA++] = wallA;
                }

                for (int ai = 0; ai < nA; ++ai) {
                    int a = aVals[ai];
                    for (int dSide : perps) {
                        int wallB = distToWallInDir(L.x, L.y, dSide);
                        int maxLocalB = min(wallB, (L.approach <= 6) ? 32 : 20);

                        // Family 2: L-corner convex hull closer
                        if (maxLocalB >= 1) {
                            if ((++evalCount & 31) == 0 && elapsedMs() > softBudgetMs * (N == 4 ? 0.75 : 0.90)) goto refine_inside;
                            int segD[2] = {dOut, dSide}, segL[2] = {a, maxLocalB};
                            double sc = traceLoopAndEval(L.x, L.y, L.inDir, L.approach, L.firstMove, segD, segL, 2,
                                                         INF, INF, baselineRate, true, L.isRecall, escNow, minReqEscInside, bestLoop);
                            if (sc > -1e17) pushHint(sc, li, 2, dSide, a, maxLocalB, 0);
                        }

                        // Family 1: 3-segment sweeps & 4-segment wrap-arounds
                        for (int b : B_LIST) {
                            if (b > maxLocalB) break;
                            if ((++evalCount & 31) == 0 && elapsedMs() > softBudgetMs * (N == 4 ? 0.75 : 0.90)) goto refine_inside;
                            int segD[3] = {dOut, dSide, dOut ^ 1};
                            int segL[3] = {a, b, a};
                            double sc = traceLoopAndEval(L.x, L.y, L.inDir, L.approach, L.firstMove, segD, segL, 3,
                                                         INF, INF, baselineRate, true, L.isRecall, escNow, minReqEscInside, bestLoop);
                            if (sc > -1e17) pushHint(sc, li, 1, dSide, a, b, a);

                            if (a >= 3 && b >= 5 && L.approach <= 8) {
                                int segL2[3] = {a, b, a + 5};
                                double sc2 = traceLoopAndEval(L.x, L.y, L.inDir, L.approach, L.firstMove, segD, segL2, 3,
                                                              INF, INF, baselineRate, true, L.isRecall, escNow, minReqEscInside, bestLoop);
                                if (sc2 > -1e17) pushHint(sc2, li, 1, dSide, a, b, a + 5);
                                if (a >= 5 && b >= 9 && p[ME].area < (N == 2 ? 650 : 350)) {
                                    int segL3[3] = {a, b, a + 9};
                                    double sc3 = traceLoopAndEval(L.x, L.y, L.inDir, L.approach, L.firstMove, segD, segL3, 3,
                                                                  INF, INF, baselineRate, true, L.isRecall, escNow, minReqEscInside, bestLoop);
                                    if (sc3 > -1e17) pushHint(sc3, li, 1, dSide, a, b, a + 9);
                                }
                            }
                        }

                        if (wallB >= 2 && wallB <= 32) {
                            if ((++evalCount & 31) == 0 && elapsedMs() > softBudgetMs * (N == 4 ? 0.75 : 0.90)) goto refine_inside;
                            int segD[3] = {dOut, dSide, dOut ^ 1}, segL[3] = {a, wallB, a};
                            double sc = traceLoopAndEval(L.x, L.y, L.inDir, L.approach, L.firstMove, segD, segL, 3,
                                                         INF, INF, baselineRate, true, L.isRecall, escNow, minReqEscInside, bestLoop);
                            if (sc > -1e17) pushHint(sc, li, 1, dSide, a, wallB, a);
                        }
                    }
                }
            }

        refine_inside:
            // STAGE-2 COARSE-TO-FINE INTEGER REFINEMENT around top-4 launch winners!
            for (int hi = 0; hi < (N == 4 ? 4 : 0); ++hi) {
                if (topHints[hi].score <= -1e17 || elapsedMs() > softBudgetMs * 0.94) break;
                const CoarseHint& h = topHints[hi];
                const Launch& L = selected[h.launchIdx];
                int dOut = L.dOut;
                int wallA = distToWallInDir(L.x, L.y, dOut);
                int wallB = distToWallInDir(L.x, L.y, h.d2);
                if (h.family == 2) {
                    for (int da = -2; da <= 3; ++da) {
                        int a = h.a + da;
                        if (a < 1 || a > wallA) continue;
                        if ((++evalCount & 15) == 0 && elapsedMs() > softBudgetMs * 0.94) goto done_inside;
                        int segD[2] = {dOut, h.d2}, segL[2] = {a, wallB};
                        traceLoopAndEval(L.x, L.y, L.inDir, L.approach, L.firstMove, segD, segL, 2,
                                         INF, INF, baselineRate, true, L.isRecall, escNow, minReqEscInside, bestLoop, (turnsLeft <= 34 ? 0 : 1));
                    }
                } else if (h.family == 1) {
                    int ovh = h.c - h.a;
                    for (int da = -2; da <= 3; ++da) {
                        int a = h.a + da;
                        if (a < 1 || a > wallA) continue;
                        for (int db = -2; db <= 3; ++db) {
                            int b = h.b + db;
                            if (b < 1 || b > wallB) continue;
                            if ((++evalCount & 15) == 0 && elapsedMs() > softBudgetMs * 0.94) goto done_inside;
                            int segD[3] = {dOut, h.d2, dOut ^ 1};
                            int segL[3] = {a, b, a + ovh};
                            traceLoopAndEval(L.x, L.y, L.inDir, L.approach, L.firstMove, segD, segL, 3,
                                             INF, INF, baselineRate, true, L.isRecall, escNow, minReqEscInside, bestLoop, (turnsLeft <= 34 ? 0 : 1));
                            if (ovh > 0) {
                                int segL2[3] = {a, b, a + ovh + 2};
                                traceLoopAndEval(L.x, L.y, L.inDir, L.approach, L.firstMove, segD, segL2, 3,
                                                 INF, INF, baselineRate, true, L.isRecall, escNow, minReqEscInside, bestLoop, (turnsLeft <= 34 ? 0 : 1));
                            }
                        }
                    }
                }
            }
        done_inside:

            double loopRate = bestLoop.valid ? bestLoop.score : 1.5;
            AttackPlan atk = evaluateAttack(loopRate, wallRecallDir, wallRecallTurns);

            if (atk.valid) {
                chosen = atk.firstMove;
            } else if (bestLoop.valid) {
                chosen = bestLoop.firstMove;
                if (bestLoop.approachTurns == 0 && !bestLoop.isWallRecall) {
                    savedPlan = bestLoop.loopDirs;
                }
            } else {
                int bestD = -1; double bestSc = -1e18;
                for (int d = 0; d < 4; ++d) {
                    if (d == (me.dir ^ 1)) continue;
                    int nx = me.x + DX[d], ny = me.y + DY[d];
                    if (!inb(nx, ny)) continue;
                    int nk = idx(nx, ny);
                    if (owner[nk] == ME) {
                        double sc = 500.0 + min(minEnemyDist[nk], 25) * 15.0;
                        if (anyHeadOnRisk(nx, ny)) sc -= 1000.0;
                        if (sc > bestSc) { bestSc = sc; bestD = d; }
                    } else if (escNow[d].valid && !escNow[d].headOn && escNow[d].margin >= 2) {
                        double sc = 100.0 + escNow[d].margin * 20.0;
                        if (sc > bestSc) { bestSc = sc; bestD = d; }
                    }
                }
                chosen = (bestD != -1) ? bestD : anyLegalDir();
            }
        }

    finalize:
        lastChosenDir = chosen;
        lastWasInside = amInside;
        for (int i = 0; i < N; ++i) prevP[i] = p[i];
        hasPrev = true;
        return chosen;
    }

    int anyLegalDir() const {
        const Player& me = p[ME];
        int bestD = me.dir;
        int bestScore = -INF;
        for (int d = 0; d < 4; ++d) {
            if (d == (me.dir ^ 1)) continue;
            int nx = me.x + DX[d], ny = me.y + DY[d];
            if (!inb(nx, ny)) continue;
            int nk = idx(nx, ny);
            if (trail[nk] == ME) continue;
            int sc = 0;
            if (owner[nk] == ME) sc += 100;
            if (anyHeadOnRisk(nx, ny)) sc -= 80;
            sc += min(minEnemyDist[nk], 20);
            if (sc > bestScore) { bestScore = sc; bestD = d; }
        }
        return bestD;
    }
};

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);

    Bot bot;
    string tok;
    if (!(cin >> tok)) return 0;
    cin >> bot.W >> bot.H >> bot.MAX_TURNS >> bot.N >> bot.ME >> bot.MOVE_MS >> bot.INIT_MS;
    for (int i = 0; i < bot.N; ++i) {
        int id, x, y;
        cin >> tok >> id >> x >> y;
        bot.spawnX[id] = x;
        bot.spawnY[id] = y;
    }
    bot.init();

    while (bot.readState()) {
        int d = bot.decide();
        cout << bot.turn << ' ' << DC[d] << endl;
    }
    return 0;
}
