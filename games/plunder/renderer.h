#pragma once

#include <SDL3/SDL.h>
#include <SDL3/SDL_image.h>

#include "helpers.h"

class Asset_Texture;

class Renderer {
public:
    bool rendering_obs = false;

    SDL_Renderer* window_renderer = nullptr;
    SDL_Renderer* obs_renderer = nullptr;

    // Camera
    Vector2 camera_position{ 0 };
    Vector2 camera_size{ 64, 64 };
    float camera_scale = 1.0f;

    void render_texture(Asset_Texture* texture, const Vector2 &position, float scale = 1.0f, float alpha = 1.0f, bool flip_horizontal = false, bool flip_vertical = false);
    void render_texture_rotated(Asset_Texture* texture, const Vector2 &position, float rotation, float scale = 1.0f, float alpha = 1.0f);

    // Repeat a texture across a world-space rectangle whose top-left corner is
    // at `top_left` (world units) and which spans width_units x height_units.
    // Each tile is roughly tile_units square; the count is rounded so tiles fill
    // the rectangle exactly (no overflow past the edges). Used for lava walls.
    void render_texture_tiled(Asset_Texture* texture, const Vector2 &top_left, float width_units, float height_units, float tile_units, float alpha = 1.0f);

    // Fill a solid-color world-space rectangle whose top-left corner is at
    // `top_left` (world units) and which spans width_units x height_units. Used
    // for the juice / progress HUD bars.
    void render_fill_rect(const Vector2 &top_left, float width_units, float height_units, const Color &color);

    SDL_Renderer* get_renderer() const {
        return rendering_obs ? obs_renderer : window_renderer;
    }

    ~Renderer();
};

extern Renderer gr; // Global renderer

