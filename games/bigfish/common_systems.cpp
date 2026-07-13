#include "common_systems.h"

#include "helpers.h"
#include <iostream>

// -------------------- Gameplay constants (from original bigfish.cpp) --------------------

const float FISH_MIN_R = 0.25f;
const float FISH_MAX_R = 2.0f;
const int FISH_QUOTA = 30;
const float POSITIVE_REWARD = 1.0f;

// Arena half-extent in world units, derived from the camera. This equals
// obs_width / (2 * game_zoom * unit_to_pixels) and is identical whether the
// last render targeted the obs (64px) or the window, because camera_size and
// camera_scale scale together.
static float arena_half_x() {
    return gr.camera_size.x / gr.camera_scale * pixels_to_unit * 0.5f;
}

static float arena_half_y() {
    return gr.camera_size.y / gr.camera_scale * pixels_to_unit * 0.5f;
}

// -------------------- Sprite render (verbatim from bossfight) --------------------

void System_Sprite_Render::update(float dt) {
    if (render_entities.size() != entities.size())
        render_entities.resize(entities.size());

    int index = 0;

    for (auto const &e : entities) {
        auto &sprite = c.get_component<Component_Sprite>(e);

        render_entities[index] = std::make_pair(sprite.z, e);
        index++;
    }

    // Sort sprites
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

        gr.render_texture(sprite.texture, (Vector2){ (transform.position.x + sprite.position.x) * unit_to_pixels, (transform.position.y + sprite.position.y) * unit_to_pixels }, scale * unit_to_pixels / sprite.texture->width, 1.0f, sprite.flip_x, sprite.flip_y);
    }
}

// -------------------- Fish --------------------

void System_Fish::init() {
    fish_textures.resize(3);

    fish_textures[0].load("assets/misc_assets/fishTile_074.png");
    fish_textures[1].load("assets/misc_assets/fishTile_078.png");
    fish_textures[2].load("assets/misc_assets/fishTile_080.png");
}

void System_Fish::spawn(std::mt19937 &rng) {
    // 1/10 chance per cenv_step (matches original rand_gen.randn(10) == 1)
    std::uniform_int_distribution<int> chance(0, 9);
    if (chance(rng) != 0)
        return;

    const float half_x = arena_half_x();
    const float half_y = arena_half_y();

    std::uniform_real_distribution<float> dist01(0.0f, 1.0f);

    float r = (FISH_MAX_R - FISH_MIN_R) * std::pow(dist01(rng), 1.4f) + FISH_MIN_R;

    // Center y so the fish stays fully inside the arena vertically
    float y = dist01(rng) * (2.0f * half_y - 2.0f * r) - (half_y - r);

    bool moves_right = dist01(rng) < 0.5f;
    float speed = 0.15f + dist01(rng) * 0.25f;
    float vx = moves_right ? speed : -speed;
    float x = moves_right ? -(half_x + r) : (half_x + r);

    std::uniform_int_distribution<int> tex_dist(0, (int)fish_textures.size() - 1);
    int tex = tex_dist(rng);

    // Center the (non-square) sprite: it is drawn 2r units wide and
    // 2r*(h/w) units tall, so the top-left offset is (-r, -r*h/w).
    float aspect = (float)fish_textures[tex].height / fish_textures[tex].width;

    Entity e = c.create_entity();

    c.add_component(e, Component_Transform{ .position = { x, y } });
    c.add_component(e, Component_Collision{ .bounds = { -r, -r, 2.0f * r, 2.0f * r } });
    c.add_component(e, Component_Dynamics{ .velocity = { vx, 0.0f } });
    c.add_component(e, Component_Fish{ .r = r, .moves_right = moves_right, .erase = false });
    c.add_component(e, Component_Sprite{ .position = { -r, -r * aspect }, .scale = 2.0f * r, .flip_x = !moves_right, .z = 0.0f, .texture = &fish_textures[tex] });
}

void System_Fish::move_and_cull(float dt) {
    const float half_x = arena_half_x();

    std::vector<Entity> to_erase;

    for (auto const &e : entities) {
        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &fish = c.get_component<Component_Fish>(e);

        transform.position.x += dynamics.velocity.x * dt;

        // Destroy if eaten (erase flag) or fully off either edge
        if (fish.erase ||
            transform.position.x - fish.r > half_x + 1.0f ||
            transform.position.x + fish.r < -half_x - 1.0f) {
            to_erase.push_back(e);
        }
    }

    // Destroy after iterating to avoid mutating the set mid-loop
    for (Entity e : to_erase)
        c.destroy_entity(e);
}

// -------------------- Agent --------------------

void System_Agent::init() {
    player_texture.load("assets/misc_assets/fishTile_072.png");
}

void System_Agent::apply_radius(Entity e, float r) {
    auto &agent = c.get_component<Component_Agent>(e);
    auto &collision = c.get_component<Component_Collision>(e);
    auto &sprite = c.get_component<Component_Sprite>(e);

    agent.r = r;
    collision.bounds = { -r, -r, 2.0f * r, 2.0f * r };
    sprite.scale = 2.0f * r;

    float aspect = sprite.texture ? (float)sprite.texture->height / sprite.texture->width : 1.0f;
    sprite.position = { -r, -r * aspect };
}

