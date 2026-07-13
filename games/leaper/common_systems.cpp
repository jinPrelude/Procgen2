#include "common_systems.h"

#include "tilemap.h"
#include "helpers.h"

#include <iostream>

// -------------------- Constants (from original leaper.cpp) --------------------

const int NSTEP = 5;                 // Frames per hop
const float MONSTER_RADIUS = 0.25f;  // Car half-height / spawn offset
const float LOG_RADIUS = 0.45f;

// Car themes (matches original asset_for_type order).
static const std::vector<std::string> car_assets = {
    "assets/misc_assets/car_yellow_5.png",
    "assets/misc_assets/car_black_1.png",
    "assets/misc_assets/car_blue_2.png",
    "assets/misc_assets/car_green_3.png",
    "assets/misc_assets/car_red_4.png"
};

// Frog hop frames (matches original PLAYER asset order).
static const std::vector<std::string> frog_assets = {
    "assets/misc_assets/frog1.png",
    "assets/misc_assets/frog2.png",
    "assets/misc_assets/frog4.png",
    "assets/misc_assets/frog6.png",
    "assets/misc_assets/frog7.png"
};

static float rand01(std::mt19937 &rng) {
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);
    return dist(rng);
}

static float randrange(std::mt19937 &rng, float lo, float hi) {
    std::uniform_real_distribution<float> dist(lo, hi);
    return dist(rng);
}

// AABB overlap with the original's threshold convention (has_collision).
static bool overlap(float ax, float ay, float arx, float ary,
                    float bx, float by, float brx, float bry, float margin) {
    return (std::fabs(ax - bx) < (arx + brx) + margin) &&
           (std::fabs(ay - by) < (ary + bry) + margin);
}

// -------------------- Sprite render --------------------

void System_Sprite_Render::update(float dt) {
    if (render_entities.size() != entities.size())
        render_entities.resize(entities.size());

    int index = 0;

    for (auto const &e : entities) {
        auto &sprite = c.get_component<Component_Sprite>(e);
        render_entities[index] = std::make_pair(sprite.z, e);
        index++;
    }

    std::sort(render_entities.begin(), render_entities.end(), [](const std::pair<float, Entity> &left, const std::pair<float, Entity> &right) {
        return left.first < right.first;
    });
}

void System_Sprite_Render::render(Sprite_Render_Mode mode) {
    for (size_t i = 0; i < render_entities.size(); i++) {
        Entity e = render_entities[i].second;

        auto const &sprite = c.get_component<Component_Sprite>(e);
        auto const &transform = c.get_component<Component_Transform>(e);

        if (sprite.texture == nullptr)
            continue;

        if (mode == positive_z && sprite.z < 0.0f)
            continue;
        else if (mode == negative_z && sprite.z >= 0.0f)
            break;

        float scale = transform.scale * sprite.scale;
        Vector2 pos{ (transform.position.x + sprite.position.x) * unit_to_pixels, (transform.position.y + sprite.position.y) * unit_to_pixels };
        float draw_scale = scale * unit_to_pixels / sprite.texture->width;
        float alpha = sprite.tint.a / 255.0f;

        float rot = transform.rotation + sprite.rotation;

        if (rot != 0.0f)
            gr.render_texture_rotated(sprite.texture, pos, rot, draw_scale, alpha);
        else
            gr.render_texture(sprite.texture, pos, draw_scale, alpha, sprite.flip_x);
    }
}

// -------------------- Cars --------------------

void System_Car::init() {
    car_textures.resize(car_assets.size());
    for (size_t i = 0; i < car_assets.size(); i++)
        car_textures[i].load(car_assets[i]);
}

