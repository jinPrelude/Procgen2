#include "../../cenv/cenv.h"

#include <cmath>
#include <iostream>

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

const int WORLD_DIM = 16;
const int SHOOTER_WIN_TIME = 500;
const int SAFETY_TIMEOUT = 1000; // Post-win the finish always reaches the frog; this is only a runaway guard.
const float ENEMY_REWARD = 1.0f;
const float COMPLETION_BONUS = 10.0f;

std::mt19937 rng;

SDL_Surface* window_target;
SDL_Surface* obs_target;
SDL_Renderer* window_renderer;
SDL_Renderer* obs_renderer;

uint32_t rmask, gmask, bmask, amask;

const int sub_steps = 1; // Per-step model (fire/spawn/death all tick once per step)
float dt = 1.0f;

// Systems
std::shared_ptr<System_Sprite_Render> sprite_render;
std::shared_ptr<System_Agent> agent;
std::shared_ptr<System_Enemy> enemy;
std::shared_ptr<System_Bullet> bullet;
std::shared_ptr<System_Explosion> explosion;
std::shared_ptr<System_Finish> finish;

Distribution_Mode distribution_mode = hard_mode;
int step_count = 0;

// -------------------- Per-mode "hyperparameters" (init_hps) --------------------
const int NUM_BASIC_OBJECTS = 9;
float hp_vs[NUM_BASIC_OBJECTS];
float hp_healths[NUM_BASIC_OBJECTS];
float hp_bullet_r[NUM_BASIC_OBJECTS];
float hp_object_r[NUM_BASIC_OBJECTS];
float hp_prob_weight[NUM_BASIC_OBJECTS];
float total_prob_weight = 0.0f;
float hp_slow_v = 0.5f;
float maxspeed = 0.75f;
int hp_min_delta_t = 10;
int hp_max_delta_t = 30;
int hp_max_group_size = 5;
float hp_spawn_right_threshold = 0.9f;

// Pre-generated spawn schedule (sorted so back() has the smallest spawn_time).
std::vector<Enemy_Spawn> spawners;

std::vector<std::string> background_names {
    "assets/space_backgrounds/deep_sky_01.png",
    "assets/space_backgrounds/deep_space_01.png",
    "assets/space_backgrounds/eye_nebula_01.png",
    "assets/space_backgrounds/ez_space_lite_01.png",
    "assets/space_backgrounds/meyespace_v1_01.png",
    "assets/space_backgrounds/milky_way_01.png",
    "assets/space_backgrounds/space_nebula_01.png",
    "assets/space_backgrounds/spacegen_01.png"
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
    if (v == 3)
        return extreme_mode;
    return hard_mode; // hard / memory (memory unsupported by starpilot -> hard)
}

// RNG helpers (self-consistent per seed; procgen semantics: randint = [low, high),
// randn = [0, high), rand_pos = uniform in [r, dim - r]).
static int randint(int low, int high) {
    if (high <= low)
        return low;
    std::uniform_int_distribution<int> dist(low, high - 1);
    return dist(rng);
}

static int randn(int high) {
    if (high <= 0)
        return 0;
    std::uniform_int_distribution<int> dist(0, high - 1);
    return dist(rng);
}

static float rand01() {
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);
    return dist(rng);
}

static float rand_pos(float r, int dim) {
    if (dim - 2.0f * r <= 0.0f)
        return dim / 2.0f;
    return (dim - 2.0f * r) * rand01() + r;
}

