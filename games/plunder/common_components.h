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

// An enemy ship sailing across a lane. Its image_theme selects one of the six
// ship sprites; whether that theme is a "target" (worth shooting) or a decoy is
// decided per-level by the target_bools table. Ships are non-square, so they
// carry both half-extents.
struct Component_Ship {
    float rx = 1.0f;
    float ry = 1.0f;
    int image_theme = 0;
    bool erase = false;
};

// A player-fired cannonball travelling straight up. Kills a ship (target ->
// +reward/+juice, decoy -> -juice) or is absorbed by a wooden panel.
struct Component_Bullet {
    float r = 0.25f;
    float expire_timer = 0.0f; // Step-unit lifetime countdown
    bool erase = false;
};

// A static wooden panel that blocks cannonballs (hard modes only).
struct Component_Panel {
    float rx = 1.2f;
    float ry = 0.5f;
};

// A short-lived explosion puff (spawned when a cannonball destroys a ship). It
// drifts at half the ship's velocity, grows, and animates through frames.
struct Component_Explosion {
    float expire_timer = 0.0f; // Step-unit lifetime countdown
    float grow_rate = 1.4f;    // Per-step scale multiplier
    int num_frames = 1;
    bool erase = false;
};

// The player ship (bottom of the screen, horizontal movement only).
struct Component_Agent {
    int action = 0;
    float rx = 1.0f;
    float ry = 1.0f;
};
