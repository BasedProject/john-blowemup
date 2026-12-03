typedef struct {
    ;
} reward_t;

entt::entity create_reward(b2WorldId world, b2Vec2 pos) {
    const float radius = 8;

    entt::entity e = entities.create();

    b2BodyDef body_def = b2DefaultBodyDef();
    body_def.type = b2_dynamicBody;
    body_def.position = pos;

    b2BodyId body = b2CreateBody(world, &body_def);

    b2Circle circle = {};
    circle.radius = radius;

    b2ShapeDef shape_def = b2DefaultShapeDef();
    shape_def.isSensor = true;
    shape_def.enableSensorEvents = true;

    b2CreateCircleShape(body, &shape_def, &circle);

    entities.emplace<entity_body_t>(
        e,
        entity_body_t{
            body,
            radius,
            tms->get("asset/reward.png"),
        }
    );

    entities.emplace<reward_t>(e);

    body_set_entity(body, e);

    return e;
}

void process_reward_sensor_events(b2WorldId world) {
    b2SensorEvents events = b2World_GetSensorEvents(world);

    for (int i = 0; i < events.beginCount; ++i) {
        const auto& event = events.beginEvents[i];

        // Must come before any b2Shape_* / b2Body_* call on this event.
        if (!b2Shape_IsValid(event.sensorShapeId) || !b2Shape_IsValid(event.visitorShapeId))
            continue;

        b2BodyId sensor_body  = b2Shape_GetBody(event.sensorShapeId);
        b2BodyId visitor_body = b2Shape_GetBody(event.visitorShapeId);
        if (!b2Body_IsValid(sensor_body) || !b2Body_IsValid(visitor_body))
            continue;

        entt::entity sensor  = body_get_entity(sensor_body);
        entt::entity visitor = body_get_entity(visitor_body);

        if (!entities.valid(sensor) || !entities.valid(visitor))
            continue;

        if (!entities.all_of<reward_t>(sensor))
            continue;
        if (!entities.all_of<player_t>(visitor))
            continue;

        has_won = true;
    }
}
