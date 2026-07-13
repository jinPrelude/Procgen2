#include "../../cenv/cenv.h"

#include <cmath>
#include <iostream>
#include <numeric>
#include <random>
#include <vector>

#include "common_systems.h"

const int version = 100;
const bool show_log = false;

// ---------------------- CEnv Interface ----------------------

cenv_make_data make_data;
cenv_reset_data reset_data;
cenv_step_data step_data;
cenv_render_data render_data;

cenv_key_value observation;

// ---------------------- Game ----------------------

const int obs_width = 64;
const int obs_height = 64;
const int num_actions = 15;

int window_width = 512;
int window_height = 512;

const int WORLD_DIM = 20;             // Fixed 20x20 arena
const float game_zoom = 0.2f;         // obs_width / (unit_to_pixels * 20) -> whole arena
const int TIMEOUT = 4000;             // Truncate after this many cenv_steps

// Gameplay constants (from original plunder.cpp)
const int TARGET_QUOTA = 20;
const float SPAWN_PROB = 0.06f;
const int FIRE_COOLDOWN = 3;
const float JUICE_DECAY_PER_STEP = 0.0015f;
const float JUICE_PER_SHOT = 0.02f;
const float COMPLETION_BONUS = 10.0f;
const int NUM_LANES = 5;
const int NUM_TOTAL_SHIP_TYPES = 6;
const int NUM_CURRENT_SHIP_TYPES = 2;
const float LEGEND_R = 2.0f;
const float KEY_SCALE = 1.5f;

std::mt19937 rng;

SDL_Surface* window_target;
SDL_Surface* obs_target;
SDL_Renderer* window_renderer;
SDL_Renderer* obs_renderer;

uint32_t rmask, gmask, bmask, amask;

const int sub_steps = 1;              // Plunder integrates once per step (dt = 1)
float dt = 1.0f / sub_steps;

// Systems
std::shared_ptr<System_Sprite_Render> sprite_render;
std::shared_ptr<System_Ship> ship;
std::shared_ptr<System_Bullet> bullet;
std::shared_ptr<System_Panel> panel;
std::shared_ptr<System_Explosion> explosion;
std::shared_ptr<System_Agent> agent;

Distribution_Mode distribution_mode = hard_mode;
int step_count = 0;

// Per-episode game state
float juice_left = 1.0f;
int targets_hit = 0;
float r_scale = 1.0f;
float min_x = 0.0f;
int last_fire_time = -1;
std::vector<int> image_permutation;   // Random permutation of ship themes
std::vector<bool> target_bools;       // target_bools[theme] -> is a target
std::vector<bool> lane_directions;    // per-lane travel direction
std::vector<float> lane_vels;         // per-lane speed

// Textures (owned here; systems reference these)
std::vector<Asset_Texture> ship_textures;      // ship_1..6
Asset_Texture bullet_texture;                  // cannonBall
Asset_Texture panel_texture;                   // panel_wood
Asset_Texture target_bg_texture;               // target_red2
std::vector<Asset_Texture> explosion_textures; // explosion1..5
std::vector<Asset_Texture> background_textures;// water1..4
int current_background_index = 0;

std::vector<std::string> ship_names {
    "assets/misc_assets/ship_1.png", "assets/misc_assets/ship_2.png", "assets/misc_assets/ship_3.png",
    "assets/misc_assets/ship_4.png", "assets/misc_assets/ship_5.png", "assets/misc_assets/ship_6.png"
};
std::vector<std::string> explosion_names {
    "assets/misc_assets/explosion1.png", "assets/misc_assets/explosion2.png", "assets/misc_assets/explosion3.png",
    "assets/misc_assets/explosion4.png", "assets/misc_assets/explosion5.png"
};
std::vector<std::string> background_names {
    "assets/water_backgrounds/water1.png", "assets/water_backgrounds/water2.png",
    "assets/water_backgrounds/water3.png", "assets/water_backgrounds/water4.png"
};

