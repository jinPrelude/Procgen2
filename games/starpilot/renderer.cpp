#include "renderer.h"

#include "common_assets.h"

void Renderer::render_texture(Asset_Texture* texture, const Vector2 &position, float scale, float alpha, bool flip_horizontal, bool flip_vertical) {
    SDL_Renderer* renderer = get_renderer();

    SDL_FRect src_rect{ 0.0f, 0.0f, static_cast<float>(texture->width), static_cast<float>(texture->height) };

    SDL_FRect dst_rect{ (position.x - camera_position.x) * camera_scale + camera_size.x * 0.5f, (position.y - camera_position.y) * camera_scale + camera_size.y * 0.5f,
        texture->width * scale * camera_scale, texture->height * scale * camera_scale };

    // Culling
    if (dst_rect.x > camera_size.x || dst_rect.y >= camera_size.y || dst_rect.x + dst_rect.w < 0 || dst_rect.y + dst_rect.h < 0)
        return;

    // Shrink if needed to avoid overdraw on large textures
    if (dst_rect.x < 0.0f) {
        float ratio = -dst_rect.x / dst_rect.w; 

        src_rect.x += src_rect.w * ratio;
        src_rect.w -= src_rect.x;

        dst_rect.w += dst_rect.x;
        dst_rect.x = 0.0f; 
    }
        
    if (dst_rect.x + dst_rect.w > camera_size.x) {
        float ratio = (dst_rect.x + dst_rect.w - camera_size.x) / dst_rect.w; 
        
        src_rect.w = src_rect.w * (1.0f - ratio);

        dst_rect.w = camera_size.x - dst_rect.x;
    }
    
    if (dst_rect.y < 0.0f) {
        float ratio = -dst_rect.y / dst_rect.h; 

        src_rect.y += src_rect.h * ratio;
        src_rect.h -= src_rect.y;

        dst_rect.h += dst_rect.y;
        dst_rect.y = 0.0f; 
    }
        
    if (dst_rect.y + dst_rect.h > camera_size.y) {
        float ratio = (dst_rect.y + dst_rect.h - camera_size.y) / dst_rect.h; 
        
        src_rect.h = src_rect.h * (1.0f - ratio);

        dst_rect.h = camera_size.y - dst_rect.y;
    }

    SDL_Texture* current_texture = rendering_obs ? texture->obs_texture : texture->window_texture;

    if (alpha != 1.0f)
        SDL_SetTextureAlphaMod(current_texture, 255 * alpha);

    int padding = std::ceil(1.0f / (scale * camera_scale));

    SDL_Rect src_recti{ static_cast<int>(std::floor(src_rect.x)), static_cast<int>(std::floor(src_rect.y)), static_cast<int>(std::ceil(src_rect.w)) + padding, static_cast<int>(std::ceil(src_rect.h)) + padding };

    // Prevent flickering from integer src_rect values by compensating
    Vector2 offset{ src_rect.x - src_recti.x, src_rect.y - src_recti.y };
    Vector2 size_ratio{ src_recti.w / src_rect.w, src_recti.h / src_rect.h };

    dst_rect.w *= size_ratio.x;
    dst_rect.h *= size_ratio.y;
    dst_rect.x -= offset.x * (dst_rect.w / src_rect.w);
    dst_rect.y -= offset.y * (dst_rect.h / src_rect.h);

    if (flip_horizontal)
        // Flip src_rect
        src_recti.x = texture->width - src_recti.w - src_recti.x;

    src_rect = { static_cast<float>(src_recti.x), static_cast<float>(src_recti.y), static_cast<float>(src_recti.w), static_cast<float>(src_recti.h) };

    SDL_RenderTextureRotated(renderer, rendering_obs ? texture->obs_texture : texture->window_texture, &src_rect, &dst_rect, 0.0f, NULL, flip_horizontal ? SDL_FLIP_HORIZONTAL : (flip_vertical ? SDL_FLIP_VERTICAL : SDL_FLIP_NONE));

    if (alpha != 1.0f)
        SDL_SetTextureAlphaMod(current_texture, 255);
}

void Renderer::render_texture_rotated(Asset_Texture* texture, const Vector2 &position, float rotation, float scale, float alpha) {
    SDL_Renderer* renderer = get_renderer();

    SDL_FRect src_rect{ 0.0f, 0.0f, static_cast<float>(texture->width), static_cast<float>(texture->height) };

    SDL_FRect dst_rect{ (position.x - camera_position.x) * camera_scale + camera_size.x * 0.5f, (position.y - camera_position.y) * camera_scale + camera_size.y * 0.5f,
        texture->width * scale * camera_scale, texture->height * scale * camera_scale };

    SDL_Texture* current_texture = rendering_obs ? texture->obs_texture : texture->window_texture;

    if (alpha != 1.0f)
        SDL_SetTextureAlphaMod(current_texture, 255 * alpha);

    SDL_RenderTextureRotated(renderer, rendering_obs ? texture->obs_texture : texture->window_texture, NULL, &dst_rect, rotation * 180.0f / M_PI, NULL, SDL_FLIP_NONE);

    if (alpha != 1.0f)
        SDL_SetTextureAlphaMod(current_texture, 255);
}

void Renderer::render_texture_tiled(Asset_Texture* texture, const Vector2 &top_left, float width_units, float height_units, float tile_units, float alpha) {
    SDL_Renderer* renderer = get_renderer();
    SDL_Texture* current_texture = rendering_obs ? texture->obs_texture : texture->window_texture;

    int nx = std::max(1, (int)std::round(width_units / tile_units));
    int ny = std::max(1, (int)std::round(height_units / tile_units));

    float tw = width_units / nx;
    float th = height_units / ny;

    if (alpha != 1.0f)
        SDL_SetTextureAlphaMod(current_texture, (Uint8)(255 * alpha));

    for (int j = 0; j < ny; j++) {
        for (int i = 0; i < nx; i++) {
            float wx = top_left.x + i * tw;
            float wy = top_left.y + j * th;

            SDL_FRect dst{
                (wx * unit_to_pixels - camera_position.x) * camera_scale + camera_size.x * 0.5f,
                (wy * unit_to_pixels - camera_position.y) * camera_scale + camera_size.y * 0.5f,
                tw * unit_to_pixels * camera_scale,
                th * unit_to_pixels * camera_scale
            };

            // Cull tiles fully outside the camera
            if (dst.x > camera_size.x || dst.y > camera_size.y || dst.x + dst.w < 0.0f || dst.y + dst.h < 0.0f)
                continue;

            SDL_RenderTexture(renderer, current_texture, NULL, &dst);
        }
    }

    if (alpha != 1.0f)
        SDL_SetTextureAlphaMod(current_texture, 255);
}

void Renderer::render_fill_rect(const Vector2 &top_left, float width_units, float height_units, const Color &color) {
    SDL_Renderer* renderer = get_renderer();

    SDL_FRect dst{
        (top_left.x * unit_to_pixels - camera_position.x) * camera_scale + camera_size.x * 0.5f,
        (top_left.y * unit_to_pixels - camera_position.y) * camera_scale + camera_size.y * 0.5f,
        width_units * unit_to_pixels * camera_scale,
        height_units * unit_to_pixels * camera_scale
    };

    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(renderer, &dst);
    SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
}

Renderer::~Renderer() {
}

Renderer gr;
