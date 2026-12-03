/* Box2d objects of interest get a corresponding entity as user data.
 * The void* is punned to hold IDs.
 * Entt IDs can legally be 0, but 0 is the null object of pointers,
 *  so we offset the whole thing by one during conversion.
 */
typedef struct {
    b2BodyId  body;
    float     radius;
    Texture2D texture;
} entity_body_t;

void body_set_entity(b2BodyId body, entt::entity e) {
    b2Body_SetUserData(body, (void*)(uintptr_t)(entt::to_integral(e) + 1));
}

entt::entity body_get_entity(b2BodyId body) {
    uintptr_t v = (uintptr_t)b2Body_GetUserData(body);
    if (v == 0) { return entt::null; }
    return static_cast<entt::entity>(static_cast<uint32_t>(v - 1));
}
// ---

typedef struct {
    int health;
} health_t;

entt::entity create_entity(
    b2WorldId world,
    b2Vec2 pos,
    float radius,
    int health,
    Texture2D texture
) {
    entt::entity e = entities.create();
    b2BodyId body  = box2d_easy_circle_dynamic(world, pos, radius);

    entities.emplace<entity_body_t>(
        e,
        entity_body_t{
            body,
            radius,
            texture,
        }
    );
    entities.emplace<health_t>(
        e,
        health_t{
            health
        }
    );
    body_set_entity(body, e);

    return e;
}

void damage_entity(b2BodyId body, int amount) {
    entt::entity e = body_get_entity(body);

    if (e == entt::null
    || !entities.valid(e)) {
        return;
    }

    if (auto * h = entities.try_get<health_t>(e)) {
        h->health -= amount;
        create_blood_splatter(b2Body_GetPosition(body));
    }
}

void health_reap(void) {
    std::vector<entt::entity> dead;
    for (auto [e, h] : entities.view<health_t>().each()) {
        if (h.health <= 0) {
            if (entities.all_of<player_t>(e)) {
                auto & p = entities.get<player_t>(e);
                p.is_alive = false;
            } else {
                dead.push_back(e);
            }
        }
    }
    entities.destroy(dead.begin(), dead.end());
}

/* Destroying an entity with a body also destroys the body
 */
void on_body_destroyed(entt::registry & reg, entt::entity e) {
    b2DestroyBody(reg.get<entity_body_t>(e).body);
}

bool init_entt(void) {
    entities.on_destroy<entity_body_t>().connect<&on_body_destroyed>();

    return true;
}
