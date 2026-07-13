#include "tilemap.h"

#include "maze_generator.h"
#include "common_systems.h"
#include <random>

void System_Tilemap::init() {
    id_to_textures.resize(num_ids);

    // Load tile textures
    id_to_textures[wall].load("assets/kenney/Ground/Dirt/dirtCenter.png");
    id_to_textures[door0].load("assets/misc_assets/lock_blue.png");
    id_to_textures[door1].load("assets/misc_assets/lock_green.png");
    id_to_textures[door2].load("assets/misc_assets/lock_red.png");

    // Pre-load entity sprites (keys, exit)
    manager_texture.get("assets/misc_assets/keyBlue.png");
    manager_texture.get("assets/misc_assets/keyGreen.png");
    manager_texture.get("assets/misc_assets/keyRed.png");
    manager_texture.get("assets/misc_assets/gemYellow.png");
}

// Tile manipulation
void System_Tilemap::set_area(int x, int y, int width, int height, Tile_ID id) {
    for (int dx = 0; dx < width; dx++)
        for (int dy = 0; dy < height; dy++)
            set(x + dx, y + dy, id);
}

void System_Tilemap::set_area_with_top(int x, int y, int width, int height, Tile_ID mid_id, Tile_ID top_id) {
    set_area(x, y, width, height - 1, mid_id);
    set_area(x, y + height - 1, width, 1, top_id);
}

// Spawn a colored key pickup entity at world position pos
static void spawn_key(Vector2 pos, int color) {
    static const char* key_tex[3] = {
        "assets/misc_assets/keyBlue.png",
        "assets/misc_assets/keyGreen.png",
        "assets/misc_assets/keyRed.png"
    };

    Entity key = c.create_entity();

    c.add_component(key, Component_Transform{ .position = pos });
    c.add_component(key, Component_Sprite{ .position{ -0.4f, -0.4f }, .scale = 0.8f, .z = 1.0f, .texture = &manager_texture.get(key_tex[color % 3]) });
    c.add_component(key, Component_Collision{ .bounds{ -0.5f, -0.5f, 1.0f, 1.0f } });
    c.add_component(key, Component_Key{ .color = color });
}

// Spawn the exit (goal) entity at world position pos
static void spawn_exit(Vector2 pos) {
    Entity exit = c.create_entity();

    c.add_component(exit, Component_Transform{ .position = pos });
    c.add_component(exit, Component_Sprite{ .position{ -0.45f, -0.5f }, .scale = 0.9f, .z = 1.0f, .texture = &manager_texture.get("assets/misc_assets/gemYellow.png") });
    c.add_component(exit, Component_Goal{});
    c.add_component(exit, Component_Collision{ .bounds{ -0.5f, -0.5f, 1.0f, 1.0f } });
}

// Main map generation
void System_Tilemap::regenerate(std::mt19937 &rng, const Config &cfg) {
    // World size and camera per distribution mode (matches original heist)
    int world_dim;

    if (cfg.mode == easy_mode)
        world_dim = 9;
    else if (cfg.mode == memory_mode)
        world_dim = 23;
    else // hard_mode
        world_dim = 13;

    if (cfg.mode == memory_mode) {
        visible_width = visible_height = 8;
        agent_centered = true;
    } else {
        visible_width = visible_height = world_dim;
        agent_centered = false;
    }

    map_width = world_dim;
    map_height = world_dim;

    tile_ids.resize(map_width * map_height);
    std::fill(tile_ids.begin(), tile_ids.end(), wall);

    // Difficulty -> maze size and key count
    const int min_maze_dim = 5;
    int max_diff = (world_dim - min_maze_dim) / 2;

    std::uniform_int_distribution<int> diff_dist(0, max_diff);
    int difficulty = diff_dist(rng);
    int maze_dim = difficulty * 2 + min_maze_dim;

    int num_keys;

    if (cfg.mode == memory_mode) {
        std::uniform_int_distribution<int> k(0, 3);
        num_keys = k(rng);
    } else {
        std::uniform_int_distribution<int> k(0, 1);
        num_keys = difficulty + k(rng);
    }

    if (num_keys > 3)
        num_keys = 3;

    // Randomly place the maze within the world
    std::uniform_int_distribution<int> off_dist(0, world_dim - maze_dim);
    int off_x = off_dist(rng);
    int off_y = off_dist(rng);

    // Generate the door maze
    Maze_Generator gen;
    int placed = gen.generate_maze_with_doors(maze_dim, num_keys, rng);

    int agent_x = off_x;
    int agent_y = off_y;

    for (int i = 0; i < maze_dim; i++) {
        for (int j = 0; j < maze_dim; j++) {
            int obj = gen.get(i + maze_offset, j + maze_offset);

            int x = off_x + i;
            int y = off_y + j;

            Tile_ID tile = empty;

            if (obj == WALL_CELL) {
                tile = wall;
            } else if (obj > DOOR_OBJ && obj <= DOOR_OBJ + 3) {
                tile = static_cast<Tile_ID>(door0 + (obj - (DOOR_OBJ + 1)));
            }

            set(x, y, tile);

            Vector2 wpos{ static_cast<float>(x) + 0.5f, static_cast<float>(map_height - 1 - y) + 0.5f };

            if (obj > KEY_OBJ && obj <= KEY_OBJ + 3) {
                spawn_key(wpos, obj - (KEY_OBJ + 1));
            } else if (obj == EXIT_OBJ) {
                spawn_exit(wpos);
            } else if (obj == AGENT_OBJ) {
                agent_x = x;
                agent_y = y;
            }
        }
    }

    // Spawn the player (agent)
    Vector2 agent_pos{ static_cast<float>(agent_x) + 0.5f, static_cast<float>(map_height - 1 - agent_y) + 0.5f };

    Entity agent = c.create_entity();

    c.add_component(agent, Component_Transform{ .position = agent_pos });
    c.add_component(agent, Component_Collision{ .bounds{ -0.5f, -0.5f, 1.0f, 1.0f } });
    c.add_component(agent, Component_Agent{});

    // Tell the agent system how many keys/doors exist this episode
    c.system_manager.get_system<System_Agent>()->set_num_keys(placed);
}

