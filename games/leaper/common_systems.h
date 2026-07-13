#pragma once

#include "common_components.h"
#include "common_assets.h"
#include "ecs.h"

#include <cmath>
#include <algorithm>
#include <memory>
#include <random>

class System_Tilemap;

// -------------------- Sprites ---------------------

enum Sprite_Render_Mode {
    all,
    positive_z,
    negative_z
};

class System_Sprite_Render : public System {
private:
    std::vector<std::pair<float, Entity>> render_entities;

public:
    void update(float dt);
    void render(Sprite_Render_Mode mode);

    void reset() {
        render_entities.clear();
    }
};

// A traffic/water lane: screen-space center y and a signed horizontal speed.
struct Lane {
    float y = 0.0f;
    float speed = 0.0f;
};

// -------------------- Cars --------------------

class System_Car : public System {
private:
    std::vector<Asset_Texture> car_textures; // 5 colours

public:
    void init();

    // Probabilistically spawn one car per road lane at the inflow edge. Skips a
    // spawn that would overlap an existing car or the frog (original
    // has_any_collision includes the agent).
    void spawn(std::mt19937 &rng, const std::vector<Lane> &lanes, int world_dim,
               const Vector2 &agent_pos, float agent_rx, float agent_ry);

    // Move cars; erase those fully out of bounds.
    void update(float dt, int world_dim);

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

// -------------------- Logs --------------------

class System_Log : public System {
private:
    Asset_Texture log_texture;

public:
    void init();

    void spawn(std::mt19937 &rng, const std::vector<Lane> &lanes, int world_dim,
               const Vector2 &agent_pos, float agent_rx, float agent_ry);
    void update(float dt, int world_dim);

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

// -------------------- Finish line --------------------

class System_Finish : public System {
private:
    Asset_Texture finish_texture;

public:
    void init();

    void spawn(const Vector2 &pos, float half_width);

    // Draw the finish band tiled across the full width of the top row.
    void render();

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

// --------------------- Player (frog) --------------------

class System_Agent : public System {
private:
    std::vector<Asset_Texture> frog_textures; // 5 animation frames

public:
    void init();

    void spawn(const Vector2 &pos);

    Vector2 agent_position();

    struct Result {
        bool alive = true;
        bool won = false;
    };

    // Advance the hop animation, apply the leap velocity model (a new hop only
    // starts when stationary), integrate the agent position, and keep the frog
    // walled inside the board (original blocks self-driven hops at the edges).
    void step_movement(int action, float dt, float maxspeed, float vel_decay, int world_dim);

    // Car collision (death) + finish-line contact while stationary (win).
    // Evaluated after everything has moved, before new traffic spawns.
    Result check_lethal(const std::shared_ptr<System_Car> &car,
                        const std::shared_ptr<System_Finish> &finish);

    // Log riding (carry) + drowning (stationary in water without a log) + falling
    // off the board (out of bounds). Evaluated after new traffic spawns.
    Result post_step(const std::shared_ptr<System_Log> &log,
                     const std::shared_ptr<System_Tilemap> &tilemap, int world_dim);

    void render();
};
