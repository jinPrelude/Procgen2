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
    memory_mode,
    extreme_mode
};

// Lane bands overlaid on a grassy top-down background. Road/water are purely
// visual + a "did the frog land in water?" query; nothing here is solid.
enum Tile_ID {
    out_of_bounds = -1,
    empty = 0,
    road,
    water,
    num_ids
};

// Tile map system. Tiles are stored y-down (row 0 = top of the screen, where the
// goal is; the frog starts at the bottom row).
class System_Tilemap : public System {
public:
    struct Config {
        Distribution_Mode mode = easy_mode;
    };

private:
    int map_width, map_height;

    std::vector<Asset_Texture> id_to_textures;

    std::vector<Tile_ID> tile_ids;

public:
    void init();

    // Resize + clear to a world_dim x world_dim grass field.
    void reset_grid(int world_dim);

    void set(int x, int y, Tile_ID id) {
        if (x < 0 || y < 0 || x >= map_width || y >= map_height)
            return;

        tile_ids[y + x * map_height] = id;
    }

    // Top-left corner x y (y-down), size, id to fill.
    void set_area(int x, int y, int width, int height, Tile_ID id);

    Tile_ID get(int x, int y) {
        if (x < 0 || y < 0 || x >= map_width || y >= map_height)
            return out_of_bounds;

        return tile_ids[y + x * map_height];
    }

    void render();

    int get_width() const {
        return map_width;
    }

    int get_height() const {
        return map_height;
    }
};
