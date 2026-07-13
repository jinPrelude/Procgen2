#include "common_systems.h"

#include "helpers.h"
#include <iostream>

// -------------------- Gameplay constants (from original fruitbot.cpp) --------------------

const float POSITIVE_REWARD = 1.0f;    // Fruit
const float PENALTY = -4.0f;           // Junk
const float COMPLETION_BONUS = 10.0f;  // Present (win)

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

        if (rot != 0.0f)
            gr.render_texture_rotated(sprite.texture, pos, rot, draw_scale, alpha);
        else
            gr.render_texture(sprite.texture, pos, draw_scale, alpha, sprite.flip_x, sprite.flip_y);
    }
}

// -------------------- Bullets (keys) --------------------

void System_Bullet::init(Asset_Texture* texture) {
    bullet_texture = texture;
}

void System_Bullet::spawn(const Vector2 &pos, float vscale, float expire) {
    const float r = 0.25f;

    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos });
    c.add_component(e, Component_Collision{ .bounds = { -r, -r, 2.0f * r, 2.0f * r } });
    c.add_component(e, Component_Dynamics{ .velocity = { 0.0f, -vscale } }); // travels up (screen -y)
    c.add_component(e, Component_Bullet{ .r = r, .expire_timer = expire, .erase = false });
    c.add_component(e, Component_Sprite{ .position = { -r, -r }, .scale = 2.0f * r, .z = 1.0f, .texture = bullet_texture });
}

void System_Bullet::update(float dt, const std::shared_ptr<System_Barrier> &barrier,
                           const std::shared_ptr<System_Lock> &lock, float top_y) {
    std::vector<Entity> to_erase;
    std::vector<Entity> doors_to_open;

    for (auto const &e : entities) {
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &bullet = c.get_component<Component_Bullet>(e);

        transform.position.y += dynamics.velocity.y * dt;
        bullet.expire_timer -= dt;

        if (bullet.expire_timer <= 0.0f || transform.position.y + bullet.r < top_y - 2.0f) {
            bullet.erase = true;
            to_erase.push_back(e);
            continue;
        }

        Rectangle brect = world_rect(transform.position, bullet.r, bullet.r);

        // A plain barrier absorbs the bullet (doors let it pass to the lock).
        for (Entity b : barrier->get_entities()) {
            const auto &bc = c.get_component<Component_Barrier>(b);
            if (bc.is_door)
                continue;
            const auto &bt = c.get_component<Component_Transform>(b);
            if (check_collision(brect, world_rect(bt.position, bc.rx, bc.ry))) {
                bullet.erase = true;
                to_erase.push_back(e);
                break;
            }
        }

        if (bullet.erase)
            continue;

        // A lock is opened: erase the lock + the door on the same wall row.
        for (Entity l : lock->get_entities()) {
            auto &lc = c.get_component<Component_Lock>(l);
            const auto &lt = c.get_component<Component_Transform>(l);
            if (check_collision(brect, world_rect(lt.position, lc.rx, lc.ry))) {
                bullet.erase = true;
                lc.erase = true;
                to_erase.push_back(e);
                to_erase.push_back(l);

                for (Entity b : barrier->get_entities()) {
                    auto &bc = c.get_component<Component_Barrier>(b);
                    if (bc.is_door && !bc.erase && std::fabs(c.get_component<Component_Transform>(b).position.y - lt.position.y) < 1.0f) {
                        bc.erase = true;
                        doors_to_open.push_back(b);
                        break;
                    }
                }
                break;
            }
        }
    }

    for (Entity e : to_erase)
        c.destroy_entity(e);
    for (Entity e : doors_to_open)
        c.destroy_entity(e);
}

// -------------------- Agent --------------------

void System_Agent::init(Asset_Texture* texture) {
    robot_texture = texture;
}

