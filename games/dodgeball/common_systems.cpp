#include "common_systems.h"

#include "helpers.h"
#include <iostream>

// -------------------- Gameplay constants (from original dodgeball.cpp) --------------------

const float ENEMY_VEL = 0.05f;
const int ENEMY_FIRE_DELAY = 50;
const float BALL_EXPIRE = 50.0f;       // Projectile lifetime in step-units
const float ENEMY_REWARD = 2.0f;       // Reward per enemy killed
const float COMPLETION_BONUS = 10.0f;  // Reward for reaching the open door
const int PLAYER_FIRE_COOLDOWN = 7;    // Steps between player shots
const float MOVEMENT_MIXRATE = 0.5f;   // Original "mixrate"
const float AGENT_VEL_DECAY = 0.9f;    // Original per-frame decay_agent_velocity

// Dust puff (spawned on enemy death) — ported from the original's spawn_child.
const float DUST_GROW = 1.0f / 1.2f;   // Per-step scale multiplier
const float DUST_ALPHA_DECAY = 0.9f;   // Per-step alpha multiplier
const float DUST_EXPIRE = 4.0f;        // Lifetime in step-units

// Center + half-extents -> corner-origin world rectangle.
static Rectangle world_rect(const Vector2 &pos, float rx, float ry) {
    return Rectangle{ pos.x - rx, pos.y - ry, 2.0f * rx, 2.0f * ry };
}

// randn(high) from the original RandGen: uniform int in [0, high).
static int randn(std::mt19937 &rng, int high) {
    std::uniform_int_distribution<int> dist(0, high - 1);
    return dist(rng);
}

// -------------------- Sprite render (from bigfish; now applies tint alpha) --------------------

void System_Sprite_Render::update(float dt) {
    if (render_entities.size() != entities.size())
        render_entities.resize(entities.size());

    int index = 0;

    for (auto const &e : entities) {
        auto &sprite = c.get_component<Component_Sprite>(e);

        render_entities[index] = std::make_pair(sprite.z, e);
        index++;
    }

    // Sort sprites by z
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

        gr.render_texture(sprite.texture, (Vector2){ (transform.position.x + sprite.position.x) * unit_to_pixels, (transform.position.y + sprite.position.y) * unit_to_pixels }, scale * unit_to_pixels / sprite.texture->width, sprite.tint.a / 255.0f, sprite.flip_x, sprite.flip_y);
    }
}

// -------------------- Difficulty --------------------

Difficulty get_difficulty(Distribution_Mode mode) {
    Difficulty d;

    // Non-memory modes frame the whole 20x20 arena (original visibility =
    // max(main_w, main_h) = 20). Memory mode is agent-centered and keeps the
    // engine default visibility = 16, so it frames a tighter 16-unit window.
    switch (mode) {
    case easy_mode:
        d.world_dim = 20;
        d.view_units = 20;
        d.num_iterations = 2;
        d.thickness = 0.6f;
        d.enemy_r = 1.0f;
        d.ball_r = 0.5f;
        d.ball_vscale = 0.5f;
        d.maxspeed = 0.75f;
        d.agent_r = 1.0f;
        d.exit_r = 1.5f;
        d.max_extra_enemies = 3;
        d.center_agent = false;
        break;
    case hard_mode:
        d.world_dim = 20;
        d.view_units = 20;
        d.num_iterations = 4;
        d.thickness = 0.45f;
        d.enemy_r = 0.75f;
        d.ball_r = 0.375f;
        d.ball_vscale = 0.375f;
        d.maxspeed = 0.5f;
        d.agent_r = 0.75f;
        d.exit_r = 0.75f;
        d.max_extra_enemies = 3;
        d.center_agent = false;
        break;
    case extreme_mode:
        // Original ExtremeMode overrides only num_iterations + maxspeed; the
        // agent keeps the engine-default radius 0.4 (NOT 0.5), which also feeds
        // the min_dim / hard_min_dim generation thresholds.
        d.world_dim = 20;
        d.view_units = 20;
        d.num_iterations = 8;
        d.thickness = 0.3f;
        d.enemy_r = 0.5f;
        d.ball_r = 0.25f;
        d.ball_vscale = 0.25f;
        d.maxspeed = 0.25f;
        d.agent_r = 0.4f;
        d.exit_r = 0.75f;
        d.max_extra_enemies = 3;
        d.center_agent = false;
        break;
    case memory_mode:
        d.world_dim = 40;
        d.view_units = 16;
        d.num_iterations = 16;
        d.thickness = 0.45f;
        d.enemy_r = 0.75f;
        d.ball_r = 0.375f;
        d.ball_vscale = 0.375f;
        d.maxspeed = 0.5f;
        d.agent_r = 0.75f;
        d.exit_r = 0.75f;
        d.max_extra_enemies = 16;
        d.center_agent = true;
        break;
    }

    return d;
}

