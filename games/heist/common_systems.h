#pragma once

#include "common_components.h"
#include "common_assets.h"
#include "ecs.h"

#include <cmath>
#include <algorithm>

// -------------------- Sprites ---------------------
//
// Selector for sprites to render
enum Sprite_Render_Mode {
    all,
    positive_z,
    negative_z
};

// Sprite rendering system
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

// -------------------- Hazards --------------------

// Empty mostly, since just need it to collect hazards for agent system
class System_Hazard : public System {
public:
    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

// -------------------- Goals --------------------

// Empty mostly, since just need it to collect goals for agent system
class System_Goal : public System {
public:
    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

// -------------------- Keys --------------------

// Collects key pickup entities for the agent system
class System_Key : public System {
public:
    std::unordered_set<Entity> &get_entities() {
        return entities;
    }
};

// --------------------- Player --------------------

class System_Agent : public System {
private:
    Asset_Texture agent_texture;
    std::vector<Asset_Texture*> key_textures; // HUD key icons (blue/green/red)

    std::vector<bool> has_keys; // Which colored keys the agent currently holds

public:
    void init(); // Needs to load sprites

    // Set the number of colored keys/doors for the current episode
    void set_num_keys(int num_keys) {
        has_keys.assign(num_keys, false);
    }

    // Returns whether the exit was reached
    bool update(float dt, const std::shared_ptr<System_Goal> &goal, const std::shared_ptr<System_Key> &key, int action);
    void render();
};

// ------------------- Particles ------------------

class System_Particles : public System {
private:
    Asset_Texture particle_texture;

public:
    void init(); // Loads sprites
    
    void update(float dt);
    void render();
};
