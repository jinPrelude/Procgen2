#include "../../cenv/cenv.h"

#include <cmath>
#include <iostream>

#include "tilemap.h"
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

float game_zoom = 0.25f;

// Hop kinematics (original: MAX_SPEED = 2/(NSTEP-1), VEL_DECAY = MAX_SPEED/NSTEP).
const float MAX_SPEED = 0.5f;
const float VEL_DECAY = 0.1f;
const int TIMEOUT = 500;

std::mt19937 rng;

SDL_Surface* window_target;
SDL_Surface* obs_target;
SDL_Renderer* window_renderer;
SDL_Renderer* obs_renderer;

uint32_t rmask, gmask, bmask, amask;

// Leaper is a per-step game (hop decay, spawn, log carry all tick once per step).
const int sub_steps = 1;
float dt = 1.0f;

// Systems
std::shared_ptr<System_Sprite_Render> sprite_render;
std::shared_ptr<System_Tilemap> tilemap;
std::shared_ptr<System_Car> car;
std::shared_ptr<System_Log> log_sys;
std::shared_ptr<System_Finish> finish;
std::shared_ptr<System_Agent> agent;

System_Tilemap::Config tilemap_config;
Distribution_Mode distribution_mode = hard_mode;
int world_dim = 15;

// Lane layout (screen-space centres + signed speeds), used for spawning.
std::vector<Lane> road_lanes;
std::vector<Lane> water_lanes;

int step_count = 0;

std::vector<std::string> background_names {
    "assets/topdown_backgrounds/floortiles.png",
    "assets/topdown_backgrounds/backgrounddetailed1.png",
    "assets/topdown_backgrounds/backgrounddetailed2.png",
    "assets/topdown_backgrounds/backgrounddetailed3.png",
    "assets/topdown_backgrounds/backgrounddetailed4.png",
    "assets/topdown_backgrounds/backgrounddetailed5.png",
    "assets/topdown_backgrounds/backgrounddetailed6.png",
    "assets/topdown_backgrounds/backgrounddetailed7.png",
    "assets/topdown_backgrounds/backgrounddetailed8.png"
};

std::vector<Asset_Texture> background_textures;
int current_background_index = 0;

// Forward declarations
void render_game(bool is_obs);
void reset();

int32_t cenv_get_env_version() {
    return version;
}

static Distribution_Mode parse_mode(int v) {
    if (v == 0)
        return easy_mode;
    if (v == 2)
        return memory_mode;
    if (v == 3)
        return extreme_mode;
    return hard_mode;
}

// RNG helpers (self-consistent per seed; the exact sequence differs from procgen).
static int randn(int n) {
    if (n <= 0)
        return 0;
    std::uniform_int_distribution<int> dist(0, n - 1);
    return dist(rng);
}

static float rand01() {
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);
    return dist(rng);
}

static float randrange(float lo, float hi) {
    std::uniform_real_distribution<float> dist(lo, hi);
    return dist(rng);
}

static float rand_sign() {
    return rand01() < 0.5f ? 1.0f : -1.0f;
}

static int choose_extra_space() {
    return distribution_mode == easy_mode ? 0 : randn(2);
}

static void apply_distribution_mode(int v) {
    distribution_mode = parse_mode(v);

    if (distribution_mode == easy_mode)
        world_dim = 9;
    else if (distribution_mode == hard_mode)
        world_dim = 15;
    else
        world_dim = 20; // memory / extreme

    tilemap_config.mode = distribution_mode;
}

int32_t cenv_make(const char* render_mode, cenv_option* options, int32_t options_size) {
    unsigned int seed = time(nullptr);
    int mode = 1;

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
            mode = options[i].value.i;
        }
    }

    apply_distribution_mode(mode);

    // Allocate make data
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

    // ---------------------- Game ----------------------

#if SDL_BYTEORDER == SDL_BIG_ENDIAN
    rmask = 0xff000000;
    gmask = 0x00ff0000;
    bmask = 0x0000ff00;
    amask = 0x000000ff;
#else
    rmask = 0x000000ff;
    gmask = 0x0000ff00;
    bmask = 0x00ff0000;
    amask = 0xff000000;