// -------------------- Balls --------------------

void System_Ball::init() {
    player_ball_texture.load("assets/misc_assets/ball_soccer1.png");
    enemy_ball_texture.load("assets/misc_assets/ball_soccer2.png");
}

void System_Ball::spawn(const Vector2 &pos, const Vector2 &dir, float r, float vscale, bool from_player) {
    Asset_Texture* tex = from_player ? &player_ball_texture : &enemy_ball_texture;

    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos });
    c.add_component(e, Component_Collision{ .bounds = { -r, -r, 2.0f * r, 2.0f * r } });
    c.add_component(e, Component_Dynamics{ .velocity = { dir.x * vscale, dir.y * vscale } });
    c.add_component(e, Component_Ball{ .r = r, .from_player = from_player, .expire_timer = BALL_EXPIRE, .erase = false });
    c.add_component(e, Component_Sprite{ .position = { -r, -r }, .scale = 2.0f * r, .z = 0.5f, .texture = tex });
}

float System_Ball::update(float dt, const std::shared_ptr<System_Enemy> &enemy,
                          const std::shared_ptr<System_Wall> &wall,
                          const std::shared_ptr<System_Dust> &dust,
                          float half_x, float half_y, std::mt19937 &rng) {
    float reward = 0.0f;

    std::vector<Entity> to_erase;

    for (auto const &e : entities) {
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &ball = c.get_component<Component_Ball>(e);

        // Integrate + expire
        transform.position.x += dynamics.velocity.x * dt;
        transform.position.y += dynamics.velocity.y * dt;
        ball.expire_timer -= dt;

        // Cull when expired or the center reaches the arena border (matches the
        // original's x < rx / x > W - rx test in centered coordinates).
        if (ball.expire_timer <= 0.0f ||
            transform.position.x < -half_x + ball.r || transform.position.x > half_x - ball.r ||
            transform.position.y < -half_y + ball.r || transform.position.y > half_y - ball.r) {
            ball.erase = true;
            to_erase.push_back(e);
            continue;
        }

        Rectangle brect = world_rect(transform.position, ball.r, ball.r);

        // Player balls damage enemies
        if (ball.from_player) {
            for (Entity en : enemy->get_entities()) {
                auto &ecomp = c.get_component<Component_Enemy>(en);

                if (ecomp.erase)
                    continue;

                const auto &et = c.get_component<Component_Transform>(en);
                Rectangle erect = world_rect(et.position, ecomp.r, ecomp.r);

                if (check_collision(brect, erect)) {
                    ecomp.health -= 1;
                    ball.erase = true;
                    to_erase.push_back(e);

                    if (ecomp.health <= 0) {
                        ecomp.erase = true;
                        reward += ENEMY_REWARD;
                        dust->spawn(et.position, ecomp.r, rng);
                    }

                    break;
                }
            }
        }

        if (ball.erase)
            continue;

        // Any ball is erased on a wall hit
        for (Entity w : wall->get_entities()) {
            const auto &wcomp = c.get_component<Component_Wall>(w);
            const auto &wt = c.get_component<Component_Transform>(w);
            Rectangle wrect = world_rect(wt.position, wcomp.rx, wcomp.ry);

            if (check_collision(brect, wrect)) {
                ball.erase = true;
                to_erase.push_back(e);
                break;
            }
        }
    }

    for (Entity e : to_erase)
        c.destroy_entity(e);

    return reward;
}

// -------------------- Dust --------------------

void System_Dust::init() {
    dust_textures.resize(9);

    for (int i = 0; i < 9; i++)
        dust_textures[i].load("assets/misc_assets/spaceEffect" + std::to_string(i + 1) + ".png");
}

void System_Dust::spawn(const Vector2 &pos, float r, std::mt19937 &rng) {
    int tex = randn(rng, (int)dust_textures.size());

    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos });
    c.add_component(e, Component_Sprite{ .position = { -r, -r }, .scale = 2.0f * r, .z = 2.0f, .texture = &dust_textures[tex] });
    c.add_component(e, Component_Dust{ .expire_timer = DUST_EXPIRE, .grow_rate = DUST_GROW, .alpha_decay = DUST_ALPHA_DECAY, .vrot = 0.0f, .erase = false });
}