void System_Car::spawn(std::mt19937 &rng, const std::vector<Lane> &lanes, int world_dim,
                       const Vector2 &agent_pos, float agent_rx, float agent_ry) {
    const float rx = 2.0f * MONSTER_RADIUS; // 0.5
    const float ry = MONSTER_RADIUS;        // 0.25

    for (const Lane &lane : lanes) {
        float speed = lane.speed;
        float spawn_prob = std::fabs(speed) / 6.0f;

        if (rand01(rng) >= spawn_prob)
            continue;

        float x = speed > 0.0f ? (-MONSTER_RADIUS) : (world_dim + MONSTER_RADIUS);

        // has_any_collision: don't spawn on top of an existing car or the frog.
        bool blocked = overlap(x, lane.y, rx, ry, agent_pos.x, agent_pos.y, agent_rx, agent_ry, 0.0f);
        for (Entity o : entities) {
            if (blocked)
                break;
            const auto &ot = c.get_component<Component_Transform>(o);
            const auto &oc = c.get_component<Component_Car>(o);
            if (overlap(x, lane.y, rx, ry, ot.position.x, ot.position.y, oc.rx, oc.ry, 0.0f))
                blocked = true;
        }
        if (blocked)
            continue;

        std::uniform_int_distribution<int> theme_dist(0, (int)car_textures.size() - 1);
        int theme = theme_dist(rng);

        Entity e = c.create_entity();

        c.add_component(e, Component_Transform{ .position{ x, lane.y } });
        c.add_component(e, Component_Dynamics{ .velocity{ speed, 0.0f } });
        c.add_component(e, Component_Car{ .rx = rx, .ry = ry, .erase = false });
        c.add_component(e, Component_Sprite{ .position{ -rx, -ry }, .rotation = (speed < 0.0f ? (float)M_PI : 0.0f), .scale = 2.0f * rx, .z = 1.0f, .texture = &car_textures[theme] });
    }
}

void System_Car::update(float dt, int world_dim) {
    std::vector<Entity> to_erase;

    for (auto const &e : entities) {
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &car = c.get_component<Component_Car>(e);

        transform.position.x += dynamics.velocity.x * dt;

        if (transform.position.x + car.rx < 0.0f || transform.position.x - car.rx > world_dim) {
            car.erase = true;
            to_erase.push_back(e);
        }
    }

    for (Entity e : to_erase)
        c.destroy_entity(e);
}

// -------------------- Logs --------------------

void System_Log::init() {
    log_texture.load("assets/misc_assets/elementWood044.png");
}

void System_Log::spawn(std::mt19937 &rng, const std::vector<Lane> &lanes, int world_dim,
                       const Vector2 &agent_pos, float agent_rx, float agent_ry) {
    const float r = LOG_RADIUS;

    for (const Lane &lane : lanes) {
        float speed = lane.speed;
        float spawn_prob = std::fabs(speed) / 2.0f;

        if (rand01(rng) >= spawn_prob)
            continue;

        float x = speed > 0.0f ? (-LOG_RADIUS) : (world_dim + LOG_RADIUS);

        bool blocked = overlap(x, lane.y, r, r, agent_pos.x, agent_pos.y, agent_rx, agent_ry, 0.0f);
        for (Entity o : entities) {
            if (blocked)
                break;
            const auto &ot = c.get_component<Component_Transform>(o);
            const auto &oc = c.get_component<Component_Log>(o);
            if (overlap(x, lane.y, r, r, ot.position.x, ot.position.y, oc.r, oc.r, 0.0f))
                blocked = true;
        }
        if (blocked)
            continue;

        Entity e = c.create_entity();

        c.add_component(e, Component_Transform{ .position{ x, lane.y } });
        c.add_component(e, Component_Dynamics{ .velocity{ speed, 0.0f } });
        c.add_component(e, Component_Log{ .r = r, .erase = false });
        c.add_component(e, Component_Sprite{ .position{ -r, -r }, .scale = 2.0f * r, .z = 1.0f, .texture = &log_texture });
    }
}

void System_Log::update(float dt, int world_dim) {
    std::vector<Entity> to_erase;

    for (auto const &e : entities) {
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &log = c.get_component<Component_Log>(e);

        transform.position.x += dynamics.velocity.x * dt;

        if (transform.position.x + log.r < 0.0f || transform.position.x - log.r > world_dim) {
            log.erase = true;
            to_erase.push_back(e);
        }
    }

    for (Entity e : to_erase)
        c.destroy_entity(e);
}

