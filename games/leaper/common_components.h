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

// -------------------- Game-specific --------------------

// The player frog: hops one tile at a time (a leap locks out new input until the
// velocity has decayed back to zero). image_theme drives the hop animation
// (0 = idle, 1..4 = mid-hop frames).
struct Component_Agent {
    int action = 0;
    int image_theme = 0;
    float rx = 0.4f;
    float ry = 0.4f;
};

// A car sliding along a road lane (constant horizontal velocity). Lethal to the
// frog on contact. rx=0.5, ry=0.25 (matches original 2*MONSTER_RADIUS x MONSTER_RADIUS).
struct Component_Car {
    float rx = 0.5f;
    float ry = 0.25f;
    bool erase = false;
};

// A log floating along a water lane. The frog rides it (carried by log_vx);
// landing in water without a log is fatal. r = LOG_RADIUS.
struct Component_Log {
    float r = 0.45f;
    bool erase = false;
};

// The finish line spanning the top row: landing on it (stationary) wins.
struct Component_Finish {
    float rx = 0.5f;
    float ry = 0.5f;
};
