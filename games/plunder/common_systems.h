#pragma once

#include "common_components.h"
#include "common_assets.h"
#include "ecs.h"

#include <cmath>
#include <algorithm>
#include <random>
#include <vector>

// -------------------- Sprites ---------------------
//
// Selector for sprites to render
enum Sprite_Render_Mode {
    all,
    positive_z,
    negative_z
};

// Sprite rendering system. render() applies tint alpha, and uses the rotated
// draw path for any sprite with a non-zero rotation (the player ship points up
// and the legend ship is turned on its side).
class System_Sprite_Render : public System {
private:
    std::vector<std::pair<float, Entity>> render_entities;

public:
    void update(float dt);
    void render(Sprite_Render_Mode mode);

    void clear_render() {
        render_entities.clear();
    }
};

// -------------------- Difficulty --------------------
//
// Plunder only distinguishes easy from the rest (bigger ships / no panels);
// hard covers hard/extreme/memory, which share parameters.
enum Distribution_Mode {
    easy_mode,
    hard_mode
};

// -------------------- Panels (static blockers) --------------------

class System_Panel : public System {
public:
    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

// Forward declarations for cross-system references
class System_Ship;
class System_Explosion;

// -------------------- Explosions (FX) --------------------

class System_Explosion : public System {
public:
    void init(std::vector<Asset_Texture>* textures);

    void spawn(const Vector2 &pos, float r, const Vector2 &vel);

    // Per step: drift, grow, advance animation frame, cull expired.
    void update(float dt);

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }

private:
    std::vector<Asset_Texture>* explosion_textures = nullptr;
};

// -------------------- Ships --------------------

class System_Ship : public System {
public:
    void init(std::vector<Asset_Texture>* textures);

    // Create one ship of the given theme at pos, moving horizontally at vx.
    void spawn(const Vector2 &pos, float rx, float ry, int theme, float vx, bool flip);

    // Per step: integrate horizontally and cull ships fully off the arena.
    void update(float dt, float half_x);

    // True if a candidate (rx, ry) box at pos would overlap an existing ship
    // (used to avoid spawning ships on top of each other).
    bool overlaps_any(const Vector2 &pos, float rx, float ry);

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }

    // Texture aspect (height/width) for a theme, for match_aspect_ratio.
    float aspect(int theme) const;

private:
    std::vector<Asset_Texture>* ship_textures = nullptr;
};

// -------------------- Bullets (cannonballs) --------------------

class System_Bullet : public System {
public:
    // Result of one update: reward + juice change + target-count change.
    struct Hit {
        float reward = 0.0f;
        float juice_delta = 0.0f;
        int targets_hit_delta = 0;
    };

    void init(Asset_Texture* texture);

    void spawn(const Vector2 &pos);

    // Per step: integrate upward, expire, cull off-top, and resolve collisions
    // (vs ship -> target/decoy scoring + explosion; vs panel -> absorbed).
    Hit update(float dt, const std::shared_ptr<System_Ship> &ship,
               const std::shared_ptr<System_Panel> &panel,
               const std::shared_ptr<System_Explosion> &explosion,
               const std::vector<bool> &target_bools, float half_y);

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }

private:
    Asset_Texture* bullet_texture = nullptr;
};

// -------------------- Player --------------------

class System_Agent : public System {
public:
    void init(std::vector<Asset_Texture>* textures);

    // Create the player ship (theme, half-width rx) near the bottom at start_x.
    void spawn(int theme, float rx, float half_y, float start_x);

    // Per step: horizontal move (maxspeed) + clamp to [min_x, half_x - rx].
    void update(float dt, int action, float maxspeed, float half_x, float min_x);

    Vector2 agent_position();

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }

private:
    std::vector<Asset_Texture>* ship_textures = nullptr;
};
