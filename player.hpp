entt::entity create_player(b2WorldId world, b2Vec2 pos) {
    entt::entity e = create_entity(
        world,
        pos,
        5.0f,
        100,
        tms->get("asset/emil.png")
    );

    player_t p;
    p.is_alive        = true;
    p.speed           = 25.0f;
    p.camera.offset   = (Vector2){ W / 2.0f, H / 2.0f };   // screen center
    p.camera.target   = (Vector2){ pos.x, -pos.y };
    p.camera.rotation = 0.0f;
    p.camera.zoom     = 2.3f;
    entities.emplace<player_t>(e, p);

    return e;
}

// Call after b2World_Step so the camera uses the latest position.
// Target y is negated because the world is flipped in player_camera_begin.
void player_camera_update(entt::entity e) {
    b2Vec2 pos = b2Body_GetPosition(entities.get<entity_body_t>(e).body);
    entities.get<player_t>(e).camera.target = (Vector2){ pos.x, -pos.y };
}

void player_camera_begin(entt::entity e) {
    BeginMode2D(entities.get<player_t>(e).camera);
    rlScalef(1.0f, -1.0f, 1.0f);   // y-up world -> y-down screen
    rlDisableBackfaceCulling();    // the flip reverses triangle winding
}

void player_camera_end(void) {
    EndMode2D();
    rlEnableBackfaceCulling();
}

b2Vec2 player_read_input(void) {
    b2Vec2 dir = { 0.0f, 0.0f };

    if (IsKeyDown(KEY_RIGHT) || IsKeyDown(KEY_D)) { dir.x += 1.0f; }
    if (IsKeyDown(KEY_LEFT)  || IsKeyDown(KEY_A)) { dir.x -= 1.0f; }
    if (IsKeyDown(KEY_UP)    || IsKeyDown(KEY_W)) { dir.y += 1.0f; }
    if (IsKeyDown(KEY_DOWN)  || IsKeyDown(KEY_S)) { dir.y -= 1.0f; }

    return b2Normalize(dir);
}

// Constant speed, no acceleration: set velocity directly each frame
void player_update(entt::entity e) {
    auto & p  = entities.get<player_t>(e);
    auto & pb = entities.get<entity_body_t>(e);
    int health = entities.get<health_t>(e).health;

    // Took damage since last frame: show the dead sprite for 12 frames (0.2 s at 60 fps).
    if (p.last_health != INT_MIN && health < p.last_health) {
        p.hurt_frames = 12;
    }
    p.last_health = health;
    if (p.hurt_frames > 0) p.hurt_frames--;

    bool show_dead = !p.is_alive || p.hurt_frames > 0;
    pb.texture = tms->get(show_dead ? "asset/emil-dead.png" : "asset/emil.png");

    b2Vec2 vel = b2MulSV(p.speed, player_read_input());
    b2Body_SetLinearVelocity(pb.body, vel);
}

void draw_health_hud(entt::entity player) {
    // Bar width and margin from the window edges, in pixels.
    const int HEALTH_BAR_WIDTH  = 24;
    const int HEALTH_BAR_MARGIN = 16;
    // Health that fills 30% of the screen height. Health above this still
    // clamps to the 30% max.
    const float HEALTH_FULL_FRACTION = 0.4f;
    const float HEALTH_FULL_VALUE    = 100.0f;
    // ---
    const health_t * h = entities.try_get<health_t>(player);
    if (!h) return;

    float screen_w = (float)GetScreenWidth();
    float screen_h = (float)GetScreenHeight();

    float fraction = (float)h->health / HEALTH_FULL_VALUE;
    float max_h    = screen_h * HEALTH_FULL_FRACTION;
    float bar_h   = max_h * fraction;

    int x = (int)(screen_w - HEALTH_BAR_WIDTH - HEALTH_BAR_MARGIN);
    int y = (int)(screen_h - HEALTH_BAR_MARGIN - bar_h);

    DrawRectangle(x, y, HEALTH_BAR_WIDTH, (int)bar_h, RED);
}

void draw_hud(entt::entity e) {
    DrawTextureEx(
        tms->get("asset/1911-small.png"),
        Vector2{
            W / 2,
            H / 2,
        },
        0,
        0.2f,
        WHITE
    );
    draw_health_hud(e);
}

void draw_debug_hud(entt::entity e) {
    b2Vec2 pos = b2Body_GetPosition(entities.get<entity_body_t>(e).body);
    DrawText(TextFormat("x: %.2f  y: %.2f", pos.x, pos.y), 10, 10, 20, RED);
    DrawText(TextFormat("hp: %d", entities.get<health_t>(e).health), 10, 35, 20, RED);
}

// ---
b2Vec2 mouse_world(entt::entity player) {
    Vector2 w = GetScreenToWorld2D(GetMousePosition(), entities.get<player_t>(player).camera);
    return (b2Vec2){ w.x, -w.y };   // undo the camera's y flip
}

// Player shot: starts just outside the player, aims at the mouse
void spawn_bullet(bullets_t & bullets, entt::entity player) {
    const auto & pb = entities.get<entity_body_t>(player);
    b2Vec2 origin   = b2Body_GetPosition(pb.body);
    b2Vec2 dir      = b2Sub(mouse_world(player), origin);
    spawn_bullet(bullets, b2MulAdd(origin, pb.radius + 1.0f, b2Normalize(dir)), dir);
}

void draw_laser(b2WorldId world, entt::entity player) {
    const auto & player_body = entities.get<entity_body_t>(player);

    b2Vec2 origin = b2Body_GetPosition(player_body.body);
    auto target = mouse_world(player);

    b2Vec2 direction = {
        target.x - origin.x,
        target.y - origin.y
    };

    float length = b2Length(direction);
    if (length < 0.001f) { return; }

    direction = b2MulSV(1.0f / length, direction);

    constexpr float laser_length = 10000.0f;

    b2Vec2 translation = b2MulSV(laser_length, direction);

    b2RayResult result = b2World_CastRayClosest(
        world,
        origin,
        translation,
        b2DefaultQueryFilter()
    );

    b2Vec2 endpoint = result.hit
        ? result.point
        : b2MulAdd(origin, laser_length, direction)
    ;

    DrawLineEx(
        Vector2{origin.x, origin.y},
        Vector2{endpoint.x, endpoint.y},
        2.0f,
        RED
    );
}
