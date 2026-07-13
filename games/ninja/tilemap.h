#pragma once

#include "common_components.h"
#include "common_assets.h"
#include "helpers.h"
#include "ecs.h"

#include <cmath>
#include <algorithm>
#include <random>
#include <functional>

// Ninja has a single solid wall type (themed brick), plus two lethal tiles:
// a stationary FIRE floor and destructible BOMB cells. GOAL is an entity.
enum Tile_ID {
    empty = 0,
    wall,
    fire,
    bomb,
    num_ids
};

enum Collision_Type {
    none = 0,
    full
};

// Three brick themes, chosen per episode (matches original wall_theme 0..2).
static const std::vector<std::string> wall_themes = {
    "assets/misc_assets/tile_bricksGrey.png",
    "assets/misc_assets/tile_bricksGrown.png",
    "assets/misc_assets/tile_bricksRed.png"
};

// Tile map system
class System_Tilemap : public System {
public:
    struct Config {
        bool easy_mode = false;

        // Physics params needed by the generator (max reachable dy depends on
        // the jump height, which differs between easy and hard).
        float max_jump = 1.5f;
        float gravity = 0.2f;
    };

    // Where the generator wants the agent to start (world y-down coords) and
    // the goal it spawned, so the game layer can follow the camera etc.
    Vector2 agent_start{ 1.5f, 31.5f };

private:
    int map_width, map_height;

    // wall (themed) + fire + bomb textures; goal shroom variants.
    std::vector<std::vector<Asset_Texture>> id_to_textures;
    std::vector<Asset_Texture> goal_textures;

    std::vector<Tile_ID> tile_ids;

    std::mt19937* rng_ptr = nullptr;

    // Convenience: uniform int in [0, n) and uniform float in [0, 1).
    int randn(int n);
    float rand01();

    // Direct ports of the original fill helpers (y-up storage).
    void fill_ground_block(int x, int y, int dx, int dy);
    void init_floor_and_walls();
    void generate_coin_to_the_right(int difficulty, const Config &cfg);

public:
    void init();

    void regenerate(std::mt19937 &rng, const Config &cfg);

    void set(int x, int y, Tile_ID id) {
        if (x < 0 || y < 0 || x >= map_width || y >= map_height)
            return;

        tile_ids[y + x * map_height] = id;
    }

    // Top left corner x y (y-up), size, id to fill.
    void set_area(int x, int y, int width, int height, Tile_ID id);

    Tile_ID get(int x, int y) {
        if (x < 0 || y < 0 || x >= map_width || y >= map_height)
            return wall; // Out of bounds is a wall (original out_of_bounds_object)

        return tile_ids[y + x * map_height];
    }

    void render(int theme);

    // General collision detection, returns new rectangle position and a
    // collision flag. Ninja walls are all fully solid (no one-way platforms).
    std::pair<Vector2, bool> get_collision(Rectangle rectangle, const std::function<Collision_Type(Tile_ID)> &collision_id_func);

    int get_width() const {
        return map_width;
    }

    int get_height() const {
        return map_height;
    }
};
