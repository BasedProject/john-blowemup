typedef struct {
    int healing;
} tea_t;

entt::entity create_tea(
    b2WorldId world,
    b2Vec2 pos
) {
    const float radius = 6;
    const int healing = 50;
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
            tms->get("asset/tea.png"),
        }
    );

    entities.emplace<tea_t>(
        e,
        tea_t{healing}
    );

    body_set_entity(body, e);

    return e;
}

void process_tea_sensor_events(b2WorldId world) {
    b2SensorEvents events = b2World_GetSensorEvents(world);

    for (int i = 0; i < events.beginCount; ++i) {
        const auto& event = events.beginEvents[i];

        b2BodyId sensor_body = b2Shape_GetBody(event.sensorShapeId);
        b2BodyId visitor_body = b2Shape_GetBody(event.visitorShapeId);

        entt::entity sensor = body_get_entity(sensor_body);
        entt::entity visitor = body_get_entity(visitor_body);

        if (!entities.valid(sensor) || !entities.valid(visitor))
            continue;

        auto* tea = entities.try_get<tea_t>(sensor);
        auto* health = entities.try_get<health_t>(visitor);

        if (!tea || !health)
            continue;

        health->health += tea->healing;

        entities.destroy(sensor);
    }
}
