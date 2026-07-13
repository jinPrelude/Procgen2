#pragma once

#include "common_components.h"
#include "common_assets.h"
#include "ecs.h"

#include <cmath>
#include <algorithm>
#include <random>
#include <vector>

// -------------------- Sprites ---------------------

enum Sprite_Render_Mode {
    all,
    positive_z,
    negative_z
};

// Sprite rendering system: applies tint alpha, and uses the rotated draw path
// for any sprite with a non-zero rotation (the robot points up).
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
    hard_mode
};

// -------------------- Static collectors --------------------
//
// Signature-only systems queried by the agent / bullet for collision handling.

class System_Object : public System { // fruit + junk
public:
    std::unordered_set<Entity> &get_entities() { return entities; }
};

class System_Barrier : public System { // walls + doors
public:
    std::unordered_set<Entity> &get_entities() { return entities; }
};

class System_Lock : public System {
public:
    std::unordered_set<Entity> &get_entities() { return entities; }
};

class System_Present : public System {
public:
    std::unordered_set<Entity> &get_entities() { return entities; }
};

// -------------------- Bullets (keys) --------------------

class System_Bullet : public System {
public:
    void init(Asset_Texture* texture);

    void spawn(const Vector2 &pos, float vscale, float expire);

    // Per step: integrate up, expire, cull, and resolve collisions (barrier ->
    // absorbed; lock -> erase lock + open the door on the same wall row).
    void update(float dt, const std::shared_ptr<System_Barrier> &barrier,
                const std::shared_ptr<System_Lock> &lock, float top_y);

    std::unordered_set<Entity> &get_entities() { return entities; }

private:
    Asset_Texture* bullet_texture = nullptr;
};

// -------------------- Player --------------------

class System_Agent : public System {
public:
    void init(Asset_Texture* texture);

    void spawn(const Vector2 &pos, float rx, float ry);

    struct Step {
        float reward = 0.0f;
        bool terminated = false;
        bool win = false;
    };

    // Per step: constant upward auto-scroll + horizontal steering, clamp to the
    // world width, then dispatch collisions (fruit +1 / junk -4 / barrier|door
    // death / present +10 win).
    Step update(float dt, int action, float maxspeed, float scroll_vy, float world_w,
                const std::shared_ptr<System_Object> &object,
                const std::shared_ptr<System_Barrier> &barrier,
                const std::shared_ptr<System_Present> &present);

    Vector2 agent_position();

    std::unordered_set<Entity> &get_entities() { return entities; }

private:
    Asset_Texture* robot_texture = nullptr;
};
