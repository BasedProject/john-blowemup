/* box2d-easy.h - tiny convenience layer over the Box2D v3 C API (stb-style)
 *
 * USAGE
 *   In exactly ONE translation unit:
 *       #define BOX2D_EASY_IMPLEMENTATION
 *       #include "box2d-easy.h"
 *   Everywhere else just #include "box2d-easy.h".
 *
 * VERSION SWITCHES (Box2D moved some fields between releases)
 *   v3.0.x : works out of the box (friction/restitution live in b2ShapeDef).
 *   v3.1.x : #define BOX2D_EASY_MATERIAL_SUBSTRUCT before including.
 *   v3.2+  : detected automatically (B2_VERSION_MAJOR exists).
 *
 * CONVENTIONS
 *   - everything is passed a world and returns b2BodyId
 *   - plain names are STATIC bodies
 *   - *_dynamic names are DYNAMIC bodies.
 *   - shapes use the globals box2d_easy_static_def and box2d_easy_dynamic_def,
 *     tweak them before creating objects if you want other
 *     friction/restitution/density
 */

#ifndef BOX2D_EASY_H
#define BOX2D_EASY_H

#include "box2d/box2d.h"

#ifdef __cplusplus
extern "C" {
#endif

// --- Shape presets
extern b2ShapeDef box2d_easy_static_def;
extern b2ShapeDef box2d_easy_dynamic_def;

void box2d_easy_init(void);

b2BodyId box2d_easy_circle(b2WorldId world, b2Vec2 center, float radius);
b2BodyId box2d_easy_circle_dynamic(b2WorldId world, b2Vec2 center, float radius);
b2BodyId box2d_easy_circle_dynamic_no_rotate(b2WorldId world, b2Vec2 center, float radius);

b2BodyId box2d_easy_rectangle(b2WorldId world, float x, float y, float w, float h);
b2BodyId box2d_easy_rectangle_dynamic(b2WorldId world, float x, float y, float w, float h);

b2BodyId box2d_easy_triangle(b2WorldId world, b2Vec2 p1, b2Vec2 p2, b2Vec2 p3);
b2BodyId box2d_easy_triangle_dynamic(b2WorldId world, b2Vec2 p1, b2Vec2 p2, b2Vec2 p3);

b2BodyId box2d_easy_capsule(b2WorldId world, b2Vec2 position, b2Capsule capsule);
b2BodyId box2d_easy_capsule_dynamic(b2WorldId world, b2Vec2 position, b2Capsule capsule);

#define box2d_easy_ball box2d_easy_circle_dynamic
#define box2d_easy_rectangle_rect(world, r) \
    box2d_easy_rectangle((world), (r).x, (r).y, (r).width, (r).height)
#define box2d_easy_rectangle_dynamic_rect(world, r) \
    box2d_easy_rectangle_dynamic((world), (r).x, (r).y, (r).width, (r).height)

#ifdef __cplusplus
}
#endif
#endif


// ======================
// ======================
// ||| Implementation |||
// ======================
// ======================
#ifdef BOX2D_EASY_IMPLEMENTATION
#ifndef BOX2D_EASY_IMPLEMENTATION_DONE
#define BOX2D_EASY_IMPLEMENTATION_DONE

