#pragma once

#include "raylib.h"

#include <entt/entt.hpp>

#include <string>
#include <vector>

// Landing yard heightfield. Row is north, column is east, both spanning
// [-size/2, size/2]. Heights are metres of relief, not a planet radius.
struct YardMap {
    int n{0};
    float size{0.0f};
    float minUp{0.0f};
    float maxUp{0.0f};
    std::vector<float> height;
};

struct SceneAssets {
    std::string note;
    Model curiosity{};
    Model opportunity{};
    Model sojourner{};
    Model mro{};
    Model odyssey{};
    Model yard{};
    Model rock{};
    Model find{};
    bool curiosityReady{false};
    bool opportunityReady{false};
    bool sojournerReady{false};
    bool mroReady{false};
    bool odysseyReady{false};
    bool yardReady{false};
    bool artefactsReady{false};
    YardMap yardMap{};
};

void SpawnFleet(entt::registry &world);
SceneAssets LoadScene(entt::registry &world);
void UnloadScene(entt::registry &world, SceneAssets &assets);
