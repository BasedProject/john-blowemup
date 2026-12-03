// navmesh.h  (stb-style)
// In exactly one .cpp, before including this header:
//   #include "CDT.h"
//   #include "clipper2/clipper.h"
//   #define NAVMESH_IMPLEMENTATION
//   #include "navmesh.h"
// Define NAVMESH_WITH_BOX2D (and include box2d first) to enable the Box2D adapter.

#ifndef NAVMESH_H
#define NAVMESH_H

#include <cstdint>
#include <vector>

struct NavVec2 { float x, y; };
struct NavRect { NavVec2 min, max; };
typedef std::vector<NavVec2> NavPolygon;

struct NavTri {
    int     v[3];   // vertex indices, edge i = v[i] -> v[(i+1)%3]
    int     n[3];   // neighbor across edge i, -1 = boundary
    NavVec2 centroid;
};

struct Navmesh {
    std::vector<NavVec2> verts;
    std::vector<NavTri>  tris;
    NavRect              bounds;
};

struct NavmeshOptions {
    float agent_radius     = 0.5f;    // obstacles inflated by this
    float cell_size        = 1.0f;    // Steiner grid spacing: main granularity knob
    float simplify_epsilon = 0.0f;    // outline simplification tolerance, 0 = off
    bool  rounded_offset   = true;    // round vs. mitred inflation
    float precision        = 1000.0f; // Clipper2 integer units per world unit
};

// obstacles: closed polygons (any winding) in world space
bool navmesh_build(Navmesh& out, const std::vector<NavPolygon>& obstacles,
                   NavRect area, const NavmeshOptions& opt);

// triangle index containing p, or -1
int navmesh_locate(const Navmesh& m, NavVec2 p);

// path from -> to, including both endpoints. returns false if either point is
// off the mesh or unreachable.
bool navmesh_find_path(const Navmesh& m, NavVec2 from, NavVec2 to,
                       std::vector<NavVec2>& path);

#ifdef NAVMESH_WITH_BOX2D
#include "box2d/types.h"
// Collects outlines of static polygon/circle shapes intersecting the area.
bool navmesh_collect_obstacles_box2d(b2WorldId world, NavRect area,
                                     std::vector<NavPolygon>& out,
                                     uint64_t category_mask = UINT64_MAX);
#endif

#endif // NAVMESH_H

// ============================================================================
#ifdef NAVMESH_IMPLEMENTATION
#ifndef NAVMESH_IMPLEMENTATION_DONE
#define NAVMESH_IMPLEMENTATION_DONE

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <queue>
#include <unordered_map>
#include <utility>

#include "CDT.h"
#include "clipper2/clipper.h"

