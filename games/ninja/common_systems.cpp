#include "common_systems.h"

#include "tilemap.h"
#include "helpers.h"

#include <iostream>

// -------------------- Constants --------------------

const float STAR_BULLET_VEL = 1.0f;   // Throwing-star speed (tiles / step)
const float STAR_EXPIRE = 16.0f;      // Star lifetime (steps); original erases when life_time > 15
const int STAR_FIRE_COOLDOWN = 3;     // Steps between throws
const int EXPLOSION_EXPIRE = 4;       // Blast erased once life > 4 (original expire_time)
const float EXPLOSION_GROW = 1.4f;    // Blast radius growth per step (original grow_rate)

// World position -> tile id (out of bounds returns wall via tilemap->get).
static Tile_ID tile_at(const std::shared_ptr<System_Tilemap> &tm, float wx, float wy) {
    return tm->get((int)std::floor(wx), tm->get_height() - 1 - (int)std::floor(wy));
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

        gr.render_texture(sprite.texture, (Vector2){ (transform.position.x + sprite.position.x) * unit_to_pixels, (transform.position.y + sprite.position.y) * unit_to_pixels }, scale * unit_to_pixels / sprite.texture->width, 1.0f, sprite.flip_x);
    }
}

// -------------------- Explosions --------------------

void System_Explosion::init() {
    explosion_texture.load("assets/misc_assets/bomb.png");
}

void System_Explosion::spawn(const Vector2 &pos) {
    const float r = 0.5f;

    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos });
    c.add_component(e, Component_Collision{ .bounds{ -r, -r, 2.0f * r, 2.0f * r } });
    c.add_component(e, Component_Hazard{});
    c.add_component(e, Component_Explosion{ .r = r, .life = 0, .erase = false });
    c.add_component(e, Component_Sprite{ .position{ -r, -r }, .scale = 2.0f * r, .z = 1.0f, .texture = &explosion_texture });
}

// Once per cenv_step: age existing blasts, grow the survivors (original grows
// rx/ry by grow_rate every step), and erase those past expire_time.
void System_Explosion::update() {
    std::vector<Entity> to_erase;

    for (auto const &e : entities) {
        auto &ex = c.get_component<Component_Explosion>(e);

        ex.life++;

        if (ex.life > EXPLOSION_EXPIRE) {
            ex.erase = true;
            to_erase.push_back(e);
            continue;
        }

        ex.r *= EXPLOSION_GROW;

        auto &collision = c.get_component<Component_Collision>(e);
        collision.bounds = Rectangle{ -ex.r, -ex.r, 2.0f * ex.r, 2.0f * ex.r };

        auto &sprite = c.get_component<Component_Sprite>(e);
        sprite.position = Vector2{ -ex.r, -ex.r };
        sprite.scale = 2.0f * ex.r;
    }

    for (Entity e : to_erase)
        c.destroy_entity(e);
}

// -------------------- Throwing stars --------------------

void System_Star::init() {
    star_texture.load("assets/misc_assets/saw.png");
}

void System_Star::spawn(const Vector2 &pos, const Vector2 &velocity) {
    const float r = 0.25f;

    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = pos });
    c.add_component(e, Component_Dynamics{ .velocity = velocity });
    c.add_component(e, Component_Star{ .r = r, .expire_timer = STAR_EXPIRE, .erase = false });
    c.add_component(e, Component_Sprite{ .position{ -r, -r }, .scale = 2.0f * r, .z = 1.0f, .texture = &star_texture });
}

void System_Star::update(float dt, const std::shared_ptr<System_Tilemap> &tilemap, const std::shared_ptr<System_Explosion> &explosion) {
    std::vector<Entity> to_erase;
    std::vector<std::pair<int, int>> bombs_to_clear; // (grid x, storage y)
    std::vector<Vector2> explosions_to_spawn;

    for (auto const &e : entities) {
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &star = c.get_component<Component_Star>(e);

        transform.position.x += dynamics.velocity.x * dt;
        transform.position.y += dynamics.velocity.y * dt;

        Rectangle srect{ transform.position.x - star.r, transform.position.y - star.r, 2.0f * star.r, 2.0f * star.r };

        int lx = std::floor(srect.x);
        int ly = std::floor(srect.y);
        int ux = std::ceil(srect.x + srect.width);
        int uy = std::ceil(srect.y + srect.height);

        bool hit = false;

        for (int y = ly; y <= uy && !hit; y++)
            for (int x = lx; x <= ux && !hit; x++) {
                int sy = tilemap->get_height() - 1 - y;
                Tile_ID id = tilemap->get(x, sy);

                if (id != bomb && id != wall)
                    continue;

                Rectangle tr{ (float)x, (float)y, 1.0f, 1.0f };

                if (!check_collision(srect, tr))
                    continue;

                if (id == bomb) {
                    // Blow it up: clear the tile and spawn a blast at its center.
                    bombs_to_clear.push_back({ x, sy });
                    explosions_to_spawn.push_back(Vector2{ x + 0.5f, y + 0.5f });
                }

                // Stars stick to / erase on both walls and bombs.
                star.erase = true;
                to_erase.push_back(e);
                hit = true;
            }

        if (hit)
            continue;

        // Expiry is checked after the collision test so the final tile of flight
        // is still able to detonate a bomb / stick to a wall (original erases
        // only once life_time exceeds the limit, after that step's collisions).
        star.expire_timer -= dt;

        if (star.expire_timer <= 0.0f) {
            star.erase = true;
            to_erase.push_back(e);
        }
    }

    for (auto &b : bombs_to_clear)
        tilemap->set(b.first, b.second, empty);
    for (auto &p : explosions_to_spawn)
        explosion->spawn(p);
    for (Entity e : to_erase)
        c.destroy_entity(e);
}

