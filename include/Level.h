#ifndef LEVEL_H
#define LEVEL_H
// =====================================================================
//  Level.h - procedural Backrooms maze, single map (no assets used)
//
//  Eerie repetition toolkit:
//   - random DFS maze + loop knocks: huge amount of identical corridors
//   - narrow passages (stub walls shrink a corridor to ~1.8m)
//   - subtle floor misalignment: some rooms sit +/-0.18 m off the grid
//   - ceiling sag variation, so identical corners differ slightly
//   - ramps rise LH=2.3 over CS=4.0  =>  ~30 degree slopes
//   - fluorescent lamps: steady / slow breathing / stuttering / dead,
//     dead fixtures are not even built, leaving fully dark pockets
//  Collision: circle-vs-cell + stub AABB blockers. Camera Y is locked
//  to floorAt(x,z), so falling/ceiling-clip is impossible.
// =====================================================================
#include <vector>
#include <random>
#include <cmath>
#include <cstdint>
#include <algorithm>

namespace bkr
{
static const int   GRID_W = 31;
static const int   GRID_H = 31;
static const float CS     = 4.0f;         // cell width
static const float RH     = 3.1f;         // floor to ceiling (nominal)
static const float LH     = 2.3f;         // level step; atan(2.3/4) ~ 30 deg
static const float NARROW_GAP = 1.8f;     // clear width inside a pinch

struct Light
{
    float x, y, z;
    float base;
    float broken;   // >0.5 stuttering lamp
    float pulse;    // >0.5 slow breathing lamp
    float phase;
};

class Level
{
public:
    int GW = GRID_W, GH = GRID_H;
    std::vector<uint8_t> open;
    std::vector<float>   cellH;
    std::vector<float>   ceilSag;         // ceiling droop per cell
    std::vector<int8_t>  ramp;            // 1 low@-X 2 low@+X 3 low@-Z 4 low@+Z
    std::vector<uint8_t> fixture;
    std::vector<uint8_t> narrow;          // pinched corridor cell
    std::vector<Light>   lights;
    std::vector<int>     roomIds, openIds;

    struct Rect { float x0, z0, x1, z1; };
    std::vector<Rect> blockers;           // narrow-passage stub AABBs

    float spawnX = 0, spawnZ = 0, spawnYaw = 0;
    float topY = 0;
    int corridorCells = 0, rampCount = 0, narrowCount = 0;

    std::vector<float> sceneVerts;        // px py pz nx ny nz mat (stride 7)
    std::vector<float> mapVerts;          // px pz kind          (stride 3)

    int I(int cx, int cz) const { return cz * GW + cx; }
    bool inB(int cx, int cz) const { return cx >= 0 && cz >= 0 && cx < GW && cz < GH; }
    bool cellOpen(int cx, int cz) const { return inB(cx, cz) && open[I(cx, cz)] != 0; }
    bool isRoomCell(int cx, int cz) const { return (cx & 1) != 0 && (cz & 1) != 0; }
    bool pointOpen(float x, float z) const
    {
        return cellOpen((int)std::floor(x / CS), (int)std::floor(z / CS));
    }
    void centerOf(int id, float& x, float& z) const
    {
        x = ((id % GW) + 0.5f) * CS;
        z = ((id / GW) + 0.5f) * CS;
    }

    float cornerH(int cx, int cz, int corner) const
    {
        int8_t r = ramp[I(cx, cz)];
        if (r == 0) return cellH[I(cx, cz)];
        float a = (r <= 2) ? cellH[I(cx - 1, cz)] : cellH[I(cx, cz - 1)];
        float b = (r <= 2) ? cellH[I(cx + 1, cz)] : cellH[I(cx, cz + 1)];
        bool onNeg = (r <= 2) ? (corner == 0 || corner == 3)
                              : (corner == 0 || corner == 1);
        return onNeg ? a : b;
    }

    float floorAt(float x, float z) const
    {
        int cx = (int)std::floor(x / CS);
        int cz = (int)std::floor(z / CS);
        if (!cellOpen(cx, cz)) return 0.0f;
        int8_t r = ramp[I(cx, cz)];
        if (r == 0) return cellH[I(cx, cz)];
        float a, b, t;
        if (r <= 2)
        {
            a = cellH[I(cx - 1, cz)]; b = cellH[I(cx + 1, cz)];
            t = x / CS - (float)cx;
        }
        else
        {
            a = cellH[I(cx, cz - 1)]; b = cellH[I(cx, cz + 1)];
            t = z / CS - (float)cz;
        }
        if (t < 0) t = 0; if (t > 1) t = 1;
        return a + (b - a) * t;
    }

