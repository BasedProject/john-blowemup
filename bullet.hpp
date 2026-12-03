struct Bullet {
    b2Vec2 pos;
    b2Vec2 vel;
    float  life;   // seconds remaining
};

typedef swappop_vector<Bullet> bullets_t;

const float DT            = 0.2f;    // must match the b2World_Step timestep
const float BULLET_SPEED  = 25.0f;  // world units per second
const float BULLET_LIFE   = 60.0f;
const float BULLET_RADIUS = 3.5f;    // visual only; collision is a point
const int   BULLET_DAMAGE = 10;

// Core spawner: exact position, any direction (normalized here)
void spawn_bullet(bullets_t & bullets, b2Vec2 pos, b2Vec2 dir) {
    dir = b2Normalize(dir);
    if (dir.x == 0.0f && dir.y == 0.0f) { return; }

    Bullet b;
    b.pos  = pos;
    b.vel  = b2MulSV(BULLET_SPEED, dir);
    b.life = BULLET_LIFE;
    bullets.push_back(b);
}

void bullets_update(b2WorldId world, bullets_t & bullets) {
    for (size_t i = 0; i < bullets.size(); ) {
        Bullet & b = bullets[i];

        b2Vec2 delta = b2MulSV(DT, b.vel);
        b.life -= DT;

        b2RayResult hit = b2World_CastRayClosest(world, b.pos, delta, b2DefaultQueryFilter());

        if (hit.hit) {
            damage_entity(b2Shape_GetBody(hit.shapeId), BULLET_DAMAGE);

            auto dir = b2Normalize(b.vel);
            dir.x = -dir.x;
            create_bullet_splatter(hit.point, dir);
        }
        if (hit.hit || b.life <= 0.0f) {
            bullets.erase_at(i);
            continue;
        }

        b.pos = b2Add(b.pos, delta);
        ++i;
    }
}

// Call inside the camera block (world coordinates, flip applied)
void bullets_draw(const bullets_t & bullets) {
    for (const auto & b : bullets) {
        DrawCircleV((Vector2){ b.pos.x, b.pos.y }, BULLET_RADIUS, YELLOW);
    }
}