namespace navmesh_detail {

inline NavVec2 operator-(NavVec2 a, NavVec2 b) { return {a.x - b.x, a.y - b.y}; }
inline NavVec2 operator+(NavVec2 a, NavVec2 b) { return {a.x + b.x, a.y + b.y}; }
inline NavVec2 operator*(NavVec2 a, float s)   { return {a.x * s, a.y * s}; }
inline float   cross(NavVec2 a, NavVec2 b)     { return a.x * b.y - a.y * b.x; }
inline float   dist2(NavVec2 a, NavVec2 b)     { NavVec2 d = a - b; return d.x * d.x + d.y * d.y; }
inline float   dist(NavVec2 a, NavVec2 b)      { return std::sqrt(dist2(a, b)); }
inline bool    vequal(NavVec2 a, NavVec2 b)    { return dist2(a, b) < 1e-10f; }

// Funnel convention (Mononen): sign of this tells which side c lies on relative to a->b.
inline float triarea2(NavVec2 a, NavVec2 b, NavVec2 c) {
    float ax = b.x - a.x, ay = b.y - a.y;
    float bx = c.x - a.x, by = c.y - a.y;
    return bx * ay - ax * by;
}

// even-odd containment over all rings (outer rings and holes)
bool point_in_rings(const std::vector<NavPolygon>& rings, NavVec2 p) {
    bool in = false;
    for (const auto& r : rings) {
        size_t n = r.size();
        for (size_t i = 0, j = n - 1; i < n; j = i++) {
            const NavVec2& a = r[i];
            const NavVec2& b = r[j];
            if ((a.y > p.y) != (b.y > p.y) &&
                p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)
                in = !in;
        }
    }
    return in;
}

float dist_point_segment(NavVec2 p, NavVec2 a, NavVec2 b) {
    NavVec2 ab = b - a, ap = p - a;
    float len2 = ab.x * ab.x + ab.y * ab.y;
    float t = len2 > 0.f ? std::clamp((ap.x * ab.x + ap.y * ab.y) / len2, 0.f, 1.f) : 0.f;
    return dist(p, a + ab * t);
}

float min_dist_to_rings(const std::vector<NavPolygon>& rings, NavVec2 p) {
    float best = std::numeric_limits<float>::max();
    for (const auto& r : rings) {
        size_t n = r.size();
        for (size_t i = 0; i < n; i++)
            best = std::min(best, dist_point_segment(p, r[i], r[(i + 1) % n]));
    }
    return best;
}

// Thin wrapper so the CDT dependency lives in one place.
// Assumes CDT keeps input vertex order for segs indices; verify for your CDT version.
bool triangulate_cdt(const std::vector<NavVec2>& pts,
                     const std::vector<std::pair<int, int>>& segs,
                     std::vector<NavVec2>& outVerts,
                     std::vector<std::array<int, 3>>& outTris) {
    CDT::Triangulation<double> cdt;

    std::vector<CDT::V2d<double>> cv;
    cv.reserve(pts.size());
    for (const auto& p : pts)
        cv.push_back(CDT::V2d<double>{p.x, p.y});
    cdt.insertVertices(cv);

    std::vector<CDT::Edge> edges;
    edges.reserve(segs.size());
    for (const auto& s : segs)
        edges.emplace_back(s.first, s.second);
    cdt.insertEdges(edges);
    cdt.eraseSuperTriangle();

    outVerts.clear();
    for (const auto& v : cdt.vertices)
        outVerts.push_back(NavVec2{(float)v.x, (float)v.y});

    outTris.clear();
    for (const auto& t : cdt.triangles)
        outTris.push_back({(int)t.vertices[0], (int)t.vertices[1], (int)t.vertices[2]});

    return !outTris.empty();
}

} // namespace navmesh_detail

using namespace navmesh_detail;

// Returns the index of the walkable triangle whose centroid is closest to p.
// Used when a point is off the mesh (inside an inflated obstacle, or just outside it).
int navmesh_nearest(const Navmesh& m, NavVec2 p) {
    int best = -1;
    float best_d2 = std::numeric_limits<float>::max();
    for (int i = 0; i < (int)m.tris.size(); i++) {
        float d2 = dist2(p, m.tris[i].centroid);
        if (d2 < best_d2) { best_d2 = d2; best = i; }
    }
    return best;
}