#ifdef __cplusplus
extern "C" {
#endif

// --- Box2D version shims
// XXX remove this in 2028
#if defined(B2_VERSION_MAJOR) || defined(BOX2D_EASY_MATERIAL_SUBSTRUCT)
#define BOX2D_EASY_SET_MATERIAL(def, f, r) \
    do { (def).material.friction = (f); (def).material.restitution = (r); } while (0)
#else
#define BOX2D_EASY_SET_MATERIAL(def, f, r) \
    do { (def).friction = (f); (def).restitution = (r); } while (0)
#endif

#if defined(B2_VERSION_MAJOR)   /* v3.2+: motion locks replaced fixedRotation */
#define BOX2D_EASY_LOCK_ROTATION(bodyDef) ((bodyDef).motionLocks.angularZ = true)
#else
#define BOX2D_EASY_LOCK_ROTATION(bodyDef) ((bodyDef).fixedRotation = true)
#endif
// ---

// --- Init
b2ShapeDef box2d_easy_static_def;
b2ShapeDef box2d_easy_dynamic_def;

void box2d_easy_init(void) {
    box2d_easy_static_def = b2DefaultShapeDef();
    box2d_easy_static_def.density = 1.0f;
    BOX2D_EASY_SET_MATERIAL(box2d_easy_static_def, 0.3f, 0.6f);

    box2d_easy_dynamic_def = b2DefaultShapeDef();
    box2d_easy_dynamic_def.density = 1.0f;
    BOX2D_EASY_SET_MATERIAL(box2d_easy_dynamic_def, 0.2f, 0.9f);
}

// --- Helpers
static
b2BodyId box2d_easy__body(b2WorldId world, b2BodyType type, b2Vec2 position) {
    b2BodyDef bodyDef = b2DefaultBodyDef();
    bodyDef.type      = type;
    bodyDef.position  = position;
    return b2CreateBody(world, &bodyDef);
}

static
const b2ShapeDef *box2d_easy__def(b2BodyType type) {
    return type == b2_dynamicBody ? &box2d_easy_dynamic_def : &box2d_easy_static_def;
}

static
b2BodyId box2d_easy__circle(b2WorldId world, b2BodyType type, b2Vec2 center, float radius) {
    b2BodyId body = box2d_easy__body(world, type, center);

    b2Circle circle;
    circle.center.x = 0.0f;
    circle.center.y = 0.0f;
    circle.radius   = radius;

    b2CreateCircleShape(body, box2d_easy__def(type), &circle);
    return body;
}

static
b2BodyId box2d_easy__rect(b2WorldId world, b2BodyType type, float x, float y, float w, float h) {
    b2Vec2 center;
    center.x = x + w * 0.5f;
    center.y = y + h * 0.5f;

    b2BodyId body = box2d_easy__body(world, type, center);

    b2Polygon box = b2MakeBox(w * 0.5f, h * 0.5f);
    b2CreatePolygonShape(body, box2d_easy__def(type), &box);
    return body;
}

static
b2BodyId box2d_easy__poly3(b2WorldId world, b2BodyType type, b2Vec2 position, const b2Vec2 v[3]) {
    b2Hull hull = b2ComputeHull(v, 3);

    b2BodyId body = box2d_easy__body(world, type, position);

    b2Polygon poly = b2MakePolygon(&hull, 0.0f);
    b2CreatePolygonShape(body, box2d_easy__def(type), &poly);
    return body;
}

static
b2BodyId box2d_easy__tri(b2WorldId world, b2BodyType type, b2Vec2 center, float a) {
    float equilateral_triangle_height = 0.866025403784f;
    float h = a * equilateral_triangle_height;

    b2Vec2 v[3];
    v[0].x = -a * 0.5f; v[0].y = -h / 3.0f;        // bottom left
    v[1].x =  a * 0.5f; v[1].y = -h / 3.0f;        // bottom right
    v[2].x =  0.0f;     v[2].y =  2.0f * h / 3.0f; // top

    return box2d_easy__poly3(world, type, center, v);
}

static
b2BodyId box2d_easy__triangle(b2WorldId world, b2BodyType type, b2Vec2 p1, b2Vec2 p2, b2Vec2 p3) {
    b2Vec2 c;
    c.x = (p1.x + p2.x + p3.x) / 3.0f;
    c.y = (p1.y + p2.y + p3.y) / 3.0f;

    b2Vec2 v[3];
    v[0].x = p1.x - c.x; v[0].y = p1.y - c.y;
    v[1].x = p2.x - c.x; v[1].y = p2.y - c.y;
    v[2].x = p3.x - c.x; v[2].y = p3.y - c.y;

    return box2d_easy__poly3(world, type, c, v);
}

static
b2BodyId box2d_easy__capsule(b2WorldId world, b2BodyType type, b2Vec2 position, b2Capsule capsule) {
    b2BodyId body = box2d_easy__body(world, type, position);
    b2CreateCapsuleShape(body, box2d_easy__def(type), &capsule);
    return body;
}

// --- Public API
b2BodyId box2d_easy_circle(b2WorldId world, b2Vec2 center, float radius) {
    return box2d_easy__circle(world, b2_staticBody, center, radius);
}

b2BodyId box2d_easy_circle_dynamic(b2WorldId world, b2Vec2 center, float radius) {
    return box2d_easy__circle(world, b2_dynamicBody, center, radius);
}

b2BodyId box2d_easy_circle_dynamic_no_rotate(b2WorldId world, b2Vec2 center, float radius) {
    b2BodyDef bodyDef = b2DefaultBodyDef();
    bodyDef.type      = b2_dynamicBody;
    bodyDef.position  = center;
    BOX2D_EASY_LOCK_ROTATION(bodyDef);
    b2BodyId body = b2CreateBody(world, &bodyDef);

    b2Circle circle;
    circle.center.x = 0.0f;
    circle.center.y = 0.0f;
    circle.radius   = radius;

    b2ShapeDef shapeDef = b2DefaultShapeDef();
    shapeDef.density = 1.0f; // must be non-zero to have mass

    b2CreateCircleShape(body, &shapeDef, &circle);
    return body;
}

b2BodyId box2d_easy_rectangle(b2WorldId world, float x, float y, float w, float h) {
    return box2d_easy__rect(world, b2_staticBody, x, y, w, h);
}

b2BodyId box2d_easy_rectangle_dynamic(b2WorldId world, float x, float y, float w, float h) {
    return box2d_easy__rect(world, b2_dynamicBody, x, y, w, h);
}

b2BodyId box2d_easy_triangle(b2WorldId world, b2Vec2 p1, b2Vec2 p2, b2Vec2 p3) {
    return box2d_easy__triangle(world, b2_staticBody, p1, p2, p3);
}

b2BodyId box2d_easy_triangle_dynamic(b2WorldId world, b2Vec2 p1, b2Vec2 p2, b2Vec2 p3) {
    return box2d_easy__triangle(world, b2_dynamicBody, p1, p2, p3);
}

b2BodyId box2d_easy_capsule(b2WorldId world, b2Vec2 position, b2Capsule capsule) {
    return box2d_easy__capsule(world, b2_staticBody, position, capsule);
}

b2BodyId box2d_easy_capsule_dynamic(b2WorldId world, b2Vec2 position, b2Capsule capsule) {
    return box2d_easy__capsule(world, b2_dynamicBody, position, capsule);
}

#ifdef __cplusplus
}
#endif

#endif
#endif