void render_game(bool is_obs);
void reset();

int32_t cenv_get_env_version() {
    return version;
}

// Plunder only distinguishes easy (bigger ships, no panels) from the rest.
static Distribution_Mode parse_mode(int v) {
    return v == 0 ? easy_mode : hard_mode;
}

static float rand01() {
    return std::uniform_real_distribution<float>(0.0f, 1.0f)(rng);
}

static int rng_randn(int high) {
    return std::uniform_int_distribution<int>(0, high - 1)(rng);
}

int32_t cenv_make(const char* render_mode, cenv_option* options, int32_t options_size) {
    unsigned int seed = time(nullptr);

    for (int i = 0; i < options_size; i++) {
        std::string name(options[i].name);

        if (name == "seed") {
            assert(options[i].value_type == CENV_VALUE_TYPE_INT);
            seed = options[i].value.i;
        }
        else if (name == "width") {
            assert(options[i].value_type == CENV_VALUE_TYPE_INT);
            window_width = options[i].value.i;
        }
        else if (name == "height") {
            assert(options[i].value_type == CENV_VALUE_TYPE_INT);
            window_height = options[i].value.i;
        }
        else if (name == "distribution_mode") {
            assert(options[i].value_type == CENV_VALUE_TYPE_INT);
            distribution_mode = parse_mode(options[i].value.i);
        }
    }

    make_data.observation_spaces_size = 1;
    make_data.observation_spaces = (cenv_key_value*)malloc(sizeof(cenv_key_value));

    make_data.observation_spaces[0].key = "screen";
    make_data.observation_spaces[0].value_type = CENV_SPACE_TYPE_BOX;
    make_data.observation_spaces[0].value_buffer_size = 2;

    make_data.observation_spaces[0].value_buffer.f = (float*)malloc(make_data.observation_spaces[0].value_buffer_size * sizeof(float));
    make_data.observation_spaces[0].value_buffer.f[0] = 0.0f;
    make_data.observation_spaces[0].value_buffer.f[1] = 255.0f;

    make_data.action_spaces_size = 1;
    make_data.action_spaces = (cenv_key_value*)malloc(sizeof(cenv_key_value));

    make_data.action_spaces[0].key = "action";
    make_data.action_spaces[0].value_type = CENV_SPACE_TYPE_MULTI_DISCRETE;
    make_data.action_spaces[0].value_buffer_size = 1;

    make_data.action_spaces[0].value_buffer.i = (int32_t*)malloc(sizeof(int32_t));
    make_data.action_spaces[0].value_buffer.i[0] = num_actions;

    observation.key = "screen";
    observation.value_type = CENV_VALUE_TYPE_BYTE;
    observation.value_buffer_size = obs_width * obs_height * 3;
    observation.value_buffer.b = (uint8_t*)malloc(obs_width * obs_height * 3 * sizeof(uint8_t));

    reset_data.observations_size = 1;
    reset_data.observations = &observation;
    reset_data.infos_size = 0;
    reset_data.infos = NULL;

    step_data.observations_size = 1;
    step_data.observations = &observation;
    step_data.reward.f = 0.0f;
    step_data.terminated = false;
    step_data.truncated = false;
    step_data.infos_size = 0;
    step_data.infos = NULL;

    render_data.value_type = CENV_VALUE_TYPE_BYTE;
    render_data.value_buffer_height = window_height;
    render_data.value_buffer_width = window_width;
    render_data.value_buffer_channels = 3;
    render_data.value_buffer.b = (uint8_t*)malloc(window_width * window_height * 3 * sizeof(uint8_t));

#if SDL_BYTEORDER == SDL_BIG_ENDIAN
    rmask = 0xff000000; gmask = 0x00ff0000; bmask = 0x0000ff00; amask = 0x000000ff;
#else
    rmask = 0x000000ff; gmask = 0x0000ff00; bmask = 0x00ff0000; amask = 0xff000000;
#endif

    SDL_SetLogPriority(SDL_LOG_CATEGORY_APPLICATION, SDL_LOG_PRIORITY_INFO);
    SDL_Init(SDL_INIT_VIDEO);

    window_target = SDL_CreateSurface(window_width, window_height, SDL_GetPixelFormatForMasks(32, rmask, gmask, bmask, amask));
    obs_target = SDL_CreateSurface(obs_width, obs_height, SDL_GetPixelFormatForMasks(32, rmask, gmask, bmask, amask));

    window_renderer = SDL_CreateSoftwareRenderer(window_target);
    obs_renderer = SDL_CreateSoftwareRenderer(obs_target);

    gr.window_renderer = window_renderer;
    gr.obs_renderer = obs_renderer;

    gr.camera_position = (Vector2){ 0.0f, 0.0f };
    gr.camera_size = (Vector2){ static_cast<float>(obs_width), static_cast<float>(obs_height) };
    gr.camera_scale = game_zoom;

    rng.seed(seed);

    // Register components
    c.register_component<Component_Transform>();
    c.register_component<Component_Collision>();
    c.register_component<Component_Dynamics>();
    c.register_component<Component_Sprite>();
    c.register_component<Component_Ship>();
    c.register_component<Component_Bullet>();
    c.register_component<Component_Panel>();
    c.register_component<Component_Explosion>();
    c.register_component<Component_Agent>();

    sprite_render = c.register_system<System_Sprite_Render>();
    Signature sprite_sig; sprite_sig.set(c.get_component_type<Component_Sprite>());
    c.set_system_signature<System_Sprite_Render>(sprite_sig);

    ship = c.register_system<System_Ship>();
    Signature ship_sig; ship_sig.set(c.get_component_type<Component_Ship>());
    c.set_system_signature<System_Ship>(ship_sig);

    bullet = c.register_system<System_Bullet>();
    Signature bullet_sig; bullet_sig.set(c.get_component_type<Component_Bullet>());
    c.set_system_signature<System_Bullet>(bullet_sig);

    panel = c.register_system<System_Panel>();
    Signature panel_sig; panel_sig.set(c.get_component_type<Component_Panel>());
    c.set_system_signature<System_Panel>(panel_sig);

    explosion = c.register_system<System_Explosion>();
    Signature expl_sig; expl_sig.set(c.get_component_type<Component_Explosion>());
    c.set_system_signature<System_Explosion>(expl_sig);

    agent = c.register_system<System_Agent>();
    Signature agent_sig; agent_sig.set(c.get_component_type<Component_Agent>());
    c.set_system_signature<System_Agent>(agent_sig);

    // Load textures
    ship_textures.resize(ship_names.size());
    for (size_t i = 0; i < ship_names.size(); i++)
        ship_textures[i].load(ship_names[i]);

    bullet_texture.load("assets/misc_assets/cannonBall.png");
    panel_texture.load("assets/misc_assets/panel_wood.png");
    target_bg_texture.load("assets/misc_assets/target_red2.png");

    explosion_textures.resize(explosion_names.size());
    for (size_t i = 0; i < explosion_names.size(); i++)
        explosion_textures[i].load(explosion_names[i]);

    background_textures.resize(background_names.size());
    for (size_t i = 0; i < background_names.size(); i++)
        background_textures[i].load(background_names[i]);

    // Wire textures into systems
    ship->init(&ship_textures);
    bullet->init(&bullet_texture);
    explosion->init(&explosion_textures);
    agent->init(&ship_textures);

    reset();

    return 0;
}

