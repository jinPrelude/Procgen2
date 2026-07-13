#include "../../cenv/cenv.h"

#include <cmath>
#include <iostream>
#include <random>
#include <vector>

#include "common_systems.h"

const int version = 100;
const bool show_log = false;

// ---------------------- CEnv Interface ----------------------

// Define globals from cenv
cenv_make_data make_data;
cenv_reset_data reset_data;
cenv_step_data step_data;
cenv_render_data render_data;

// Shared value between different datas (optional)
cenv_key_value observation;

// ---------------------- Game ----------------------

const int obs_width = 64;
const int obs_height = 64;
const int num_actions = 15;

int window_width = 512;
int window_height = 512;

// The framed view width (in world units) is per-mode and comes from
// diff.view_units: 20 for easy/hard/extreme (whole 20x20 arena) and 16 for the
// agent-centered memory mode (a 16-unit window of the 40x40 arena). render_game
// derives game_zoom from it; this constant is only the pre-reset placeholder for
// the initial camera before the first Difficulty is resolved.
const float initial_game_zoom = 0.2f;

const int TIMEOUT = 1000; // Truncate after this many cenv_steps

std::mt19937 rng;

SDL_Surface* window_target; // Main render window
SDL_Surface* obs_target; // Observation target
SDL_Renderer* window_renderer;
SDL_Renderer* obs_renderer;

// Masking for SDL surfaces
uint32_t rmask, gmask, bmask, amask;

const int sub_steps = 4; // Physics sub-steps
float dt = 1.0f / sub_steps;

// Systems
std::shared_ptr<System_Sprite_Render> sprite_render;
std::shared_ptr<System_Wall> wall;
std::shared_ptr<System_Door> door;
std::shared_ptr<System_Enemy> enemy;
std::shared_ptr<System_Ball> ball;
std::shared_ptr<System_Dust> dust;
std::shared_ptr<System_Agent> agent;

Distribution_Mode distribution_mode = hard_mode;
Difficulty diff;
int step_count = 0;

// Top-down floor backgrounds (from original resources.cpp topdown_backgrounds)
std::vector<std::string> background_names {
    "assets/topdown_backgrounds/backgrounddetailed1.png",
    "assets/topdown_backgrounds/backgrounddetailed2.png",
    "assets/topdown_backgrounds/backgrounddetailed3.png",
    "assets/topdown_backgrounds/backgrounddetailed4.png",
    "assets/topdown_backgrounds/backgrounddetailed5.png",
    "assets/topdown_backgrounds/backgrounddetailed6.png",
    "assets/topdown_backgrounds/backgrounddetailed7.png",
    "assets/topdown_backgrounds/backgrounddetailed8.png",
    "assets/topdown_backgrounds/floortiles.png"
};

std::vector<Asset_Texture> background_textures;
int current_background_index = 0;

// Structural textures (managed here; systems own their own sprites)
Asset_Texture wall_texture;
Asset_Texture door_closed_texture;
Asset_Texture door_open_texture;

// Forward declarations
void render_game(bool is_obs);
void reset();

int32_t cenv_get_env_version() {
    return version;
}

// Map the external distribution_mode option to the local enum. 0/1/2 match the
// convention shared by the other Procgen2 games (easy/hard/memory); 3 selects
// the original dodgeball "extreme" mode.
static Distribution_Mode parse_mode(int v) {
    if (v == 0)
        return easy_mode;
    if (v == 2)
        return memory_mode;
    if (v == 3)
        return extreme_mode;
    return hard_mode;
}

// -------------------- RNG helpers (mirror the original RandGen) --------------------

static float rand01() {
    return std::uniform_real_distribution<float>(0.0f, 1.0f)(rng);
}

static int rng_randn(int high) {
    return std::uniform_int_distribution<int>(0, high - 1)(rng);
}

// -------------------- Level generation --------------------

struct Rect {
    float x, y, w, h;
};

// Create a static lava wall centered at arena coords (cx, cy) with half-extents
// (rx, ry). Arena coords are [0, world_dim]; entity transforms are centered so
// the origin sits at the arena middle.
static void create_wall(float cx, float cy, float rx, float ry, float offset) {
    Entity e = c.create_entity();
    c.add_component(e, Component_Transform{ .position = { cx - offset, cy - offset } });
    c.add_component(e, Component_Wall{ .rx = rx, .ry = ry });
}

