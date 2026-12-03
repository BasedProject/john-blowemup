/* fog-of-war.h - CPU visibility-polygon fog of war for raylib + Box2D v3 (stb-style)
 *
 * USAGE
 *   In exactly ONE translation unit:
 *       #define FOG_OF_WAR_IMPLEMENTATION
 *       #include "fog-of-war.h"
 *   Everywhere else just #include "fog-of-war.h".
 *
 *   Each frame, inside BeginMode2D(camera) and AFTER drawing the world (and
 *   anything that should be hidden by fog), but BEFORE drawing things that
 *   must stay visible (the player, the HUD):
 *
 *       BeginMode2D(camera);
 *           ...draw world...
 *           fog_of_war_draw(world, camera, b2Body_GetPosition(player), 0.0f, BLACK);
 *           ...draw player...
 *       EndMode2D();
 *
 * WHAT COUNTS AS A WALL
 *   Every polygon shape in the world (this is what b2MakeBox / your
 *   box2d_easy_rect create). Circles, capsules and everything else are
 *   ignored: they neither block vision nor cast shadows. Rotated and moving
 *   polygons are fine, the edges are re-read from Box2D every frame.
 *
 * VISION
 *   Vision starts at the `viewer` position you pass in (normally the player's
 *   body position). vision_radius <= 0 means unlimited (the whole screen);
 *   otherwise anything farther than vision_radius is fogged too.
 *   The result is binary: a point is either visible or covered by fog_color.
 *   Use an opaque fog_color for hard fog, an alpha < 255 for dimming.
 *
 * ASSUMPTIONS
 *   Box2D space and the space you draw in are the same space, and the viewer
 *   is on screen. Walls are looked up within one screen-width of the viewer
 *   in every direction (derived from camera.zoom and the window size only),
 *   so camera offset, lag, rotation or an extra y-flip cannot hide walls.
 *   Backface culling is turned off while drawing the fog, so triangle
 *   winding does not matter.
 *
 * BOX2D VERSIONS
 *   v3.0.x and v3.1.x: out of the box. v3.2 (non-large-world build): detected
 *   automatically via B2_VERSION_MAJOR.
 *
 * COST
 *   About 2 rays per visible wall vertex. Back-facing edges are skipped and
 *   edges are bucketed by the angle they cover, so a ray only tests the few
 *   edges in its own direction. A wall polygon that contains the viewer is
 *   ignored (you see out of it).
 */

#ifndef FOG_OF_WAR_H
#define FOG_OF_WAR_H

#include "box2d/box2d.h"
#include "raylib.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Draw the fog. Call between BeginMode2D(camera) and EndMode2D().
 * viewer: where vision starts, in Box2D/world coordinates. Pass the player's
 *         position, e.g. b2Body_GetPosition(player_body). It does not have
 *         to be at the centre of the screen or equal to camera.target.
 * camera: only camera.zoom is used (to know how much world fits on screen).
 *         Its target/offset/rotation are ignored on purpose, so it does not
 *         matter how you flip or move the view (Camera2D, rlScalef, ...). */
void fog_of_war_draw(b2WorldId world, Camera2D camera, b2Vec2 viewer, float vision_radius, Color fog_color);

/* Debug aid: call right after fog_of_war_draw(), in the same camera mode.
 * Draws every wall edge the fog used this frame (wall_color) and the outline
 * of the visibility polygon (view_color). A wall that casts no shadow but has
 * no outline here never reached the algorithm; one that has an outline but
 * still casts no shadow points at the fog maths. */
void fog_of_war_draw_debug(Color wall_color, Color view_color);

/* Number of wall edges (not counting the screen boundary) used last frame. */
int fog_of_war_wall_edge_count(void);

/* Free the internal scratch buffers (optional, call at exit). */
void fog_of_war_shutdown(void);

#ifdef __cplusplus
}
#endif

#endif /* FOG_OF_WAR_H */


/* ========================================================================== *
 *                              IMPLEMENTATION                                *
 * ========================================================================== */
#ifdef FOG_OF_WAR_IMPLEMENTATION
#ifndef FOG_OF_WAR_IMPLEMENTATION_DONE
#define FOG_OF_WAR_IMPLEMENTATION_DONE

