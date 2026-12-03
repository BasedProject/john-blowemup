/* @BAKE
    g++ -std=c++20 -Ilibrary -o john-blowemup.out $@ -Wall -lbox2d -lClipper2 $(pkg-config --cflags --libs raylib)
   @STOP
*/
#define TINYOBJLOADER_IMPLEMENTATION
#define BOX2D_EASY_IMPLEMENTATION
#define FOG_OF_WAR_IMPLEMENTATION
#define NAVMESH_IMPLEMENTATION
#define NAVMESH_WITH_BOX2D

#include <stdio.h>
#include <stdint.h>
#include <limits.h>
#include <string>
#include <vector>
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>
#include <box2d/box2d.h>
#include "tiny_obj_loader.h"
#include "box2d-debugdraw-raylib.h"
#include "box2d-easy.h"
#include "swappopp_vector.hpp"
#include "entt.hpp"
#include "Resource_manager.hpp"

#include "CDT.h"
#include "clipper2/clipper.h"

#include "fog-of-war.h"
#include "navmesh.hpp"

using namespace std;
using namespace tinyobj;

const int W = 1000;
const int H = 1000;

inline
unsigned long long current_tick(void) {
    return (unsigned long long)(GetTime() * 60.0);
}

Resource_manager<Texture2D> * tms;

/* To understand where things are stored, the following 3 categories must be known:
 * - object : something physical in the world, exists in box2d
 * - entity : character or prop, exists in entt and box2d
 * - aux    : mostly bullets, ducktape layed on top
 */
entt::registry entities;

bool init_world(b2WorldId & world) {
    box2d_easy_init();

    b2WorldDef worldDef = b2DefaultWorldDef();
    worldDef.gravity = (b2Vec2){0.0f, 0.0f};
    world = b2CreateWorld(&worldDef);

    return true;
}

typedef struct {
    float speed;
    Camera2D camera;
    bool is_alive;
    int last_health = INT_MIN;
    int hurt_frames = 0;
} player_t;

bool has_won = false;

#include "effect.hpp"

#include "obj-on-box2d.hpp"
#include "entt-on-box2d.hpp"

#include "bullet.hpp"
#include "player.hpp"
#include "turret.hpp"
#include "zombie.hpp"
#include "tea.hpp"
#include "reward.hpp"

void draw_entity(const entity_body_t& entity) {
    const b2Vec2 position = b2Body_GetPosition(entity.body);
    const float angle = b2Rot_GetAngle(b2Body_GetRotation(entity.body));

    const float diameter = entity.radius * 2.0f;

    DrawTexturePro(
        entity.texture,
        Rectangle{
            0,
            0,
            static_cast<float>(entity.texture.width),
            -static_cast<float>(entity.texture.height),
        },
        Rectangle{
            position.x,
            position.y,
            diameter,
            diameter,
        },
        Vector2{
            entity.radius,
            entity.radius,
        },
        angle * RAD2DEG,
        WHITE
    );
}

void draw_entities(void) {
    for (const auto& [entity, body] :
         entities.view<entity_body_t>().each()) {
        draw_entity(body);
    }
}

void reward_scene(void) {
    // Fill in the life event before shipping. Kept as-is until then.
    const char * message  = "Congratulation to your\n[REDACTED-LIFE-EVENT], Emil!";
    const int font_size   = 40;
    const int spawn_every = 3;   // frames between new splatters
    int frame             = 0;

    while (!WindowShouldClose()) {
        // No input is read in this scene.

        if (frame % spawn_every == 0) {
            splatter_config_t cfg;
            cfg.color = Color{
                (unsigned char)GetRandomValue(80, 255),
                (unsigned char)GetRandomValue(0, 255),
                (unsigned char)GetRandomValue(0, 255),
                255
            };
            cfg.size      = (float)GetRandomValue(2, 8);
            cfg.direction = 0.0f;
            cfg.deviation = GetRandomValue(20, 200) / 100.0f;    // 0.2 .. 2.0 rad
            cfg.count     = GetRandomValue(5, 24);
            cfg.min_speed = 2.0f;
            cfg.min_speed = 6.0f;

            b2Vec2 pos{
                (float)GetRandomValue(0, GetScreenWidth()),
                (float)GetRandomValue(0, GetScreenHeight())
            };
            create_splatter(pos, cfg);
        }
        frame++;

        effects_update(current_tick());

        BeginDrawing();
        ClearBackground(BLACK);
        effects_draw();

        int text_w = MeasureText(message, font_size);
        DrawText(
            message,
            (GetScreenWidth() - text_w) / 2,
            (GetScreenHeight() - font_size) / 2,
            font_size,
            WHITE
        );
        EndDrawing();
    }
}

