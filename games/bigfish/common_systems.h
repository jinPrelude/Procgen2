#pragma once

#include "common_components.h"
#include "common_assets.h"
#include "ecs.h"

#include <cmath>
#include <algorithm>
#include <random>

// -------------------- Sprites ---------------------
//
// Selector for sprites to render
enum Sprite_Render_Mode {
    all,
    positive_z,
    negative_z
};

// Sprite rendering system (verbatim from the bossfight template)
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

enum Distribution_Mode {
    easy_mode,
    hard_mode,
    memory_mode
};

// -------------------- Fish (prey/predators) --------------------
//
// Continuously spawns fish from the left/right edges, integrates them
// ballistically, and culls them once they leave the arena. Prey fish are
// the game's only interactive objects; the agent queries this system's
// entity set directly for eat/die resolution.
class System_Fish : public System {
public:
    struct Config {
        Distribution_Mode mode = hard_mode;
    };

    Config config;

    void init(); // Load fish textures

    // Spawn is intentionally separated from movement so it can be called
    // ONCE per cenv_step (not once per physics sub-step) to match the
    // original 1/10-per-step spawn rate.
    void spawn(std::mt19937 &rng);

    // Integrate all fish, mark off-screen fish for erase, then destroy every
    // fish flagged for erase (off-screen OR eaten by the agent this sub-step).
    void move_and_cull(float dt);

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }

private:
    std::vector<Asset_Texture> fish_textures;
};

// --------------------- Player --------------------

class System_Agent : public System {
public:
    bool alive = true;
    int fish_eaten = 0;
    float last_reward = 0.0f; // Reward gained during the most recent update() call

    void init(); // Load player texture

    // Move + clamp to arena, then resolve collisions against every fish:
    // bigger fish -> death; smaller fish -> eat (reward, grow, erase).
    // Returns alive status.
    bool update(float dt, const std::shared_ptr<System_Fish> &fish, int action, std::mt19937 &rng);

    void reset(std::mt19937 &rng, Distribution_Mode mode);

private:
    Asset_Texture player_texture;
    float r_inc = 0.0f; // Radius gained per fish eaten

    void apply_radius(Entity e, float r); // Update collision bounds + sprite for a new radius
};