#include <math.h>
#include <stdlib.h>
#include "rlgl.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FOG__PI         3.14159265358979323846
#define FOG__TWO_PI     (2.0 * FOG__PI)
#define FOG__RAY_EPS    1e-4    /* angular offset of the two rays cast past each vertex */
#define FOG__U_EPS      1e-9    /* slack on segment ends; must stay far below RAY_EPS * distance */
#define FOG__MAX_POLY   8       /* Box2D polygons never exceed 8 vertices (name differs per version) */
#define FOG__MAX_PASSES 8       /* refinement passes for crossing walls */
#define FOG__CIRCLE_N   64      /* boundary polygon sides when vision_radius is set */
#define FOG__BUCKETS    512     /* angular buckets used to speed up ray casts */

typedef struct { double ax, ay, bx, by; int b0, nb; } FogEdge;   /* b0/nb: first bucket, bucket count */
typedef struct { double x, y; }                       FogVertex;
typedef struct { double angle, x, y; int edge; }      FogHit;     /* edge: index of the edge that was hit */
typedef struct { double ox, oy; }                     FogViewer;

static FogEdge   *fog__edges;
static int        fog__edge_count, fog__edge_cap;
static FogVertex *fog__verts;
static int        fog__vert_count, fog__vert_cap;
static FogHit    *fog__hits;
static int        fog__hit_count, fog__hit_cap;
static int        fog__bstart[FOG__BUCKETS + 1];
static int       *fog__bitems;
static int        fog__bitem_cap;
static int        fog__wall_edges;   /* edges that came from Box2D, before the boundary was added */

static void fog__push_edge(double ax, double ay, double bx, double by) {
    if (fog__edge_count == fog__edge_cap) {
        int cap = fog__edge_cap ? fog__edge_cap * 2 : 256;
        FogEdge *p = (FogEdge *)realloc(fog__edges, (size_t)cap * sizeof(FogEdge));
        if (!p) return;
        fog__edges = p;
        fog__edge_cap = cap;
    }
    FogEdge *e = &fog__edges[fog__edge_count++];
    e->ax = ax; e->ay = ay; e->bx = bx; e->by = by; e->b0 = 0; e->nb = 0;
}

static void fog__push_vertex(double x, double y) {
    if (fog__vert_count == fog__vert_cap) {
        int cap = fog__vert_cap ? fog__vert_cap * 2 : 256;
        FogVertex *p = (FogVertex *)realloc(fog__verts, (size_t)cap * sizeof(FogVertex));
        if (!p) return;
        fog__verts = p;
        fog__vert_cap = cap;
    }
    fog__verts[fog__vert_count].x = x;
    fog__verts[fog__vert_count].y = y;
    fog__vert_count++;
}

static int fog__push_hit(double angle, double x, double y, int edge) {
    if (fog__hit_count == fog__hit_cap) {
        int cap = fog__hit_cap ? fog__hit_cap * 2 : 512;
        FogHit *p = (FogHit *)realloc(fog__hits, (size_t)cap * sizeof(FogHit));
        if (!p) return 0;
        fog__hits = p;
        fog__hit_cap = cap;
    }
    FogHit *h = &fog__hits[fog__hit_count++];
    h->angle = angle; h->x = x; h->y = y; h->edge = edge;
    return 1;
}

/* Box2D overlap callback: collect the viewer-facing edges of every polygon. */
static bool fog__collect(b2ShapeId shape, void *context) {
    const FogViewer *v = (const FogViewer *)context;
    if (b2Shape_GetType(shape) != b2_polygonShape) return true;

    b2BodyId  body = b2Shape_GetBody(shape);
    b2Polygon poly = b2Shape_GetPolygon(shape);
    int count = poly.count > FOG__MAX_POLY ? FOG__MAX_POLY : poly.count;

    double wx[FOG__MAX_POLY], wy[FOG__MAX_POLY];
    int front[FOG__MAX_POLY];
    for (int i = 0; i < count; i++) {
        /* returns b2Vec2 in v3.0/3.1 and b2Pos in v3.2; both have .x/.y */
        wx[i] = b2Body_GetWorldPoint(body, poly.vertices[i]).x;
        wy[i] = b2Body_GetWorldPoint(body, poly.vertices[i]).y;
    }
    /* Polygons are convex and counter-clockwise, so the viewer sees edge i->j
     * from outside exactly when it lies on the edge's right-hand side. A ray
     * from outside a convex polygon always hits a front-facing edge first,
     * so back-facing edges can never matter. */
    for (int i = 0; i < count; i++) {
        int j = (i + 1) % count;
        double ex = wx[j] - wx[i], ey = wy[j] - wy[i];
        front[i] = (ex * (v->oy - wy[i]) - ey * (v->ox - wx[i])) < 0.0;
        if (front[i]) fog__push_edge(wx[i], wy[i], wx[j], wy[j]);
    }
    /* a vertex needs rays only if it touches a front-facing edge */
    for (int i = 0; i < count; i++) {
        int prev = (i + count - 1) % count;
        if (front[i] || front[prev]) fog__push_vertex(wx[i], wy[i]);
    }
    return true;   /* keep going */
}