void System_Agent::spawn(const Vector2 &pos, float rx, float ry) {
    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos, .rotation = -(float)M_PI / 2.0f });
    c.add_component(e, Component_Collision{ .bounds = { -rx, -ry, 2.0f * rx, 2.0f * ry } });
    c.add_component(e, Component_Dynamics{});
    c.add_component(e, Component_Sprite{ .position = { -rx, -ry }, .scale = 2.0f * rx, .z = 1.0f, .texture = robot_texture });
    c.add_component(e, Component_Agent{ .action = 0, .rx = rx, .ry = ry });
}

Vector2 System_Agent::agent_position() {
    for (auto const &e : entities)
        return c.get_component<Component_Transform>(e).position;
    return Vector2{ 0.0f, 0.0f };
}

System_Agent::Step System_Agent::update(float dt, int action, float maxspeed, float scroll_vy, float world_w,
                                        const std::shared_ptr<System_Object> &object,
                                        const std::shared_ptr<System_Barrier> &barrier,
                                        const std::shared_ptr<System_Present> &present) {
    Step result;

    int move_action = (action >= 9) ? 4 : action;
    float action_vx = (float)(move_action / 3 - 1);
    float action_vy = -scroll_vy; // constant upward scroll (screen -y)

    std::vector<Entity> objects_eaten;

    for (auto const &e : entities) {
        auto &agent = c.get_component<Component_Agent>(e);
        agent.action = action;

        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);

        // Original per-frame velocity model (once per step; sub_steps == 1).
        dynamics.velocity.x = AGENT_VEL_DECAY * ((1.0f - AGENT_MIXRATE) * dynamics.velocity.x + AGENT_MIXRATE * maxspeed * action_vx);
        dynamics.velocity.y = AGENT_VEL_DECAY * ((1.0f - AGENT_MIXRATE) * dynamics.velocity.y + AGENT_MIXRATE * maxspeed * action_vy);

        transform.position.x += dynamics.velocity.x * dt;
        transform.position.y += dynamics.velocity.y * dt;

        // Clamp horizontally to the world (out-of-bounds walls).
        if (transform.position.x - agent.rx < 0.0f) {
            transform.position.x = agent.rx;
            dynamics.velocity.x = 0.0f;
        } else if (transform.position.x + agent.rx > world_w) {
            transform.position.x = world_w - agent.rx;
            dynamics.velocity.x = 0.0f;
        }

        Rectangle arect = world_rect(transform.position, agent.rx, agent.ry);

        // Collect fruit (+1) / junk (-4). All overlapping objects apply.
        for (Entity o : object->get_entities()) {
            auto &oc = c.get_component<Component_Object>(o);
            if (oc.erase)
                continue;
            const auto &ot = c.get_component<Component_Transform>(o);
            if (check_collision(arect, world_rect(ot.position, oc.rx, oc.ry))) {
                result.reward += oc.is_good ? POSITIVE_REWARD : PENALTY;
                oc.erase = true;
                objects_eaten.push_back(o);
            }
        }

        // Death: barrier or (still-locked) door.
        for (Entity b : barrier->get_entities()) {
            const auto &bc = c.get_component<Component_Barrier>(b);
            const auto &bt = c.get_component<Component_Transform>(b);
            if (check_collision(arect, world_rect(bt.position, bc.rx, bc.ry))) {
                result.terminated = true;
                break;
            }
        }

        // Win: reaching the top row. The reference runs the present handler for
        // EVERY overlapping present (no break), so a win that straddles two
        // presents awards COMPLETION_BONUS twice.
        for (Entity p : present->get_entities()) {
            const auto &pc = c.get_component<Component_Present>(p);
            const auto &pt = c.get_component<Component_Transform>(p);
            if (check_collision(arect, world_rect(pt.position, pc.r, pc.r))) {
                result.reward += COMPLETION_BONUS;
                result.terminated = true;
                result.win = true;
            }
        }
    }

    for (Entity o : objects_eaten)
        c.destroy_entity(o);

    return result;
}
