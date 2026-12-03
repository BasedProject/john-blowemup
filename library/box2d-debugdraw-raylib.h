#ifndef BOX2D_DEBUGDRAW_RAYLIB_H
#define BOX2D_DEBUGDRAW_RAYLIB_H

#include <raylib.h>
#include <box2d/box2d.h>

typedef struct {
    Vector2 world_offset;
    double scale;
} draw_context_t;

// --- ------- ---
// --- Helpers ---
// --- ------- ---
static inline
Color b2HexToRaylibColor(uint32_t hex) {
    Color c;
    c.a = 0xFFu;
    c.r = (hex >> 16) & 0xFFu;
    c.b = (hex >>  0) & 0xFFu;
    c.g = (hex >>  8) & 0xFFu;
    return c;
}

static inline
uint8_t clamp8(int v) {
    if (v < 0)   { return   0; }
    if (v > 255) { return 255; }
    return (uint8_t)v;
}

static inline
uint32_t hex_shade(uint32_t color, float factor) {
    if (factor > 1.0f)  { factor =  1.0f; } // + : lighten
    if (factor < -1.0f) { factor = -1.0f; } // - : darken

    uint8_t a = (color >> 24) & 0xFF;
    uint8_t r = (color >> 16) & 0xFF;
    uint8_t g = (color >>  8) & 0xFF;
    uint8_t b = (color >>  0) & 0xFF;

    float f = factor;
    r = clamp8((int)(r + (f > 0 ? (255 - r) : -r) * (f > 0 ? f : -f)));
    g = clamp8((int)(g + (f > 0 ? (255 - g) : -g) * (f > 0 ? f : -f)));
    b = clamp8((int)(b + (f > 0 ? (255 - b) : -b) * (f > 0 ? f : -f)));

    return (a << 24) | (r << 16) | (g << 8) | b;
}

static inline
uint32_t hex_darken(uint32_t color) {
    return hex_shade(color, -0.2);
}

static inline
uint32_t hex_lighten(uint32_t color) {
    return hex_shade(color, 0.2);
}

static inline
Vector2 b2Vec2Vector(b2Vec2 v) {
    return (Vector2) {
        .x = v.x,
        .y = v.y,
    };
}

static inline
float transform2pipN(float f, draw_context_t * context) {
    return (float)(f * context->scale);
}

static inline
Vector2 transform2pipV(Vector2 p, draw_context_t * context) {
    return (Vector2) {
        .x = (float)((p.x - context->world_offset.x) * context->scale),
        .y = (float)((p.y - context->world_offset.y) * context->scale),
    };
}

// --- -------------- ---
// --- Draw functions ---
// --- -------------- ---
void RaylibDrawPoint(
  b2Vec2 p,
  float size,
  b2HexColor color,
  void * context_
) {
    draw_context_t * context = (draw_context_t*)context_;

    DrawPixelV(
        transform2pipV(b2Vec2Vector(p), context),
        b2HexToRaylibColor(color)
    );
}

void RaylibDrawTransform(
  b2Transform transform,
  void * context_
) {
    draw_context_t * context = (draw_context_t*)context_;

    b2Vec2 zp = (b2Vec2) {
        .x = 0,
        .y = 0,
    };

    DrawPixelV(
        transform2pipV(
            b2Vec2Vector(
                b2TransformPoint(transform, zp)
            ),
            context
        ),
        BLACK
    );
}

void RaylibDrawSegment(
  b2Vec2 p1,
  b2Vec2 p2,
  b2HexColor color,
  void * context_
) {
    draw_context_t * context = (draw_context_t*)context_;

    DrawLineV(
        transform2pipV(b2Vec2Vector(p1), context),
        transform2pipV(b2Vec2Vector(p2), context),
        b2HexToRaylibColor(color)
    );
}

void RaylibDrawCircle(
  b2Vec2 center,
  float radius,
  b2HexColor color,
  void * context_
) {
    draw_context_t * context = (draw_context_t*)context_;

    DrawCircleLinesV(
        transform2pipV(b2Vec2Vector(center), context),
        transform2pipN(radius, context),
        b2HexToRaylibColor(color)
    );
}