static int fog__bucket_of(double angle) {
    double w = angle < 0.0 ? angle + FOG__TWO_PI : angle;
    int b = (int)(w * (FOG__BUCKETS / FOG__TWO_PI));
    return b < 0 ? 0 : (b >= FOG__BUCKETS ? FOG__BUCKETS - 1 : b);
}

/* Register every edge in each angular bucket it covers (seen from the viewer). */
static void fog__build_buckets(double ox, double oy) {
    const double scale = FOG__BUCKETS / FOG__TWO_PI;
    const double margin = 3.0 * FOG__RAY_EPS;   /* rays sit up to RAY_EPS outside a vertex's angle */
    int total = 0;

    for (int i = 0; i <= FOG__BUCKETS; i++) fog__bstart[i] = 0;

    for (int i = 0; i < fog__edge_count; i++) {
        FogEdge *e = &fog__edges[i];
        double a1 = atan2(e->ay - oy, e->ax - ox), a2 = atan2(e->by - oy, e->bx - ox);
        double d = a2 - a1;
        if (d >  FOG__PI) d -= FOG__TWO_PI;
        if (d < -FOG__PI) d += FOG__TWO_PI;
        double start = (d >= 0.0 ? a1 : a2) - margin;
        double len   = fabs(d) + 2.0 * margin;
        while (start < 0.0) start += FOG__TWO_PI;
        while (start >= FOG__TWO_PI) start -= FOG__TWO_PI;

        e->b0 = (int)(start * scale) % FOG__BUCKETS;
        e->nb = (int)(len * scale) + 2;
        if (e->nb > FOG__BUCKETS) e->nb = FOG__BUCKETS;
        for (int k = 0; k < e->nb; k++) fog__bstart[(e->b0 + k) % FOG__BUCKETS + 1]++;
        total += e->nb;
    }
    for (int i = 0; i < FOG__BUCKETS; i++) fog__bstart[i + 1] += fog__bstart[i];

    if (total > fog__bitem_cap) {
        int cap = total * 2;
        int *p = (int *)realloc(fog__bitems, (size_t)cap * sizeof(int));
        if (!p) { fog__edge_count = 0; return; }   /* out of memory: draw no fog blockers */
        fog__bitems = p;
        fog__bitem_cap = cap;
    }
    int fill[FOG__BUCKETS];
    for (int i = 0; i < FOG__BUCKETS; i++) fill[i] = fog__bstart[i];
    for (int i = 0; i < fog__edge_count; i++) {
        const FogEdge *e = &fog__edges[i];
        for (int k = 0; k < e->nb; k++) fog__bitems[fill[(e->b0 + k) % FOG__BUCKETS]++] = i;
    }
}

/* Distance along the ray (ox,oy)+t*(dx,dy) (at `angle`) to the nearest edge;
 * *edge gets that edge's index. Only edges in the ray's bucket are tested. */
static double fog__cast(double ox, double oy, double angle, double dx, double dy,
                        double fallback, int *edge) {
    double best = 1e300;
    int b = fog__bucket_of(angle);
    *edge = -1;
    for (int k = fog__bstart[b]; k < fog__bstart[b + 1]; k++) {
        int i = fog__bitems[k];
        const FogEdge *e = &fog__edges[i];
        double ex = e->bx - e->ax, ey = e->by - e->ay;
        double denom = dx * ey - dy * ex;
        if (fabs(denom) < 1e-12) continue;           /* parallel */
        double wx = e->ax - ox, wy = e->ay - oy;
        double t = (wx * ey - wy * ex) / denom;
        double u = (wx * dy - wy * dx) / denom;
        if (t >= 0.0 && u >= -FOG__U_EPS && u <= 1.0 + FOG__U_EPS && t < best) { best = t; *edge = i; }
    }
    return best < 1e300 ? best : fallback;
}

static int fog__cmp_hit(const void *a, const void *b) {
    double x = ((const FogHit *)a)->angle, y = ((const FogHit *)b)->angle;
    return (x > y) - (x < y);
}

