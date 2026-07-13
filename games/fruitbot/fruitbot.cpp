#include "../../cenv/cenv.h"

#include <cmath>
#include <iostream>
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

const int WORLD_H = 60;               // World height in tiles (scrolls vertically)
const float SCROLL_VY = 0.2f;         // Constant upward auto-scroll (action_vy)
const float MAXSPEED = 0.85f;
const float BULLET_VSCALE = 0.5f;     // Key bullet speed scale
const int KEY_DURATION = 8;           // Fire cooldown AND bullet lifetime (steps)
const float DOOR_ASPECT_RATIO = 3.25f;
const float AGENT_R = 0.4f;           // Robot half-extent (engine default)
const int TIMEOUT = 1000;

std::mt19937 rng;

SDL_Surface* window_target;
SDL_Surface* obs_target;
SDL_Renderer* window_renderer;
SDL_Renderer* obs_renderer;

uint32_t rmask, gmask, bmask, amask;

const int sub_steps = 1;              // Integrate once per step (dt = 1)
float dt = 1.0f / sub_steps;

// Systems
std::shared_ptr<System_Sprite_Render> sprite_render;
std::shared_ptr<System_Object> object;
std::shared_ptr<System_Barrier> barrier;
std::shared_ptr<System_Lock> lock_sys;
std::shared_ptr<System_Present> present;
std::shared_ptr<System_Bullet> bullet;
std::shared_ptr<System_Agent> agent;

Distribution_Mode distribution_mode = hard_mode;
int step_count = 0;
int last_fire_time = -100;
int world_w = 20;                     // 10 (easy) / 20 (hard)

// Textures (owned here)
Asset_Texture robot_texture;          // player
Asset_Texture key_texture;            // bullet
Asset_Texture stone_texture;          // barrier + out-of-bounds
Asset_Texture fence_texture;          // door
Asset_Texture lock_texture;           // lock
std::vector<Asset_Texture> food_textures;    // junk (BAD_OBJ)
std::vector<Asset_Texture> fruit_textures;   // fruit (GOOD_OBJ)
std::vector<Asset_Texture> present_textures; // presents
std::vector<Asset_Texture> background_textures;
int current_background_index = 0;

std::vector<std::string> background_names {
    "assets/topdown_backgrounds/backgrounddetailed1.png", "assets/topdown_backgrounds/backgrounddetailed2.png",
    "assets/topdown_backgrounds/backgrounddetailed3.png", "assets/topdown_backgrounds/backgrounddetailed4.png",
    "assets/topdown_backgrounds/backgrounddetailed5.png", "assets/topdown_backgrounds/backgrounddetailed6.png",
    "assets/topdown_backgrounds/backgrounddetailed7.png", "assets/topdown_backgrounds/backgrounddetailed8.png",
    "assets/topdown_backgrounds/floortiles.png"
};

void render_game(bool is_obs);
void reset();

int32_t cenv_get_env_version() {
    return version;
}

static Distribution_Mode parse_mode(int v) {
    return v == 0 ? easy_mode : hard_mode;
}

static float rand01() {
    return std::uniform_real_distribution<float>(0.0f, 1.0f)(rng);
}

static int rng_randn(int high) {
    return std::uniform_int_distribution<int>(0, high - 1)(rng);
}

// partition(x, n): distribute x units into n bins uniformly (mirrors RandGen).
static std::vector<int> partition(int x, int n) {
    std::vector<int> p(n, 0);
    for (int i = 0; i < x; i++)
        p[rng_randn(n)] += 1;
    return p;
}

// -------------------- Entity creation --------------------
//
// The world uses screen (y-down) coordinates: y = 0 is the TOP (presents), y =
// WORLD_H is the BOTTOM (agent start). Each entity's screen y is WORLD_H minus
// its original y-up coordinate.

static void create_barrier(float cx, float cy, float rx, float ry, bool is_door) {
    Entity e = c.create_entity();
    c.add_component(e, Component_Transform{ .position = { cx, cy } });
    c.add_component(e, Component_Barrier{ .rx = rx, .ry = ry, .is_door = is_door, .erase = false });
}

static void create_lock(float cx, float cy, float rx, float ry) {
    Entity e = c.create_entity();
    c.add_component(e, Component_Transform{ .position = { cx, cy } });
    c.add_component(e, Component_Lock{ .rx = rx, .ry = ry, .erase = false });
    c.add_component(e, Component_Sprite{ .position = { -rx, -ry }, .scale = 2.0f * rx, .z = 0.5f, .texture = &lock_texture });
}

