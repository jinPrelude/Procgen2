#pragma once

#include "ecs.h"
#include "common_assets.h"

// General
struct Component_Transform {
    Vector2 position{ 0.0f, 0.0f };
    float rotation = 0.0f;
    float scale = 1.0f;
};

// Physics
struct Component_Collision {
    Rectangle bounds{ -0.5f, -0.5f, 1.0f, 1.0f };
};

struct Component_Dynamics {
    Vector2 velocity{ 0.0f, 0.0f };
};

// Sprites
struct Component_Sprite {
    // Relative to transform
    Vector2 position{ 0.0f, 0.0f };
    float rotation = 0.0f;
    float scale = 1.0f;
    bool flip_x = false;
    bool flip_y = false;

    Color tint{ 255, 255, 255, 255 };
    float z = 0.0f; // Ordering

    Asset_Texture* texture = nullptr;
};

// -------------------- Object type ids (match original) --------------------
enum Object_Type {
    OBJ_BULLET_PLAYER = 1,
    OBJ_BULLET2 = 2,       // flyer bullet
    OBJ_BULLET3 = 3,       // turret bullet
    OBJ_FLYER = 4,
    OBJ_METEOR = 5,
    OBJ_CLOUD = 6,
    OBJ_TURRET = 7,
    OBJ_FAST_FLYER = 8,
    OBJ_FINISH = 9
};

// -------------------- Game-specific --------------------

// The player ship. Moves freely (walled inside the arena) and fires bullets.
struct Component_Agent {
    int action = 0;
    float r = 0.4f; // Original BasicAbstractGame a_r default
};

// A hostile/scenery entity: flyer, fast flyer, meteor, cloud, or turret.
// health<=0 destroys destructible enemies (+1 reward). Clouds are inert scenery.
struct Component_Enemy {
    int type = OBJ_FLYER;
    float health = 0.0f;
    int fire_time = 0;   // per-type firing schedule parameter
    int spawn_time = 0;  // step at which it entered play (turret firing cadence)
    float r = 0.5f;      // horizontal half-extent (rx)
    float ry = 0.5f;     // vertical half-extent (= r except turrets, which are wide/short)
    bool erase = false;
};

// A bullet. Player bullets destroy enemies; enemy bullets kill the player.
struct Component_Bullet {
    bool from_player = true;
    float r = 0.4f;
    bool erase = false;
};

// A short-lived blast drawn where something was destroyed.
struct Component_Explosion {
    float timer = 0.0f;
    float r = 0.5f;
    bool erase = false;
};

// The end-of-level banner that sweeps in from the right after the survive timer.
struct Component_Finish {
    float rx = 1.5f;
    float ry = 8.0f;
    bool erase = false;
};