void System_Dust::update(float dt) {
    std::vector<Entity> to_erase;

    for (auto const &e : entities) {
        auto &dustc = c.get_component<Component_Dust>(e);
        auto &sprite = c.get_component<Component_Sprite>(e);

        dustc.expire_timer -= dt;

        if (dustc.expire_timer <= 0.0f) {
            to_erase.push_back(e);
            continue;
        }

        // Apply the per-step grow/fade multipliers smoothly over sub-steps.
        float gr_step = std::pow(dustc.grow_rate, dt);
        float al_step = std::pow(dustc.alpha_decay, dt);

        float new_scale = sprite.scale * gr_step;
        // Keep the sprite centered as it grows/shrinks (offset = -radius).
        sprite.position = { -new_scale * 0.5f, -new_scale * 0.5f };
        sprite.scale = new_scale;

        sprite.tint.a = (uint8_t)std::max(0.0f, std::min(255.0f, sprite.tint.a * al_step));
    }

    for (Entity e : to_erase)
        c.destroy_entity(e);
}

// -------------------- Enemies --------------------

void System_Enemy::init() {
    enemy_textures.resize(11);

    for (int i = 0; i < 11; i++)
        enemy_textures[i].load("assets/misc_assets/character" + std::to_string(i + 1) + ".png");
}

void System_Enemy::choose_vel(Entity e, std::mt19937 &rng) {
    auto &dynamics = c.get_component<Component_Dynamics>(e);
    auto &ecomp = c.get_component<Component_Enemy>(e);

    float vel = ENEMY_VEL * (randn(rng, 2) * 2 - 1); // +/- ENEMY_VEL

    if (randn(rng, 2) == 0) {
        dynamics.velocity.x = vel;
        dynamics.velocity.y = 0.0f;
    } else {
        dynamics.velocity.y = vel;
        dynamics.velocity.x = 0.0f;
    }

    ecomp.spawn_time = randn(rng, 50) + 25;
}

void System_Enemy::spawn(const Vector2 &pos, float r, int theme, std::mt19937 &rng) {
    // Enemy sprite theme: original picks one of the first 7 characters per level.
    int tex = theme % (int)enemy_textures.size();

    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos });
    c.add_component(e, Component_Collision{ .bounds = { -r, -r, 2.0f * r, 2.0f * r } });
    c.add_component(e, Component_Dynamics{});
    c.add_component(e, Component_Enemy{ .r = r, .health = 1, .spawn_time = 0, .fire_time = 10, .erase = false });
    c.add_component(e, Component_Sprite{ .position = { -r, -r }, .scale = 2.0f * r, .z = 0.0f, .texture = &enemy_textures[tex] });

    choose_vel(e, rng);
}

void System_Enemy::step_logic(const Vector2 &agent_pos, int cur_time, float ball_r,
                              float ball_vscale, const std::shared_ptr<System_Ball> &ball,
                              std::mt19937 &rng) {
    for (auto const &e : entities) {
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &ecomp = c.get_component<Component_Enemy>(e);

        // Random-walk timer: pick a fresh velocity when it elapses.
        if (ecomp.spawn_time == 0)
            choose_vel(e, rng);
        else
            ecomp.spawn_time -= 1;

        // Fire an aimed ball at the agent when axis-aligned and off cooldown.
        bool can_fire = (cur_time - ecomp.fire_time) >= ENEMY_FIRE_DELAY;

        if (can_fire) {
            float dx = transform.position.x - agent_pos.x;
            float dy = transform.position.y - agent_pos.y;

            float bvelx = (transform.position.x < agent_pos.x) ? 1.0f : -1.0f;
            float bvely = (transform.position.y < agent_pos.y) ? 1.0f : -1.0f;

            if (std::fabs(dx) < 1.0f) {
                ball->spawn(transform.position, Vector2{ 0.0f, bvely }, ball_r, ball_vscale, false);
                ecomp.fire_time = cur_time + randn(rng, 4);
                dynamics.velocity.x = 0.0f;
                dynamics.velocity.y = bvely * ENEMY_VEL;
            } else if (std::fabs(dy) < 1.0f) {
                ball->spawn(transform.position, Vector2{ bvelx, 0.0f }, ball_r, ball_vscale, false);
                ecomp.fire_time = cur_time + randn(rng, 4);
                dynamics.velocity.x = bvelx * ENEMY_VEL;
                dynamics.velocity.y = 0.0f;
            }
        }

        auto &sprite = c.get_component<Component_Sprite>(e);
        if (dynamics.velocity.x < 0.0f)
            sprite.flip_x = true;
        else if (dynamics.velocity.x > 0.0f)
            sprite.flip_x = false;
    }
}