static void create_present(float cx, float cy, int theme) {
    Entity e = c.create_entity();
    c.add_component(e, Component_Transform{ .position = { cx, cy } });
    c.add_component(e, Component_Present{ .r = 0.5f });
    c.add_component(e, Component_Sprite{ .position = { -0.5f, -0.5f }, .scale = 1.0f, .z = 0.0f, .texture = &present_textures[theme] });
}

static void create_object(float cx, float cy, bool is_good, int theme) {
    Asset_Texture* tex = is_good ? &fruit_textures[theme] : &food_textures[theme];

    // fit_aspect_ratio: keep the larger half-extent at 0.5, shrink the other to
    // the sprite aspect (ar = width/height).
    float ar = (float)tex->width / (float)tex->height;
    float rx = 0.5f, ry = 0.5f;
    if (ar > 1.0f)
        ry = 0.5f / ar;
    else
        rx = 0.5f * ar;

    Entity e = c.create_entity();
    c.add_component(e, Component_Transform{ .position = { cx, cy } });
    c.add_component(e, Component_Object{ .rx = rx, .ry = ry, .is_good = is_good, .erase = false });
    c.add_component(e, Component_Sprite{ .position = { -rx, -ry }, .scale = 2.0f * rx, .z = 0.0f, .texture = tex });
}

// One wall row: two barrier segments framing a gap, optionally locked by a door
// + lock (screen y = WORLD_H - curr_h). Ported from the original add_walls.
static void add_walls(float curr_h, bool use_door, float min_pct) {
    float screen_y = WORLD_H - curr_h;
    float rw = (float)world_w;
    float wall_ry = 0.3f;
    float lock_rx = 0.25f;
    float lock_ry = 0.45f;

    float pct = min_pct + 0.2f * rand01();

    if (use_door) {
        pct += 0.1f;
        float lock_pct_w = 2.0f * lock_rx / rw;
        float door_pct_w = (wall_ry * 2.0f * DOOR_ASPECT_RATIO) / rw;
        int num_doors = (int)std::ceil((pct - 2.0f * lock_pct_w) / door_pct_w);
        pct = 2.0f * lock_pct_w + door_pct_w * num_doors;
    }

    float gapw = pct * rw;
    float w1 = rand01() * (rw - gapw);
    float w2 = rw - w1 - gapw;

    create_barrier(w1 / 2.0f, screen_y, w1 / 2.0f, wall_ry, false);
    create_barrier(rw - w2 / 2.0f, screen_y, w2 / 2.0f, wall_ry, false);

    if (use_door) {
        int is_on_right = rng_randn(2);
        float lock_x = w1 + lock_rx + is_on_right * (gapw - 2.0f * lock_rx);
        float door_x = w1 + gapw / 2.0f - (is_on_right * 2 - 1) * lock_rx;

        create_barrier(door_x, screen_y, gapw / 2.0f - lock_rx, wall_ry, true);
        // Lock sits just below the wall row (screen +y) by (lock_ry - wall_ry).
        create_lock(lock_x, screen_y + (lock_ry - wall_ry), lock_rx, lock_ry);
    }
}