    bool blockedPoint(float x, float z) const
    {
        for (size_t i = 0; i < blockers.size(); ++i)
        {
            const Rect& b = blockers[i];
            if (x > b.x0 && x < b.x1 && z > b.z0 && z < b.z1) return true;
        }
        return false;
    }

    // four sampled corners of the player circle must be in open cells
    // and outside every stub blocker
    bool canStand(float x, float z, float rad) const
    {
        float pts[4][2] = {
            { x - rad, z - rad }, { x + rad, z - rad },
            { x + rad, z + rad }, { x - rad, z + rad }
        };
        for (int i = 0; i < 4; ++i)
            if (!pointOpen(pts[i][0], pts[i][1]) || blockedPoint(pts[i][0], pts[i][1]))
                return false;
        return true;
    }

    // ---------------------------------------------------------------
    void build(unsigned seed)
    {
        std::mt19937 rng(seed ? seed : 0x9e3779b9u);
        open.assign(GW * GH, 0);
        cellH.assign(GW * GH, 0.0f);
        ceilSag.assign(GW * GH, 0.0f);
        ramp.assign(GW * GH, 0);
        fixture.assign(GW * GH, 0);
        narrow.assign(GW * GH, 0);
        lights.clear(); roomIds.clear(); openIds.clear();
        blockers.clear(); sceneVerts.clear(); mapVerts.clear();
        corridorCells = 0; rampCount = 0; narrowCount = 0;

        const int dxs[4] = { 2, -2, 0, 0 };
        const int dzs[4] = { 0, 0, 2, -2 };

        // ---------- 1. perfect maze ----------
        int sx = GW / 2 + 1; if ((sx & 1) == 0) sx += 1;
        int sz = GH / 2 + 1; if ((sz & 1) == 0) sz += 1;
        struct P { int x, z; };
        std::vector<P> stk;
        std::vector<uint8_t> vis(GW * GH, 0);
        open[I(sx, sz)] = 1; vis[I(sx, sz)] = 1; stk.push_back({ sx, sz });
        while (!stk.empty())
        {
            P c = stk.back();
            std::vector<P> nb;
            for (int d = 0; d < 4; ++d)
            {
                int nx = c.x + dxs[d], nz = c.z + dzs[d];
                if (inB(nx, nz) && !vis[I(nx, nz)]) nb.push_back({ nx, nz });
            }
            if (nb.empty()) { stk.pop_back(); continue; }
            P n = nb[rng() % nb.size()];
            open[I((c.x + n.x) / 2, (c.z + n.z) / 2)] = 1;
            open[I(n.x, n.z)] = 1; vis[I(n.x, n.z)] = 1;
            stk.push_back(n);
        }

        // ---------- 2. knock extra walls: loops + halls ----------
        for (int cz = 1; cz < GH - 1; cz += 2)
            for (int cx = 1; cx < GW - 1; cx += 2)
            {
                if (!cellOpen(cx, cz)) continue;
                for (int d = 0; d < 4; ++d)
                {
                    int px = cx + dxs[d] / 2, pz = cz + dzs[d] / 2;
                    int nx = cx + dxs[d], nz = cz + dzs[d];
                    if (inB(nx, nz) && cellOpen(nx, nz) && !open[I(px, pz)] &&
                        (int)(rng() % 100) < 30)
                        open[I(px, pz)] = 1;
                }
            }

        spawnX = (sx + 0.5f) * CS;
        spawnZ = (sz + 0.5f) * CS;
        for (int d = 0; d < 4; ++d)
            if (cellOpen(sx + dxs[d], sz + dzs[d]))
            {
                if (dxs[d] == 2)  spawnYaw = 0.0f;
                if (dxs[d] == -2) spawnYaw = 180.0f;
                if (dzs[d] == 2)  spawnYaw = 90.0f;
                if (dzs[d] == -2) spawnYaw = -90.0f;
                break;
            }

        for (int cz = 0; cz < GH; ++cz)
            for (int cx = 0; cx < GW; ++cx)
            {
                int id = I(cx, cz);
                if (!open[id]) continue;
                openIds.push_back(id);
                if (isRoomCell(cx, cz)) roomIds.push_back(id);
            }

        // ---------- 3. heights: evenly scattered elevated pockets ----------
        {
            std::vector<int> shuffled = roomIds;
            std::shuffle(shuffled.begin(), shuffled.end(), rng);
            std::vector<int> picks;                       // raised room cell ids
            auto farFrom = [&](int cx, int cz, int need) -> bool
            {
                for (size_t k = 0; k < picks.size(); ++k)
                {
                    int px = picks[k] % GW, pz = picks[k] / GW;
                    if (std::max(std::abs(cx - px), std::abs(cz - pz)) < need) return false;
                }
                return true;
            };
            // band 1: single-room plateaus, min Chebyshev gap 9 cells apart,
            // so the surrounding ramp corridors spread evenly over the map
            for (size_t k = 0; k < shuffled.size(); ++k)
            {
                int id = shuffled[k], cx = id % GW, cz = id / GW;
                if (!farFrom(cx, cz, 9)) continue;
                cellH[id] = LH; picks.push_back(id);
            }
            // band 2: a few higher pockets, kept even farther from anything
            std::shuffle(shuffled.begin(), shuffled.end(), rng);
            int band2 = 0;
            for (size_t k = 0; k < shuffled.size() && band2 < 6; ++k)
            {
                int id = shuffled[k];
                if (cellH[id] > 0.01f) continue;
                int cx = id % GW, cz = id / GW;
                if (!farFrom(cx, cz, 12)) continue;
                cellH[id] = 2.0f * LH; picks.push_back(id); ++band2;
            }
            // flat ground near spawn
            int scx = (int)(spawnX / CS), scz = (int)(spawnZ / CS);
            for (size_t k = 0; k < roomIds.size(); ++k)
            {
                int id = roomIds[k];
                int cx = id % GW, cz = id / GW;
                if (std::abs(cx - scx) + std::abs(cz - scz) <= 8) cellH[id] = 0.0f;
            }
        }

        // ---------- 4. subtle misalignment: +/- 0.18 m pockets ----------
        for (size_t k = 0; k < roomIds.size(); ++k)
        {
            int id = roomIds[k];
            int cx = id % GW, cz = id / GW;
            if ((int)(rng() % 100) >= 9) continue;
            if (std::abs(cx - (int)(spawnX / CS)) + std::abs(cz - (int)(spawnZ / CS)) < 5)
                continue;
            cellH[id] += ((rng() & 1) ? 0.18f : -0.18f);
        }

        // ---------- 5. corridor cells: flat / ramp ----------
        for (int cz = 0; cz < GH; ++cz)
            for (int cx = 0; cx < GW; ++cx)
            {
                int id = I(cx, cz);
                if (!open[id] || isRoomCell(cx, cz)) continue;
                ++corridorCells;
                if (!inB(cx - 1, cz) || !inB(cx + 1, cz) ||
                    !inB(cx, cz - 1) || !inB(cx, cz + 1)) { cellH[id] = 0.0f; continue; }
                bool horiz = (cx & 1) == 0;
                float a = horiz ? cellH[I(cx - 1, cz)] : cellH[I(cx, cz - 1)];
                float b = horiz ? cellH[I(cx + 1, cz)] : cellH[I(cx, cz + 1)];
                if (std::fabs(a - b) < 0.01f) { cellH[id] = a; ramp[id] = 0; }
                else
                {
                    cellH[id] = a < b ? a : b;
                    ramp[id] = horiz ? (int8_t)(a < b ? 1 : 2) : (int8_t)(a < b ? 3 : 4);
                    ++rampCount;
                }
            }

        // ---------- 6. ceiling sag (rooms, corridors = neighbour avg) ----------
        for (size_t k = 0; k < roomIds.size(); ++k)
        {
            int id = roomIds[k];
            ceilSag[id] = -(float)(rng() % 18) / 100.0f;      // 0 .. -0.17
        }
        for (int cz = 0; cz < GH; ++cz)
            for (int cx = 0; cx < GW; ++cx)
            {
                int id = I(cx, cz);
                if (!open[id] || isRoomCell(cx, cz)) continue;
                if (inB(cx - 1, cz) && inB(cx + 1, cz))
                    ceilSag[id] = 0.5f * (ceilSag[I(cx - 1, cz)] + ceilSag[I(cx + 1, cz)]);
                else if (inB(cx, cz - 1) && inB(cx, cz + 1))
                    ceilSag[id] = 0.5f * (ceilSag[I(cx, cz - 1)] + ceilSag[I(cx, cz + 1)]);
            }

        // ---------- 7. narrow passages (claustrophobia) ----------
        const int ex[4] = { 1, -1, 0, 0 }, ez[4] = { 0, 0, 1, -1 };
        for (int cz = 0; cz < GH; ++cz)
            for (int cx = 0; cx < GW; ++cx)
            {
                int id = I(cx, cz);
                if (!open[id] || isRoomCell(cx, cz) || ramp[id] != 0) continue;
                if ((int)(rng() % 100) >= 13) continue;
                narrow[id] = 1; ++narrowCount;
                float x0 = cx * CS, z0 = cz * CS, x1 = x0 + CS, z1 = z0 + CS;
                float depth = (CS - NARROW_GAP) * 0.5f;       // 1.1 m each side
                bool horiz = (cx & 1) == 0;
                if (horiz)
                {
                    Rect a = { x0, z0, x1, z0 + depth };
                    Rect b = { x0, z1 - depth, x1, z1 };
                    blockers.push_back(a); blockers.push_back(b);
                    addStubBox(sceneVerts, a, cellH[id]);
                    addStubBox(sceneVerts, b, cellH[id]);
                }
                else
                {
                    Rect a = { x0, z0, x0 + depth, z1 };
                    Rect b = { x1 - depth, z0, x1, z1 };
                    blockers.push_back(a); blockers.push_back(b);
                    addStubBox(sceneVerts, a, cellH[id]);
                    addStubBox(sceneVerts, b, cellH[id]);
                }
            }

        // ---------- 8. lamps: steady / breathing / stutter / dead ----------
        float maxH = 0.0f;
        for (size_t k = 0; k < openIds.size(); ++k)
            if (cellH[openIds[k]] > maxH) maxH = cellH[openIds[k]];
        topY = maxH + RH + 0.3f;

        for (size_t k = 0; k < roomIds.size(); ++k)
        {
            int id = roomIds[k];
            int cx = id % GW, cz = id / GW;
            // sparse grid: only every other room row AND column gets a lamp,
            // so fixtures sit ~16 m apart instead of flooding every corner
            bool cand = (((cx >> 1) & 1) == 0) && (((cz >> 1) & 1) == 0);
            if (!cand) continue;
            int r = (int)(rng() % 100);
            if (r < 16) continue;                // DEAD room: no fixture at all
            fixture[id] = 1;
            Light L;
            centerOf(id, L.x, L.z);
            L.y = cellH[id] + RH + ceilSag[id] - 0.14f;
            L.base = 1.0f;
            L.broken = (r >= 16 && r < 34) ? 1.0f : 0.0f;   // stutter
            L.pulse  = (r >= 34 && r < 55) ? 1.0f : 0.0f;   // slow breathe
            L.phase = (float)(rng() % 628) / 100.0f;
            lights.push_back(L);
        }

        // ---------- 9. main meshes ----------
        for (int cz = 0; cz < GH; ++cz)
            for (int cx = 0; cx < GW; ++cx)
            {
                int id = I(cx, cz);
                if (!open[id]) continue;
                float x0 = cx * CS, z0 = cz * CS, x1 = x0 + CS, z1 = z0 + CS;
                float h0 = cornerH(cx, cz, 0), h1 = cornerH(cx, cz, 1);
                float h2 = cornerH(cx, cz, 2), h3 = cornerH(cx, cz, 3);
                float c0 = h0 + RH + ceilSag[id], c1 = h1 + RH + ceilSag[id];
                float c2 = h2 + RH + ceilSag[id], c3 = h3 + RH + ceilSag[id];

                addQuad(sceneVerts, x0, h0, z0, x1, h1, z0, x1, h2, z1, x0, h3, z1, 0.0f, +1);
                addQuad(sceneVerts, x0, c0, z0, x1, c1, z0, x1, c2, z1, x0, c3, z1, 1.0f, -1);
                if (fixture[id])
                {
                    float fy = cellH[id] + RH + ceilSag[id] - 0.03f;
                    float ia = 1.0f, ib = CS - 1.0f;
                    pushV(sceneVerts, x0 + ia, fy, z0 + ia, 0, -1, 0, 3.0f);
                    pushV(sceneVerts, x0 + ia, fy, z0 + ib, 0, -1, 0, 3.0f);
                    pushV(sceneVerts, x1 - ib, fy, z1 - ia, 0, -1, 0, 3.0f);
                    pushV(sceneVerts, x0 + ia, fy, z0 + ib, 0, -1, 0, 3.0f);
                    pushV(sceneVerts, x1 - ib, fy, z1 - ia, 0, -1, 0, 3.0f);
                    pushV(sceneVerts, x1 - ib, fy, z0 + ib, 0, -1, 0, 3.0f);
                }
                for (int d = 0; d < 4; ++d)
                {
                    if (cellOpen(cx + ex[d], cz + ez[d])) continue;
                    // wall face sits on the edge toward the closed neighbour,
                    // its normal must point BACK into the open cell (lit side)
                    if (d == 0)      addWallX(sceneVerts, x1, h1, h2, z0, z1, -1, topY);
                    else if (d == 1) addWallX(sceneVerts, x0, h0, h3, z0, z1, +1, topY);
                    else if (d == 2) addWallZ(sceneVerts, z1, h2, h3, x0, x1, -1, topY);
                    else             addWallZ(sceneVerts, z0, h0, h1, x0, x1, +1, topY);
                }
                pushM(mapVerts, x0, z0, 0.0f); pushM(mapVerts, x1, z0, 0.0f); pushM(mapVerts, x1, z1, 0.0f);
                pushM(mapVerts, x0, z0, 0.0f); pushM(mapVerts, x1, z1, 0.0f); pushM(mapVerts, x0, z1, 0.0f);
            }
        for (int cz = 0; cz < GH; ++cz)
            for (int cx = 0; cx < GW; ++cx)
            {
                if (open[I(cx, cz)]) continue;
                bool nearOpen = cellOpen(cx - 1, cz) || cellOpen(cx + 1, cz) ||
                                cellOpen(cx, cz - 1) || cellOpen(cx, cz + 1);
                if (!nearOpen) continue;
                float x0 = cx * CS, z0 = cz * CS, x1 = x0 + CS, z1 = z0 + CS;
                pushM(mapVerts, x0, z0, 1.0f); pushM(mapVerts, x1, z0, 1.0f); pushM(mapVerts, x1, z1, 1.0f);
                pushM(mapVerts, x0, z0, 1.0f); pushM(mapVerts, x1, z1, 1.0f); pushM(mapVerts, x0, z1, 1.0f);
            }
    }

private:
    static void pushV(std::vector<float>& v,
                      float px, float py, float pz,
                      float nx, float ny, float nz, float m)
    {
        v.push_back(px); v.push_back(py); v.push_back(pz);
        v.push_back(nx); v.push_back(ny); v.push_back(nz);
        v.push_back(m);
    }
    static void pushM(std::vector<float>& v, float px, float pz, float m)
    {
        v.push_back(px); v.push_back(pz); v.push_back(m);
    }