void fog_of_war_draw(b2WorldId world, Camera2D camera, b2Vec2 viewer, float vision_radius, Color fog_color) {
    /* --- viewer and visible world region -------------------------------- */
    int sw = GetScreenWidth(), sh = GetScreenHeight();
    double ox = viewer.x, oy = viewer.y;

    /* How much world fits on screen, from the zoom alone. Any point on screen
     * is within one screen-width/height of the viewer along each axis, so a
     * square of half-size H around the viewer contains everything visible no
     * matter how the camera is offset, rotated or flipped. */
    double zoom = fabs((double)camera.zoom);
    if (zoom < 1e-9) zoom = 1.0;
    double H = (sw > sh ? sw : sh) / zoom * 1.05 + 1.0;
    double radius = vision_radius > 0.0f ? (double)vision_radius : 0.0;
    double R = 3.0 * (radius > H ? radius : H);   /* how far the fog quads reach */

    /* --- gather wall edges and vertices --------------------------------- */
    fog__edge_count = 0;
    fog__vert_count = 0;

    b2AABB box;
    if (radius > 0.0) {
        box.lowerBound.x = (float)(ox - radius); box.lowerBound.y = (float)(oy - radius);
        box.upperBound.x = (float)(ox + radius); box.upperBound.y = (float)(oy + radius);
    } else {
        box.lowerBound.x = (float)(ox - H); box.lowerBound.y = (float)(oy - H);
        box.upperBound.x = (float)(ox + H); box.upperBound.y = (float)(oy + H);
    }
    FogViewer ctx;
    ctx.ox = ox;
    ctx.oy = oy;

    /* Match every shape: Box2D only reports a shape when its maskBits contain
     * the query's categoryBits, so the default filter (category 1) would skip
     * walls that use custom collision filters. */
    b2QueryFilter filter = b2DefaultQueryFilter();
    filter.categoryBits = filter.maskBits;   /* default mask = all bits set (32 or 64 bit, per version) */
#ifdef B2_VERSION_MAJOR
    b2World_OverlapAABB(world, b2Pos_zero, box, filter, fog__collect, &ctx);
#else
    b2World_OverlapAABB(world, box, filter, fog__collect, &ctx);
#endif

    fog__wall_edges = fog__edge_count;

    /* the boundary is just more walls, so every ray is guaranteed a hit */
    if (radius > 0.0) {
        for (int i = 0; i < FOG__CIRCLE_N; i++) {
            double a0 = FOG__TWO_PI * i / FOG__CIRCLE_N;
            double a1 = FOG__TWO_PI * (i + 1) / FOG__CIRCLE_N;
            fog__push_edge(ox + radius * cos(a0), oy + radius * sin(a0),
                           ox + radius * cos(a1), oy + radius * sin(a1));
            fog__push_vertex(ox + radius * cos(a0), oy + radius * sin(a0));
        }
    } else {
        fog__push_edge(ox - H, oy - H, ox + H, oy - H);
        fog__push_edge(ox + H, oy - H, ox + H, oy + H);
        fog__push_edge(ox + H, oy + H, ox - H, oy + H);
        fog__push_edge(ox - H, oy + H, ox - H, oy - H);
        fog__push_vertex(ox - H, oy - H);
        fog__push_vertex(ox + H, oy - H);
        fog__push_vertex(ox + H, oy + H);
        fog__push_vertex(ox - H, oy + H);
    }
    fog__build_buckets(ox, oy);

    /* --- two rays just either side of every vertex ---------------------- */
    fog__hit_count = 0;
    for (int i = 0; i < fog__vert_count; i++) {
        double base = atan2(fog__verts[i].y - oy, fog__verts[i].x - ox);
        for (int s = -1; s <= 1; s += 2) {
            double a = base + s * FOG__RAY_EPS;
            if (a >   FOG__PI) a -= FOG__TWO_PI;
            if (a <= -FOG__PI) a += FOG__TWO_PI;
            double dx = cos(a), dy = sin(a);
            int hit_edge;
            double t = fog__cast(ox, oy, a, dx, dy, H, &hit_edge);
            if (!fog__push_hit(a, ox + dx * t, oy + dy * t, hit_edge)) return;
        }
    }
    qsort(fog__hits, (size_t)fog__hit_count, sizeof(FogHit), fog__cmp_hit);

    /* --- walls that cross each other ------------------------------------ *
     * Between two neighbouring rays the nearest wall can still change if two
     * walls cross there (overlapping rectangles): no vertex, so no ray. When
     * neighbouring hits sit on different edges, look for their crossing point
     * inside that angular gap and add a ray through it. Repeat until stable. */
    for (int pass = 0; pass < FOG__MAX_PASSES; pass++) {
        int n0 = fog__hit_count, added = 0;
        for (int i = 0; i < n0; i++) {
            const FogHit *p = &fog__hits[i];
            const FogHit *q = &fog__hits[(i + 1) % n0];
            if (p->edge == q->edge || p->edge < 0 || q->edge < 0) continue;

            double gap = q->angle - p->angle;
            if (gap < 0.0) gap += FOG__TWO_PI;
            if (gap < 4.0 * FOG__RAY_EPS) continue;   /* the +-eps pair around one vertex */

            const FogEdge *a = &fog__edges[p->edge], *b = &fog__edges[q->edge];
            double e1x = a->bx - a->ax, e1y = a->by - a->ay;
            double e2x = b->bx - b->ax, e2y = b->by - b->ay;
            double den = e1x * e2y - e1y * e2x;
            if (fabs(den) < 1e-12) continue;
            double cx = b->ax - a->ax, cy = b->ay - a->ay;
            double u = (cx * e2y - cy * e2x) / den;
            double v = (cx * e1y - cy * e1x) / den;
            if (u < 0.0 || u > 1.0 || v < 0.0 || v > 1.0) continue;

            double xa = atan2(a->ay + u * e1y - oy, a->ax + u * e1x - ox);
            double g1 = xa - p->angle;
            if (g1 < 0.0) g1 += FOG__TWO_PI;
            if (g1 < 1e-9 || gap - g1 < 1e-9) continue;   /* not strictly inside the gap */

            double dx = cos(xa), dy = sin(xa);
            int hit_edge;
            double t = fog__cast(ox, oy, xa, dx, dy, H, &hit_edge);
            if (!fog__push_hit(xa, ox + dx * t, oy + dy * t, hit_edge)) return;
            added++;
        }
        if (!added) break;
        qsort(fog__hits, (size_t)fog__hit_count, sizeof(FogHit), fog__cmp_hit);
    }
    int n = fog__hit_count;

    /* --- paint everything outside the visibility polygon ----------------- *
     * Between two neighbouring rays the visible region ends at the straight
     * segment hit[i]..hit[i+1]; the fog is the quad from that segment out to
     * radius R along the same two rays.                                      */
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();       /* winding depends on the camera flip */

    for (int i = 0; i < n; i++) {
        const FogHit *p = &fog__hits[i];
        const FogHit *q = &fog__hits[(i + 1) % n];

        double pdx = p->x - ox, pdy = p->y - oy, pl = sqrt(pdx * pdx + pdy * pdy);
        double qdx = q->x - ox, qdy = q->y - oy, ql = sqrt(qdx * qdx + qdy * qdy);
        if (pl <= 0.0 || ql <= 0.0) continue;

        Vector2 a, b, fa, fb;
        a.x  = (float)p->x;                  a.y  = (float)p->y;
        b.x  = (float)q->x;                  b.y  = (float)q->y;
        fa.x = (float)(ox + pdx / pl * R);   fa.y = (float)(oy + pdy / pl * R);
        fb.x = (float)(ox + qdx / ql * R);   fb.y = (float)(oy + qdy / ql * R);

        DrawTriangle(a, b, fb, fog_color);
        DrawTriangle(a, fb, fa, fog_color);
    }

    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
}

