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

    Color tint{ 255, 255, 255, 255 };
    float z = 0.0f; // Ordering

    Asset_Texture* texture = nullptr;
};

// -------------------- Reset-triggering collectors --------------------

// A lethal thing (fire tiles are handled in-grid, but explosions are entities).
struct Component_Hazard {};
// The level-completing shroom.
struct Component_Goal {};

// -------------------- Game-specific --------------------

// The player ninja: charge-based jump platformer with a throwing-star attack.
struct Component_Agent {
    int action = 0;

    bool on_ground = false;   // "has_support" in the original
    bool face_forward = true; // "facing_right"

    float jump_charge = 0.0f; // Accumulates while holding jump on the ground

    int last_fire_time = 0;   // Step index of the last throw (fire cooldown)

    // Animation cycle
    float rate = 0.1f;
    float t = 0.0f;
};

// A player-thrown shuriken. Flies straight, sticks/erases on walls, and blows
// up bombs (spawning an explosion). Movement uses Component_Dynamics.
struct Component_Star {
    float r = 0.25f;
    float expire_timer = 0.0f; // Step-unit lifetime countdown
    bool erase = false;
};

// A short-lived blast left by a destroyed bomb; lethal to the player while alive.
// Like the original EXPLOSION entity it grows each step (grow_rate 1.4) and
// expires after a few steps (expire_time 4).
struct Component_Explosion {
    float r = 0.5f;
    int life = 0; // Steps alive (erased once life > expire)
    bool erase = false;
};