void System_Agent::reset(std::mt19937 &rng, Distribution_Mode mode) {
    alive = true;
    fish_eaten = 0;
    last_reward = 0.0f;

    float start_r = (mode == easy_mode) ? 1.0f : 0.5f;
    r_inc = (FISH_MAX_R - start_r) / FISH_QUOTA;

    float aspect = (float)player_texture.height / player_texture.width;

    Entity player = c.create_entity();

    c.add_component(player, Component_Transform{ .position = { 0.0f, 0.0f } });
    c.add_component(player, Component_Collision{ .bounds = { -start_r, -start_r, 2.0f * start_r, 2.0f * start_r } });
    c.add_component(player, Component_Dynamics{});
    c.add_component(player, Component_Sprite{ .position = { -start_r, -start_r * aspect }, .scale = 2.0f * start_r, .z = 1.0f, .texture = &player_texture });
    c.add_component(player, Component_Agent{ .action = 0, .r = start_r });
}

bool System_Agent::update(float dt, const std::shared_ptr<System_Fish> &fish, int action, std::mt19937 &rng) {
    const float movement_mixrate = 0.5f;
    const float movement_speed = 0.5f; // Matches original maxspeed in the 20-unit arena

    last_reward = 0.0f;

    const float half_x = arena_half_x();
    const float half_y = arena_half_y();
    Rectangle screen_rect{ -half_x, -half_y, 2.0f * half_x, 2.0f * half_y };

    for (auto const &e : entities) {
        auto &agent = c.get_component<Component_Agent>(e);
        agent.action = action;

        auto &transform = c.get_component<Component_Transform>(e);
        auto &dynamics = c.get_component<Component_Dynamics>(e);
        auto &sprite = c.get_component<Component_Sprite>(e);
        const auto &collision = c.get_component<Component_Collision>(e);

        float movement_x = (agent.action == 6 || agent.action == 7 || agent.action == 8) - (agent.action == 0 || agent.action == 1 || agent.action == 2);
        float movement_y = (agent.action == 2 || agent.action == 5 || agent.action == 8) - (agent.action == 0 || agent.action == 3 || agent.action == 6);

        dynamics.velocity.x += movement_mixrate * (movement_x * movement_speed - dynamics.velocity.x) * dt;
        dynamics.velocity.y += movement_mixrate * (-movement_y * movement_speed - dynamics.velocity.y) * dt;

        transform.position.x += dynamics.velocity.x * dt;
        transform.position.y += dynamics.velocity.y * dt;

        if (movement_x > 0)
            sprite.flip_x = false;
        else if (movement_x < 0)
            sprite.flip_x = true;

        // Clamp to arena edges
        Rectangle wc{ transform.position.x + collision.bounds.x, transform.position.y + collision.bounds.y, collision.bounds.width, collision.bounds.height };

        if (wc.x < screen_rect.x) {
            transform.position.x += screen_rect.x - wc.x;
            dynamics.velocity.x = 0.0f;
        }
        else if (wc.x + wc.width > screen_rect.x + screen_rect.width) {
            transform.position.x += screen_rect.x + screen_rect.width - (wc.x + wc.width);
            dynamics.velocity.x = 0.0f;
        }

        if (wc.y < screen_rect.y) {
            transform.position.y += screen_rect.y - wc.y;
            dynamics.velocity.y = 0.0f;
        }
        else if (wc.y + wc.height > screen_rect.y + screen_rect.height) {
            transform.position.y += screen_rect.y + screen_rect.height - (wc.y + wc.height);
            dynamics.velocity.y = 0.0f;
        }

        wc = Rectangle{ transform.position.x + collision.bounds.x, transform.position.y + collision.bounds.y, collision.bounds.width, collision.bounds.height };

        // Resolve collisions against every fish
        for (Entity f : fish->get_entities()) {
            auto &fcomp = c.get_component<Component_Fish>(f);

            if (fcomp.erase)
                continue;

            const auto &ft = c.get_component<Component_Transform>(f);
            const auto &fcol = c.get_component<Component_Collision>(f);

            Rectangle fwc{ ft.position.x + fcol.bounds.x, ft.position.y + fcol.bounds.y, fcol.bounds.width, fcol.bounds.height };

            if (check_collision(wc, fwc)) {
                if (fcomp.r > agent.r) {
                    // A bigger fish eats the player
                    alive = false;
                    break;
                }
                else {
                    // Eat the fish: reward, grow, remove
                    last_reward += POSITIVE_REWARD;
                    fcomp.erase = true;
                    fish_eaten++;

                    apply_radius(e, std::min(agent.r + r_inc, FISH_MAX_R));

                    // Recompute world collision after growth
                    const auto &nc = c.get_component<Component_Collision>(e);
                    wc = Rectangle{ transform.position.x + nc.bounds.x, transform.position.y + nc.bounds.y, nc.bounds.width, nc.bounds.height };
                }
            }
        }
    }

    return alive;
}