void System_Enemy::update(float dt, const std::shared_ptr<System_Wall> &wall,
                          float half_x, float half_y) {
    // Destroy killed enemies first (flagged by System_Ball last sub-step).
    std::vector<Entity> to_erase;
    for (auto const &e : entities) {
        if (c.get_component<Component_Enemy>(e).erase)
            to_erase.push_back(e);
    }
    for (Entity e : to_erase)
        c.destroy_entity(e);

    for (auto const &e : entities) {
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &ecomp = c.get_component<Component_Enemy>(e);

        Vector2 prev = transform.position;

        transform.position.x += dynamics.velocity.x * dt;
        transform.position.y += dynamics.velocity.y * dt;

        // Reflect off walls: undo the move and reverse (enemies move on a single
        // axis, and are slow enough that tunneling thin walls is impossible).
        Rectangle erect = world_rect(transform.position, ecomp.r, ecomp.r);

        for (Entity w : wall->get_entities()) {
            const auto &wcomp = c.get_component<Component_Wall>(w);
            const auto &wt = c.get_component<Component_Transform>(w);
            Rectangle wrect = world_rect(wt.position, wcomp.rx, wcomp.ry);

            if (check_collision(erect, wrect)) {
                transform.position = prev;
                dynamics.velocity.x = -dynamics.velocity.x;
                dynamics.velocity.y = -dynamics.velocity.y;
                break;
            }
        }

        // Reflect off the arena border.
        if (transform.position.x - ecomp.r < -half_x) {
            transform.position.x = -half_x + ecomp.r;
            dynamics.velocity.x = std::fabs(dynamics.velocity.x);
        } else if (transform.position.x + ecomp.r > half_x) {
            transform.position.x = half_x - ecomp.r;
            dynamics.velocity.x = -std::fabs(dynamics.velocity.x);
        }

        if (transform.position.y - ecomp.r < -half_y) {
            transform.position.y = -half_y + ecomp.r;
            dynamics.velocity.y = std::fabs(dynamics.velocity.y);
        } else if (transform.position.y + ecomp.r > half_y) {
            transform.position.y = half_y - ecomp.r;
            dynamics.velocity.y = -std::fabs(dynamics.velocity.y);
        }
    }
}

// -------------------- Agent --------------------

void System_Agent::init() {
    player_texture.load("assets/misc_assets/character12.png");
}

void System_Agent::reset(std::mt19937 &rng, const Difficulty &diff) {
    last_move_action = 7; // Facing right
    // -1 reproduces the original's ~7-step initial fire lockout: with step_count
    // 0-indexed, the first shot is only allowed once step_count - (-1) >= 7.
    last_fire_time = -1;

    // NOTE: the agent entity itself is created by the level generator via
    // spawn() (it needs a wall-free position), so reset only clears state.
}

void System_Agent::spawn(const Vector2 &pos, const Difficulty &diff) {
    float r = diff.agent_r;

    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos });
    c.add_component(e, Component_Collision{ .bounds = { -r, -r, 2.0f * r, 2.0f * r } });
    c.add_component(e, Component_Dynamics{});
    c.add_component(e, Component_Sprite{ .position = { -r, -r }, .scale = 2.0f * r, .z = 1.0f, .texture = &player_texture });
    c.add_component(e, Component_Agent{ .action = 0, .r = r });
}

Vector2 System_Agent::agent_position() {
    for (auto const &e : entities)
        return c.get_component<Component_Transform>(e).position;

    return Vector2{ 0.0f, 0.0f };
}

void System_Agent::step_logic(int action, int cur_time, const Difficulty &diff,
                              const std::shared_ptr<System_Ball> &ball) {
    // Decode the move component; a special (fire) action stands still.
    int move_action = (action >= 9) ? 4 : action;
    if (move_action != 4)
        last_move_action = move_action;

    // action_vx/vy in {-1,0,1}; flip vy to screen coordinates (y-down).
    float action_vx = (float)(move_action / 3 - 1);
    float action_vy = -(float)(move_action % 3 - 1);

    // Player velocity uses the original per-FRAME model, applied ONCE per
    // cenv_step here and then integrated across sub-steps by update():
    //   v = decay * ((1 - mix) * v + mix * maxspeed * action)
    // Its fixed point is 0.9 * 0.5 / (1 - 0.9 * 0.5) * maxspeed = ~0.818 * maxspeed,
    // matching the reference (a per-sub-step lerp would instead reach maxspeed).
    float face_vx = (float)(last_move_action / 3 - 1);

    for (auto const &e : entities) {
        auto &agent = c.get_component<Component_Agent>(e);
        agent.action = action;

        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &sprite = c.get_component<Component_Sprite>(e);

        dynamics.velocity.x = (1.0f - MOVEMENT_MIXRATE) * dynamics.velocity.x + MOVEMENT_MIXRATE * diff.maxspeed * action_vx;
        dynamics.velocity.y = (1.0f - MOVEMENT_MIXRATE) * dynamics.velocity.y + MOVEMENT_MIXRATE * diff.maxspeed * action_vy;
        dynamics.velocity.x *= AGENT_VEL_DECAY;
        dynamics.velocity.y *= AGENT_VEL_DECAY;

        // Face the last-moved direction (original face_direction semantics).
        if (face_vx > 0.0f)
            sprite.flip_x = false;
        else if (face_vx < 0.0f)
            sprite.flip_x = true;
    }

    bool fire = (action == 9);

    if (fire && (cur_time - last_fire_time) >= PLAYER_FIRE_COOLDOWN) {
        // Fire in the last-moved direction (original semantics).
        float mx = last_move_action / 3 - 1;
        float my = last_move_action % 3 - 1;

        // Flip vertical to screen coordinates (y-down).
        Vector2 dir{ mx, -my };

        ball->spawn(agent_position(), dir, diff.ball_r, diff.ball_vscale, true);
        last_fire_time = cur_time;
    }
}

