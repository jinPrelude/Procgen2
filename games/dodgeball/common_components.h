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

// A static lava wall (thin rectangle). Kills the agent on contact, reflects
// enemies, and erases balls. Rendered as a tiled stone strip (non-square), so
// it carries its own half-extents instead of relying on a square sprite scale.
struct Component_Wall {
    float rx = 0.5f; // Half-extents in world units
    float ry = 0.5f;
};

// The exit door. Opens (win-gate) only once every enemy has been cleared.
struct Component_Door {
    float r = 0.75f;
};

// A wandering enemy that periodically fires balls at the agent when aligned.
struct Component_Enemy {
    float r = 0.5f;
    int health = 1;
    int spawn_time = 0; // Steps until the next random velocity change
    int fire_time = 0;  // cur_time reference for the fire cooldown
    bool erase = false; // Marked for destruction (killed)
};

// A projectile, either player-fired (kills enemies) or enemy-fired (kills the
// agent). Both integrate ballistically, spin, expire on a timer, and are culled
// at the arena border or on a wall hit.
struct Component_Ball {
    float r = 0.25f;
    bool from_player = true;
    float expire_timer = 0.0f; // Counts down in step-units; erased at <= 0
    bool erase = false;
};

// A short-lived explosion/dust puff spawned when an enemy dies. Purely visual:
// spins, grows, and fades before expiring.
struct Component_Dust {
    float expire_timer = 0.0f; // Counts down in step-units
    float grow_rate = 1.0f;    // Per-step scale multiplier
    float alpha_decay = 1.0f;  // Per-step alpha multiplier
    float vrot = 0.0f;         // Rotation added per step
    bool erase = false;
};

// The player.
struct Component_Agent {
    int action = 0;
    float r = 0.75f;
};
