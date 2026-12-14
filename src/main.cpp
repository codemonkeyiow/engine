#include "scene.hpp"
#include "systems.hpp"

#include "raylib.h"

#include <cstdio>
#include <string>

int main() {
    std::string error;
    if (!FleetSelfTest(error)) {
        std::fprintf(stderr, "self-test failed: %s\n", error.c_str());
        return 1;
    }
    std::fprintf(stderr, "self-test ok\n");

    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(1280, 720, "Fleet");
    SetExitKey(KEY_NULL);
    SetTargetFPS(60);
    EnableCursor();

    entt::registry world;
    SceneAssets assets = LoadScene(world);
    Session session;
    Clock clock;
    session.message = assets.note;
    session.tool = ControlTool::Route;
    for (auto entity : world.view<Name, Kind>()) {
        if (world.get<Kind>(entity).kind == CraftKind::Rover && world.get<Name>(entity).text == "Rover Pathfinder") {
            session.profile = entity;
        }
    }

    while (!WindowShouldClose()) {
        const float frame = GetFrameTime();
        if (IsKeyPressed(KEY_F1)) {
            if (session.view == GameView::Debug) {
                session.view = GameView::Orbit;
                EnableCursor();
            } else {
                session.view = GameView::Debug;
                DisableCursor();
            }
        }

        AdvanceClock(world, session, clock, frame);
        if (session.view == GameView::Debug) UpdateFlyCameras(world, frame);
        else HandleGameInput(world, session, clock, assets);

        BeginDrawing();
        if (session.view == GameView::Debug) DrawDebug(world, clock);
        else DrawGame(world, session, clock, assets);
        EndDrawing();
    }

    UnloadScene(world, assets);
    CloseWindow();
    return 0;
}