static void grab_observation() {
    SDL_LockSurface(obs_target);
    uint8_t* pixels = (uint8_t*)obs_target->pixels;
    for (int x = 0; x < obs_width; x++)
        for (int y = 0; y < obs_height; y++) {
            observation.value_buffer.b[0 + 3 * (y + obs_height * x)] = pixels[0 + 4 * (y + obs_height * x)];
            observation.value_buffer.b[1 + 3 * (y + obs_height * x)] = pixels[1 + 4 * (y + obs_height * x)];
            observation.value_buffer.b[2 + 3 * (y + obs_height * x)] = pixels[2 + 4 * (y + obs_height * x)];
        }
    SDL_UnlockSurface(obs_target);
}

int32_t cenv_reset(cenv_option* options, int32_t options_size) {
    for (int i = 0; i < options_size; i++) {
        std::string name(options[i].name);

        if (name == "seed") {
            assert(options[i].value_type == CENV_VALUE_TYPE_INT);
            rng.seed(options[i].value.i);
        }
        else if (name == "distribution_mode") {
            assert(options[i].value_type == CENV_VALUE_TYPE_INT);
            distribution_mode = parse_mode(options[i].value.i);
        }
    }

    reset();

    render_game(true);
    grab_observation();

    return 0;
}

int32_t cenv_step(cenv_key_value* actions, int32_t actions_size) {
    int action = 0;

    for (int i = 0; i < actions_size; i++) {
        std::string key(actions[i].key);
        if (key == "action") {
            assert(actions[i].value_type == CENV_VALUE_TYPE_INT);
            assert(actions[i].value_buffer_size == 1);
            action = actions[i].value_buffer.i[0];
        }
    }

    float reward = 0.0f;
    bool terminated = false;

    const float half = WORLD_DIM / 2.0f;
    const float maxspeed = 0.85f;

    // ---- Per-step discrete events (juice decay, ship spawn, fire) ----
    juice_left -= JUICE_DECAY_PER_STEP;

    if (rand01() < SPAWN_PROB) {
        int lane = rng_randn(NUM_LANES);
        int theme = image_permutation[rng_randn(NUM_CURRENT_SHIP_TYPES)];
        float rx = r_scale;
        float ry = rx * ship->aspect(theme);

        float lane_y = -(lane * 0.11f + 0.4f) * (half - rx); // screen (top area)
        bool moves_right = lane_directions[lane];
        float vx = lane_vels[lane] * (moves_right ? 1.0f : -1.0f);
        float x = moves_right ? -(half + rx) : (half + rx);

        Vector2 pos{ x, lane_y };
        if (!ship->overlaps_any(pos, rx, ry))
            ship->spawn(pos, rx, ry, theme, vx, !moves_right);
    }

    bool fire = (action == 9);
    if (fire && (step_count - last_fire_time) >= FIRE_COOLDOWN) {
        bullet->spawn(agent->agent_position());
        juice_left -= JUICE_PER_SHOT;
        last_fire_time = step_count;
    }

    // ---- Integrate + collide (single sub-step) ----
    System_Bullet::Hit hit = bullet->update(dt, ship, panel, explosion, target_bools, half);
    reward += hit.reward;
    juice_left += hit.juice_delta;
    targets_hit += hit.targets_hit_delta;

    ship->update(dt, half);
    explosion->update(dt);
    agent->update(dt, action, maxspeed, half, min_x);

    // ---- End-of-step juice / quota resolution ----
    if (juice_left <= 0.0f) {
        terminated = true; // Out of juice -> loss (no reward)
    } else if (juice_left >= 1.0f) {
        juice_left = 1.0f;
    }

    if (targets_hit >= TARGET_QUOTA) {
        terminated = true;
        reward += COMPLETION_BONUS;
    }

    step_count++;

    step_data.reward.f = reward;
    step_data.terminated = terminated;
    step_data.truncated = (!terminated && step_count >= TIMEOUT);

    render_game(true);
    grab_observation();

    return 0;
}