void generate_level() {
    int min_sep = 4;
    int num_walls = 10;
    int object_group_size = 6;
    int buf_h = 4;
    float door_prob = 0.125f;
    float min_pct = 0.1f;

    if (distribution_mode == easy_mode) {
        num_walls = 5;
        object_group_size = 2;
        door_prob = 0.0f;
        min_pct = 0.2f;
    }

    std::vector<int> parts = partition(WORLD_H - min_sep * num_walls - buf_h, num_walls);

    int curr_h = 0;
    for (int part : parts) {
        int dy = min_sep + part;
        curr_h += dy;

        bool use_door = (dy > 5) && rand01() < door_prob;
        add_walls((float)curr_h, use_door, min_pct);
    }

    // Presents fill the top row (one per column).
    for (int i = 0; i < world_w; i++)
        create_present(i + 0.5f, 0.5f, rng_randn((int)present_textures.size()));

    // Agent at the bottom, pointing up, at a random x (random_agent_start).
    float agent_x = AGENT_R + rand01() * (world_w - 2.0f * AGENT_R);
    agent->spawn(Vector2{ agent_x, WORLD_H - AGENT_R }, AGENT_R, AGENT_R);

    // Fruit + junk scattered through the world (avoiding walls / each other).
    int num_good = rng_randn(10) + 10;
    int num_bad = rng_randn(10) + 10;

    auto overlaps_solid = [&](float x, float y) -> bool {
        Rectangle rect = { x - 0.5f, y - 0.5f, 1.0f, 1.0f };
        for (Entity b : barrier->get_entities()) {
            const auto &bc = c.get_component<Component_Barrier>(b);
            const auto &bt = c.get_component<Component_Transform>(b);
            if (check_collision(rect, { bt.position.x - bc.rx, bt.position.y - bc.ry, 2.0f * bc.rx, 2.0f * bc.ry }))
                return true;
        }
        for (Entity o : object->get_entities()) {
            const auto &ot = c.get_component<Component_Transform>(o);
            if (check_collision(rect, { ot.position.x - 0.5f, ot.position.y - 0.5f, 1.0f, 1.0f }))
                return true;
        }
        return false;
    };

    auto place_objects = [&](int count, bool is_good) {
        for (int i = 0; i < count; i++) {
            for (int t = 0; t < 30; t++) {
                float x = 0.5f + rand01() * (world_w - 1.0f);
                float y = 2.0f + rand01() * (WORLD_H - 4.0f); // avoid top presents / bottom start
                if (overlaps_solid(x, y))
                    continue;
                create_object(x, y, is_good, rng_randn(object_group_size));
                break;
            }
        }
    };

    place_objects(num_good, true);
    place_objects(num_bad, false);
}