// Port of the original recursive room-split generator (split_room / add_room),
// followed by door / agent / enemy placement.
void generate_level() {
    const float W = (float)diff.world_dim;
    const float H = (float)diff.world_dim;
    const float offset = diff.world_dim / 2.0f;
    const float thickness = diff.thickness;
    const float agent_r = diff.agent_r;

    const float min_dim = agent_r * 8.0f + 0.5f;
    const float hard_min_dim = 4.0f * agent_r + 2.0f * thickness + 0.5f;

    std::vector<Rect> rooms;
    rooms.push_back({ 0.0f, 0.0f, W, H });

    auto add_room = [&](Rect room) {
        if ((room.w >= min_dim || room.h >= min_dim) && room.w >= hard_min_dim && room.h >= hard_min_dim)
            rooms.push_back(room);
    };

    auto split_room = [&](Rect room) {
        bool will_split_width = rand01() < 0.5f;
        bool choice2 = rand01() < 0.5f;

        if (room.w < min_dim)
            will_split_width = false;
        if (room.h < min_dim)
            will_split_width = true;

        float rx = room.x, ry = room.y, rw = room.w, rh = room.h;

        float gap = 0.25f * (rng_randn(3) + 1);
        float pct = 1.0f - gap;

        if (!will_split_width) {
            float wy, wh, remy;

            if (choice2) {
                wy = ry;
                remy = ry + pct * rh;
                wh = pct * rh;
            } else {
                wy = ry + (1.0f - pct) * rh;
                remy = ry;
                wh = pct * rh;
            }

            create_wall(rx + rw / 2.0f, wy + wh / 2.0f, thickness, wh / 2.0f, offset);

            float nextw = rw / 2.0f - thickness;

            add_room({ rx, wy, nextw, wh });
            add_room({ rx + rw / 2.0f + thickness, wy, nextw, wh });
            add_room({ rx, remy, rw, rh - wh });
        } else {
            float wx, ww, remx;

            if (choice2) {
                wx = rx;
                remx = rx + pct * rw;
                ww = pct * rw;
            } else {
                wx = rx + (1.0f - pct) * rw;
                remx = rx;
                ww = pct * rw;
            }

            create_wall(wx + ww / 2.0f, ry + rh / 2.0f, ww / 2.0f, thickness, offset);

            float nexth = rh / 2.0f - thickness;

            add_room({ wx, ry, ww, nexth });
            add_room({ wx, ry + rh / 2.0f + thickness, ww, nexth });
            add_room({ remx, ry, rw - ww, rh });
        }
    };

    for (int it = 0; it < diff.num_iterations; it++) {
        if (rooms.empty())
            break;

        int idx = rng_randn((int)rooms.size());
        Rect room = rooms[idx];
        rooms.erase(rooms.begin() + idx);

        split_room(room);
    }

    // -------- Door: random position along one of the four borders --------
    const float exit_r = diff.exit_r;
    const float doorlen = 2.0f * exit_r;

    auto place_in_region = [&](float rx, float ry, float regx, float regy, float regw, float regh) {
        float cx = regx + rx + rand01() * std::max(0.0f, regw - 2.0f * rx);
        float cy = regy + ry + rand01() * std::max(0.0f, regh - 2.0f * ry);
        return Vector2{ cx, cy };
    };

    // Free-position test: true if a (square, half-extent r) box at the given
    // arena position overlaps no lava wall.
    auto wall_free = [&](Vector2 arena_pos, float r) -> bool {
        Rectangle rect = { arena_pos.x - r, arena_pos.y - r, 2.0f * r, 2.0f * r };

        for (Entity w : wall->get_entities()) {
            const auto &wc = c.get_component<Component_Wall>(w);
            const auto &wt = c.get_component<Component_Transform>(w);

            Vector2 wpos = { wt.position.x + offset, wt.position.y + offset }; // back to arena coords
            Rectangle wrect = { wpos.x - wc.rx, wpos.y - wc.ry, 2.0f * wc.rx, 2.0f * wc.ry };

            if (check_collision(rect, wrect))
                return false;
        }

        return true;
    };

    // The door is square (half-extent exit_r). Redraw its position within the
    // chosen border strip until it clears the lava walls (the original spawns it
    // with collision checks that reposition up to 100x); fall back to the last
    // draw if the strip is fully blocked.
    int choice = rng_randn(4);
    Vector2 door_center;

    for (int t = 0; t < 100; t++) {
        if (choice == 0)
            door_center = place_in_region(doorlen / 2.0f, exit_r, 0.0f, 0.0f, W, 2.0f * exit_r);
        else if (choice == 1)
            door_center = place_in_region(doorlen / 2.0f, exit_r, 0.0f, H - 2.0f * exit_r, W, 2.0f * exit_r);
        else if (choice == 2)
            door_center = place_in_region(exit_r, doorlen / 2.0f, 0.0f, 0.0f, 2.0f * exit_r, H);
        else
            door_center = place_in_region(exit_r, doorlen / 2.0f, W - 2.0f * exit_r, 0.0f, 2.0f * exit_r, H);

        if (wall_free(door_center, exit_r))
            break;
    }

    {
        Entity e = c.create_entity();
        c.add_component(e, Component_Transform{ .position = { door_center.x - offset, door_center.y - offset } });
        c.add_component(e, Component_Door{ .r = exit_r });
        c.add_component(e, Component_Sprite{ .position = { -exit_r, -exit_r }, .scale = 2.0f * exit_r, .z = -0.5f, .texture = &door_closed_texture });
    }

    // -------- Agent --------
    Vector2 agent_arena{ W / 2.0f, H / 2.0f };

    for (int t = 0; t < 1000; t++) {
        Vector2 p{ agent_r + rand01() * (W - 2.0f * agent_r), agent_r + rand01() * (H - 2.0f * agent_r) };
        if (wall_free(p, agent_r)) {
            agent_arena = p;
            break;
        }
    }

    agent->spawn({ agent_arena.x - offset, agent_arena.y - offset }, diff);

    // -------- Enemies --------
    int num_enemies = rng_randn(diff.max_extra_enemies + 1) + 3;
    int theme = rng_randn(7);
    const float enemy_r = diff.enemy_r;

    std::vector<Vector2> placed;

    for (int i = 0; i < num_enemies; i++) {
        for (int t = 0; t < 1000; t++) {
            Vector2 p{ enemy_r + rand01() * (W - 2.0f * enemy_r), enemy_r + rand01() * (H - 2.0f * enemy_r) };

            if (!wall_free(p, enemy_r))
                continue;

            // Keep away from the agent (no instant death) and other enemies.
            float dxa = p.x - agent_arena.x, dya = p.y - agent_arena.y;
            if (std::sqrt(dxa * dxa + dya * dya) < enemy_r + agent_r + 1.0f)
                continue;

            bool ok = true;
            for (auto &q : placed) {
                float ddx = p.x - q.x, ddy = p.y - q.y;
                if (std::sqrt(ddx * ddx + ddy * ddy) < 2.0f * enemy_r) {
                    ok = false;
                    break;
                }
            }
            if (!ok)
                continue;

            placed.push_back(p);
            enemy->spawn({ p.x - offset, p.y - offset }, enemy_r, theme, rng);
            break;
        }
    }
}