    static void addQuad(std::vector<float>& v,
                        float ax, float ay, float az, float bx, float by, float bz,
                        float cx, float cy, float cz, float dx, float dy, float dz,
                        float mat, int upHint)
    {
        float e1x = bx - ax, e1y = by - ay, e1z = bz - az;
        float e2x = dx - ax, e2y = dy - ay, e2z = dz - az;
        float nx = e1y * e2z - e1z * e2y;
        float ny = e1z * e2x - e1x * e2z;
        float nz = e1x * e2y - e1y * e2x;
        float len = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (len < 1e-6f) { nx = 0; ny = (float)upHint; nz = 0; len = 1; }
        nx /= len; ny /= len; nz /= len;
        if (upHint > 0 && ny < 0) { nx = -nx; ny = -ny; nz = -nz; }
        if (upHint < 0 && ny > 0) { nx = -nx; ny = -ny; nz = -nz; }
        pushV(v, ax, ay, az, nx, ny, nz, mat);
        pushV(v, bx, by, bz, nx, ny, nz, mat);
        pushV(v, cx, cy, cz, nx, ny, nz, mat);
        pushV(v, ax, ay, az, nx, ny, nz, mat);
        pushV(v, cx, cy, cz, nx, ny, nz, mat);
        pushV(v, dx, dy, dz, nx, ny, nz, mat);
    }

