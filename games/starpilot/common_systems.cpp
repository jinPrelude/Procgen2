#include "common_systems.h"

#include "helpers.h"

#include <iostream>

// -------------------- Constants --------------------

extern const float V_SCALE = 2.0f / 5.0f; // Global velocity scale
const float AGENT_MIXRATE = 0.5f;
const float AGENT_DECAY = 0.9f;
const float EXPLOSION_LIFETIME = 6.0f;

// Ship themes (7 used, matching NUM_SHIP_THEMES).
static const std::vector<std::string> ship_assets = {
    "assets/misc_assets/spaceShips_001.png",
    "assets/misc_assets/spaceShips_002.png",
    "assets/misc_assets/spaceShips_003.png",
    "assets/misc_assets/spaceShips_004.png",
    "assets/misc_assets/spaceShips_005.png",
    "assets/misc_assets/spaceShips_006.png",
    "assets/misc_assets/spaceShips_007.png"
};
static const std::vector<std::string> meteor_assets = {
    "assets/misc_assets/spaceMeteors_001.png",
    "assets/misc_assets/spaceMeteors_002.png",
    "assets/misc_assets/spaceMeteors_003.png",
    "assets/misc_assets/spaceMeteors_004.png",
    "assets/misc_assets/meteorGrey_big1.png",
    "assets/misc_assets/meteorGrey_big2.png",
    "assets/misc_assets/meteorGrey_big3.png",
    "assets/misc_assets/meteorGrey_big4.png"
};
static const std::vector<std::string> cloud_assets = {
    "assets/misc_assets/spaceEffect1.png", "assets/misc_assets/spaceEffect2.png",
    "assets/misc_assets/spaceEffect3.png", "assets/misc_assets/spaceEffect4.png",
    "assets/misc_assets/spaceEffect5.png", "assets/misc_assets/spaceEffect6.png",
    "assets/misc_assets/spaceEffect7.png", "assets/misc_assets/spaceEffect8.png",
    "assets/misc_assets/spaceEffect9.png"
};
static const std::vector<std::string> turret_assets = {
    "assets/misc_assets/spaceStation_018.png",
    "assets/misc_assets/spaceStation_019.png"
};

static bool is_lethal_enemy(int type) {
    return type == OBJ_FLYER || type == OBJ_FAST_FLYER || type == OBJ_TURRET || type == OBJ_METEOR;
}

static bool is_destructible(int type) {
    return type == OBJ_FLYER || type == OBJ_FAST_FLYER || type == OBJ_TURRET || type == OBJ_METEOR;
}

// Original is_out_of_bounds (strict >), so an entity spawned exactly at the edge
// (x = world_dim + r) is not immediately culled.
static bool is_oob(float x, float y, float r, int world_dim) {
    return (x + r < 0.0f) || (y + r < 0.0f) || (x - r > world_dim) || (y - r > world_dim);
}

static bool aabb(float ax, float ay, float arx, float ary, float bx, float by, float brx, float bry) {
    return (std::fabs(ax - bx) < arx + brx) && (std::fabs(ay - by) < ary + bry);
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
            gr.render_texture(sprite.texture, pos, draw_scale, alpha, sprite.flip_x, sprite.flip_y);
    }
}

// -------------------- Explosions --------------------

void System_Explosion::init() {
    explosion_texture.load("assets/misc_assets/explosion2.png");
}

void System_Explosion::spawn(const Vector2 &pos, float r) {
    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos });
    c.add_component(e, Component_Explosion{ .timer = EXPLOSION_LIFETIME, .r = r, .erase = false });
    c.add_component(e, Component_Sprite{ .position{ -r, -r }, .scale = 2.0f * r, .z = 2.0f, .texture = &explosion_texture });
}