void fog_of_war_draw_debug(Color wall_color, Color view_color) {
    for (int i = 0; i < fog__wall_edges; i++) {
        Vector2 a, b;
        a.x = (float)fog__edges[i].ax; a.y = (float)fog__edges[i].ay;
        b.x = (float)fog__edges[i].bx; b.y = (float)fog__edges[i].by;
        DrawLineV(a, b, wall_color);
    }
    for (int i = 0; i < fog__hit_count; i++) {
        const FogHit *p = &fog__hits[i], *q = &fog__hits[(i + 1) % fog__hit_count];
        Vector2 a, b;
        a.x = (float)p->x; a.y = (float)p->y;
        b.x = (float)q->x; b.y = (float)q->y;
        DrawLineV(a, b, view_color);
    }
}

int fog_of_war_wall_edge_count(void) { return fog__wall_edges; }

void fog_of_war_shutdown(void) {
    free(fog__edges); fog__edges = NULL; fog__edge_count = fog__edge_cap = 0;
    free(fog__verts); fog__verts = NULL; fog__vert_count = fog__vert_cap = 0;
    free(fog__hits);  fog__hits  = NULL; fog__hit_count  = fog__hit_cap  = 0;
    free(fog__bitems); fog__bitems = NULL; fog__bitem_cap = 0;
}

#ifdef __cplusplus
}
#endif

#endif /* FOG_OF_WAR_IMPLEMENTATION_DONE */
#endif /* FOG_OF_WAR_IMPLEMENTATION */