int32_t cenv_make(const char* render_mode, cenv_option* options, int32_t options_size) {
    // ---------------------- CEnv Interface ----------------------

    unsigned int seed = time(nullptr);

    // Parse options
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

    // Allocate make data
    make_data.observation_spaces_size = 1;
    make_data.observation_spaces = (cenv_key_value*)malloc(sizeof(cenv_key_value));

    make_data.observation_spaces[0].key = "screen";
    make_data.observation_spaces[0].value_type = CENV_SPACE_TYPE_BOX;
    make_data.observation_spaces[0].value_buffer_size = 2; // Low and high

    make_data.observation_spaces[0].value_buffer.f = (float*)malloc(make_data.observation_spaces[0].value_buffer_size * sizeof(float));

    // Low and high
    make_data.observation_spaces[0].value_buffer.f[0] = 0.0f;
    make_data.observation_spaces[0].value_buffer.f[1] = 255.0f;

    make_data.action_spaces_size = 1;
    make_data.action_spaces = (cenv_key_value*)malloc(sizeof(cenv_key_value));

    make_data.action_spaces[0].key = "action";
    make_data.action_spaces[0].value_type = CENV_SPACE_TYPE_MULTI_DISCRETE;
    make_data.action_spaces[0].value_buffer_size = 1;

    make_data.action_spaces[0].value_buffer.i = (int32_t*)malloc(sizeof(int32_t));
    make_data.action_spaces[0].value_buffer.i[0] = num_actions;

    // Allocate observations once and re-use (doesn't resize dynamically)
    observation.key = "screen";
    observation.value_type = CENV_VALUE_TYPE_BYTE;
    observation.value_buffer_size = obs_width * obs_height * 3;
    observation.value_buffer.b = (uint8_t*)malloc(obs_width * obs_height * 3 * sizeof(uint8_t));

    // Reset data
    reset_data.observations_size = 1;
    reset_data.observations = &observation;
    reset_data.infos_size = 0;
    reset_data.infos = NULL;

    // Step data
    step_data.observations_size = 1;
    step_data.observations = &observation;
    step_data.reward.f = 0.0f;
    step_data.terminated = false;
    step_data.truncated = false;
    step_data.infos_size = 0;
    step_data.infos = NULL;

    // Frame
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

    // Initialize camera so extent queries work before the first render_game.
    gr.camera_position = (Vector2){ 0.0f, 0.0f };
    gr.camera_size = (Vector2){ static_cast<float>(obs_width), static_cast<float>(obs_height) };
    gr.camera_scale = initial_game_zoom;

    // Seed RNG
    rng.seed(seed);

    // Register components
    c.register_component<Component_Transform>();
    c.register_component<Component_Collision>();
    c.register_component<Component_Dynamics>();
    c.register_component<Component_Sprite>();
    c.register_component<Component_Wall>();
    c.register_component<Component_Door>();
    c.register_component<Component_Enemy>();
    c.register_component<Component_Ball>();
    c.register_component<Component_Dust>();
    c.register_component<Component_Agent>();

    // Sprite rendering system
    sprite_render = c.register_system<System_Sprite_Render>();
    Signature sprite_render_signature;
    sprite_render_signature.set(c.get_component_type<Component_Sprite>());
    c.set_system_signature<System_Sprite_Render>(sprite_render_signature);

    // Wall system (signature-only collector)
    wall = c.register_system<System_Wall>();
    Signature wall_signature;
    wall_signature.set(c.get_component_type<Component_Wall>());
    c.set_system_signature<System_Wall>(wall_signature);

    // Door system (signature-only collector)
    door = c.register_system<System_Door>();
    Signature door_signature;
    door_signature.set(c.get_component_type<Component_Door>());
    c.set_system_signature<System_Door>(door_signature);

    // Enemy system
    enemy = c.register_system<System_Enemy>();
    Signature enemy_signature;
    enemy_signature.set(c.get_component_type<Component_Enemy>());
    c.set_system_signature<System_Enemy>(enemy_signature);
    enemy->init();

    // Ball system
    ball = c.register_system<System_Ball>();
    Signature ball_signature;
    ball_signature.set(c.get_component_type<Component_Ball>());
    c.set_system_signature<System_Ball>(ball_signature);
    ball->init();

    // Dust system
    dust = c.register_system<System_Dust>();
    Signature dust_signature;
    dust_signature.set(c.get_component_type<Component_Dust>());
    c.set_system_signature<System_Dust>(dust_signature);
    dust->init();

    // Agent system
    agent = c.register_system<System_Agent>();
    Signature agent_signature;
    agent_signature.set(c.get_component_type<Component_Agent>());
    c.set_system_signature<System_Agent>(agent_signature);
    agent->init();

    // Load structural textures
    wall_texture.load("assets/misc_assets/tileStone_slope2.png");
    door_closed_texture.load("assets/misc_assets/blockRed.png");
    door_open_texture.load("assets/misc_assets/blockGreen.png");

    // Load backgrounds
    background_textures.resize(background_names.size());

    for (int i = 0; i < background_names.size(); i++)
        background_textures[i].load(background_names[i]);

    // Reset spawns entities while generating map
    reset();

    return 0; // No error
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
    // Parse options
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

    return 0; // No error
}

