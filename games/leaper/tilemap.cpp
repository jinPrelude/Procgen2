#include "tilemap.h"

void System_Tilemap::init() {
    id_to_textures.resize(num_ids);

    id_to_textures[road].load("assets/misc_assets/roadTile6b.png");
    id_to_textures[water].load("assets/misc_assets/terrainTile6.png");
}

void System_Tilemap::set_area(int x, int y, int width, int height, Tile_ID id) {
    for (int dx = 0; dx < width; dx++)
        for (int dy = 0; dy < height; dy++)
            set(x + dx, y + dy, id);
}

void System_Tilemap::reset_grid(int world_dim) {
    map_width = world_dim;
    map_height = world_dim;

    tile_ids.resize(map_width * map_height);
    std::fill(tile_ids.begin(), tile_ids.end(), empty);
}

void System_Tilemap::render() {
    Rectangle camera_aabb{ (gr.camera_position.x - gr.camera_size.x * 0.5f / gr.camera_scale) * pixels_to_unit, (gr.camera_position.y - gr.camera_size.y * 0.5f / gr.camera_scale) * pixels_to_unit,
        gr.camera_size.x * pixels_to_unit / gr.camera_scale, gr.camera_size.y * pixels_to_unit / gr.camera_scale };

    int lower_x = std::floor(camera_aabb.x);
    int lower_y = std::floor(camera_aabb.y);
    int upper_x = std::ceil(camera_aabb.x + camera_aabb.width);
    int upper_y = std::ceil(camera_aabb.y + camera_aabb.height);

    // Tiles are stored y-down, so no flip here.
    for (int y = lower_y; y <= upper_y; y++)
        for (int x = lower_x; x <= upper_x; x++) {
            Tile_ID id = get(x, y);

            if (id == empty || id == out_of_bounds)
                continue;

            Asset_Texture* tex = &id_to_textures[id];

            gr.render_texture(tex, (Vector2){ x * unit_to_pixels, y * unit_to_pixels }, unit_to_pixels / tex->width);
        }
}