// -------------------- Finish line --------------------

void System_Finish::init() {
    finish_texture.load("assets/misc_assets/finish2.png");
}

void System_Finish::spawn(const Vector2 &pos, float half_width) {
    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos });
    c.add_component(e, Component_Finish{ .rx = half_width, .ry = 0.5f });
}

void System_Finish::render() {
    for (auto const &e : entities) {
        const auto &transform = c.get_component<Component_Transform>(e);
        const auto &finish = c.get_component<Component_Finish>(e);

        Vector2 top_left{ transform.position.x - finish.rx, transform.position.y - finish.ry };
        gr.render_texture_tiled(&finish_texture, top_left, 2.0f * finish.rx, 2.0f * finish.ry, 1.0f);
    }
}

// -------------------- Player (frog) --------------------

void System_Agent::init() {
    frog_textures.resize(frog_assets.size());
    for (size_t i = 0; i < frog_assets.size(); i++)
        frog_textures[i].load(frog_assets[i]);
}

void System_Agent::spawn(const Vector2 &pos) {
    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos });
    c.add_component(e, Component_Dynamics{});
    c.add_component(e, Component_Agent{ .action = 0, .image_theme = 0, .rx = 0.4f, .ry = 0.4f });
}

Vector2 System_Agent::agent_position() {
    for (auto const &e : entities)
        return c.get_component<Component_Transform>(e).position;
    return Vector2{ 0.0f, 0.0f };
}

static void decay_vel(float &vel, float vel_decay) {
    float s = (vel > 0.0f) ? 1.0f : ((vel == 0.0f) ? 0.0f : -1.0f);
    vel = std::fabs(vel) - vel_decay;
    if (vel < 0.0f)
        vel = 0.0f;
    vel = vel * s;
}

void System_Agent::step_movement(int action, float dt, float maxspeed, float vel_decay, int world_dim) {
    for (auto const &e : entities) {
        auto &agent = c.get_component<Component_Agent>(e);
        agent.action = action;

        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);

        // Advance the hop animation (image_theme 1..4 cycle back to 0).
        if (agent.image_theme >= 1)
            agent.image_theme = (agent.image_theme + 1) % NSTEP;

        // Decode action (special actions 9..14 stand still).
        int move_action = (action >= 9) ? 4 : (action % 9);
        float action_vx = (float)(move_action / 3 - 1);
        float action_vy = -(float)(move_action % 3 - 1); // procgen up (+1) -> screen -y

        // A new hop only starts when stationary; x takes priority over y.
        if (dynamics.velocity.x == 0.0f && dynamics.velocity.y == 0.0f) {
            if (action_vx != 0.0f) {
                dynamics.velocity.x = maxspeed * action_vx;
                agent.image_theme = 1;
                transform.rotation = (dynamics.velocity.x > 0.0f ? 1.0f : -1.0f) * (float)M_PI / 2.0f;
            } else if (action_vy != 0.0f) {
                dynamics.velocity.y = maxspeed * action_vy;
                agent.image_theme = 1;
                transform.rotation = (dynamics.velocity.y < 0.0f) ? 0.0f : (float)M_PI; // up -> 0, down -> PI
            }
        }

        decay_vel(dynamics.velocity.x, vel_decay);
        decay_vel(dynamics.velocity.y, vel_decay);

        transform.position.x += dynamics.velocity.x * dt;
        transform.position.y += dynamics.velocity.y * dt;

        // The frog is walled inside the board: a self-driven hop into an edge is
        // arrested (original blocks it via out_of_bounds_object). Only the log
        // carry in post_step can push the frog off the board (-> drowning/OOB).
        transform.position.x = std::max(agent.rx, std::min((float)world_dim - agent.rx, transform.position.x));
        transform.position.y = std::max(agent.ry, std::min((float)world_dim - agent.ry, transform.position.y));
    }
}