int32_t cenv_step(cenv_key_value* actions, int32_t actions_size) {
    int action = 0;

    // Parse actions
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

    const float half = diff.world_dim / 2.0f;

    // Per-step logic (once, outside the sub-step loop, to match the original's
    // once-per-frame enemy AI and player fire cadence).
    Vector2 agent_pos = agent->agent_position();
    enemy->step_logic(agent_pos, step_count, diff.ball_r, diff.ball_vscale, ball, rng);
    agent->step_logic(action, step_count, diff, ball);

    for (int ss = 0; ss < sub_steps; ss++) {
        reward += ball->update(dt, enemy, wall, dust, half, half, rng);
        enemy->update(dt, wall, half, half);
        dust->update(dt);

        int num_enemies = enemy->count();

        System_Agent::Step astep = agent->update(dt, num_enemies, diff, enemy, ball, wall, door, half, half);
        reward += astep.reward;

        if (astep.terminated) {
            terminated = true;
            break;
        }
    }

    step_count++;

    step_data.reward.f = reward;
    step_data.terminated = terminated;
    step_data.truncated = (!terminated && step_count >= TIMEOUT);

    // Render and grab pixels
    render_game(true);
    grab_observation();

    return 0; // No error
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

    return 0; // No error
}

void cenv_close() {
    // Dealloc make data
    for (int i = 0; i < make_data.observation_spaces_size; i++)
        free(make_data.observation_spaces[i].value_buffer.f);

    free(make_data.observation_spaces);

    for (int i = 0; i < make_data.action_spaces_size; i++)
        free(make_data.action_spaces[i].value_buffer.i);

    free(make_data.action_spaces);

    // Observations
    free(observation.value_buffer.b);

    // Frame
    free(render_data.value_buffer.b);

    // ---------------------- Game ----------------------

    // Explicit destruct before renderer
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

    // Frame exactly diff.view_units world units across the 64px observation
    // (20 for easy/hard/extreme, 16 for agent-centered memory mode).
    float game_zoom = static_cast<float>(obs_width) / (unit_to_pixels * static_cast<float>(diff.view_units));

    gr.camera_scale = game_zoom * static_cast<float>(width) / static_cast<float>(obs_width);
    gr.camera_size = (Vector2){ static_cast<float>(width), static_cast<float>(height) };

    const float half = diff.world_dim / 2.0f;

    // Camera follows the agent in memory mode; otherwise it is fixed on the
    // arena center (origin).
    if (diff.center_agent) {
        Vector2 ap = agent->agent_position();
        gr.camera_position = (Vector2){ ap.x * unit_to_pixels, ap.y * unit_to_pixels };
    } else {
        gr.camera_position = (Vector2){ 0.0f, 0.0f };
    }

    // Background: one stretched tile covering the whole arena in world coords.
    gr.render_texture_tiled(&background_textures[current_background_index],
        Vector2{ -half, -half }, (float)diff.world_dim, (float)diff.world_dim, (float)diff.world_dim);

    // Lava walls (tiled stone strips).
    for (Entity w : wall->get_entities()) {
        const auto &wc = c.get_component<Component_Wall>(w);
        const auto &wt = c.get_component<Component_Transform>(w);

        gr.render_texture_tiled(&wall_texture,
            Vector2{ wt.position.x - wc.rx, wt.position.y - wc.ry }, 2.0f * wc.rx, 2.0f * wc.ry, 1.0f);
    }

    // Door texture reflects the win-gate state (open once enemies are cleared).
    bool cleared = enemy->count() == 0;
    for (Entity d : door->get_entities()) {
        auto &sprite = c.get_component<Component_Sprite>(d);
        sprite.texture = cleared ? &door_open_texture : &door_closed_texture;
    }

    // Rebuild the sorted sprite list (needed for the reset frame, where the
    // sub-step loop that normally calls update() has not run yet).
    sprite_render->update(0.0f);

    sprite_render->render(negative_z);
    sprite_render->render(positive_z);

    // Flush queued draw commands to the target surface (SDL3 software renderer)
    SDL_RenderPresent(gr.get_renderer());
}

void reset() {
    c.clear_entities();

    diff = get_difficulty(distribution_mode);

    // Determine background (theming)
    std::uniform_int_distribution<int> background_dist(0, background_textures.size() - 1);
    current_background_index = background_dist(rng);

    // Clear before next render to remove now-destroyed entities from previous episode
    sprite_render->clear_render();

    agent->reset(rng, diff);
    generate_level();

    step_count = 0;
}
