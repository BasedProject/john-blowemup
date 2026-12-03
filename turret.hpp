typedef struct {
    float cooldown;   // seconds until it may fire again
} turret_t;

const float TURRET_FIRE_DELAY = 1.8f;
const float TURRET_RANGE      = 400.0f;

entt::entity create_turret(b2WorldId world, b2Vec2 pos) {
    entt::entity e = create_entity(
        world,
        pos,
        4.0f,
        30,
        tms->get("asset/skelington.png")
    );
    entities.emplace<turret_t>(e, turret_t{ 0.5f });

    return e;
}

// Clear if the first thing the ray touches is the player's body
bool turret_has_line_of_sight(b2WorldId world, b2Vec2 from, b2Vec2 to, b2BodyId player_body) {
    b2Vec2 ray = b2Sub(to, from);
    if (b2Length(ray) > TURRET_RANGE) { return false; }

    b2RayResult hit = b2World_CastRayClosest(world, from, ray, b2DefaultQueryFilter());

    return hit.hit && B2_ID_EQUALS(b2Shape_GetBody(hit.shapeId), player_body);
}

void turret_update(b2WorldId world, turret_t & t, const entity_body_t & tb,
                   const entity_body_t & pb, bullets_t & bullets) {
    t.cooldown -= DT;
    if (t.cooldown > 0.0f) { return; }
    t.cooldown = 0.0f;   // don't bank negative time; first sighting fires immediately

    b2Vec2 t_pos = b2Body_GetPosition(tb.body);
    b2Vec2 p_pos = b2Body_GetPosition(pb.body);

    // Start outside the turret's own shape so the ray and the bullet don't begin inside it
    b2Vec2 dir   = b2Normalize(b2Sub(p_pos, t_pos));
    b2Vec2 start = b2MulAdd(t_pos, tb.radius + 0.5f, dir);

    if (!turret_has_line_of_sight(world, start, p_pos, pb.body)) { return; }

    spawn_bullet(bullets, start, dir);
    t.cooldown = TURRET_FIRE_DELAY;
}

void turrets_update(b2WorldId world, entt::entity player, bullets_t & bullets) {
    const auto & pb = entities.get<entity_body_t>(player);
    for (auto [e, t, tb] : entities.view<turret_t, entity_body_t>().each()) {
        turret_update(world, t, tb, pb, bullets);
    }
}