bool navmesh_build(Navmesh& out, const std::vector<NavPolygon>& obstacles,
                   NavRect area, const NavmeshOptions& opt) {
    using namespace Clipper2Lib;
    const double S = opt.precision;

    auto toPath = [&](const NavPolygon& p) {
        Path64 path;
        path.reserve(p.size());
        for (const auto& v : p)
            path.push_back(Point64((int64_t)std::llround(v.x * S), (int64_t)std::llround(v.y * S)));
        return path;
    };

    // 1. Area minus inflated obstacles => walkable rings (outer + holes).
    Paths64 subject;
    subject.push_back(toPath({{area.min.x, area.min.y}, {area.max.x, area.min.y},
                              {area.max.x, area.max.y}, {area.min.x, area.max.y}}));

    Paths64 obs;
    for (const auto& o : obstacles)
        if (o.size() >= 3) obs.push_back(toPath(o));

    if (opt.agent_radius > 0.f && !obs.empty()) {
        JoinType jt = opt.rounded_offset ? JoinType::Round : JoinType::Miter;
        obs = InflatePaths(obs, opt.agent_radius * S, jt, EndType::Polygon, 2.0, 0.0);
    }
    Paths64 walk = Difference(subject, obs, FillRule::NonZero);
    if (opt.simplify_epsilon > 0.f)
        walk = SimplifyPaths(walk, opt.simplify_epsilon * S);

    std::vector<NavPolygon> rings;
    for (const auto& p : walk) {
        if (p.size() < 3) continue;
        NavPolygon r;
        r.reserve(p.size());
        for (const auto& q : p) r.push_back({(float)(q.x / S), (float)(q.y / S)});
        rings.push_back(std::move(r));
    }
    if (rings.empty()) return false;

    // 2. Input points (ring vertices + Steiner grid), deduplicated, and segments.
    std::vector<NavVec2> pts;
    std::map<std::pair<long long, long long>, int> idx;
    auto addPoint = [&](NavVec2 p) {
        auto key = std::make_pair((long long)std::llround(p.x * 1e5), (long long)std::llround(p.y * 1e5));
        auto it = idx.find(key);
        if (it != idx.end()) return it->second;
        int i = (int)pts.size();
        pts.push_back(p);
        idx.emplace(key, i);
        return i;
    };

    std::vector<std::pair<int, int>> segs;
    for (const auto& r : rings) {
        size_t n = r.size();
        for (size_t i = 0; i < n; i++) {
            int a = addPoint(r[i]);
            int b = addPoint(r[(i + 1) % n]);
            if (a != b) segs.emplace_back(a, b);
        }
    }

    // Steiner points: granularity knob. Keep them away from boundaries to avoid slivers.
    const float h = opt.cell_size;
    if (h > 0.f) {
        for (float y = area.min.y + h * 0.5f; y < area.max.y; y += h)
            for (float x = area.min.x + h * 0.5f; x < area.max.x; x += h) {
                NavVec2 p{x, y};
                if (!point_in_rings(rings, p)) continue;
                if (min_dist_to_rings(rings, p) < h * 0.5f) continue;
                addPoint(p);
            }
    }

    // 3. Constrained Delaunay triangulation.
    std::vector<NavVec2> cdtVerts;
    std::vector<std::array<int, 3>> cdtTris;
    if (!triangulate_cdt(pts, segs, cdtVerts, cdtTris)) return false;

    // 4. Keep triangles whose centroid is walkable.
    out.verts = cdtVerts;
    out.bounds = area;
    out.tris.clear();
    for (const auto& t : cdtTris) {
        NavVec2 a = cdtVerts[t[0]], b = cdtVerts[t[1]], c = cdtVerts[t[2]];
        if (std::fabs(cross(b - a, c - a)) < 1e-9f) continue;   // degenerate
        NavVec2 cen{(a.x + b.x + c.x) / 3.f, (a.y + b.y + c.y) / 3.f};
        if (!point_in_rings(rings, cen)) continue;
        NavTri nt;
        nt.v[0] = t[0]; nt.v[1] = t[1]; nt.v[2] = t[2];
        nt.n[0] = nt.n[1] = nt.n[2] = -1;
        nt.centroid = cen;
        out.tris.push_back(nt);
    }

    // 5. Adjacency via shared edges.
    std::unordered_map<uint64_t, std::pair<int, int>> edgeMap;
    for (int ti = 0; ti < (int)out.tris.size(); ti++) {
        for (int e = 0; e < 3; e++) {
            int a = out.tris[ti].v[e], b = out.tris[ti].v[(e + 1) % 3];
            uint64_t key = ((uint64_t)std::min(a, b) << 32) | (uint32_t)std::max(a, b);
            auto it = edgeMap.find(key);
            if (it == edgeMap.end()) {
                edgeMap.emplace(key, std::make_pair(ti, e));
            } else {
                int tj = it->second.first, ej = it->second.second;
                out.tris[ti].n[e] = tj;
                out.tris[tj].n[ej] = ti;
            }
        }
    }
    return !out.tris.empty();
}

int navmesh_locate(const Navmesh& m, NavVec2 p) {
    for (int i = 0; i < (int)m.tris.size(); i++) {
        const NavTri& t = m.tris[i];
        NavVec2 a = m.verts[t.v[0]], b = m.verts[t.v[1]], c = m.verts[t.v[2]];
        float d1 = cross(b - a, p - a);
        float d2 = cross(c - b, p - b);
        float d3 = cross(a - c, p - c);
        bool hasNeg = d1 < 0 || d2 < 0 || d3 < 0;
        bool hasPos = d1 > 0 || d2 > 0 || d3 > 0;
        if (!(hasNeg && hasPos)) return i;
    }
    return -1;
}