void RaylibDrawSolidCircle(
  b2Transform transform,
  float radius,
  b2HexColor color,
  void * context_
) {
    draw_context_t * context = (draw_context_t*)context_;

    b2Vec2 center = b2TransformPoint(
        transform,
        (b2Vec2) {
            .x = 0,
            .y = 0,
        }
    );

    RaylibDrawCircle(center, radius, (b2HexColor)hex_darken(color), context_);

    DrawCircleV(
        transform2pipV(b2Vec2Vector(center), context),
        transform2pipN(radius, context),
        b2HexToRaylibColor(color)
    );

    RaylibDrawSegment(
        center,
        b2TransformPoint(
            transform,
            (b2Vec2) {
                .x = radius,
                .y = 0,
            }
        ),
        (b2HexColor)hex_darken(color),
        context
    );
}

void RaylibDrawPolygon(
  const b2Vec2 * vertices,
  int vertexCount,
  b2HexColor color,
  void * context_
) {
    draw_context_t * context = (draw_context_t*)context_;

    for (int i = 0; i < vertexCount-1; i++) {
        DrawLineEx(
            transform2pipV(b2Vec2Vector(vertices[i]), context),
            transform2pipV(b2Vec2Vector(vertices[i+1]), context),
            3,
            b2HexToRaylibColor(color)
        );
    }

    DrawLineEx(
        transform2pipV(b2Vec2Vector(vertices[vertexCount-1]), context),
        transform2pipV(b2Vec2Vector(vertices[0]), context),
        3,
        b2HexToRaylibColor(color)
    );
}

void RaylibDrawSolidPolygon(
  b2Transform transform,
  const b2Vec2 * vertices_,
  int vertexCount,
  float radius,
  b2HexColor color,
  void * context_
) {
    draw_context_t * context = (draw_context_t*)context_;

    b2Vec2 vertices[vertexCount];
    for (int i = 0; i < vertexCount; i++) {
        vertices[i] = b2TransformPoint(transform, vertices_[i]);
    }

    for (int i = 1; i < vertexCount - 1; ++i) {
        DrawTriangle(
            transform2pipV(b2Vec2Vector(vertices[0]),   context),
            transform2pipV(b2Vec2Vector(vertices[i+1]), context),
            transform2pipV(b2Vec2Vector(vertices[i]),   context),
            b2HexToRaylibColor(color)
        );
    }

    RaylibDrawPolygon(
        vertices,
        vertexCount,
        color,
        context_
    );
}

void RaylibDrawSolidCapsule(
  b2Vec2 p1,
  b2Vec2 p2,
  float radius,
  b2HexColor color,
  void * context_
) {
    draw_context_t * context = (draw_context_t*)context_;

	b2Vec2 d = b2Sub(p2, p1);
	float length = b2Length( d );
	b2Vec2 axis = { d.x / length, d.y / length };

    b2Transform transform;
    transform.q.c = axis.x;
    transform.q.s = axis.y;

    transform.p = p1;
    RaylibDrawSolidCircle(transform, transform2pipN(radius, context), color, context_);

    transform.p = p2;
    RaylibDrawSolidCircle(transform, transform2pipN(radius, context), color, context_);

    transform.p = b2Lerp(p1, p2, 0.5f);
    b2Vec2 vertices[4] = {
        { -(length * 0.5f),  radius },
        { -(length * 0.5f), -radius },
        {  (length * 0.5f), -radius },
        {  (length * 0.5f),  radius },
    };
    RaylibDrawSolidPolygon(
        transform,
        vertices,
        4,
        1,
        color,
        context_
    );
}

// --- ----------- ---
// --- Constructor ---
// --- ----------- ---
b2DebugDraw Createb2RaylibDebugDraw(draw_context_t * context_, bool is_extra_debug) {
    b2DebugDraw r = b2DefaultDebugDraw();

    r.context = (void*)context_;

	r.DrawPoint        = RaylibDrawPoint;
	r.DrawTransform    = RaylibDrawTransform;
	r.DrawSegment      = RaylibDrawSegment;
	r.DrawCircle       = RaylibDrawCircle;
	r.DrawSolidCircle  = RaylibDrawSolidCircle;
    r.DrawPolygon      = RaylibDrawPolygon;
    r.DrawSolidPolygon = RaylibDrawSolidPolygon;
	r.DrawSolidCapsule = RaylibDrawSolidCapsule;

    r.drawShapes = true;

    r.drawMass     = is_extra_debug;
    r.drawAABBs    = is_extra_debug;
    r.drawContacts = is_extra_debug;

    return r;
}

#endif
