#pragma once

#include "common_components.h"
#include "common_assets.h"
#include "helpers.h"
#include "ecs.h"

#include <cmath>
#include <algorithm>
#include <random>
#include <functional>

enum Distribution_Mode {
    easy_mode,
    hard_mode,
    memory_mode
};

enum Tile_ID {
    out_of_bounds = -1,
    empty = 0,
    dirt,
    boulder,
    diamond,
    boulder_moving,
    diamond_moving,
    wall,           // out-of-bounds border (tile_bricksGrey)
    num_ids
};

// Boulderdash object helpers
inline bool tile_is_round(Tile_ID t) {
    return t == boulder || t == boulder_moving || t == diamond || t == diamond_moving;
}
inline bool tile_is_moving(Tile_ID t) {
    return t == boulder_moving || t == diamond_moving;
}
inline Tile_ID tile_to_moving(Tile_ID t) {
    if (t == boulder) return boulder_moving;
    if (t == diamond) return diamond_moving;
    return t;
}
inline Tile_ID tile_to_stationary(Tile_ID t) {
    if (t == boulder_moving) return boulder;
    if (t == diamond_moving) return diamond;
    return t;
}
inline bool tile_is_diamond(Tile_ID t) {
    return t == diamond || t == diamond_moving;
}

enum Collision_Type {
    none = 0,
    full,
    down_only
};

// Tile map system
class System_Tilemap : public System {
public:
    struct Tile {
        std::vector<Asset_Texture> textures;
    };

    struct Config {
        Distribution_Mode mode = hard_mode;
    };


private:
    int map_width, map_height;
    int visible_width, visible_height;
    bool agent_centered = false;

    std::vector<Asset_Texture> id_to_textures;

    std::vector<Tile_ID> tile_ids;
    // std::vector<int> crate_type_indices;

    void spawn_spike(int x, int y);

    bool is_space_on_ground(int x, int y);
    bool is_top_wall(int x, int y);
    bool is_left_wall(int x, int y);
    bool is_right_wall(int x, int y);

public:
    int diamonds_remaining = 0;

    // Initialize the tilemap
    void init();

    // Generate a new random map
    void regenerate(std::mt19937 &rng, const Config &cfg);

    // Boulderdash falling/rolling sweep (once per step). agent_cx/agent_cy are
    // the agent's cell in stored-grid coords. Sets crushed=true if a moving
    // object lands on the agent. Returns the number of diamonds still on the map.
    int update_falling(int agent_cx, int agent_cy, bool &crushed);

    // Set a tile
    void set(int x, int y, Tile_ID id) {
        if (x < 0 || y < 0 || x >= map_width || y >= map_height)
            return;

        tile_ids[y + x * map_height] = id;
    }

    // Top left corner x y, size, id to fill
    void set_area(int x, int y, int width, int height, Tile_ID id);
    void set_area_with_top(int x, int y, int width, int height, Tile_ID mid_id, Tile_ID top_id);

    // Get a tile
    Tile_ID get(int x, int y) {
        if (x < 0 || y < 0 || x >= map_width || y >= map_height)
            return wall; // Out of bounds is a wall

        return tile_ids[y + x * map_height];
    }

    void render();

    // General collision detection, returns new rectangle position and a collision flag
    std::pair<Vector2, bool> get_collision(Rectangle rectangle, const std::function<Collision_Type(Tile_ID)> &collision_id_func, bool fallthrough = false, float step_y = 0.0f);

    int get_width() const {
        return map_width;
    }

    int get_height() const {
        return map_height;
    }

    int get_visible_width() const {
        return visible_width;
    }

    int get_visible_height() const {
        return visible_height;
    }

    bool center_agent() const {
        return agent_centered;
    }
};
