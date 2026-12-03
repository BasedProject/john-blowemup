#include "spaller_effect_t.hpp"

// Shared spawn path: each splatter is its own entity with a splatter_effect_t component.
inline entt::entity create_splatter(b2Vec2 pos, const splatter_config_t & cfg) {
    entt::entity e = entities.create();
    entities.emplace<splatter_effect_t>(e, (int)pos.x, (int)pos.y, current_tick(), cfg);
    return e;
}

// Default config is the original blood look.
inline entt::entity create_blood_splatter(b2Vec2 pos) {
    splatter_config_t cfg;
    cfg.color     = RED;
    cfg.size      = 3.0f;
    cfg.count     = 20;
    cfg.lifetime  = 120;
    cfg.gravity   = -0.01f;
    cfg.min_speed = 1.0f;
    cfg.max_speed = 4.0f;
    cfg.deviation = 0.8f;
    return create_splatter(pos, cfg);
}

// Impact debris, spraying along the bullet's travel direction.
// dir is in the same space as the splatter's "up" (+y); angle 0 is +y.
inline entt::entity create_bullet_splatter(b2Vec2 pos, b2Vec2 dir) {
    splatter_config_t cfg;
    cfg.color     = Color{ 200, 200, 200, 255 };   // placeholder grey debris
    cfg.size      = 2.0f;
    cfg.count     = 8;
    cfg.lifetime  = 45;
    cfg.gravity   = 0.0f;
    cfg.min_speed = 1.0f;
    cfg.max_speed = 5.0f;
    cfg.direction = std::atan2(dir.x, dir.y);      // 0 = +y, positive toward +x
    cfg.deviation = 0.5f;
    return create_splatter(pos, cfg);
}

// Advances every splatter and destroys the expired ones.
inline void effects_update(unsigned long long tick) {
    std::vector<entt::entity> expired;

    for (auto [e, s] : entities.view<splatter_effect_t>().each()) {
        s.update(tick);
        if (s.should_be_destroyed()) expired.push_back(e);
    }

    // Destroy after iterating; destroying inside the view loop invalidates it.
    for (entt::entity e : expired) entities.destroy(e);
}

// Draws every live splatter. Call after the world and entities are drawn.
inline void effects_draw(void) {
    for (auto [e, s] : entities.view<splatter_effect_t>().each()) {
        s.draw();
    }
}