#endif

    SDL_SetLogPriority(SDL_LOG_CATEGORY_APPLICATION, SDL_LOG_PRIORITY_INFO);

    SDL_Init(SDL_INIT_VIDEO);

    window_target = SDL_CreateSurface(window_width, window_height, SDL_GetPixelFormatForMasks(32, rmask, gmask, bmask, amask));
    obs_target = SDL_CreateSurface(obs_width, obs_height, SDL_GetPixelFormatForMasks(32, rmask, gmask, bmask, amask));

    window_renderer = SDL_CreateSoftwareRenderer(window_target);
    obs_renderer = SDL_CreateSoftwareRenderer(obs_target);

    gr.window_renderer = window_renderer;
    gr.obs_renderer = obs_renderer;

    rng.seed(seed);

    // Register components
    c.register_component<Component_Transform>();
    c.register_component<Component_Collision>();
    c.register_component<Component_Dynamics>();
    c.register_component<Component_Sprite>();
    c.register_component<Component_Agent>();
    c.register_component<Component_Car>();
    c.register_component<Component_Log>();
    c.register_component<Component_Finish>();

    // Sprite rendering system
    sprite_render = c.register_system<System_Sprite_Render>();
    Signature sprite_render_signature;
    sprite_render_signature.set(c.get_component_type<Component_Sprite>());
    c.set_system_signature<System_Sprite_Render>(sprite_render_signature);

    // Tile map
    tilemap = c.register_system<System_Tilemap>();
    Signature tilemap_signature{ 0 };
    c.set_system_signature<System_Tilemap>(tilemap_signature);
    tilemap->init();

    // Cars
    car = c.register_system<System_Car>();
    Signature car_signature;
    car_signature.set(c.get_component_type<Component_Car>());
    c.set_system_signature<System_Car>(car_signature);
    car->init();

    // Logs
    log_sys = c.register_system<System_Log>();
    Signature log_signature;
    log_signature.set(c.get_component_type<Component_Log>());
    c.set_system_signature<System_Log>(log_signature);
    log_sys->init();

    // Finish line
    finish = c.register_system<System_Finish>();
    Signature finish_signature;
    finish_signature.set(c.get_component_type<Component_Finish>());
    c.set_system_signature<System_Finish>(finish_signature);
    finish->init();

    // Agent (frog)
    agent = c.register_system<System_Agent>();
    Signature agent_signature;
    agent_signature.set(c.get_component_type<Component_Agent>());
    c.set_system_signature<System_Agent>(agent_signature);
    agent->init();

    // Load backgrounds
    background_textures.resize(background_names.size());
    for (int i = 0; i < background_names.size(); i++)
        background_textures[i].load(background_names[i]);

    rng.seed(seed);

    reset();

    return 0;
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
            apply_distribution_mode(options[i].value.i);
        }
    }

    reset();

    render_game(true);

    SDL_LockSurface(obs_target);

    uint8_t* pixels = (uint8_t*)obs_target->pixels;

    for (int x = 0; x < obs_width; x++)
        for (int y = 0; y < obs_height; y++) {
            observation.value_buffer.b[0 + 3 * (y + obs_height * x)] = pixels[0 + 4 * (y + obs_height * x)];
            observation.value_buffer.b[1 + 3 * (y + obs_height * x)] = pixels[1 + 4 * (y + obs_height * x)];
            observation.value_buffer.b[2 + 3 * (y + obs_height * x)] = pixels[2 + 4 * (y + obs_height * x)];
        }

    SDL_UnlockSurface(obs_target);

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

    step_count++;

    // Move the frog (hop + decay), then the traffic; check lethal contacts;
    // spawn new traffic; finally resolve log-riding / drowning / falling off.
    agent->step_movement(action, dt, MAX_SPEED, VEL_DECAY, world_dim);
    car->update(dt, world_dim);
    log_sys->update(dt, world_dim);

    System_Agent::Result r1 = agent->check_lethal(car, finish);

    Vector2 apos = agent->agent_position();
    car->spawn(rng, road_lanes, world_dim, apos, 0.4f, 0.4f);
    log_sys->spawn(rng, water_lanes, world_dim, apos, 0.4f, 0.4f);

    System_Agent::Result r2 = agent->post_step(log_sys, tilemap, world_dim);

    bool won = r1.won;
    bool dead = !r1.alive || !r2.alive;
    bool terminated = won || dead;

    sprite_render->update(dt);

    step_data.reward.f = won ? 10.0f : 0.0f;
    step_data.terminated = terminated;
    step_data.truncated = (!terminated && step_count >= TIMEOUT);

    render_game(true);

    SDL_LockSurface(obs_target);

    uint8_t* pixels = (uint8_t*)obs_target->pixels;

    for (int x = 0; x < obs_width; x++)
        for (int y = 0; y < obs_height; y++) {
            observation.value_buffer.b[0 + 3 * (y + obs_height * x)] = pixels[0 + 4 * (y + obs_height * x)];
            observation.value_buffer.b[1 + 3 * (y + obs_height * x)] = pixels[1 + 4 * (y + obs_height * x)];
            observation.value_buffer.b[2 + 3 * (y + obs_height * x)] = pixels[2 + 4 * (y + obs_height * x)];
        }

    SDL_UnlockSurface(obs_target);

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

    // Fixed camera framing the whole world_dim x world_dim board.
    game_zoom = static_cast<float>(width) * pixels_to_unit / static_cast<float>(world_dim);
    gr.camera_scale = game_zoom;
    gr.camera_size = (Vector2){ static_cast<float>(width), static_cast<float>(height) };
    gr.camera_position = (Vector2){ world_dim * 0.5f * unit_to_pixels, world_dim * 0.5f * unit_to_pixels };

    // Grassy background stretched over the whole board.
    Asset_Texture* background = &background_textures[current_background_index];
    gr.render_texture_tiled(background, Vector2{ 0.0f, 0.0f }, (float)world_dim, (float)world_dim, (float)world_dim);

    tilemap->render();               // road / water bands
    finish->render();                // finish band (top row)
    sprite_render->render(positive_z); // logs + cars
    agent->render();                 // frog

    SDL_RenderPresent(gr.get_renderer());
}