bool navmesh_find_path(const Navmesh& m, NavVec2 from, NavVec2 to,
                       std::vector<NavVec2>& path) {
    path.clear();
    int sa = navmesh_locate(m, from);
    if (sa < 0) { sa = navmesh_nearest(m, from); if (sa < 0) return false; from = m.tris[sa].centroid; }
    int ga = navmesh_locate(m, to);
    if (ga < 0) { ga = navmesh_nearest(m, to); if (ga < 0) return false; to = m.tris[ga].centroid; }
    if (sa < 0 || ga < 0) return false;
    if (sa == ga) { path = {from, to}; return true; }

    // A* over triangles. Cost = centroid distance, heuristic = distance to goal centroid.
    const size_t N = m.tris.size();
    const float INF = std::numeric_limits<float>::max();
    std::vector<float> g(N, INF);
    std::vector<int>   parent(N, -1), viaEdge(N, -1);
    std::vector<char>  closed(N, 0);
    NavVec2 goalC = m.tris[ga].centroid;

    using QE = std::pair<float, int>;
    std::priority_queue<QE, std::vector<QE>, std::greater<QE>> open;
    g[sa] = 0.f;
    open.push({dist(m.tris[sa].centroid, goalC), sa});

    while (!open.empty()) {
        int cur = open.top().second;
        open.pop();
        if (cur == ga) break;
        if (closed[cur]) continue;
        closed[cur] = 1;
        for (int e = 0; e < 3; e++) {
            int nb = m.tris[cur].n[e];
            if (nb < 0 || closed[nb]) continue;
            float ng = g[cur] + dist(m.tris[cur].centroid, m.tris[nb].centroid);
            if (ng < g[nb]) {
                g[nb] = ng;
                parent[nb] = cur;
                viaEdge[nb] = e;
                open.push({ng + dist(m.tris[nb].centroid, goalC), nb});
            }
        }
    }
    if (ga != sa && parent[ga] < 0) return false;

    // Triangle chain start -> goal.
    std::vector<int> chain;
    for (int t = ga; t != -1; t = parent[t]) chain.push_back(t);
    std::reverse(chain.begin(), chain.end());

    // Portals: shared edge between consecutive triangles, oriented left/right of travel.
    struct Portal { NavVec2 l, r; };
    std::vector<Portal> portals;
    portals.push_back({from, from});
    for (size_t j = 1; j < chain.size(); j++) {
        int a = chain[j - 1], b = chain[j];
        int e = viaEdge[b];
        NavVec2 p = m.verts[m.tris[a].v[e]];
        NavVec2 q = m.verts[m.tris[a].v[(e + 1) % 3]];
        NavVec2 dir = m.tris[b].centroid - m.tris[a].centroid;
        NavVec2 mid = (p + q) * 0.5f;
        if (cross(dir, p - mid) > 0.f) portals.push_back({p, q});
        else                           portals.push_back({q, p});
    }
    portals.push_back({to, to});

    // Simple stupid funnel algorithm.
    path.push_back(from);
    NavVec2 apex = from, left = portals[0].l, right = portals[0].r;
    size_t apexIdx = 0, leftIdx = 0, rightIdx = 0;

    for (size_t i = 1; i < portals.size(); i++) {
        NavVec2 pl = portals[i].l, pr = portals[i].r;

        // right side
        if (triarea2(apex, right, pr) <= 0.f) {
            if (vequal(apex, right) || triarea2(apex, left, pr) > 0.f) {
                right = pr; rightIdx = i;
            } else {
                path.push_back(left);
                apex = left; apexIdx = leftIdx;
                left = right = apex; leftIdx = rightIdx = apexIdx;
                i = apexIdx;
                continue;
            }
        }

        // left side
        if (triarea2(apex, left, pl) >= 0.f) {
            if (vequal(apex, left) || triarea2(apex, right, pl) < 0.f) {
                left = pl; leftIdx = i;
            } else {
                path.push_back(right);
                apex = right; apexIdx = rightIdx;
                left = right = apex; leftIdx = rightIdx = apexIdx;
                i = apexIdx;
                continue;
            }
        }
    }

    if (!vequal(path.back(), to)) path.push_back(to);
    return true;
}

#ifdef NAVMESH_WITH_BOX2D
#include "box2d/box2d.h"