// -------------------- Player (ninja) --------------------

void System_Agent::init() {
    idle_texture.load("assets/platformer/zombie_idle.png");
    walk1_texture.load("assets/platformer/zombie_walk1.png");
    walk2_texture.load("assets/platformer/zombie_walk2.png");
    jump_texture.load("assets/platformer/zombie_jump.png");
}

Vector2 System_Agent::agent_position() {
    for (auto const &e : entities)
        return c.get_component<Component_Transform>(e).position;
    return Vector2{ 0.0f, 0.0f };
}

float System_Agent::get_jump_charge() {
    for (auto const &e : entities)
        return c.get_component<Component_Agent>(e).jump_charge;
    return 0.0f;
}

void System_Agent::pre_step(int action, const Ninja_Params &params,
                            const std::shared_ptr<System_Tilemap> &tilemap) {
    for (auto const &e : entities) {
        auto &agent = c.get_component<Component_Agent>(e);
        agent.action = action;
        agent.t += 1.0f; // per-step walk-cycle counter (resets each episode with the entity)

        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        const auto &collision = c.get_component<Component_Collision>(e);

        // --- decode action ---
        int move_action = action % 9;

        if (action >= 9)
            move_action = 4; // stand still when firing

        float action_vx = (float)(move_action / 3 - 1);
        int action_vy = move_action % 3 - 1; // -1, 0, 1
        if (action_vy < 0)
            action_vy = 0; // "down" is ignored

        if (action_vx > 0.0f)
            agent.face_forward = true;
        if (action_vx < 0.0f)
            agent.face_forward = false;

        // --- ground support (sample two points just below the feet) ---
        float half_w = collision.bounds.width * 0.5f;
        float half_h = collision.bounds.height * 0.5f;
        float below_y = transform.position.y + half_h + 0.01f;

        Tile_ID b1 = tile_at(tilemap, transform.position.x - (half_w - 0.01f), below_y);
        Tile_ID b2 = tile_at(tilemap, transform.position.x + (half_w - 0.01f), below_y);

        bool has_support = (b1 == wall) || (b2 == wall);
        agent.on_ground = has_support;

        // --- jump charge accumulation ---
        if (has_support && action_vy == 1) {
            agent.jump_charge += params.jump_charge_inc;
            if (agent.jump_charge > 1.0f)
                agent.jump_charge = 1.0f;
        } else {
            action_vy = 0;
        }

        if (!has_support)
            agent.jump_charge = 0.0f;

        // --- velocity update (update_agent_velocity) ---
        float mixrate_x = has_support ? params.mixrate : (params.mixrate * params.air_control);
        dynamics.velocity.x = (1.0f - mixrate_x) * dynamics.velocity.x + mixrate_x * params.maxspeed * action_vx;

        // Jump release: up let go while charge built -> launch (up = -y here).
        if (action_vy < 1 && agent.jump_charge > 0.0f) {
            dynamics.velocity.y = -agent.jump_charge * params.max_jump;
            agent.jump_charge = 0.0f;
        }

        // Gravity, airborne only; capped fall speed of 2 (original vy > -2).
        if (!has_support) {
            if (dynamics.velocity.y < 2.0f)
                dynamics.velocity.y += params.gravity;
        }
    }
}

void System_Agent::move(float dt, const std::shared_ptr<System_Tilemap> &tilemap) {
    for (auto const &e : entities) {
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        const auto &collision = c.get_component<Component_Collision>(e);

        transform.position.x += dynamics.velocity.x * dt;
        transform.position.y += dynamics.velocity.y * dt;

        Rectangle world_collision{ transform.position.x + collision.bounds.x, transform.position.y + collision.bounds.y, collision.bounds.width, collision.bounds.height };

        // Only walls block movement (fire / bomb are non-solid, lethal on contact).
        std::pair<Vector2, bool> collision_data = tilemap->get_collision(world_collision, [](Tile_ID id) -> Collision_Type {
            return (id == wall ? full : none);
        });

        Vector2 delta{ collision_data.first.x - world_collision.x, collision_data.first.y - world_collision.y };

        transform.position.x = collision_data.first.x - collision.bounds.x;
        transform.position.y = collision_data.first.y - collision.bounds.y;

        if (delta.x != 0.0f)
            dynamics.velocity.x = 0.0f;
        if (delta.y != 0.0f)
            dynamics.velocity.y = 0.0f;
    }
}