void reset() {
    c.clear_entities();

    step_count = 0;

    tilemap->reset_grid(world_dim);
    road_lanes.clear();
    water_lanes.clear();

    // Background theme.
    std::uniform_int_distribution<int> background_dist(0, background_textures.size() - 1);
    current_background_index = background_dist(rng);

    // Per-mode speed ranges.
    float min_car = 0.05f, max_car = 0.2f, min_log = 0.05f, max_log = 0.1f;
    if (distribution_mode == easy_mode) {
        min_car = 0.03f; max_car = 0.12f; min_log = 0.025f; max_log = 0.075f;
    } else if (distribution_mode == extreme_mode) {
        min_car = 0.1f; max_car = 0.3f; min_log = 0.1f; max_log = 0.2f;
    }

    int max_diff = (distribution_mode == easy_mode) ? 3 : 4;
    int difficulty = randn(max_diff + 1);
    int extra_lane_option = (distribution_mode == easy_mode) ? 0 : randn(4);

    // --- road lanes (y-up layout; convert to y-down screen rows) ---
    int bottom_road_y = choose_extra_space() + 1;
    int num_road_lanes = difficulty + (extra_lane_option == 2 ? 1 : 0);

    for (int lane = 0; lane < num_road_lanes; lane++) {
        float speed = rand_sign() * randrange(min_car, max_car);
        int y_up = bottom_road_y + lane;
        int row = world_dim - 1 - y_up;
        tilemap->set_area(0, row, world_dim, 1, road);
        road_lanes.push_back(Lane{ (float)world_dim - (y_up + 0.5f), speed });
    }

    // --- water lanes (alternating log direction) ---
    int bottom_water_y = bottom_road_y + num_road_lanes + choose_extra_space() + 1;
    int num_water_lanes = difficulty + (extra_lane_option == 3 ? 1 : 0);

    float curr_sign = rand_sign();
    for (int lane = 0; lane < num_water_lanes; lane++) {
        float speed = curr_sign * randrange(min_log, max_log);
        curr_sign *= -1.0f;
        int y_up = bottom_water_y + lane;
        int row = world_dim - 1 - y_up;
        tilemap->set_area(0, row, world_dim, 1, water);
        water_lanes.push_back(Lane{ (float)world_dim - (y_up + 0.5f), speed });
    }

    int goal_y = bottom_water_y + num_water_lanes + 1;

    // Spawn the frog at a random x on the bottom row.
    float agent_rx = 0.4f;
    float ax = randrange(agent_rx, world_dim - agent_rx);
    float ay = (float)world_dim - agent_rx; // y-up ry -> y-down
    agent->spawn(Vector2{ ax, ay });

    // Pre-populate the lanes so the board isn't empty at t=0.
    Vector2 apos{ ax, ay };
    int prespawn = (int)(world_dim / std::min(min_car, min_log));
    for (int i = 0; i < prespawn; i++) {
        car->spawn(rng, road_lanes, world_dim, apos, agent_rx, agent_rx);
        log_sys->spawn(rng, water_lanes, world_dim, apos, agent_rx, agent_rx);
        car->update(dt, world_dim);
        log_sys->update(dt, world_dim);
    }

    // Finish line spanning the full width at the goal row.
    finish->spawn(Vector2{ world_dim * 0.5f, (float)world_dim - (goal_y - 0.5f) }, world_dim * 0.5f);

    sprite_render->reset();
    sprite_render->update(0.0f);
}
