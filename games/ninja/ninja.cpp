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

float game_zoom = 0.25f; // Set from the distribution mode (view = `visibility` tiles)

const int TIMEOUT = 1000;

std::mt19937 rng;

SDL_Surface* window_target;
SDL_Surface* obs_target;
SDL_Renderer* window_renderer;
SDL_Renderer* obs_renderer;

uint32_t rmask, gmask, bmask, amask;

const int sub_steps = 4; // Physics sub-steps (velocity is updated once per step,
                         // position is integrated over sub-steps for collisions)
float dt = 1.0f / sub_steps;

// Systems
std::shared_ptr<System_Sprite_Render> sprite_render;
std::shared_ptr<System_Tilemap> tilemap;
std::shared_ptr<System_Hazard> hazard;
std::shared_ptr<System_Goal> goal;
std::shared_ptr<System_Agent> agent;
std::shared_ptr<System_Star> star;
std::shared_ptr<System_Explosion> explosion;

System_Tilemap::Config tilemap_config;
int current_map_theme = 0;

// Physics + view, resolved per episode from the distribution mode.
Ninja_Params params;
float visibility = 16.0f;
bool easy_mode = false;

int step_count = 0;

// Big list of different background images (platformer backgrounds)
std::vector<std::string> background_names {
    "assets/platform_backgrounds/alien_bg.png",
    "assets/platform_backgrounds/another_world_bg.png",
    "assets/platform_backgrounds/back_cave.png",
    "assets/platform_backgrounds/caverns.png",
    "assets/platform_backgrounds/cyberpunk_bg.png",
    "assets/platform_backgrounds/parallax_forest.png",
    "assets/platform_backgrounds/scifi_bg.png",
    "assets/platform_backgrounds/scifi2_bg.png",
    "assets/platform_backgrounds/living_tissue_bg.png",
    "assets/platform_backgrounds/airadventurelevel1.png",
    "assets/platform_backgrounds/airadventurelevel2.png",
    "assets/platform_backgrounds/airadventurelevel3.png",
    "assets/platform_backgrounds/airadventurelevel4.png",
    "assets/platform_backgrounds/cave_background.png",
    "assets/platform_backgrounds/blue_desert.png",
    "assets/platform_backgrounds/blue_grass.png",
    "assets/platform_backgrounds/blue_land.png",
    "assets/platform_backgrounds/blue_shroom.png",
    "assets/platform_backgrounds/colored_desert.png",
    "assets/platform_backgrounds/colored_grass.png",
    "assets/platform_backgrounds/colored_land.png",
    "assets/platform_backgrounds/colored_shroom.png"
};

std::vector<Asset_Texture> background_textures;

int current_background_index = 0;
float current_background_offset_x = 0.0f;

// Forward declarations
void render_game(bool is_obs);
void reset();

int32_t cenv_get_env_version() {
    return version;
}

// Apply easy vs. hard tunables (memory / extreme share hard params in ninja).
void apply_distribution_mode(int mode) {
    easy_mode = (mode == 0);

    params = Ninja_Params{}; // defaults are hard

    if (easy_mode) {
        params.max_jump = 1.25f;
        params.jump_charge_inc = 1.0f;
        visibility = 10.0f;
    } else {
        params.max_jump = 1.5f;
        params.jump_charge_inc = 0.25f;
        visibility = 16.0f;
    }

    game_zoom = 4.0f / visibility; // camera_scale (obs) = game_zoom -> view = `visibility` tiles

    tilemap_config.easy_mode = easy_mode;
    tilemap_config.max_jump = params.max_jump;
    tilemap_config.gravity = params.gravity;
}