void System_Explosion::update(float dt) {
    std::vector<Entity> to_erase;

    for (auto const &e : entities) {
        auto &ex = c.get_component<Component_Explosion>(e);
        auto &sprite = c.get_component<Component_Sprite>(e);

        ex.timer -= dt;

        if (ex.timer <= 0.0f) {
            ex.erase = true;
            to_erase.push_back(e);
            continue;
        }

        // Fade out over the lifetime.
        sprite.tint.a = (uint8_t)(255.0f * (ex.timer / EXPLOSION_LIFETIME));
    }

    for (Entity e : to_erase)
        c.destroy_entity(e);
}

// -------------------- Bullets --------------------

void System_Bullet::init() {
    bullet_textures.resize(4);
    bullet_textures[OBJ_BULLET_PLAYER].load("assets/misc_assets/towerDefense_tile295.png");
    bullet_textures[OBJ_BULLET2].load("assets/misc_assets/towerDefense_tile296.png");
    bullet_textures[OBJ_BULLET3].load("assets/misc_assets/towerDefense_tile297.png");
}

void System_Bullet::spawn(const Vector2 &pos, const Vector2 &vel, float r, int type, bool from_player) {
    Entity e = c.create_entity();

    // Point the bullet sprite along its travel direction.
    float rotation = (vel.x != 0.0f || vel.y != 0.0f) ? (-std::atan2(vel.y, vel.x) - (float)M_PI / 2.0f) : 0.0f;

    c.add_component(e, Component_Transform{ .position = pos, .rotation = rotation });
    c.add_component(e, Component_Dynamics{ .velocity = vel });
    c.add_component(e, Component_Bullet{ .from_player = from_player, .r = r, .erase = false });
    c.add_component(e, Component_Sprite{ .position{ -r, -r }, .scale = 2.0f * r, .z = 1.0f, .texture = &bullet_textures[type] });
}

void System_Bullet::update(float dt, int world_dim) {
    std::vector<Entity> to_erase;

    for (auto const &e : entities) {
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &bullet = c.get_component<Component_Bullet>(e);

        transform.position.x += dynamics.velocity.x * dt;
        transform.position.y += dynamics.velocity.y * dt;

        if (bullet.erase || is_oob(transform.position.x, transform.position.y, bullet.r, world_dim)) {
            bullet.erase = true;
            to_erase.push_back(e);
        }
    }

    for (Entity e : to_erase)
        c.destroy_entity(e);
}

// -------------------- Enemies --------------------

void System_Enemy::init() {
    textures.resize(OBJ_FINISH + 1);

    textures[OBJ_FLYER].resize(ship_assets.size());
    textures[OBJ_FAST_FLYER].resize(ship_assets.size());
    for (size_t i = 0; i < ship_assets.size(); i++) {
        textures[OBJ_FLYER][i].load(ship_assets[i]);
        textures[OBJ_FAST_FLYER][i].load(ship_assets[i]);
    }

    textures[OBJ_METEOR].resize(meteor_assets.size());
    for (size_t i = 0; i < meteor_assets.size(); i++)
        textures[OBJ_METEOR][i].load(meteor_assets[i]);

    textures[OBJ_CLOUD].resize(cloud_assets.size());
    for (size_t i = 0; i < cloud_assets.size(); i++)
        textures[OBJ_CLOUD][i].load(cloud_assets[i]);

    textures[OBJ_TURRET].resize(turret_assets.size());
    for (size_t i = 0; i < turret_assets.size(); i++)
        textures[OBJ_TURRET][i].load(turret_assets[i]);
}