void System_Tilemap::render() {
    Rectangle camera_aabb{ (gr.camera_position.x - gr.camera_size.x * 0.5f / gr.camera_scale) * pixels_to_unit, (gr.camera_position.y - gr.camera_size.y * 0.5f / gr.camera_scale) * pixels_to_unit,
        gr.camera_size.x * pixels_to_unit / gr.camera_scale, gr.camera_size.y * pixels_to_unit / gr.camera_scale };

    int lower_x = std::floor(camera_aabb.x);
    int lower_y = std::floor(camera_aabb.y);
    int upper_x = std::ceil(camera_aabb.x + camera_aabb.width);
    int upper_y = std::ceil(camera_aabb.y + camera_aabb.height);

    for (int y = lower_y; y <= upper_y; y++)
        for (int x = lower_x; x <= upper_x; x++) {
            Tile_ID id = get(x, map_height - 1 - y);

            if (id == empty)
                continue;

            Asset_Texture* tex = &id_to_textures[id];

            gr.render_texture(tex, (Vector2){ x * unit_to_pixels, y * unit_to_pixels }, unit_to_pixels / tex->width);
        }
}

std::pair<Vector2, bool> System_Tilemap::get_collision(Rectangle rectangle, const std::function<Collision_Type(Tile_ID)> &collision_id_func, bool fallthrough, float step_y) {
    bool collided = false;

    int lower_x = std::floor(rectangle.x);
    int lower_y = std::floor(rectangle.y);
    int upper_x = std::ceil(rectangle.x + rectangle.width);
    int upper_y = std::ceil(rectangle.y + rectangle.height);

    Vector2 center{ rectangle.x + rectangle.width * 0.5f, rectangle.y + rectangle.height * 0.5f };

    Rectangle tile;
    tile.width = 1.0f;
    tile.height = 1.0f;
    
    for (int y = lower_y; y <= upper_y; y++)
        for (int x = lower_x; x <= upper_x; x++) {
            Tile_ID id = get(x, map_height - 1 - y);

            Collision_Type type = collision_id_func(id);

            if (type != none) {
                tile.x = x;
                tile.y = y;

                Rectangle collision = get_collision_overlap(rectangle, tile);

                if (collision.width != 0.0f || collision.height != 0.0f) {
                    Vector2 collision_center{ collision.x + collision.width * 0.5f, collision.y + collision.height * 0.5f };

                    if (collision.width > collision.height) {
                        rectangle.y = (collision_center.y > center.y ? tile.y - rectangle.height : tile.y + tile.height);
                        collided = true;
                    }
                }
            }
        }

    for (int y = lower_y; y <= upper_y; y++)
        for (int x = lower_x; x <= upper_x; x++) {
            Tile_ID id = get(x, map_height - 1 - y);

            Collision_Type type = collision_id_func(id);

            if (type != none) {
                tile.x = x;
                tile.y = y;

                Rectangle collision = get_collision_overlap(rectangle, tile);

                if (collision.width != 0.0f || collision.height != 0.0f) {
                    Vector2 collision_center{ collision.x + collision.width * 0.5f, collision.y + collision.height * 0.5f };

                    if (collision.width <= collision.height) {
                        rectangle.x = (collision_center.x > center.x ? tile.x - rectangle.width : tile.x + tile.width);
                        collided = true;
                    }
                }
            }
        }

    return std::make_pair(Vector2{ rectangle.x, rectangle.y }, collided);
}
