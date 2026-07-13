#pragma once

#include "common_components.h"
#include "common_assets.h"
#include "ecs.h"

#include <cmath>
#include <algorithm>
#include <memory>
#include <random>
#include <vector>

enum Distribution_Mode {
    easy_mode,
    hard_mode,
    extreme_mode
};

// Global velocity scale (original V_SCALE = 2/5).
extern const float V_SCALE;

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

// A pre-generated enemy spawn event (produced at reset, released at spawn_time).
struct Enemy_Spawn {
    int type = OBJ_FLYER;
    float x = 0.0f, y = 0.0f, vx = 0.0f, vy = 0.0f, r = 0.5f;
    int fire_time = 0;
    int spawn_time = 0;
    float health = 0.0f;
    int theme = 0;
    float rotation = 0.0f;
    int render_z = 0;
};

// -------------------- Explosions --------------------

class System_Explosion : public System {
private:
    Asset_Texture explosion_texture;

public:
    void init();
    void spawn(const Vector2 &pos, float r);
    void update(float dt);
};

// -------------------- Bullets --------------------

class System_Bullet : public System {
private:
    std::vector<Asset_Texture> bullet_textures; // indexed by object type (1..3)

public:
    void init();

    void spawn(const Vector2 &pos, const Vector2 &vel, float r, int type, bool from_player);

    void update(float dt, int world_dim);

    // Player bullets vs destructible enemies: erase bullet, damage enemy, blast.
    void hit_enemies(const std::shared_ptr<class System_Enemy> &enemy,
                     const std::shared_ptr<System_Explosion> &explosion);

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

// -------------------- Enemies (flyers / meteors / clouds / turrets) --------------------

class System_Enemy : public System {
private:
    // textures[type] -> theme variants
    std::vector<std::vector<Asset_Texture>> textures;

public:
    void init();

    void spawn(const Enemy_Spawn &s);

    void update(float dt, int world_dim);

    // Fire aimed bullets at the player where the per-type schedule says so.
    void fire(int cur_time, const Vector2 &agent_pos,
              const std::shared_ptr<System_Bullet> &bullet,
              float bullet_r2, float bullet_r3, float vs_bullet2, float vs_bullet3, float v_scale);

    // Destroy enemies whose health has dropped to 0; returns the reward earned.
    float resolve_deaths(const std::shared_ptr<System_Explosion> &explosion);

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

// -------------------- Finish line --------------------

class System_Finish : public System {
private:
    std::vector<Asset_Texture> finish_textures;

public:
    void init();
    void spawn(const Vector2 &pos, float ry, float vx, int theme);
    void update(float dt);

    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

// --------------------- Player --------------------

class System_Agent : public System {
private:
    Asset_Texture ship_texture;

public:
    void init();

    void spawn(const Vector2 &pos, float r);

    Vector2 agent_position();

    // Mixrate movement + clamp inside the arena.
    void move(float dt, int action, float maxspeed, int world_dim);

    // Fire a player bullet (special_action==2 -> left, else right).
    void fire(int special_action, float bullet_r, float v_scale,
              const std::shared_ptr<System_Bullet> &bullet);

    struct Result {
        bool alive = true;
        bool won = false;
    };

    // Lethal enemy / enemy bullet -> death; finish contact -> win.
    Result check_collisions(const std::shared_ptr<System_Enemy> &enemy,
                            const std::shared_ptr<System_Bullet> &bullet,
                            const std::shared_ptr<System_Finish> &finish);

    void render();
};