    static void addWallX(std::vector<float>& v, float x, float h0, float h1,
                         float z0, float z1, int dir, float top)
    {
        float yb = (h0 < h1 ? h0 : h1) - 0.06f;
        pushV(v, x, yb, z0, (float)dir, 0, 0, 2.0f);
        pushV(v, x, yb, z1, (float)dir, 0, 0, 2.0f);
        pushV(v, x, top, z1, (float)dir, 0, 0, 2.0f);
        pushV(v, x, yb, z0, (float)dir, 0, 0, 2.0f);
        pushV(v, x, top, z1, (float)dir, 0, 0, 2.0f);
        pushV(v, x, top, z0, (float)dir, 0, 0, 2.0f);
    }
    static void addWallZ(std::vector<float>& v, float z, float h0, float h1,
                         float x0, float x1, int dir, float top)
    {
        float yb = (h0 < h1 ? h0 : h1) - 0.06f;
        pushV(v, x0, yb, z, 0, 0, (float)dir, 2.0f);
        pushV(v, x1, yb, z, 0, 0, (float)dir, 2.0f);
        pushV(v, x1, top, z, 0, 0, (float)dir, 2.0f);
        pushV(v, x0, yb, z, 0, 0, (float)dir, 2.0f);
        pushV(v, x1, top, z, 0, 0, (float)dir, 2.0f);
        pushV(v, x0, top, z, 0, 0, (float)dir, 2.0f);
    }

