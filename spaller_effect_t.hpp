#include <cmath>
#include <cstdlib>
#include <vector>

struct splatter_config_t {
    Color color      = Color{ 150, 0, 0, 255 };
    float size       = 4.0f;          // pixel-mode square edge length
    //float clip_size  = 20.0f;         // clip-mode draw size
    int   count      = 5;             // particles per splatter
    int   lifetime   = 60;            // ticks before should_be_destroyed()
    float gravity    = 98.0f / 200;
    float direction  = 0.0f;          // radians; 0 = straight up, positive = clockwise
    float deviation  = 0.8f;          // radians; total random spread centered on direction
    float min_speed  = 1.0f;
    float max_speed  = 10.0f;
};

class splatter_effect_t final {
  public:
    class BloodParticle final {
      public:
        Color   color;
        float   size;
        //float   clip_size;
        float   gravity;
        Vector2 position;
        Vector2 velocity;

        void update(void) {
            position.x += velocity.x;
            position.y -= velocity.y;
            velocity.y -= gravity;
        }

        void draw(void) const {
            //if (clip_mode) {
            //    DrawTexturePro(
            //        clip_texture,
            //        Rectangle{ 0, 0, (float)clip_texture.width, (float)clip_texture.height },
            //        Rectangle{ position.x, position.y, clip_size, clip_size },
            //        Vector2{ 0, 0 },
            //        0.0f,
            //        color
            //    );
            //} else {
                DrawRectangle((int)position.x, (int)position.y, (int)size, (int)size, color);
            //}
        }
    };

    // ---

    splatter_config_t             cfg;
    unsigned long long            birth_tick;
    unsigned long long            update_tick;
    std::vector<BloodParticle>    blood_particles;

    splatter_effect_t(
        int x,
        int y,
        unsigned long long tick,
        const splatter_config_t & config = {}
    ) :
        cfg(config),
        birth_tick(tick),
        update_tick(tick)
    {
        blood_particles.reserve(cfg.count);
        for (int i = 0; i < cfg.count; i++) {
            BloodParticle p;
            p.color     = cfg.color;
            p.size      = cfg.size;
            //p.clip_size = cfg.clip_size;
            p.gravity   = cfg.gravity;
            p.position  = Vector2{ (float)x, (float)y };

            // Pick a random angle inside the cone, then a random speed.
            float angle = cfg.direction + cfg.deviation * (frand() - 0.5f);
            float speed = cfg.min_speed + frand() * (cfg.max_speed - cfg.min_speed);
            p.velocity  = Vector2{ speed * std::sin(angle), speed * std::cos(angle) };

            blood_particles.push_back(p);
        }
    }

    void update(unsigned long long tick) {
        update_tick = tick;
        for (auto & p : blood_particles) { p.update(); }
    }

    void draw(void) const {
        for (const auto & p : blood_particles) { p.draw(); }
    }

    bool should_be_destroyed(void) const {
        return birth_tick + cfg.lifetime < update_tick;
    }

  private:
    static float frand(void) {
        return rand() / (float)RAND_MAX;
    }
};