System_Agent::Step System_Agent::update(float dt, int num_enemies, const Difficulty &diff,
                                        const std::shared_ptr<System_Enemy> &enemy,
                                        const std::shared_ptr<System_Ball> &ball,
                                        const std::shared_ptr<System_Wall> &wall,
                                        const std::shared_ptr<System_Door> &door,
                                        float half_x, float half_y) {
    Step result;

    // Velocity + facing were set once per cenv_step in step_logic(); update()
    // only integrates position across sub-steps and resolves collisions.
    for (auto const &e : entities) {
        auto &agent = c.get_component<Component_Agent>(e);

        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);

        transform.position.x += dynamics.velocity.x * dt;
        transform.position.y += dynamics.velocity.y * dt;

        // Clamp to the arena border.
        if (transform.position.x - agent.r < -half_x) {
            transform.position.x = -half_x + agent.r;
            dynamics.velocity.x = 0.0f;
        } else if (transform.position.x + agent.r > half_x) {
            transform.position.x = half_x - agent.r;
            dynamics.velocity.x = 0.0f;
        }

        if (transform.position.y - agent.r < -half_y) {
            transform.position.y = -half_y + agent.r;
            dynamics.velocity.y = 0.0f;
        } else if (transform.position.y + agent.r > half_y) {
            transform.position.y = half_y - agent.r;
            dynamics.velocity.y = 0.0f;
        }

        Rectangle arect = world_rect(transform.position, agent.r, agent.r);

        // Win: reaching the door once every enemy is cleared. Checked before the
        // death sources so that touching the open door still completes the level
        // even if the agent also grazes a lava wall or an in-flight enemy ball
        // on the same sub-step (matches the original, which runs every collision
        // handler and always adds the completion bonus at the open door).
        if (num_enemies == 0) {
            for (Entity dr : door->get_entities()) {
                const auto &dc = c.get_component<Component_Door>(dr);
                const auto &dtf = c.get_component<Component_Transform>(dr);
                if (check_collision(arect, world_rect(dtf.position, dc.r, dc.r))) {
                    result.reward += COMPLETION_BONUS;
                    result.terminated = true;
                    result.win = true;
                    return result;
                }
            }
        }

        // Death: touching an enemy.
        for (Entity en : enemy->get_entities()) {
            const auto &ecomp = c.get_component<Component_Enemy>(en);
            if (ecomp.erase)
                continue;
            const auto &et = c.get_component<Component_Transform>(en);
            if (check_collision(arect, world_rect(et.position, ecomp.r, ecomp.r))) {
                result.terminated = true;
                return result;
            }
        }

        // Death: touching an enemy ball.
        for (Entity b : ball->get_entities()) {
            const auto &bcomp = c.get_component<Component_Ball>(b);
            if (bcomp.from_player || bcomp.erase)
                continue;
            const auto &bt = c.get_component<Component_Transform>(b);
            if (check_collision(arect, world_rect(bt.position, bcomp.r, bcomp.r))) {
                result.terminated = true;
                return result;
            }
        }

        // Death: touching a lava wall.
        for (Entity w : wall->get_entities()) {
            const auto &wcomp = c.get_component<Component_Wall>(w);
            const auto &wt = c.get_component<Component_Transform>(w);
            if (check_collision(arect, world_rect(wt.position, wcomp.rx, wcomp.ry))) {
                result.terminated = true;
                return result;
            }
        }
    }

    return result;
}
