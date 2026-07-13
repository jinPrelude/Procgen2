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

// Sprite rendering system (from the bossfight/bigfish template). render() now
// also applies each sprite's tint alpha, so fading FX (dust puffs) work without
// a bespoke render path.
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
    memory_mode,
    extreme_mode
};

// All per-mode tunables, resolved once at reset from the distribution mode.
// Values are ported verbatim from the original dodgeball game_reset().
struct Difficulty {
    int world_dim = 20;
    int view_units = 20; // World units framed by the 64px observation (original "visibility")
    int num_iterations = 4;
    float thickness = 0.45f;
    float enemy_r = 0.75f;
    float ball_r = 0.375f;
    float ball_vscale = 0.375f;
    float maxspeed = 0.5f;
    float agent_r = 0.75f;
    float exit_r = 0.75f;
    int max_extra_enemies = 3;
    bool center_agent = false;
};

Difficulty get_difficulty(Distribution_Mode mode);

// -------------------- Static collectors --------------------
//
// Signature-only systems: they exist purely so other systems can query the set
// of walls / the door for collision resolution.

class System_Wall : public System {
public:
    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

class System_Door : public System {
public:
    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

// Forward declarations for cross-system references
class System_Enemy;
class System_Dust;

// -------------------- Balls (projectiles) --------------------
//
// The pooled-projectile core of the shooter cluster, implemented as ECS
// entities. Player balls kill enemies; enemy balls kill the agent (checked by
// System_Agent). Both integrate ballistically, count down a step-unit expire
// timer, cull at the arena border, and are erased on a wall hit.
class System_Ball : public System {
public:
    void init();

    // Spawn a projectile at pos travelling in unit-direction dir.
    void spawn(const Vector2 &pos, const Vector2 &dir, float r, float vscale, bool from_player);

    // Per sub-step: integrate, expire, cull off-arena, and resolve collisions
    // (player ball vs enemy -> damage/kill/reward/dust; any ball vs wall ->
    // erase). Returns the reward earned from kills this sub-step.
    float update(float dt, const std::shared_ptr<System_Enemy> &enemy,
                 const std::shared_ptr<System_Wall> &wall,
                 const std::shared_ptr<System_Dust> &dust,
                 float half_x, float half_y, std::mt19937 &rng);

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }

private:
    Asset_Texture player_ball_texture;
    Asset_Texture enemy_ball_texture;
};

// -------------------- Dust / explosion FX --------------------

class System_Dust : public System {
public:
    void init();

    // Spawn a dust puff of radius r at pos (random sprite theme).
    void spawn(const Vector2 &pos, float r, std::mt19937 &rng);

    // Per sub-step: spin/grow/fade and cull expired puffs.
    void update(float dt);

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }

private:
    std::vector<Asset_Texture> dust_textures;
};

// -------------------- Enemies --------------------

class System_Enemy : public System {
public:
    void init();

    // Create one enemy of radius r at pos, using the given shared sprite theme.
    void spawn(const Vector2 &pos, float r, int theme, std::mt19937 &rng);

    // Per cenv_step (once): tick the random-walk timer + fire aimed balls at the
    // agent when axis-aligned. cur_time is the step counter.
    void step_logic(const Vector2 &agent_pos, int cur_time, float ball_r,
                    float ball_vscale, const std::shared_ptr<System_Ball> &ball,
                    std::mt19937 &rng);

    // Per sub-step: destroy killed enemies, then integrate + reflect off walls
    // and the arena border.
    void update(float dt, const std::shared_ptr<System_Wall> &wall,
                float half_x, float half_y);

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }

    int count() const {
        return (int)entities.size();
    }

private:
    std::vector<Asset_Texture> enemy_textures;

    void choose_vel(Entity e, std::mt19937 &rng);
};

// -------------------- Player --------------------

class System_Agent : public System {
public:
    void init();

    void reset(std::mt19937 &rng, const Difficulty &diff);

    // Create the agent entity at a wall-free position chosen by the generator.
    void spawn(const Vector2 &pos, const Difficulty &diff);

    // Per cenv_step (once): update the remembered facing direction from the
    // action and, on a special (fire) action past cooldown, spawn a player ball.
    void step_logic(int action, int cur_time, const Difficulty &diff,
                    const std::shared_ptr<System_Ball> &ball);

    struct Step {
        float reward = 0.0f;  // Win bonus (kills are credited by System_Ball)
        bool terminated = false;
        bool win = false;
    };

    // Per sub-step: move + clamp to arena, then check every death source
    // (enemy / enemy ball / wall) and the win-gate door (open iff num_enemies
    // == 0). Movement speed comes from the Difficulty.
    Step update(float dt, int num_enemies, const Difficulty &diff,
                const std::shared_ptr<System_Enemy> &enemy,
                const std::shared_ptr<System_Ball> &ball,
                const std::shared_ptr<System_Wall> &wall,
                const std::shared_ptr<System_Door> &door,
                float half_x, float half_y);

    Vector2 agent_position(); // Center of the agent (for camera + enemy aim)

private:
    Asset_Texture player_texture;

    int last_move_action = 7; // Remembered facing (7 = right), original default
    int last_fire_time = -100;
};
