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

// -------------------- Game-specific --------------------

// A collectible the agent scrolls into: fruit (good, +1) or junk (bad, -4).
// Half-extents come from the sprite aspect (fit_aspect_ratio), so a non-square
// fruit/junk has a non-square hitbox.
struct Component_Object {
    float rx = 0.5f;
    float ry = 0.5f;
    bool is_good = true;
    bool erase = false;
};

// A horizontal wall segment. A plain barrier kills on contact; a door (is_door)
// also kills but can be opened by shooting its matching lock. Non-square.
struct Component_Barrier {
    float rx = 1.0f;
    float ry = 0.3f;
    bool is_door = false;
    bool erase = false;
};

// A lock beside a door gap. A key bullet opens it, erasing the lock and the
// door on the same wall row.
struct Component_Lock {
    float rx = 0.25f;
    float ry = 0.45f;
    bool erase = false;
};

// A present in the top row: touching one completes the level (+10 win).
struct Component_Present {
    float r = 0.5f;
};

// A player-fired key bullet travelling up (opens locks, absorbed by barriers).
struct Component_Bullet {
    float r = 0.25f;
    float expire_timer = 0.0f; // Step-unit lifetime countdown
    bool erase = false;
};

// The player robot: constant upward auto-scroll + horizontal steering.
struct Component_Agent {
    int action = 0;
    float rx = 0.4f;
    float ry = 0.4f;
};
