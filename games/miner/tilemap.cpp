#include "tilemap.h"

#include <random>
#include <algorithm>

void System_Tilemap::init() {
    id_to_textures.resize(num_ids);

    id_to_textures[dirt].load("assets/misc_assets/dirt.png");
    id_to_textures[boulder].load("assets/misc_assets/elementStone007.png");
    id_to_textures[diamond].load("assets/misc_assets/gemBlue.png");
    id_to_textures[boulder_moving].load("assets/misc_assets/elementStone007.png");
    id_to_textures[diamond_moving].load("assets/misc_assets/gemBlue.png");
    id_to_textures[wall].load("assets/misc_assets/tile_bricksGrey.png");

    manager_texture.get("assets/misc_assets/window.png"); // exit sprite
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

static bool tm_is_free(System_Tilemap *tm, int x, int y, int acx, int acy) {
    return tm->get(x, y) == empty && !(acx == x && acy == y);
}

// Main map generation (Boulderdash-style; matches original miner game_reset).
// Everything works in stored-grid coords (x, y); gravity pulls toward -y
// (decreasing y), which is visual "down" given the map_height-1-y render flip.
void System_Tilemap::regenerate(std::mt19937 &rng, const Config &cfg) {
    int world_dim;

    if (cfg.mode == easy_mode)
        world_dim = 10;
    else if (cfg.mode == memory_mode)
        world_dim = 35;
    else // hard_mode
        world_dim = 20;

    if (cfg.mode == memory_mode) {
        visible_width = visible_height = 8;
        agent_centered = true;
    } else {
        visible_width = visible_height = world_dim;
        agent_centered = false;
    }

    map_width = world_dim;
    map_height = world_dim;

    int area = map_width * map_height;
    tile_ids.resize(area);

    const float diamond_pct = 12 / 400.0f;
    const float boulder_pct = 80 / 400.0f;
    int num_diamonds = (int)(diamond_pct * area);
    int num_boulders = (int)(boulder_pct * area);

    // simple_choose: distinct random cells (agent, then diamonds, then boulders)
    std::vector<int> cells(area);
    for (int i = 0; i < area; i++)
        cells[i] = i;
    std::shuffle(cells.begin(), cells.end(), rng);

    int agent_idx = cells[0];
    int ax = agent_idx % map_width;
    int ay = agent_idx / map_width;

    // Fill everything with dirt, then scatter diamonds and boulders
    std::fill(tile_ids.begin(), tile_ids.end(), dirt);

    for (int i = 0; i < num_diamonds; i++) {
        int cll = cells[1 + i];
        set(cll % map_width, cll / map_width, diamond);
    }
    for (int i = 0; i < num_boulders; i++) {
        int cll = cells[1 + num_diamonds + i];
        set(cll % map_width, cll / map_width, boulder);
    }

    // Dirt cells (captured before clearing the agent's neighborhood)
    std::vector<int> dirt_cells;
    for (int i = 0; i < area; i++)
        if (get(i % map_width, i / map_width) == dirt)
            dirt_cells.push_back(i);

    // Clear the agent's cell, and downgrade any boulders in its 3x3 to dirt so
    // it is not immediately trapped or crushed at spawn.
    set(ax, ay, empty);
    for (int i = -1; i <= 1; i++)
        for (int j = -1; j <= 1; j++)
            if (get(ax + i, ay + j) == boulder)
                set(ax + i, ay + j, dirt);

    // Exit goes on a dirt cell whose cell "above" (+y, anti-gravity) is solid
    // (dirt or the OOB wall), so nothing is resting directly on top of it.
    std::vector<int> exit_candidates;
    for (int cll : dirt_cells) {
        int cx = cll % map_width;
        int cy = cll / map_width;
        Tile_ID above = get(cx, cy + 1);
        if (above == dirt || above == wall)
            exit_candidates.push_back(cll);
    }

    int exit_cell;
    if (!exit_candidates.empty()) {
        std::uniform_int_distribution<int> d(0, (int)exit_candidates.size() - 1);
        exit_cell = exit_candidates[d(rng)];
    } else {
        exit_cell = dirt_cells.empty() ? agent_idx : dirt_cells[0]; // fallback
    }

    int ex = exit_cell % map_width;
    int ey = exit_cell / map_width;
    set(ex, ey, empty);

    // Spawn the exit (goal) entity, drawn behind the tiles
    Entity exit = c.create_entity();
    Vector2 exit_pos{ static_cast<float>(ex) + 0.5f, static_cast<float>(map_height - 1 - ey) + 0.5f };
    c.add_component(exit, Component_Transform{ .position = exit_pos });
    c.add_component(exit, Component_Sprite{ .position{ -0.5f, -0.5f }, .scale = 1.0f, .z = -1.0f, .texture = &manager_texture.get("assets/misc_assets/window.png") });
    c.add_component(exit, Component_Goal{});
    c.add_component(exit, Component_Collision{ .bounds{ -0.5f, -0.5f, 1.0f, 1.0f } });

    // Spawn the player (agent)
    Entity agent = c.create_entity();
    Vector2 agent_pos{ static_cast<float>(ax) + 0.5f, static_cast<float>(map_height - 1 - ay) + 0.5f };
    c.add_component(agent, Component_Transform{ .position = agent_pos });
    c.add_component(agent, Component_Collision{ .bounds{ -0.5f, -0.5f, 1.0f, 1.0f } });
    c.add_component(agent, Component_Agent{});

    diamonds_remaining = num_diamonds;
}

// Boulderdash falling/rolling sweep. Processes the grid bottom (y=0) to top so a
// vacated cell below is already handled, giving the one-cell-per-step fall.
int System_Tilemap::update_falling(int agent_cx, int agent_cy, bool &crushed) {
    crushed = false;

    for (int y = 0; y < map_height; y++) {
        for (int x = 0; x < map_width; x++) {
            Tile_ID o = get(x, y);

            if (!tile_is_round(o))
                continue;

            Tile_ID below = get(x, y - 1);
            bool agent_below = (agent_cx == x && agent_cy == y - 1);

            if (below == empty && !agent_below) {
                // Fall one cell (flag as moving)
                set(x, y, empty);
                set(x, y - 1, tile_to_moving(o));
            } else if (agent_below && tile_is_moving(o)) {
                // A moving object lands on the agent -> crushed
                crushed = true;
            } else if (tile_is_round(below) && x > 0 && tm_is_free(this, x - 1, y, agent_cx, agent_cy) && tm_is_free(this, x - 1, y - 1, agent_cx, agent_cy)) {
                // Roll left off a rounded object
                set(x, y, empty);
                set(x - 1, y, tile_to_stationary(o));
            } else if (tile_is_round(below) && x < map_width - 1 && tm_is_free(this, x + 1, y, agent_cx, agent_cy) && tm_is_free(this, x + 1, y - 1, agent_cx, agent_cy)) {
                // Roll right
                set(x, y, empty);
                set(x + 1, y, tile_to_stationary(o));
            } else {
                // Come to rest
                set(x, y, tile_to_stationary(o));
            }
        }
    }

    // Count remaining diamonds
    int dc = 0;
    for (int i = 0; i < map_width * map_height; i++)
        if (tile_is_diamond(tile_ids[i]))
            dc++;

    diamonds_remaining = dc;
    return dc;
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