System_Agent::Move_Result System_Agent::check_collisions(const std::shared_ptr<System_Tilemap> &tilemap,
                                                          const std::shared_ptr<System_Hazard> &hazard,
                                                          const std::shared_ptr<System_Goal> &goal) {
    Move_Result result;

    for (auto const &e : entities) {
        const auto &transform = c.get_component<Component_Transform>(e);
        const auto &collision = c.get_component<Component_Collision>(e);

        Rectangle world_collision{ transform.position.x + collision.bounds.x, transform.position.y + collision.bounds.y, collision.bounds.width, collision.bounds.height };

        // Lethal tiles: fire / bomb overlap kills the player.
        {
            int lx = std::floor(world_collision.x);
            int ly = std::floor(world_collision.y);
            int ux = std::ceil(world_collision.x + world_collision.width);
            int uy = std::ceil(world_collision.y + world_collision.height);

            for (int y = ly; y <= uy; y++)
                for (int x = lx; x <= ux; x++) {
                    Tile_ID id = tilemap->get(x, tilemap->get_height() - 1 - y);

                    if (id != fire && id != bomb)
                        continue;

                    Rectangle tr{ (float)x, (float)y, 1.0f, 1.0f };

                    if (check_collision(world_collision, tr))
                        result.alive = false;
                }
        }

        // Hazards (explosions).
        for (auto const &h : hazard->get_entities()) {
            const auto &ht = c.get_component<Component_Transform>(h);
            const auto &hc = c.get_component<Component_Collision>(h);

            Rectangle hr{ ht.position.x + hc.bounds.x, ht.position.y + hc.bounds.y, hc.bounds.width, hc.bounds.height };

            if (check_collision(world_collision, hr)) {
                result.alive = false;
                break;
            }
        }

        // Goal.
        for (auto const &g : goal->get_entities()) {
            const auto &gt = c.get_component<Component_Transform>(g);
            const auto &gc = c.get_component<Component_Collision>(g);

            Rectangle grect{ gt.position.x + gc.bounds.x, gt.position.y + gc.bounds.y, gc.bounds.width, gc.bounds.height };

            if (check_collision(world_collision, grect)) {
                result.achieved_goal = true;
                break;
            }
        }
    }

    return result;
}

void System_Agent::fire_star(int cur_time, const std::shared_ptr<System_Star> &star) {
    for (auto const &e : entities) {
        auto &agent = c.get_component<Component_Agent>(e);
        const auto &transform = c.get_component<Component_Transform>(e);

        int special_action = (agent.action >= 9) ? (agent.action - 8) : 0;

        if (special_action > 0 && (cur_time - agent.last_fire_time) >= STAR_FIRE_COOLDOWN) {
            float theta = 0.0f;

            if (special_action == 1)
                theta = 0.0f;
            else if (special_action == 2)
                theta = (float)M_PI / 4.0f;
            else if (special_action == 3)
                theta = (float)M_PI / 2.0f;
            else if (special_action == 4)
                theta = -(float)M_PI / 4.0f;
            // special_action 5, 6 -> theta stays 0 (fire horizontally)

            if (!agent.face_forward)
                theta = (float)M_PI - theta; // reflect when facing left

            // Original velocity (cos, sin) is y-up; flip vy for y-down world.
            Vector2 vel{ STAR_BULLET_VEL * std::cos(theta), -STAR_BULLET_VEL * std::sin(theta) };

            // Spawn at the agent's final (post-move) position; not stepped this
            // frame (original add_entity runs after step_entities).
            star->spawn(transform.position, vel);
            agent.last_fire_time = cur_time;
        }
    }
}

void System_Agent::render() {
    for (auto const &e : entities) {
        const auto &agent = c.get_component<Component_Agent>(e);
        const auto &transform = c.get_component<Component_Transform>(e);
        const auto &dynamics = c.get_component<Component_Dynamics>(e);

        int ma = (agent.action >= 9) ? 4 : (agent.action % 9);
        float avx = (float)(ma / 3 - 1);

        Asset_Texture* texture;

        if (std::abs(dynamics.velocity.x) < 0.01f && avx == 0.0f && agent.on_ground)
            texture = &idle_texture;
        else
            texture = (((int)agent.t / 5) % 2 == 0 || !agent.on_ground) ? &walk1_texture : &walk2_texture;

        // Draw one tile wide, bottom-aligned to the collision box bottom.
        float draw_h = (float)texture->height / (float)texture->width; // tiles (width = 1)
        Vector2 top_left{ transform.position.x - 0.5f, transform.position.y + 0.5f - draw_h };

        gr.render_texture(texture, (Vector2){ top_left.x * unit_to_pixels, top_left.y * unit_to_pixels }, unit_to_pixels / (float)texture->width, 1.0f, !agent.face_forward);
    }
}