    // solid stub box (wall material) filling one side of a pinched corridor;
    // explicit outward normals, faces: -X, +X, gapZ, top
    static void addStubBox(std::vector<float>& v, const Rect& b, float floorH)
    {
        float y0 = floorH - 0.06f, y1 = floorH + RH + 0.08f;
        // west face (-X) and east face (+X)
        for (int f = 0; f < 2; ++f)
        {
            float x = f ? b.x1 : b.x0;
            float n = f ? 1.0f : -1.0f;
            pushV(v, x, y0, b.z0, n, 0, 0, 2.0f); pushV(v, x, y0, b.z1, n, 0, 0, 2.0f);
            pushV(v, x, y1, b.z1, n, 0, 0, 2.0f); pushV(v, x, y0, b.z0, n, 0, 0, 2.0f);
            pushV(v, x, y1, b.z1, n, 0, 0, 2.0f); pushV(v, x, y1, b.z0, n, 0, 0, 2.0f);
        }
        // north (z0, normal -Z) and south (z1, normal +Z) faces
        pushV(v, b.x0, y0, b.z0, 0, 0, -1, 2.0f); pushV(v, b.x1, y0, b.z0, 0, 0, -1, 2.0f);
        pushV(v, b.x1, y1, b.z0, 0, 0, -1, 2.0f); pushV(v, b.x0, y0, b.z0, 0, 0, -1, 2.0f);
        pushV(v, b.x1, y1, b.z0, 0, 0, -1, 2.0f); pushV(v, b.x0, y1, b.z0, 0, 0, -1, 2.0f);
        pushV(v, b.x1, y0, b.z1, 0, 0, 1, 2.0f); pushV(v, b.x0, y0, b.z1, 0, 0, 1, 2.0f);
        pushV(v, b.x0, y1, b.z1, 0, 0, 1, 2.0f); pushV(v, b.x1, y0, b.z1, 0, 0, 1, 2.0f);
        pushV(v, b.x0, y1, b.z1, 0, 0, 1, 2.0f); pushV(v, b.x1, y1, b.z1, 0, 0, 1, 2.0f);
        // top (+Y)
        pushV(v, b.x0, y1, b.z0, 0, 1, 0, 2.0f); pushV(v, b.x1, y1, b.z0, 0, 1, 0, 2.0f);
        pushV(v, b.x1, y1, b.z1, 0, 1, 0, 2.0f); pushV(v, b.x0, y1, b.z0, 0, 1, 0, 2.0f);
        pushV(v, b.x1, y1, b.z1, 0, 1, 0, 2.0f); pushV(v, b.x0, y1, b.z1, 0, 1, 0, 2.0f);
    }
};

} // namespace bkr
#endif // LEVEL_H