int32_t cenv_make(const char* render_mode, cenv_option* options, int32_t options_size) {
    unsigned int seed = time(nullptr);

    for (int i = 0; i < options_size; i++) {
        std::string name(options[i].name);
        if (name == "seed") { assert(options[i].value_type == CENV_VALUE_TYPE_INT); seed = options[i].value.i; }
        else if (name == "width") { assert(options[i].value_type == CENV_VALUE_TYPE_INT); window_width = options[i].value.i; }
        else if (name == "height") { assert(options[i].value_type == CENV_VALUE_TYPE_INT); window_height = options[i].value.i; }
        else if (name == "distribution_mode") { assert(options[i].value_type == CENV_VALUE_TYPE_INT); distribution_mode = parse_mode(options[i].value.i); }
    }

    make_data.observation_spaces_size = 1;
    make_data.observation_spaces = (cenv_key_value*)malloc(sizeof(cenv_key_value));
    make_data.observation_spaces[0].key = "screen";
    make_data.observation_spaces[0].value_type = CENV_SPACE_TYPE_BOX;
    make_data.observation_spaces[0].value_buffer_size = 2;
    make_data.observation_spaces[0].value_buffer.f = (float*)malloc(2 * sizeof(float));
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
    gr.camera_scale = 0.2f;

    rng.seed(seed);

    c.register_component<Component_Transform>();
    c.register_component<Component_Collision>();
    c.register_component<Component_Dynamics>();
    c.register_component<Component_Sprite>();
    c.register_component<Component_Object>();
    c.register_component<Component_Barrier>();
    c.register_component<Component_Lock>();
    c.register_component<Component_Present>();
    c.register_component<Component_Bullet>();
    c.register_component<Component_Agent>();

    sprite_render = c.register_system<System_Sprite_Render>();
    Signature s_sig; s_sig.set(c.get_component_type<Component_Sprite>());
    c.set_system_signature<System_Sprite_Render>(s_sig);

    object = c.register_system<System_Object>();
    Signature o_sig; o_sig.set(c.get_component_type<Component_Object>());
    c.set_system_signature<System_Object>(o_sig);

    barrier = c.register_system<System_Barrier>();
    Signature b_sig; b_sig.set(c.get_component_type<Component_Barrier>());
    c.set_system_signature<System_Barrier>(b_sig);

    lock_sys = c.register_system<System_Lock>();
    Signature l_sig; l_sig.set(c.get_component_type<Component_Lock>());
    c.set_system_signature<System_Lock>(l_sig);

    present = c.register_system<System_Present>();
    Signature p_sig; p_sig.set(c.get_component_type<Component_Present>());
    c.set_system_signature<System_Present>(p_sig);

    bullet = c.register_system<System_Bullet>();
    Signature bu_sig; bu_sig.set(c.get_component_type<Component_Bullet>());
    c.set_system_signature<System_Bullet>(bu_sig);

    agent = c.register_system<System_Agent>();
    Signature a_sig; a_sig.set(c.get_component_type<Component_Agent>());
    c.set_system_signature<System_Agent>(a_sig);

    // Load textures
    robot_texture.load("assets/misc_assets/robot_3Dblue.png");
    key_texture.load("assets/misc_assets/keyRed2.png");
    stone_texture.load("assets/misc_assets/tileStone_slope.png");
    fence_texture.load("assets/misc_assets/fenceYellow.png");
    lock_texture.load("assets/misc_assets/lockRed2.png");

    food_textures.resize(6);
    fruit_textures.resize(6);
    for (int i = 0; i < 6; i++) {
        food_textures[i].load("assets/misc_assets/food" + std::to_string(i + 1) + ".png");
        fruit_textures[i].load("assets/misc_assets/fruit" + std::to_string(i + 1) + ".png");
    }
    present_textures.resize(3);
    for (int i = 0; i < 3; i++)
        present_textures[i].load("assets/misc_assets/present" + std::to_string(i + 1) + ".png");

    background_textures.resize(background_names.size());
    for (size_t i = 0; i < background_names.size(); i++)
        background_textures[i].load(background_names[i]);

    bullet->init(&key_texture);
    agent->init(&robot_texture);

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
        if (name == "seed") { assert(options[i].value_type == CENV_VALUE_TYPE_INT); rng.seed(options[i].value.i); }
        else if (name == "distribution_mode") { assert(options[i].value_type == CENV_VALUE_TYPE_INT); distribution_mode = parse_mode(options[i].value.i); }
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

    // Fire a key bullet (per-step cooldown).
    if (action == 9 && (step_count - last_fire_time) >= KEY_DURATION) {
        bullet->spawn(agent->agent_position(), BULLET_VSCALE, (float)KEY_DURATION);
        last_fire_time = step_count;
    }

    // Integrate (single sub-step). Bullets first, so a door opened this step is
    // gone before the agent's barrier-death check.
    bullet->update(dt, barrier, lock_sys, 0.0f);
    System_Agent::Step astep = agent->update(dt, action, MAXSPEED, SCROLL_VY, (float)world_w, object, barrier, present);
    reward += astep.reward;
    if (astep.terminated)
        terminated = true;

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

    food_textures.clear();
    fruit_textures.clear();
    present_textures.clear();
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

    // Frame exactly world_w world units (original visibility = main_width).
    float game_zoom = (float)obs_width / (unit_to_pixels * (float)world_w);
    gr.camera_scale = game_zoom * static_cast<float>(width) / static_cast<float>(obs_width);
    gr.camera_size = (Vector2){ static_cast<float>(width), static_cast<float>(height) };

    // Vertical follow-camera: fixed on the world center horizontally, tracking
    // the agent (which sits near the bottom of the view, looking up).
    Vector2 ap = agent->agent_position();
    float cam_cy = ap.y - ((float)world_w / 2.0f - 2.0f * AGENT_R);
    gr.camera_position = (Vector2){ (world_w / 2.0f) * unit_to_pixels, cam_cy * unit_to_pixels };

    // Background: tiled floor covering the whole tall world.
    gr.render_texture_tiled(&background_textures[current_background_index],
        Vector2{ 0.0f, 0.0f }, (float)world_w, (float)WORLD_H, (float)world_w);

    // Barriers (stone) and doors (yellow fence), tiled.
    for (Entity b : barrier->get_entities()) {
        const auto &bc = c.get_component<Component_Barrier>(b);
        const auto &bt = c.get_component<Component_Transform>(b);
        Asset_Texture* tex = bc.is_door ? &fence_texture : &stone_texture;
        gr.render_texture_tiled(tex, Vector2{ bt.position.x - bc.rx, bt.position.y - bc.ry }, 2.0f * bc.rx, 2.0f * bc.ry, 2.0f * bc.ry);
    }

    sprite_render->update(0.0f);
    sprite_render->render(negative_z);
    sprite_render->render(positive_z);

    SDL_RenderPresent(gr.get_renderer());
}

void reset() {
    c.clear_entities();
    sprite_render->clear_render();

    world_w = (distribution_mode == easy_mode) ? 10 : 20;
    step_count = 0;
    last_fire_time = -100;
    current_background_index = rng_randn((int)background_textures.size());

    generate_level();
}
