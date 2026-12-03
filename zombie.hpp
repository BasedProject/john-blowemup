#include <algorithm>
#include <random>

// ---------------------------------------------------------------------------
// !!!  HARD-CODED MAP BOUNDS  !!!
//
// The navmesh covers the level extents, hard-coded as:
//     top-left = (-550, 400)   bottom-right = (230, -150)
// which in NavRect (min, max) form is:
//     min = (-550, -150)       max = (230, 400)
//
// If the level size changes, update these numbers. Zombies outside this
// rectangle have no navmesh and fall back to straight-line steering.
// !!!  END HARD-CODED MAP BOUNDS  !!!
// ---------------------------------------------------------------------------
static const NavRect ZOMBIE_AREA = {{-550.0f, -150.0f}, {230.0f, 400.0f}};

const float ZOMBIE_SPEED          = 11.0f;   // slightly faster than the player
const float ZOMBIE_RADIUS         = 12.0f;   // also the navmesh agent radius
const float ZOMBIE_SHAMBLE        = 0.4f;    // sideways wobble, fraction of speed
const float ZOMBIE_REPATH_TIME    = 0.5f;    // seconds between A* replans
const float ZOMBIE_WAYPOINT_REACH = 2.0f;    // distance at which a waypoint counts as reached
const float ZOMBIE_TOUCH_MARGIN   = 1.0f;    // extra gap that still counts as touching
const float ZOMBIE_ATTACK_DELAY   = 1.0f;    // seconds between bites
const int   ZOMBIE_DAMAGE         = 5;
const float ZOMBIE_ACTIVATE_DIST  = 300.0f;  // N: straight-line, through walls, latched on first contact

typedef struct {
    std::vector<NavVec2> path;     // waypoints from the last replan, ending at the player
    size_t path_next;              // index of the waypoint currently being approached
    float  repath_timer;           // seconds until the next replan
    float  attack_cooldown;        // seconds until it may bite again
    float  shamble_timer;          // seconds until the sideways wobble is redrawn
    float  shamble_side;           // -1..1, current lateral wobble
    bool   active;
} zombie_t;

static Navmesh g_zombie_navmesh;
static bool    g_zombie_nav_ready = false;
static std::mt19937 g_zombie_rng{12345u};

static float zrand(float lo, float hi) {
    std::uniform_real_distribution<float> d(lo, hi);
    return d(g_zombie_rng);
}

void initialize_path_finding_for_zombies(b2WorldId world) {
    std::vector<NavPolygon> obstacles;
    navmesh_collect_obstacles_box2d(world, ZOMBIE_AREA, obstacles);

    NavmeshOptions opt;
    opt.agent_radius = ZOMBIE_RADIUS + 1.0f;   // obstacles inflated so zombies fit
    opt.cell_size    = 25.0f;                  // granularity: smaller = more triangles, finer paths

    g_zombie_nav_ready = navmesh_build(g_zombie_navmesh, obstacles, ZOMBIE_AREA, opt);
}

entt::entity create_zombie(b2WorldId world, b2Vec2 pos) {
    entt::entity e = create_entity(
        world,
        pos,
        ZOMBIE_RADIUS,
        30,                              // assumed: health, same as turret call
        tms->get("asset/zombie.png")
    );
    entities.emplace<zombie_t>(e, zombie_t{
        {},                              // path
        0,                               // path_next
        zrand(0.0f, ZOMBIE_REPATH_TIME), // stagger replans so they don't all hit A* on one frame
        0.0f,
        0.0f,
        0.0f,
        false,
    });
    return e;
}

static void zombie_repath(zombie_t & z, b2Vec2 zpos, b2Vec2 ppos) {
    NavVec2 from{zpos.x, zpos.y};
    NavVec2 to{ppos.x, ppos.y};

    z.path.clear();
    if (!g_zombie_nav_ready || !navmesh_find_path(g_zombie_navmesh, from, to, z.path)) {
        z.path = {to};   // fallback: walk straight at the player
    }
    z.path_next = z.path.size() > 1 ? 1 : 0;
}

void zombies_update(b2WorldId world, entt::entity player) {
    const auto & pb = entities.get<entity_body_t>(player);
    auto &       ph = entities.get<health_t>(player);
    b2Vec2 ppos = b2Body_GetPosition(pb.body);

    for (auto [e, z, zb] : entities.view<zombie_t, entity_body_t>().each()) {
        b2Vec2 zpos = b2Body_GetPosition(zb.body);

        if (!z.active) {
            if (b2Length(b2Sub(ppos, zpos)) > ZOMBIE_ACTIVATE_DIST) {
                b2Body_SetLinearVelocity(zb.body, b2Vec2{0.0f, 0.0f});
                continue;
            }
            z.active = true;
            z.repath_timer = 0.0f;   // replan on the first active frame
        }

        // 1. Replan periodically. Every zombie chases the same target and ignores the others.
        z.repath_timer -= DT;
        if (z.repath_timer <= 0.0f) {
            zombie_repath(z, zpos, ppos);
            z.repath_timer = ZOMBIE_REPATH_TIME;
        }

        // 2. Advance past waypoints that are already reached.
        while (z.path_next + 1 < z.path.size()) {
            NavVec2 w = z.path[z.path_next];
            if (b2Length(b2Sub(b2Vec2{w.x, w.y}, zpos)) >= ZOMBIE_WAYPOINT_REACH) break;
            z.path_next++;
        }

        // 3. Steer toward the current waypoint, with a sideways shamble.
        b2Vec2 target = ppos;
        if (!z.path.empty()) {
            NavVec2 w = z.path[z.path_next];
            target = b2Vec2{w.x, w.y};
        }
        b2Vec2 to_t = b2Sub(target, zpos);
        b2Vec2 dir  = b2Length(to_t) > 1e-4f ? b2Normalize(to_t) : b2Vec2{0.0f, 0.0f};

        z.shamble_timer -= DT;
        if (z.shamble_timer <= 0.0f) {
            z.shamble_side  = zrand(-1.0f, 1.0f);
            z.shamble_timer = zrand(0.3f, 0.8f);
        }

        b2Vec2 side = {-dir.y, dir.x};
        b2Vec2 vel  = b2MulSV(ZOMBIE_SPEED, dir);
        vel = b2MulAdd(vel, ZOMBIE_SPEED * ZOMBIE_SHAMBLE * z.shamble_side, side);
        b2Body_SetLinearVelocity(zb.body, vel);

        // 4. Bite the player while touching. Keeps going while they're in contact.
        z.attack_cooldown = std::max(0.0f, z.attack_cooldown - DT);
        float touch_dist = zb.radius + pb.radius + ZOMBIE_TOUCH_MARGIN;
        if (z.attack_cooldown <= 0.0f && b2Length(b2Sub(ppos, zpos)) <= touch_dist) {
            ph.health -= ZOMBIE_DAMAGE;
            z.attack_cooldown = ZOMBIE_ATTACK_DELAY;
        }
    }
}