signed main(void) {
    InitWindow(W, H, "John Blowemup - EmilEmilEmil");
    SetTargetFPS(60);

    b2WorldId world;
    init_world(world);
    init_entt();

    b2DebugDraw dd;
    draw_context_t my_context = (draw_context_t) {
        .world_offset = (Vector2) {
           0,
           0,
        },
        .scale = 1.0f,
    };

    dd = Createb2RaylibDebugDraw(&my_context, false);

    tms = new Resource_manager<Texture2D>(
        LoadTexture,
        UnloadTexture,
        IsTextureValid,
        []() -> Texture2D {
            Texture2D r;

            Image img = GenImageColor(50, 50, BLACK);

            ImageDrawRectangle(&img,  0,  0, 25, 25, PURPLE);
            ImageDrawRectangle(&img, 25, 25, 25, 25, PURPLE);

            r = LoadTextureFromImage(img);
            UnloadImage(img);

            return r;
        }()
    );
    tms->get("asset/emil.png");
    tms->get("asset/emil-dead.png");
    tms->get("asset/skelington.png");
    tms->get("asset/zombie.png");
    tms->get("asset/tea.png");
    tms->get("asset/reward.png");

    do {
        string warn;
        string err;

        auto obj = LoadObjOptTyped(
            "asset/blow.obj",
            &warn,
            &err
        );

        puts(warn.c_str());
        puts(err.c_str());

        CreateGeometries(world, obj);
    } while (0);

    initialize_path_finding_for_zombies(world);
    bullets_t bullets;

    entt::entity player = create_player(
        world,
        (b2Vec2) {
            0.0f,
            -100.0f,
        }
    );
    // enterance
    create_turret(
        world,
        (b2Vec2) {
            50.0f,
            355.0f,
        }
    );
    create_turret(
        world,
        (b2Vec2) {
            90.0f,
            240.0f,
        }
    );
    // living room
    create_turret(
        world,
        (b2Vec2) {
            -215.0f,
            160.0f,
        }
    );
    create_turret(
        world,
        (b2Vec2) {
            -190.0f,
            190.0f,
        }
    );
    create_turret(
        world,
        (b2Vec2) {
            -150.0f,
            230.0f,
        }
    );
    create_zombie(
        world,
        (b2Vec2) {
            -24.0f,
            24.0f,
        }
    );
    create_zombie(
        world,
        (b2Vec2) {
            -426.0f,
            350.0f,
        }
    );
    create_zombie(
        world,
        (b2Vec2) {
            -450.0f,
            320.0f,
        }
    );
    // backroom
    for (int i = 0; i < 2; ++i) {
        for (int h = 0; h < 8; ++h) {
            create_zombie(
                world,
                (b2Vec2) {
                    -524.0f + h * (ZOMBIE_RADIUS + 5),
                    -100.0f + i * 40,
                }
            );
        }
    }
    // tea
    create_tea(
        world,
        (b2Vec2) {
            188.0f,
            -128.0f,
        }
    );
    create_tea(
        world,
        (b2Vec2) {
            92.0f,
            22.0f,
        }
    );
    create_tea(
        world,
        (b2Vec2) {
            -360.0f,
            250.0f,
        }
    );
    create_tea(
        world,
        (b2Vec2) {
            -345.0f,
            250.0f,
        }
    );
    // reward
    create_reward(
        world,
        (b2Vec2) {
            -475,
            -92,
        }
    );

    while (!WindowShouldClose()) {
        bool is_alive = entities.get<player_t>(player).is_alive;

        // -- Input
        if (is_alive) {
            player_update(player);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                spawn_bullet(bullets, player);
            }
        }

        // -- Update
        if (has_won) {
            reward_scene();
        }

        b2World_Step(world, 0.2, 1);
        process_tea_sensor_events(world);
        process_reward_sensor_events(world);
        turrets_update(world, player, bullets);
        zombies_update(world, player);
        bullets_update(world, bullets);
        effects_update(current_tick());
        player_camera_update(player);
        health_reap();

        // -- Draw
        BeginDrawing();
        ClearBackground(SKYBLUE);

        do {
            player_camera_begin(player);

            b2World_Draw(world, &dd);
            if (is_alive) {
                draw_laser(world, player);
            }
            draw_entities();
            bullets_draw(bullets);
            effects_draw();

            fog_of_war_draw(
                world,
                entities.get<player_t>(player).camera,
                b2Body_GetPosition(
                    entities.get<entity_body_t>(player).body
                ),
                0.0f,
                BLACK
            );
            //fog_of_war_draw_debug(RED, GREEN);

            player_camera_end();
        } while (0);

        draw_debug_hud(player);
        draw_hud(player);

        if (!is_alive) {
            DrawText(
                "You died! (ctrl+c)",
                20,
                20,
                64,
                WHITE
            );
        }

        EndDrawing();
    }

    return 0;
}