// Port of init_hps().
void init_hps() {
    float scale = 1.0f;

    for (int i = 0; i < NUM_BASIC_OBJECTS; i++) {
        hp_vs[i] = 1.0f;
        hp_healths[i] = 0.0f;
        hp_prob_weight[i] = 1.0f;
        hp_object_r[i] = scale / 2.0f;
    }

    float default_bullet_r = scale / 2.5f;

    if (distribution_mode == easy_mode) {
        hp_prob_weight[OBJ_METEOR] = 0;
        hp_prob_weight[OBJ_CLOUD] = 0;
        hp_prob_weight[OBJ_TURRET] = 0;
        hp_prob_weight[OBJ_FAST_FLYER] = 0;
        hp_vs[OBJ_FLYER] = 0.75f;
        hp_vs[OBJ_BULLET2] = 1.25f;
        hp_healths[OBJ_TURRET] = 5;
        hp_healths[OBJ_FLYER] = 2;
        hp_healths[OBJ_FAST_FLYER] = 1;
        maxspeed = 0.75f;
    } else if (distribution_mode == hard_mode) {
        hp_vs[OBJ_BULLET2] = 2;
        hp_healths[OBJ_TURRET] = 5;
        hp_healths[OBJ_FLYER] = 2;
        hp_healths[OBJ_FAST_FLYER] = 1;
        maxspeed = 0.75f;
    } else { // extreme
        hp_vs[OBJ_BULLET2] = 2;
        hp_healths[OBJ_TURRET] = 10;
        hp_healths[OBJ_FLYER] = 5;
        hp_healths[OBJ_FAST_FLYER] = 2;
        maxspeed = 0.5f;
        default_bullet_r = scale / 5.0f;
    }

    for (int i = 0; i < NUM_BASIC_OBJECTS; i++)
        hp_bullet_r[i] = default_bullet_r;

    hp_healths[OBJ_METEOR] = 500;
    hp_vs[OBJ_FAST_FLYER] = 1.5f;
    hp_vs[OBJ_BULLET_PLAYER] = 2;
    hp_vs[OBJ_BULLET3] = 2;
    hp_object_r[OBJ_TURRET] = scale * 2.0f;
    hp_object_r[OBJ_METEOR] = scale * 2.0f;
    hp_object_r[OBJ_CLOUD] = scale * 2.0f;
    hp_prob_weight[OBJ_FLYER] = 3;

    hp_slow_v = 0.5f;
    hp_max_group_size = 5;
    hp_min_delta_t = 10;
    hp_max_delta_t = 30;
    hp_spawn_right_threshold = 0.9f;

    hp_prob_weight[OBJ_BULLET_PLAYER] = 0;
    hp_prob_weight[OBJ_BULLET2] = 0;
    hp_prob_weight[OBJ_BULLET3] = 0;

    total_prob_weight = 0.0f;
    for (int i = 2; i < NUM_BASIC_OBJECTS; i++)
        total_prob_weight += hp_prob_weight[i];
}

