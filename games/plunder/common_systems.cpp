#include "common_systems.h"

#include "helpers.h"
#include <iostream>

// -------------------- Gameplay constants (from original plunder.cpp) --------------------

const float BULLET_SPEED = 1.0f;       // Cannonball speed (units/step, travels up)
const float BULLET_EXPIRE = 50.0f;     // Cannonball lifetime in step-units
const float POSITIVE_REWARD = 1.0f;    // Reward per target ship destroyed
const float JUICE_PER_TARGET = 0.1f;   // Juice gained per target hit
const float JUICE_PER_DECOY = 0.1f;    // Juice lost per decoy hit

const float EXPLOSION_GROW = 1.4f;     // Per-step scale multiplier
const float EXPLOSION_EXPIRE = 4.0f;   // Lifetime in step-units

const float AGENT_MIXRATE = 0.5f;      // Original "mixrate"
const float AGENT_VEL_DECAY = 0.9f;    // Original per-frame decay_agent_velocity

// Center + half-extents -> corner-origin world rectangle.
static Rectangle world_rect(const Vector2 &pos, float rx, float ry) {
    return Rectangle{ pos.x - rx, pos.y - ry, 2.0f * rx, 2.0f * ry };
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

        if (rot != 0.0f) {
            // render_texture_rotated spins the sprite about its own center.
            gr.render_texture_rotated(sprite.texture, pos, rot, draw_scale, alpha);
        } else {
            gr.render_texture(sprite.texture, pos, draw_scale, alpha, sprite.flip_x, sprite.flip_y);
        }
    }
}

// -------------------- Explosions --------------------

void System_Explosion::init(std::vector<Asset_Texture>* textures) {
    explosion_textures = textures;
}

void System_Explosion::spawn(const Vector2 &pos, float r, const Vector2 &vel) {
    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos });
    c.add_component(e, Component_Dynamics{ .velocity = vel });
    c.add_component(e, Component_Sprite{ .position = { -r, -r }, .scale = 2.0f * r, .z = 2.0f, .texture = &(*explosion_textures)[0] });
    c.add_component(e, Component_Explosion{ .expire_timer = EXPLOSION_EXPIRE, .grow_rate = EXPLOSION_GROW, .num_frames = (int)explosion_textures->size(), .erase = false });
}

void System_Explosion::update(float dt) {
    std::vector<Entity> to_erase;

    for (auto const &e : entities) {
        auto &expl = c.get_component<Component_Explosion>(e);
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &sprite = c.get_component<Component_Sprite>(e);

        expl.expire_timer -= dt;

        if (expl.expire_timer <= 0.0f) {
            to_erase.push_back(e);
            continue;
        }

        transform.position.x += dynamics.velocity.x * dt;
        transform.position.y += dynamics.velocity.y * dt;

        // Grow, keeping the sprite centered (offset = -half-size).
        float new_scale = sprite.scale * std::pow(expl.grow_rate, dt);
        sprite.position = { -new_scale * 0.5f, -new_scale * 0.5f };
        sprite.scale = new_scale;

        // Animate through the explosion frames over the puff's lifetime.
        float age = EXPLOSION_EXPIRE - expl.expire_timer;
        int frame = (int)(age / EXPLOSION_EXPIRE * expl.num_frames);
        if (frame < 0) frame = 0;
        if (frame >= expl.num_frames) frame = expl.num_frames - 1;
        sprite.texture = &(*explosion_textures)[frame];
    }

    for (Entity e : to_erase)
        c.destroy_entity(e);
}

// -------------------- Ships --------------------

void System_Ship::init(std::vector<Asset_Texture>* textures) {
    ship_textures = textures;
}

float System_Ship::aspect(int theme) const {
    const Asset_Texture &t = (*ship_textures)[theme];
    return (float)t.height / (float)t.width;
}

void System_Ship::spawn(const Vector2 &pos, float rx, float ry, int theme, float vx, bool flip) {
    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos });
    c.add_component(e, Component_Collision{ .bounds = { -rx, -ry, 2.0f * rx, 2.0f * ry } });
    c.add_component(e, Component_Dynamics{ .velocity = { vx, 0.0f } });
    c.add_component(e, Component_Ship{ .rx = rx, .ry = ry, .image_theme = theme, .erase = false });
    c.add_component(e, Component_Sprite{ .position = { -rx, -ry }, .scale = 2.0f * rx, .flip_x = flip, .z = 0.0f, .texture = &(*ship_textures)[theme] });
}

bool System_Ship::overlaps_any(const Vector2 &pos, float rx, float ry) {
    Rectangle rect = world_rect(pos, rx, ry);

    for (auto const &e : entities) {
        const auto &sc = c.get_component<Component_Ship>(e);
        const auto &st = c.get_component<Component_Transform>(e);

        if (check_collision(rect, world_rect(st.position, sc.rx, sc.ry)))
            return true;
    }

    return false;
}

void System_Ship::update(float dt, float half_x) {
    std::vector<Entity> to_erase;

    for (auto const &e : entities) {
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &ship = c.get_component<Component_Ship>(e);

        transform.position.x += dynamics.velocity.x * dt;

        if (ship.erase ||
            transform.position.x - ship.rx > half_x + 1.0f ||
            transform.position.x + ship.rx < -half_x - 1.0f) {
            to_erase.push_back(e);
        }
    }

    for (Entity e : to_erase)
        c.destroy_entity(e);
}

// -------------------- Bullets --------------------