int32_t cenv_render() {
    render_game(false);

    SDL_LockSurface(window_target);
    uint8_t* pixels = (uint8_t*)window_target->pixels;
    for (int x = 0; x < window_width; x++)
        for (int y = 0; y < window_height; y++) {
            render_data.value_buffer.b[0 + 3 * (y + window_height * x)] = pixels[0 + 4 * (y + window_height * x)];
            render_data.value_buffer.b[1 + 3 * (y + window_height * x)] = pixels[1 + 4 * (y + window_height * x)];
            render_data.value_buffer.b[2 + 3 * (y + window_height * x)] = pixels[2 + 4 * (y + window_height * x)];
        }
    SDL_UnlockSurface(window_target);

    return 0;
}

void cenv_close() {
    for (int i = 0; i < make_data.observation_spaces_size; i++)
        free(make_data.observation_spaces[i].value_buffer.f);
    free(make_data.observation_spaces);

    for (int i = 0; i < make_data.action_spaces_size; i++)
        free(make_data.action_spaces[i].value_buffer.i);
    free(make_data.action_spaces);

    free(observation.value_buffer.b);
    free(render_data.value_buffer.b);

    ship_textures.clear();
    explosion_textures.clear();
    background_textures.clear();
    manager_texture.clear();

    SDL_DestroyRenderer(window_renderer);
    SDL_DestroyRenderer(obs_renderer);

    SDL_DestroySurface(window_target);
    SDL_DestroySurface(obs_target);
}

