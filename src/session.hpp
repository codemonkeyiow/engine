#pragma once

#include "components.hpp"

#include "raylib.h"

#include <entt/entt.hpp>

#include <string>

enum class GameView { Orbit, Control, Debug, System, Launch };

enum class ControlTool { Route, ChangeOrbit, Science, Drill, Deploy, Recharge };

// scale is a multiplier on real time. It never drops below 1. Accelerate eases it
// up and back down; there is no pause.
struct Clock {
    float scale{1.0f};
    double elapsed{0.0};
    bool accelerating{false};
};

// Typed orbit fields. 0 apoapsis, 1 periapsis, 2 inclination, 3 node, 4 argument of periapsis.
struct OrbitEdit {
    entt::entity craft{entt::null};
    int focus{-1};
    bool fresh{false};
    std::string text[5];
    bool dirty[5]{};
};

struct Session {
    GameView view{GameView::Orbit};
    entt::entity profile{entt::null};
    entt::entity controlling{entt::null};
    // Landmark whose card is open in the rover closeup. Null when none is open.
    entt::entity artefact{entt::null};
    ControlTool tool{ControlTool::Route};
    Route draft{};
    // Green (beamed) tail points staged for removal. They stay on the route until Space.
    int cutGreen{0};
    OrbitEdit orbitEdit{};
    float orbitYaw{0.5f};
    float orbitPitch{0.45f};
    float orbitDist{balance::kOrbitViewDist};
    // Set while the orbit camera frames a craft. Null means it orbits Mars.
    entt::entity cameraFocus{entt::null};
    // Saved the first time the camera leaves Mars, so a later retarget does not overwrite it.
    bool orbitHome{false};
    float homeYaw{0.5f};
    float homePitch{0.45f};
    float homeDist{balance::kOrbitViewDist};
    float controlYaw{0.4f};
    float controlPitch{0.7f};
    float controlDist{16.0f};
    bool dragging{false};
    // Camera orbit from mouse buttons 3, 4, and 5: middle, and the two side buttons.
    bool spinning{false};
    Vector2 press{};
    // Catalog index. 0 is Mars. The solar map and the launch screen read this.
    int focusWorld{0};
    float systemYaw{0.8f};
    float systemPitch{0.35f};
    float systemDist{6.5f};
    int launchSite{0};
    int launchPayload{0};
    int launchDest{0};
    int built{0};
    std::string message{"Select a craft, then Control."};
};