void System_Enemy::spawn(const Enemy_Spawn &s) {
    Entity e = c.create_entity();

    int theme = s.theme % (int)textures[s.type].size();
    Asset_Texture* tex = &textures[s.type][theme];

    // Turrets are wide/short: match_aspect_ratio(match_width=true) -> ry = rx * h/w.
    // Every other enemy keeps a square r x r box (matches the original).
    float ry = s.r;
    if (s.type == OBJ_TURRET)
        ry = s.r * (float)tex->height / (float)tex->width;

    c.add_component(e, Component_Transform{ .position{ s.x, s.y }, .rotation = s.rotation });
    c.add_component(e, Component_Dynamics{ .velocity{ s.vx, s.vy } });
    c.add_component(e, Component_Enemy{ .type = s.type, .health = s.health, .fire_time = s.fire_time, .spawn_time = s.spawn_time, .r = s.r, .ry = ry, .erase = false });
    c.add_component(e, Component_Sprite{ .position{ -s.r, -ry }, .scale = 2.0f * s.r, .z = (float)s.render_z, .texture = tex });
}

void System_Enemy::update(float dt, int world_dim) {
    std::vector<Entity> to_erase;

    for (auto const &e : entities) {
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &enemy = c.get_component<Component_Enemy>(e);

        transform.position.x += dynamics.velocity.x * dt;
        transform.position.y += dynamics.velocity.y * dt;

        if (enemy.erase || is_oob(transform.position.x, transform.position.y, enemy.r, world_dim)) {
            enemy.erase = true;
            to_erase.push_back(e);
        }
    }

    for (Entity e : to_erase)
        c.destroy_entity(e);
}

static bool should_fire(int type, int fire_time, int spawn_time, int cur_time) {
    if (fire_time <= 0)
        return false;

    if (type == OBJ_TURRET)
        return (cur_time - spawn_time) % fire_time == 0;

    return cur_time - spawn_time == fire_time;
}

void System_Enemy::fire(int cur_time, const Vector2 &agent_pos,
                        const std::shared_ptr<System_Bullet> &bullet,
                        float bullet_r2, float bullet_r3, float vs_bullet2, float vs_bullet3, float v_scale) {
    // Collect first (spawning bullets mutates entity sets, but bullets live in a
    // different system so no invalidation; snapshot for clarity anyway).
    std::vector<std::tuple<Vector2, int>> to_fire; // (enemy pos, bullet type)

    for (auto const &e : entities) {
        const auto &enemy = c.get_component<Component_Enemy>(e);
        const auto &transform = c.get_component<Component_Transform>(e);

        if (!should_fire(enemy.type, enemy.fire_time, enemy.spawn_time, cur_time))
            continue;

        to_fire.push_back(std::make_tuple(transform.position, enemy.type));
    }

    for (auto &tf : to_fire) {
        Vector2 pos = std::get<0>(tf);
        int etype = std::get<1>(tf);

        int bullet_type = (etype == OBJ_TURRET) ? OBJ_BULLET3 : OBJ_BULLET2;
        float bullet_r = (bullet_type == OBJ_BULLET3) ? bullet_r3 : bullet_r2;
        float vs = (bullet_type == OBJ_BULLET3) ? vs_bullet3 : vs_bullet2;

        float dx = agent_pos.x - pos.x;
        float dy = agent_pos.y - pos.y;
        float dist = std::sqrt(dx * dx + dy * dy);
        if (dist < 1e-4f)
            dist = 1e-4f;

        float bv = vs * v_scale / dist;
        Vector2 vel{ dx * bv, dy * bv };

        bullet->spawn(pos, vel, bullet_r, bullet_type, false);
    }
}

float System_Enemy::resolve_deaths(const std::shared_ptr<System_Explosion> &explosion) {
    float reward = 0.0f;
    std::vector<Entity> to_erase;

    for (auto const &e : entities) {
        auto &enemy = c.get_component<Component_Enemy>(e);
        const auto &transform = c.get_component<Component_Transform>(e);

        if (enemy.health <= 0.0f && is_destructible(enemy.type) && !enemy.erase) {
            explosion->spawn(transform.position, 0.5f * enemy.r);
            reward += 1.0f;
            enemy.erase = true;
            to_erase.push_back(e);
        }
    }

    for (Entity e : to_erase)
        c.destroy_entity(e);

    return reward;
}

