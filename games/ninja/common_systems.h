#pragma once

#include "common_components.h"
#include "common_assets.h"
#include "ecs.h"

#include <cmath>
#include <algorithm>
#include <memory>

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

    void clear_render() {
        render_entities.clear();
    }
};

// -------------------- Collectors --------------------

// Empty systems that just gather entities for the agent to test against.
class System_Hazard : public System {
public:
    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

class System_Goal : public System {
public:
    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

// -------------------- Physics parameters --------------------

// Resolved once per episode from the distribution mode.
struct Ninja_Params {
    float gravity = 0.2f;
    float max_jump = 1.5f;
    float air_control = 0.15f;
    float maxspeed = 0.5f;
    float mixrate = 0.5f;
    float jump_charge_inc = 0.25f;
};

// -------------------- Explosions (bomb blasts) --------------------

class System_Explosion : public System {
private:
    Asset_Texture explosion_texture;

public:
    void init();

    // Spawn a lethal blast (hazard) at a world position.
    void spawn(const Vector2 &pos);

    // Once per cenv_step: grow survivors and destroy expired blasts.
    void update();

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

// -------------------- Throwing stars --------------------

class System_Star : public System {
private:
    Asset_Texture star_texture;

public:
    void init();

    // Spawn a star at pos travelling with the given velocity.
    void spawn(const Vector2 &pos, const Vector2 &velocity);

    // Move stars (sub-step), stick/erase on walls, blow up bombs.
    void update(float dt, const std::shared_ptr<System_Tilemap> &tilemap, const std::shared_ptr<System_Explosion> &explosion);

    Asset_Texture* get_texture() {
        return &star_texture;
    }
};

// --------------------- Player (ninja) --------------------

class System_Agent : public System {
private:
    Asset_Texture idle_texture;
    Asset_Texture walk1_texture;
    Asset_Texture walk2_texture;
    Asset_Texture jump_texture;

public:
    void init();

    // Once per cenv_step (before the sub-step loop): decode the action, compute
    // ground support, and update the velocity (charge jump + gravity).
    void pre_step(int action, const Ninja_Params &params,
                  const std::shared_ptr<System_Tilemap> &tilemap);

    // Per sub-step: integrate position and resolve wall collisions only (fast
    // movers must not tunnel through walls). No lethal/goal detection here.
    void move(float dt, const std::shared_ptr<System_Tilemap> &tilemap);

    // Once per cenv_step (after the sub-step loop, at the final resolved
    // position): test lethal tiles / hazards / goal, matching the original which
    // evaluates these exactly once per step. Returns {alive, achieved_goal}.
    struct Move_Result {
        bool alive = true;
        bool achieved_goal = false;
    };

    Move_Result check_collisions(const std::shared_ptr<System_Tilemap> &tilemap,
                                 const std::shared_ptr<System_Hazard> &hazard,
                                 const std::shared_ptr<System_Goal> &goal);

    // Once per cenv_step (after the sub-step loop): spawn a star at the agent's
    // final position if a fire action was issued (matches original add_entity
    // after step_entities, so the star does not move on its throw frame).
    void fire_star(int cur_time, const std::shared_ptr<System_Star> &star);

    void render();

    Vector2 agent_position();
    float get_jump_charge();
};