void System_Bullet::init(Asset_Texture* texture) {
    bullet_texture = texture;
}

void System_Bullet::spawn(const Vector2 &pos) {
    const float r = 0.25f;

    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos });
    c.add_component(e, Component_Collision{ .bounds = { -r, -r, 2.0f * r, 2.0f * r } });
    c.add_component(e, Component_Dynamics{ .velocity = { 0.0f, -BULLET_SPEED } }); // Travels up (screen -y)
    c.add_component(e, Component_Bullet{ .r = r, .expire_timer = BULLET_EXPIRE, .erase = false });
    c.add_component(e, Component_Sprite{ .position = { -r, -r }, .scale = 2.0f * r, .z = 1.0f, .texture = bullet_texture });
}

System_Bullet::Hit System_Bullet::update(float dt, const std::shared_ptr<System_Ship> &ship,
                                         const std::shared_ptr<System_Panel> &panel,
                                         const std::shared_ptr<System_Explosion> &explosion,
                                         const std::vector<bool> &target_bools, float half_y) {
    Hit hit;

    std::vector<Entity> to_erase;

    for (auto const &e : entities) {
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &bullet = c.get_component<Component_Bullet>(e);

        transform.position.y += dynamics.velocity.y * dt;
        bullet.expire_timer -= dt;

        // Cull when expired or fully off the top of the arena.
        if (bullet.expire_timer <= 0.0f || transform.position.y + bullet.r < -half_y) {
            bullet.erase = true;
            to_erase.push_back(e);
            continue;
        }

        Rectangle brect = world_rect(transform.position, bullet.r, bullet.r);

        // Ship collision: target scores + gains juice, decoy loses juice.
        for (Entity s : ship->get_entities()) {
            auto &sc = c.get_component<Component_Ship>(s);
            if (sc.erase)
                continue;

            const auto &st = c.get_component<Component_Transform>(s);
            const auto &sd = c.get_component<Component_Dynamics>(s);

            if (check_collision(brect, world_rect(st.position, sc.rx, sc.ry))) {
                sc.erase = true;
                bullet.erase = true;
                to_erase.push_back(e);

                explosion->spawn(st.position, 0.5f * sc.rx, Vector2{ sd.velocity.x * 0.5f, sd.velocity.y * 0.5f });

                if (target_bools[sc.image_theme]) {
                    hit.targets_hit_delta += 1;
                    hit.reward += POSITIVE_REWARD;
                    hit.juice_delta += JUICE_PER_TARGET;
                } else {
                    hit.juice_delta -= JUICE_PER_DECOY;
                }

                break;
            }
        }

        if (bullet.erase)
            continue;

        // Panel absorbs the cannonball.
        for (Entity p : panel->get_entities()) {
            const auto &pc = c.get_component<Component_Panel>(p);
            const auto &pt = c.get_component<Component_Transform>(p);

            if (check_collision(brect, world_rect(pt.position, pc.rx, pc.ry))) {
                bullet.erase = true;
                to_erase.push_back(e);
                break;
            }
        }
    }

    // Ships flagged .erase here are destroyed by System_Ship::update; bullets
    // are destroyed now.
    for (Entity e : to_erase)
        c.destroy_entity(e);

    return hit;
}

// -------------------- Agent --------------------

void System_Agent::init(std::vector<Asset_Texture>* textures) {
    ship_textures = textures;
}

void System_Agent::spawn(int theme, float rx, float half_y, float start_x) {
    const Asset_Texture &t = (*ship_textures)[theme];
    float ry = rx * (float)t.height / (float)t.width;

    // Bottom of the screen (original agent->y = 1 + ry), pointing up.
    float y = half_y - 1.0f - ry;

    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = { start_x, y }, .rotation = -(float)M_PI / 2.0f });
    c.add_component(e, Component_Collision{ .bounds = { -rx, -ry, 2.0f * rx, 2.0f * ry } });
    c.add_component(e, Component_Dynamics{});
    c.add_component(e, Component_Sprite{ .position = { -rx, -ry }, .scale = 2.0f * rx, .z = 1.0f, .texture = &(*ship_textures)[theme] });
    c.add_component(e, Component_Agent{ .action = 0, .rx = rx, .ry = ry });
}

Vector2 System_Agent::agent_position() {
    for (auto const &e : entities)
        return c.get_component<Component_Transform>(e).position;

    return Vector2{ 0.0f, 0.0f };
}

void System_Agent::update(float dt, int action, float maxspeed, float half_x, float min_x) {
    // Horizontal-only movement; a special (fire) action stands still.
    int move_action = (action >= 9) ? 4 : action;
    float action_vx = (float)(move_action / 3 - 1);

    for (auto const &e : entities) {
        auto &agent = c.get_component<Component_Agent>(e);
        agent.action = action;

        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);

        // Original per-frame velocity model (applied once; sub_steps == 1).
        dynamics.velocity.x = AGENT_VEL_DECAY * ((1.0f - AGENT_MIXRATE) * dynamics.velocity.x + AGENT_MIXRATE * maxspeed * action_vx);
        dynamics.velocity.y = 0.0f;

        transform.position.x += dynamics.velocity.x * dt;

        // Clamp between the legend (min_x) and the right edge.
        if (transform.position.x < min_x) {
            transform.position.x = min_x;
            dynamics.velocity.x = 0.0f;
        } else if (transform.position.x + agent.rx > half_x) {
            transform.position.x = half_x - agent.rx;
            dynamics.velocity.x = 0.0f;
        }
    }
}