// Port of add_spawners().
void add_spawners() {
    spawners.clear();

    int t = 1 + randint(hp_min_delta_t, hp_max_delta_t);
    bool can_spawn_left = distribution_mode != easy_mode;

    while (t <= SHOOTER_WIN_TIME) {
        int group_size = 1;
        float curr_weight = rand01() * total_prob_weight;
        int type;
        for (type = 2; type < NUM_BASIC_OBJECTS; type++) {
            curr_weight -= hp_prob_weight[type];
            // Guard the >0 weight so a rand01()==0 draw can't select a zero-weight
            // (textureless) bullet type -> the type>=N clamp falls back to a real enemy.
            if (curr_weight <= 0 && hp_prob_weight[type] > 0)
                break;
        }
        if (type >= NUM_BASIC_OBJECTS)
            type = NUM_BASIC_OBJECTS - 1;

        float r = hp_object_r[type];
        int flyer_theme = 0;

        if (type == OBJ_FLYER || type == OBJ_FAST_FLYER) {
            group_size = randint(0, hp_max_group_size) + 1;
            flyer_theme = randn(7);
        }

        float y_pos = rand_pos(r, WORLD_DIM);

        for (int j = 0; j < group_size; j++) {
            Enemy_Spawn s;
            s.type = type;
            s.r = r;
            s.spawn_time = t + j * 5;

            int fire_time = randint(10, 100);
            float k = 2.0f * (float)M_PI / 4.0f;
            float theta = (rand01() - 0.5f) * k;
            float v_scale = hp_vs[type];

            if (randint(0, 2) == 1)
                theta = 0.0f;

            float health = hp_healths[type];

            if (type == OBJ_METEOR || type == OBJ_CLOUD) {
                theta = 0.0f;
                v_scale = hp_slow_v;
                fire_time = -1;
            } else if (type == OBJ_TURRET) {
                theta = 0.0f;
                v_scale = hp_slow_v;
                fire_time = randint(20, 30);
            }

            v_scale *= V_SCALE;

            float vx = -1.0f * std::cos(theta) * v_scale;
            float vy = std::sin(theta) * v_scale;

            bool spawn_right = true;
            if (type == OBJ_FLYER || type == OBJ_FAST_FLYER) {
                if (rand01() > hp_spawn_right_threshold && can_spawn_left)
                    spawn_right = false;
            }

            float x_pos;
            if (spawn_right) {
                x_pos = WORLD_DIM + r;
            } else {
                x_pos = -r;
                vx *= -1.0f;
            }

            s.x = x_pos;
            s.y = y_pos;
            s.vx = vx;
            s.vy = vy;
            s.fire_time = fire_time;
            s.health = health;
            s.rotation = 0.0f;
            s.render_z = 0;

            if (type == OBJ_CLOUD) {
                s.render_z = 1;
                s.theme = randn(9);
            } else if (type == OBJ_METEOR) {
                s.theme = randn(8);
            } else if (type == OBJ_FLYER || type == OBJ_FAST_FLYER) {
                s.theme = flyer_theme;
                s.rotation = ((vx > 0.0f) ? -1.0f : 1.0f) * (float)M_PI / 2.0f;
            } else if (type == OBJ_TURRET) {
                s.theme = randn(2);
            }

            spawners.push_back(s);
        }

        t += randint(hp_min_delta_t, hp_max_delta_t);
    }

    // Sort descending so the next-due spawn is at the back (cheap pop_back).
    std::sort(spawners.begin(), spawners.end(), [](const Enemy_Spawn &a, const Enemy_Spawn &b) {
        return a.spawn_time > b.spawn_time;
    });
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

    distribution_mode = parse_mode(mode);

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
    c.register_component<Component_Enemy>();
    c.register_component<Component_Bullet>();
    c.register_component<Component_Explosion>();
    c.register_component<Component_Finish>();

    // Sprite rendering system
    sprite_render = c.register_system<System_Sprite_Render>();
    Signature sprite_render_signature;
    sprite_render_signature.set(c.get_component_type<Component_Sprite>());
    c.set_system_signature<System_Sprite_Render>(sprite_render_signature);

    // Agent
    agent = c.register_system<System_Agent>();
    Signature agent_signature;
    agent_signature.set(c.get_component_type<Component_Agent>());
    c.set_system_signature<System_Agent>(agent_signature);
    agent->init();

    // Enemies
    enemy = c.register_system<System_Enemy>();
    Signature enemy_signature;
    enemy_signature.set(c.get_component_type<Component_Enemy>());
    c.set_system_signature<System_Enemy>(enemy_signature);
    enemy->init();

    // Bullets
    bullet = c.register_system<System_Bullet>();
    Signature bullet_signature;
    bullet_signature.set(c.get_component_type<Component_Bullet>());
    c.set_system_signature<System_Bullet>(bullet_signature);
    bullet->init();

    // Explosions
    explosion = c.register_system<System_Explosion>();
    Signature explosion_signature;
    explosion_signature.set(c.get_component_type<Component_Explosion>());
    c.set_system_signature<System_Explosion>(explosion_signature);
    explosion->init();

    // Finish line
    finish = c.register_system<System_Finish>();
    Signature finish_signature;
    finish_signature.set(c.get_component_type<Component_Finish>());
    c.set_system_signature<System_Finish>(finish_signature);
    finish->init();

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
            distribution_mode = parse_mode(options[i].value.i);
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

    int special_action = (action >= 9) ? (action - 8) : 0;
    bool is_firing = special_action != 0;

    // Move everything.
    agent->move(dt, action, maxspeed, WORLD_DIM);
    enemy->update(dt, WORLD_DIM);
    bullet->update(dt, WORLD_DIM);
    explosion->update(dt);
    finish->update(dt);

    // Collisions: player bullets damage enemies; agent death/win.
    bullet->hit_enemies(enemy, explosion);
    System_Agent::Result res = agent->check_collisions(enemy, bullet, finish);

    // Enemy firing + death resolution (before releasing new spawns, per original).
    Vector2 apos = agent->agent_position();
    enemy->fire(step_count, apos, bullet, hp_bullet_r[OBJ_BULLET2], hp_bullet_r[OBJ_BULLET3], hp_vs[OBJ_BULLET2], hp_vs[OBJ_BULLET3], V_SCALE);
    float reward = enemy->resolve_deaths(explosion);

    // Release due spawns.
    while (!spawners.empty() && step_count == spawners.back().spawn_time) {
        enemy->spawn(spawners.back());
        spawners.pop_back();
    }

    // Player fire.
    if (is_firing)
        agent->fire(special_action, hp_bullet_r[OBJ_BULLET_PLAYER], hp_vs[OBJ_BULLET_PLAYER] * V_SCALE, bullet);

    // Finish banner sweeps in after the survive timer.
    if (step_count == SHOOTER_WIN_TIME)
        finish->spawn(Vector2{ (float)WORLD_DIM, WORLD_DIM / 2.0f }, WORLD_DIM / 2.0f, -hp_slow_v * V_SCALE, randn(4));

    bool won = res.won;
    bool dead = !res.alive;
    bool terminated = won || dead;

    if (won)
        reward += COMPLETION_BONUS;

    sprite_render->update(dt);

    step_data.reward.f = reward;
    step_data.terminated = terminated;
    step_data.truncated = (!terminated && step_count >= SAFETY_TIMEOUT);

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

    // Fixed camera framing the whole WORLD_DIM x WORLD_DIM arena.
    game_zoom = static_cast<float>(width) * pixels_to_unit / static_cast<float>(WORLD_DIM);
    gr.camera_scale = game_zoom;
    gr.camera_size = (Vector2){ static_cast<float>(width), static_cast<float>(height) };
    gr.camera_position = (Vector2){ WORLD_DIM * 0.5f * unit_to_pixels, WORLD_DIM * 0.5f * unit_to_pixels };

    // Starfield background, scrolling left to sell forward flight.
    Asset_Texture* bg = &background_textures[current_background_index];
    float bg_w = (float)WORLD_DIM * (float)bg->width / (float)bg->height; // aspect-preserved, height = WORLD_DIM
    float scroll = std::fmod((float)step_count * hp_slow_v * V_SCALE, bg_w);
    float bg_scale = (float)WORLD_DIM * unit_to_pixels / (float)bg->height;

    for (float x0 = -scroll; x0 < WORLD_DIM; x0 += bg_w)
        gr.render_texture(bg, Vector2{ x0 * unit_to_pixels, 0.0f }, bg_scale);

    sprite_render->render(negative_z);
    sprite_render->render(positive_z); // enemies, bullets, clouds, explosions
    agent->render();                   // player ship on top

    SDL_RenderPresent(gr.get_renderer());
}

void reset() {
    c.clear_entities();

    step_count = 0;

    init_hps();
    add_spawners();

    std::uniform_int_distribution<int> background_dist(0, background_textures.size() - 1);
    current_background_index = background_dist(rng);

    // Spawn the player at a random position (walled inside the arena).
    float agent_r = 0.4f; // Original BasicAbstractGame a_r default
    float ax = rand_pos(agent_r, WORLD_DIM);
    float ay = rand_pos(agent_r, WORLD_DIM);
    agent->spawn(Vector2{ ax, ay }, agent_r);

    sprite_render->reset();
    sprite_render->update(0.0f);
}