int32_t cenv_make(const char* render_mode, cenv_option* options, int32_t options_size) {
    unsigned int seed = time(nullptr);
    int mode = 1; // hard by default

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
    c.register_component<Component_Hazard>();
    c.register_component<Component_Goal>();
    c.register_component<Component_Agent>();
    c.register_component<Component_Star>();
    c.register_component<Component_Explosion>();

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

    // Hazards
    hazard = c.register_system<System_Hazard>();
    Signature hazard_signature;
    hazard_signature.set(c.get_component_type<Component_Hazard>());
    c.set_system_signature<System_Hazard>(hazard_signature);

    // Goals
    goal = c.register_system<System_Goal>();
    Signature goal_signature;
    goal_signature.set(c.get_component_type<Component_Goal>());
    c.set_system_signature<System_Goal>(goal_signature);

    // Agent
    agent = c.register_system<System_Agent>();
    Signature agent_signature;
    agent_signature.set(c.get_component_type<Component_Agent>());
    c.set_system_signature<System_Agent>(agent_signature);
    agent->init();

    // Stars
    star = c.register_system<System_Star>();
    Signature star_signature;
    star_signature.set(c.get_component_type<Component_Star>());
    c.set_system_signature<System_Star>(star_signature);
    star->init();

    // Explosions
    explosion = c.register_system<System_Explosion>();
    Signature explosion_signature;
    explosion_signature.set(c.get_component_type<Component_Explosion>());
    c.set_system_signature<System_Explosion>(explosion_signature);
    explosion->init();

    // Load backgrounds
    background_textures.resize(background_names.size());

    for (int i = 0; i < background_names.size(); i++)
        background_textures[i].load(background_names[i]);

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

    // Age + grow existing blasts once per step (before this step's collision
    // checks); blasts spawned during this step stay at their initial radius.
    explosion->update();

    // Velocity update happens once per step; position + wall collisions are
    // integrated over the sub-steps (so fast movers can't tunnel through walls).
    agent->pre_step(action, params, tilemap);

    for (int ss = 0; ss < sub_steps; ss++) {
        agent->move(dt, tilemap);
        star->update(dt, tilemap, explosion);
    }

    // Fire after movement (original add_entity runs after step_entities), then
    // evaluate lethal tiles / hazards / goal ONCE at the final resolved position.
    agent->fire_star(step_count, star);

    System_Agent::Move_Result res = agent->check_collisions(tilemap, hazard, goal);

    bool won = res.achieved_goal;
    bool terminated = !res.alive || res.achieved_goal;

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

    gr.camera_scale = game_zoom * static_cast<float>(width) / static_cast<float>(obs_width);
    gr.camera_size = (Vector2){ static_cast<float>(width), static_cast<float>(height) };

    // Camera follows the agent.
    Vector2 apos = agent->agent_position();
    gr.camera_position = Vector2{ apos.x * unit_to_pixels, apos.y * unit_to_pixels };

    // Draw background image
    Asset_Texture* background = &background_textures[current_background_index];

    float background_aspect = static_cast<float>(background->width) / static_cast<float>(background->height);
    float extra_width = background_aspect - 1.0f;

    gr.render_texture(background, Vector2{ -current_background_offset_x * extra_width, 0.0f }, 64.0f * unit_to_pixels / background->height);

    sprite_render->render(negative_z);
    tilemap->render(current_map_theme);
    sprite_render->render(positive_z);
    agent->render();

    // Jump charge bar (HUD pinned to the bottom-left of the view, growing up,
    // following the camera; matches the original get_abs_rect placement).
    float jc = agent->get_jump_charge();
    if (jc > 0.0f) {
        float bar_h = 3.0f * jc;
        Vector2 top_left{ apos.x - visibility * 0.5f + 0.25f, apos.y + visibility * 0.5f - 0.5f - bar_h };
        gr.render_fill_rect(top_left, 0.5f, bar_h, Color{ 66, 245, 135, 255 });
    }

    SDL_RenderPresent(gr.get_renderer());
}

void reset() {
    c.clear_entities();

    step_count = 0;

    tilemap->regenerate(rng, tilemap_config);

    // Determine background (themeing)
    std::uniform_int_distribution<int> background_dist(0, background_textures.size() - 1);
    current_background_index = background_dist(rng);

    std::uniform_real_distribution<float> dist01(0.0f, 1.0f);
    current_background_offset_x = dist01(rng);

    std::uniform_int_distribution<int> map_theme_dist(0, wall_themes.size() - 1);
    current_map_theme = map_theme_dist(rng);

    // Spawn the player (agent) at the generator's start position.
    Vector2 start = tilemap->agent_start;

    Entity e = c.create_entity();
    c.add_component(e, Component_Transform{ .position{ start } });
    c.add_component(e, Component_Collision{ .bounds{ -0.5f, -0.5f, 1.0f, 1.0f } });
    c.add_component(e, Component_Dynamics{});
    c.add_component(e, Component_Agent{});

    sprite_render->clear_render();
    sprite_render->update(0.0f); // Build the render list for the reset frame
}