void System_Bullet::hit_enemies(const std::shared_ptr<System_Enemy> &enemy,
                                const std::shared_ptr<System_Explosion> &explosion) {
    std::vector<Entity> to_erase;

    for (auto const &be : entities) {
        auto &bullet = c.get_component<Component_Bullet>(be);

        if (!bullet.from_player || bullet.erase)
            continue;

        const auto &bt = c.get_component<Component_Transform>(be);

        for (Entity ee : enemy->get_entities()) {
            auto &en = c.get_component<Component_Enemy>(ee);

            // Player bullets pass through clouds; only destructibles take damage.
            if (en.erase || en.type == OBJ_CLOUD || !is_destructible(en.type))
                continue;

            const auto &et = c.get_component<Component_Transform>(ee);

            if (aabb(bt.position.x, bt.position.y, bullet.r, bullet.r, et.position.x, et.position.y, en.r, en.ry)) {
                bullet.erase = true;
                en.health -= 1.0f;
                explosion->spawn(bt.position, 0.5f * bullet.r);
                to_erase.push_back(be);
                break;
            }
        }
    }

    for (Entity e : to_erase)
        c.destroy_entity(e);
}

// -------------------- Finish line --------------------

void System_Finish::init() {
    finish_textures.resize(4);
    finish_textures[0].load("assets/misc_assets/spaceRockets_001.png");
    finish_textures[1].load("assets/misc_assets/spaceRockets_002.png");
    finish_textures[2].load("assets/misc_assets/spaceRockets_003.png");
    finish_textures[3].load("assets/misc_assets/spaceRockets_004.png");
}

void System_Finish::spawn(const Vector2 &pos, float ry, float vx, int theme) {
    Entity e = c.create_entity();

    int t = theme % (int)finish_textures.size();
    Asset_Texture* tex = &finish_textures[t];

    // match_aspect_ratio(false): rx = ry * aspect.
    float aspect = (float)tex->width / (float)tex->height;
    float rx = ry * aspect;

    Vector2 spawn_pos{ pos.x + rx, pos.y };

    c.add_component(e, Component_Transform{ .position = spawn_pos });
    c.add_component(e, Component_Dynamics{ .velocity{ vx, 0.0f } });
    c.add_component(e, Component_Finish{ .rx = rx, .ry = ry, .erase = false });
    c.add_component(e, Component_Sprite{ .position{ -rx, -ry }, .scale = 2.0f * rx, .z = 1.0f, .texture = tex });
}

void System_Finish::update(float dt) {
    for (auto const &e : entities) {
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        transform.position.x += dynamics.velocity.x * dt;
    }
}

// -------------------- Player --------------------

void System_Agent::init() {
    ship_texture.load("assets/misc_assets/playerShip2_blue.png");
}

void System_Agent::spawn(const Vector2 &pos, float r) {
    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos, .rotation = -(float)M_PI / 2.0f });
    c.add_component(e, Component_Dynamics{});
    c.add_component(e, Component_Agent{ .action = 0, .r = r });
}

Vector2 System_Agent::agent_position() {
    for (auto const &e : entities)
        return c.get_component<Component_Transform>(e).position;
    return Vector2{ 0.0f, 0.0f };
}