namespace navmesh_detail {

struct Box2DCollectCtx {
    std::vector<NavPolygon>* soup;
    uint64_t                 mask;
};

static bool box2d_collect_cb(b2ShapeId shapeId, void* context) {
    auto* ctx = static_cast<Box2DCollectCtx*>(context);

    b2BodyId body = b2Shape_GetBody(shapeId);
    if (b2Body_GetType(body) != b2_staticBody) return true;
    if (!(b2Shape_GetFilter(shapeId).categoryBits & ctx->mask)) return true;

    switch (b2Shape_GetType(shapeId)) {
    case b2_polygonShape: {
        b2Polygon p = b2Shape_GetPolygon(shapeId);   // vertices are body-local
        NavPolygon poly;
        poly.reserve(p.count);
        for (int i = 0; i < p.count; i++) {
            b2Vec2 w = b2Body_GetWorldPoint(body, p.vertices[i]);
            poly.push_back({w.x, w.y});
        }
        ctx->soup->push_back(poly);
        break;
    }
    case b2_circleShape: {
        b2Circle c = b2Shape_GetCircle(shapeId);
        b2Vec2 w = b2Body_GetWorldPoint(body, c.center);
        const int SEG = 16;
        NavPolygon poly;
        for (int i = 0; i < SEG; i++) {
            float a = 2.f * 3.14159265f * i / SEG;
            poly.push_back({w.x + c.radius * std::cos(a), w.y + c.radius * std::sin(a)});
        }
        ctx->soup->push_back(poly);
        break;
    }
    default:
        // segments, chain shapes, capsules: not handled yet
        break;
    }
    return true;
}

} // namespace navmesh_detail

bool navmesh_collect_obstacles_box2d(b2WorldId world, NavRect area,
                                     std::vector<NavPolygon>& out,
                                     uint64_t category_mask) {
    using namespace navmesh_detail;
    using K = std::pair<long long, long long>;
    auto qkey = [](NavVec2 p) {
        return K{(long long)std::llround(p.x * 1e4), (long long)std::llround(p.y * 1e4)};
    };

    // 1. Query the world for everything overlapping the area.
    std::vector<NavPolygon> soup;
    Box2DCollectCtx ctx{&soup, category_mask};
    b2AABB aabb;
    aabb.lowerBound = {area.min.x, area.min.y};
    aabb.upperBound = {area.max.x, area.max.y};
    b2World_OverlapAABB(world, aabb, b2DefaultQueryFilter(), box2d_collect_cb, &ctx);

    // 2. Undirected edge counts: edges used once form the outline of the solid union.
    auto undirected = [](K a, K b) { return a < b ? std::make_pair(a, b) : std::make_pair(b, a); };
    std::map<std::pair<K, K>, int> count;
    for (const auto& poly : soup) {
        size_t n = poly.size();
        for (size_t i = 0; i < n; i++)
            count[undirected(qkey(poly[i]), qkey(poly[(i + 1) % n]))]++;
    }

    // 3. Keep boundary edges with their original direction, index them by start vertex.
    std::vector<std::pair<NavVec2, NavVec2>> bedges;
    std::map<K, std::vector<int>> outgoing;
    for (const auto& poly : soup) {
        size_t n = poly.size();
        for (size_t i = 0; i < n; i++) {
            NavVec2 a = poly[i], b = poly[(i + 1) % n];
            if (count[undirected(qkey(a), qkey(b))] != 1) continue;
            outgoing[qkey(a)].push_back((int)bedges.size());
            bedges.push_back({a, b});
        }
    }

    // 4. Chain boundary edges into loops.
    std::vector<char> used(bedges.size(), 0);
    out.clear();
    for (int start = 0; start < (int)bedges.size(); start++) {
        if (used[start]) continue;
        NavPolygon loop;
        int cur = start;
        while (true) {
            used[cur] = 1;
            loop.push_back(bedges[cur].first);
            int next = -1;
            for (int j : outgoing[qkey(bedges[cur].second)])
                if (!used[j]) { next = j; break; }
            if (next < 0) break;
            cur = next;
        }
        if (loop.size() >= 3) out.push_back(loop);
    }

    // 5. Keep loops whose bounding box overlaps the area. Testing vertices instead
    //    would drop a large obstacle that encloses the area but has no vertex inside it.
    out.erase(std::remove_if(out.begin(), out.end(), [&](const NavPolygon& p) {
        float minx = p[0].x, maxx = p[0].x, miny = p[0].y, maxy = p[0].y;
        for (const auto& v : p) {
            minx = std::min(minx, v.x); maxx = std::max(maxx, v.x);
            miny = std::min(miny, v.y); maxy = std::max(maxy, v.y);
        }
        return maxx < area.min.x || minx > area.max.x ||
               maxy < area.min.y || miny > area.max.y;
    }), out.end());

    return !out.empty();
}
#endif // NAVMESH_WITH_BOX2D

#endif // NAVMESH_IMPLEMENTATION_DONE
#endif // NAVMESH_IMPLEMENTATION