System_Agent::Result System_Agent::check_lethal(const std::shared_ptr<System_Car> &car,
                                                const std::shared_ptr<System_Finish> &finish) {
    Result result;

    for (auto const &e : entities) {
        const auto &agent = c.get_component<Component_Agent>(e);
        const auto &transform = c.get_component<Component_Transform>(e);
        const auto &dynamics = c.get_component<Component_Dynamics>(e);

        // Cars are lethal on contact.
        for (Entity ce : car->get_entities()) {
            const auto &ct = c.get_component<Component_Transform>(ce);
            const auto &cc = c.get_component<Component_Car>(ce);
            if (overlap(transform.position.x, transform.position.y, agent.rx, agent.ry, ct.position.x, ct.position.y, cc.rx, cc.ry, 0.0f)) {
                result.alive = false;
                break;
            }
        }

        // Finish line: win only when landed (stationary).
        bool stationary = (dynamics.velocity.x == 0.0f && dynamics.velocity.y == 0.0f);
        if (stationary) {
            for (Entity fe : finish->get_entities()) {
                const auto &ft = c.get_component<Component_Transform>(fe);
                const auto &fc = c.get_component<Component_Finish>(fe);
                if (overlap(transform.position.x, transform.position.y, agent.rx, agent.ry, ft.position.x, ft.position.y, fc.rx, fc.ry, 0.0f)) {
                    result.won = true;
                    break;
                }
            }
        }
    }

    return result;
}

System_Agent::Result System_Agent::post_step(const std::shared_ptr<System_Log> &log,
                                             const std::shared_ptr<System_Tilemap> &tilemap, int world_dim) {
    Result result;

    for (auto const &e : entities) {
        const auto &agent = c.get_component<Component_Agent>(e);
        auto &transform = c.get_component<Component_Transform>(e);
        const auto &dynamics = c.get_component<Component_Dynamics>(e);

        // Standing on a log? (original margin = -agent->rx tightens the overlap.)
        bool on_log = false;
        float log_vx = 0.0f;
        float margin = -agent.rx;

        for (Entity le : log->get_entities()) {
            const auto &lt = c.get_component<Component_Transform>(le);
            const auto &lc = c.get_component<Component_Log>(le);
            const auto &ld = c.get_component<Component_Dynamics>(le);
            if (overlap(transform.position.x, transform.position.y, agent.rx, agent.ry, lt.position.x, lt.position.y, lc.r, lc.r, margin)) {
                on_log = true;
                log_vx = ld.velocity.x;
            }
        }

        bool stationary = (dynamics.velocity.x == 0.0f && dynamics.velocity.y == 0.0f);

        // Drown: landed in water without a log.
        Tile_ID tile = tilemap->get((int)std::floor(transform.position.x), (int)std::floor(transform.position.y));
        if (tile == water && !on_log && stationary)
            result.alive = false;

        // Ride the log.
        if (on_log)
            transform.position.x += log_vx;

        // Fell off the board.
        if (transform.position.x + agent.rx < 0.0f || transform.position.y + agent.ry < 0.0f ||
            transform.position.x - agent.rx > world_dim || transform.position.y - agent.ry > world_dim)
            result.alive = false;
    }

    return result;
}

void System_Agent::render() {
    for (auto const &e : entities) {
        const auto &agent = c.get_component<Component_Agent>(e);
        const auto &transform = c.get_component<Component_Transform>(e);

        int frame = agent.image_theme % (int)frog_textures.size();
        Asset_Texture* tex = &frog_textures[frame];

        // Draw ~1 tile, centred on the agent, rotated to face the hop direction.
        float draw_scale = 1.0f * unit_to_pixels / (float)tex->width;
        Vector2 pos{ (transform.position.x - 0.5f) * unit_to_pixels, (transform.position.y - 0.5f) * unit_to_pixels };

        if (transform.rotation != 0.0f)
            gr.render_texture_rotated(tex, pos, transform.rotation, draw_scale, 1.0f);
        else
            gr.render_texture(tex, pos, draw_scale, 1.0f);
    }
}