// Rendering
void render_game(bool is_obs) {
    gr.rendering_obs = is_obs;

    SDL_SetRenderDrawColor(gr.get_renderer(), 0, 0, 0, 255);
    SDL_RenderClear(gr.get_renderer());
    SDL_SetRenderDrawColor(gr.get_renderer(), 255, 255, 255, 255);

    int width = is_obs ? obs_width : window_width;
    int height = is_obs ? obs_height : window_height;

    gr.camera_scale = game_zoom * static_cast<float>(width) / static_cast<float>(obs_width);
    gr.camera_size = (Vector2){ static_cast<float>(width), static_cast<float>(height) };
    gr.camera_position = (Vector2){ 0.0f, 0.0f };

    const float half = WORLD_DIM / 2.0f;

    // Background: one stretched water tile covering the arena.
    gr.render_texture_tiled(&background_textures[current_background_index],
        Vector2{ -half, -half }, (float)WORLD_DIM, (float)WORLD_DIM, (float)WORLD_DIM);

    // Panels (tiled wood strips).
    for (Entity p : panel->get_entities()) {
        const auto &pc = c.get_component<Component_Panel>(p);
        const auto &pt = c.get_component<Component_Transform>(p);
        gr.render_texture_tiled(&panel_texture,
            Vector2{ pt.position.x - pc.rx, pt.position.y - pc.ry }, 2.0f * pc.rx, 2.0f * pc.ry, 2.0f * pc.ry);
    }

    // Ships, bullets, agent, explosions.
    sprite_render->update(0.0f);
    sprite_render->render(negative_z);
    sprite_render->render(positive_z);

    // Legend (bottom-left): target background + the target ship, rotated.
    Vector2 legend_center{ -half + LEGEND_R, half - LEGEND_R };
    gr.render_texture(&target_bg_texture,
        Vector2{ (legend_center.x - LEGEND_R) * unit_to_pixels, (legend_center.y - LEGEND_R) * unit_to_pixels },
        2.0f * LEGEND_R * unit_to_pixels / target_bg_texture.width);

    float key_r = r_scale * KEY_SCALE;
    Asset_Texture* legend_ship = &ship_textures[image_permutation[0]];
    // The ship is drawn 2*key_r wide and 2*key_r*aspect tall; offset the y by the
    // true half-height so its rotation pivot centers on the target box.
    float key_aspect = (float)legend_ship->height / (float)legend_ship->width;
    gr.render_texture_rotated(legend_ship,
        Vector2{ (legend_center.x - key_r) * unit_to_pixels, (legend_center.y - key_r * key_aspect) * unit_to_pixels },
        (float)M_PI / 2.0f, 2.0f * key_r * unit_to_pixels / legend_ship->width);

    // HUD bars (bottom): juice (green) + target progress (pink).
    float juice_frac = std::max(0.0f, std::min(1.0f, juice_left));
    gr.render_fill_rect(Vector2{ -half + 0.25f, half - 0.75f }, (float)WORLD_DIM * juice_frac, 0.5f, Color{ 66, 245, 135, 255 });
    gr.render_fill_rect(Vector2{ -half + 0.25f, half - 1.25f }, (float)WORLD_DIM * (targets_hit / (float)TARGET_QUOTA), 0.5f, Color{ 245, 66, 144, 255 });

    SDL_RenderPresent(gr.get_renderer());
}