void System_Agent::move(float dt, int action, float maxspeed, int world_dim) {
    for (auto const &e : entities) {
        auto &agent = c.get_component<Component_Agent>(e);
        agent.action = action;

        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);

        int move_action = (action >= 9) ? 4 : (action % 9);
        float action_vx = (float)(move_action / 3 - 1);
        float action_vy = -(float)(move_action % 3 - 1); // procgen up (+1) -> screen -y

        // Default update_agent_velocity: v = 0.9 * ((1-0.5)*v + 0.5*maxspeed*a).
        dynamics.velocity.x = AGENT_DECAY * ((1.0f - AGENT_MIXRATE) * dynamics.velocity.x + AGENT_MIXRATE * maxspeed * action_vx);
        dynamics.velocity.y = AGENT_DECAY * ((1.0f - AGENT_MIXRATE) * dynamics.velocity.y + AGENT_MIXRATE * maxspeed * action_vy);

        transform.position.x += dynamics.velocity.x * dt;
        transform.position.y += dynamics.velocity.y * dt;

        // Walled inside the arena (original out_of_bounds_object blocks the agent);
        // a blocked axis has its into-wall velocity zeroed, like move_entity.
        float cx = std::max(agent.r, std::min((float)world_dim - agent.r, transform.position.x));
        float cy = std::max(agent.r, std::min((float)world_dim - agent.r, transform.position.y));
        if (cx != transform.position.x)
            dynamics.velocity.x = 0.0f;
        if (cy != transform.position.y)
            dynamics.velocity.y = 0.0f;
        transform.position.x = cx;
        transform.position.y = cy;
    }
}

void System_Agent::fire(int special_action, float bullet_r, float v_scale,
                        const std::shared_ptr<System_Bullet> &bullet) {
    for (auto const &e : entities) {
        const auto &agent = c.get_component<Component_Agent>(e);
        const auto &transform = c.get_component<Component_Transform>(e);

        float theta = (special_action == 2) ? (float)M_PI : 0.0f;
        Vector2 vel{ std::cos(theta) * v_scale, std::sin(theta) * v_scale };
        float x_off = agent.r * std::cos(theta);

        bullet->spawn(Vector2{ transform.position.x + x_off, transform.position.y }, vel, bullet_r, OBJ_BULLET_PLAYER, true);
    }
}

System_Agent::Result System_Agent::check_collisions(const std::shared_ptr<System_Enemy> &enemy,
                                                    const std::shared_ptr<System_Bullet> &bullet,
                                                    const std::shared_ptr<System_Finish> &finish) {
    Result result;

    for (auto const &e : entities) {
        const auto &agent = c.get_component<Component_Agent>(e);
        const auto &transform = c.get_component<Component_Transform>(e);

        float ax = transform.position.x, ay = transform.position.y;

        // Win: touch the finish banner.
        for (Entity fe : finish->get_entities()) {
            const auto &ft = c.get_component<Component_Transform>(fe);
            const auto &fc = c.get_component<Component_Finish>(fe);
            if (aabb(ax, ay, agent.r, agent.r, ft.position.x, ft.position.y, fc.rx, fc.ry)) {
                result.won = true;
                break;
            }
        }

        // Death: lethal enemy.
        for (Entity ee : enemy->get_entities()) {
            const auto &en = c.get_component<Component_Enemy>(ee);
            if (en.erase || !is_lethal_enemy(en.type))
                continue;
            const auto &et = c.get_component<Component_Transform>(ee);
            if (aabb(ax, ay, agent.r, agent.r, et.position.x, et.position.y, en.r, en.ry)) {
                result.alive = false;
                break;
            }
        }

        // Death: enemy bullet.
        for (Entity be : bullet->get_entities()) {
            const auto &b = c.get_component<Component_Bullet>(be);
            if (b.from_player || b.erase)
                continue;
            const auto &bt = c.get_component<Component_Transform>(be);
            if (aabb(ax, ay, agent.r, agent.r, bt.position.x, bt.position.y, b.r, b.r)) {
                result.alive = false;
                break;
            }
        }
    }

    return result;
}

void System_Agent::render() {
    for (auto const &e : entities) {
        const auto &agent = c.get_component<Component_Agent>(e);
        const auto &transform = c.get_component<Component_Transform>(e);

        float r = agent.r;
        float draw = 2.0f * r; // draw ~2r tiles wide
        float draw_scale = draw * unit_to_pixels / (float)ship_texture.width;
        Vector2 pos{ (transform.position.x - r) * unit_to_pixels, (transform.position.y - r) * unit_to_pixels };

        gr.render_texture_rotated(&ship_texture, pos, transform.rotation, draw_scale, 1.0f);
    }
}