// Fisher-Yates permutation of [0, n) using the game RNG (mirrors choose_n).
static std::vector<int> random_permutation(int n) {
    std::vector<int> v(n);
    std::iota(v.begin(), v.end(), 0);
    for (int i = 0; i < n; i++)
        std::swap(v[i], v[i + rng_randn(n - i)]);
    return v;
}

void reset() {
    c.clear_entities();
    sprite_render->clear_render();

    // Per-mode parameters
    r_scale = (distribution_mode == easy_mode) ? 1.5f : 1.0f;
    int num_panels = (distribution_mode == easy_mode) ? 0 : rng_randn(4);

    juice_left = 1.0f;
    targets_hit = 0;
    last_fire_time = -1;
    step_count = 0;

    // Background theme
    current_background_index = rng_randn((int)background_textures.size());

    // Ship-theme permutation + which theme is the "target".
    image_permutation = random_permutation(NUM_TOTAL_SHIP_TYPES);
    target_bools.assign(NUM_TOTAL_SHIP_TYPES, false);
    for (int i = 0; i < NUM_CURRENT_SHIP_TYPES / 2; i++)
        target_bools[image_permutation[i]] = true;

    // Per-lane direction + speed.
    lane_directions.clear();
    lane_vels.clear();
    for (int i = 0; i < NUM_LANES; i++) {
        lane_directions.push_back(rand01() < 0.5f);
        lane_vels.push_back(0.15f + 0.1f * rand01());
    }

    const float half = WORLD_DIM / 2.0f;

    // Panels in the mid band between the agent and the ships (screen y in ~[0.5, 4.5]).
    // Re-draw each to avoid overlapping an already-placed panel (mirrors the
    // original's collision-checked spawn_entity_rxy).
    const float panel_rx = 1.2f, panel_ry = 0.5f;
    std::vector<Vector2> panels_placed;
    for (int i = 0; i < num_panels; i++) {
        float px = 0.0f, py = 0.0f;
        for (int t = 0; t < 100; t++) {
            px = -half + panel_rx + rand01() * (WORLD_DIM - 2.0f * panel_rx);
            py = 0.5f + rand01() * 4.0f;

            bool ok = true;
            for (const Vector2 &q : panels_placed) {
                if (std::fabs(px - q.x) < 2.0f * panel_rx && std::fabs(py - q.y) < 2.0f * panel_ry) {
                    ok = false;
                    break;
                }
            }
            if (ok)
                break;
        }
        panels_placed.push_back({ px, py });

        Entity e = c.create_entity();
        c.add_component(e, Component_Transform{ .position = { px, py } });
        c.add_component(e, Component_Panel{ .rx = panel_rx, .ry = panel_ry });
    }

    // Agent = the decoy theme (image_permutation[1]); min_x keeps it off the
    // legend. The starting x is random within the legal range (like the
    // original's reposition_agent + clamp).
    int agent_theme = image_permutation[NUM_CURRENT_SHIP_TYPES / 2];
    min_x = (2.0f * LEGEND_R + r_scale) - half;
    float start_x = -half + r_scale + rand01() * (WORLD_DIM - 2.0f * r_scale);
    start_x = std::max(min_x, std::min(half - r_scale, start_x));
    agent->spawn(agent_theme, r_scale, half, start_x);
}
