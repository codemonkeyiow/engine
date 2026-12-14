#include "systems.hpp"
#include "detail.hpp"
#include "chart.hpp"

#include "rlgl.h"

void UpdateFlyCameras(entt::registry &world, float dt) {
    using namespace detail;

    const Vector2 mouse = GetMouseDelta();
    constexpr float look = 0.0025f;
    for (auto entity : world.view<FlyControl>()) {
        auto &fly = world.get<FlyControl>(entity);
        if (IsCursorHidden()) {
            fly.yaw += mouse.x * look;
            fly.pitch = std::clamp(fly.pitch - mouse.y * look, -1.4f, 1.4f);
        }
        const float speed = (IsKeyDown(KEY_LEFT_SHIFT) ? fly.sprintSpeed : fly.walkSpeed) * dt;
        const Vector3 forward = FlatForward(fly.yaw);
        const Vector3 right = FlatRight(fly.yaw);
        if (IsKeyDown(KEY_W)) fly.position = Vector3Add(fly.position, Vector3Scale(forward, speed));
        if (IsKeyDown(KEY_S)) fly.position = Vector3Subtract(fly.position, Vector3Scale(forward, speed));
        if (IsKeyDown(KEY_D)) fly.position = Vector3Add(fly.position, Vector3Scale(right, speed));
        if (IsKeyDown(KEY_A)) fly.position = Vector3Subtract(fly.position, Vector3Scale(right, speed));
        if (IsKeyDown(KEY_SPACE)) fly.position.y += speed;
        if (IsKeyDown(KEY_LEFT_CONTROL)) fly.position.y -= speed;
    }
}

void HandleGameInput(entt::registry &world, Session &session, Clock &clock, const SceneAssets &assets) {
    using namespace detail;

    if (session.view == GameView::System) {
        HandleChartInput(world, session, clock);
        return;
    }
    if (session.view == GameView::Launch) {
        HandleLaunchInput(world, session, clock);
        return;
    }
    SyncOrbitEdit(world, session);
    RefreshCut(world, session);
    if (IsKeyPressed(KEY_SPACE)) {
        if (ShowRouteConfirm(world, session)) ConfirmDraft(world, session);
        else if (ShowCutConfirm(world, session)) ConfirmGreenCut(world, session);
        else if (ShowOrbitConfirm(world, session)) ConfirmOrbitEdit(world, session);
    }
    TypeOrbitField(session);
    if (IsKeyPressed(KEY_ESCAPE)) {
        if (session.orbitEdit.focus >= 0) {
            session.orbitEdit.focus = -1;
            session.orbitEdit.fresh = false;
            return;
        }
        if (session.cutGreen > 0) {
            CancelGreenCut(session);
            return;
        }
        if (session.view == GameView::Control) {
            session.view = GameView::Orbit;
            session.controlling = entt::null;
            session.artefact = entt::null;
            session.message = "Select a craft, then Control.";
            return;
        }
        if (session.view == GameView::Orbit && session.cameraFocus != entt::null) {
            ResetOrbitCamera(session);
            return;
        }
        if (session.profile != entt::null) {
            session.profile = entt::null;
            session.draft.points.clear();
            session.draft.index = 0;
            session.orbitEdit = {};
            session.message = "Select a craft, then Control.";
            return;
        }
    }

    const int width = GetScreenWidth();
    const int height = GetScreenHeight();
    const bool showTools = session.view == GameView::Control && !IsSatellite(world, session.controlling);
    Layout layout = BuildLayout(width, height, session.view, session.profile != entt::null, showTools);
    const Vector2 mouse = GetMousePosition();
    Camera3D camera = session.view == GameView::Control ? MakeControlCamera(world, session) : MakeOrbitCamera(world, session);
    if (session.view == GameView::Orbit) AnchorSatelliteCard(world, session, camera, layout, width, height);
    const bool overUi = OverUi(layout, session, world, mouse, width, height);
    const auto crafts = CraftsOf(world, session.focusWorld);

    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        session.press = mouse;
        session.dragging = !overUi;
        if (AccelerateView(world, session) && CheckCollisionPointRec(mouse, AccelerateRect())) {
            if (clock.accelerating) {
                clock.accelerating = false;
                clock.scale = 1.0f;
                session.message = "Back at 1x.";
            } else if (NextEventSeconds(world, clock)) {
                clock.accelerating = true;
                clock.scale = 1.0f;
                session.message = "Accelerating to the next event.";
            } else {
                session.message = "Nothing coming up.";
            }
            return;
        }
        if (CheckCollisionPointRec(mouse, SystemButtonRect())) {
            session.view = GameView::System;
            clock.accelerating = false;
            clock.scale = 1.0f;
            session.message = "Click a world, then click it again for the overview.";
            return;
        }
        if (WorldHasPad(session.focusWorld) && CheckCollisionPointRec(mouse, LaunchButtonRect())) {
            OpenLaunch(session);
            return;
        }

        for (std::size_t i = 0; i < crafts.size(); ++i) {
            if (!CheckCollisionPointRec(mouse, CraftRow(static_cast<int>(i)))) continue;
            if (session.cameraFocus != entt::null && session.cameraFocus != crafts[i]) ResetOrbitCamera(session);
            SelectCraft(world, session, crafts[i], IsSatellite(world, crafts[i]));
        }

        if (session.profile != entt::null && CheckCollisionPointRec(mouse, layout.profile)) {
            const Rectangle control{layout.profile.x + 12.0f, layout.profile.y + layout.profile.height - 86.0f, 250.0f, 32.0f};
            const Rectangle close{layout.profile.x + 12.0f, layout.profile.y + layout.profile.height - 44.0f, 250.0f, 32.0f};
            if (session.view == GameView::Orbit && CheckCollisionPointRec(mouse, control)) {
                clock.accelerating = false;
                clock.scale = 1.0f;
                EnterControl(world, session);
            } else if (SatelliteControl(world, session) && ShowOrbitConfirm(world, session) &&
                       CheckCollisionPointRec(mouse, ProfileButton(layout, 86.0f))) {
                ConfirmOrbitEdit(world, session);
            }
            if (CheckCollisionPointRec(mouse, close)) {
                session.profile = entt::null;
                session.draft.points.clear();
                session.draft.index = 0;
                session.orbitEdit = {};
                session.cutGreen = 0;
                session.artefact = entt::null;
                if (session.view == GameView::Control) {
                    session.view = GameView::Orbit;
                    session.controlling = entt::null;
                }
                session.message = "Select a craft, then Control.";
            } else if (SatelliteControl(world, session) && world.all_of<Orbit>(session.profile) &&
                       world.get<Orbit>(session.profile).alive) {
                const int origin = StatsOrigin(layout);
                const int right = static_cast<int>(layout.profile.x + layout.profile.width) - 12;
                const int boxLimit = static_cast<int>(layout.profile.y + layout.profile.height) - 96;
                for (int field = 0; field < kFieldCount; ++field) {
                    if (!CheckCollisionPointRec(mouse, OrbitFieldRect(field, right, origin, boxLimit))) continue;
                    FocusOrbitField(world, session, field);
                }
            }
        }

        const Rectangle confirmButton = MakeCenterConfirm(width, height).clear;
        if (ShowRouteConfirm(world, session) && CheckCollisionPointRec(mouse, confirmButton)) {
            session.draft.points.clear();
            session.draft.index = 0;
            session.message = "Route cleared.";
        } else if (ShowCutConfirm(world, session) && CheckCollisionPointRec(mouse, confirmButton)) {
            CancelGreenCut(session);
        } else if (SatelliteControl(world, session) && CheckCollisionPointRec(mouse, BackCorner(width, height))) {
            LeaveControl(session, clock);
        } else if (CheckCollisionPointRec(mouse, ArtefactCardRect(world, session))) {
            const entt::entity markEntity = session.artefact;
            if (world.valid(markEntity) && world.all_of<Landmark>(markEntity)) {
                const auto &mark = world.get<Landmark>(markEntity);
                Rectangle primary{};
                Rectangle seismo{};
                ArtefactButtons(ArtefactCardRect(world, session), mark, primary, seismo);
                const entt::entity craft = OrderTarget(session);
                if (craft != entt::null && CheckCollisionPointRec(mouse, primary)) {
                    IssueWork(world, session, craft, markEntity, mark.allowsDrill ? OrderKind::Drill : OrderKind::Science);
                } else if (craft != entt::null && mark.allowsSeismometer && CheckCollisionPointRec(mouse, seismo)) {
                    IssueWork(world, session, craft, markEntity, OrderKind::Deploy);
                }
            }
            return;
        } else if (layout.tools.height > 0.0f) {
            const OrderBar bar = MakeOrderBar(layout);
            if (CheckCollisionPointRec(mouse, bar.view)) LeaveControl(session, clock);
        }
    }

    // Buttons 3, 4, and 5 are the middle button and the two side buttons.
    const bool spinDown = IsMouseButtonDown(MOUSE_BUTTON_MIDDLE) || IsMouseButtonDown(MOUSE_BUTTON_SIDE) ||
                          IsMouseButtonDown(MOUSE_BUTTON_EXTRA);
    if (!spinDown) session.spinning = false;
    if (!overUi && (IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE) || IsMouseButtonPressed(MOUSE_BUTTON_SIDE) ||
                    IsMouseButtonPressed(MOUSE_BUTTON_EXTRA))) {
        session.spinning = true;
    }

    if ((session.dragging && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) || session.spinning) {
        const Vector2 delta = GetMouseDelta();
        if (session.view == GameView::Orbit) {
            session.orbitYaw += delta.x * 0.005f;
            const float pitchLimit = session.cameraFocus != entt::null ? 1.45f : 1.15f;
            session.orbitPitch = std::clamp(session.orbitPitch - delta.y * 0.005f, -pitchLimit, pitchLimit);
        } else if (session.view == GameView::Control) {
            session.controlYaw += delta.x * 0.005f;
            const float minPitch = IsSatellite(world, session.controlling) ? -1.2f : 0.2f;
            session.controlPitch = std::clamp(session.controlPitch - delta.y * 0.005f, minPitch, 1.35f);
        }
    }

    const float wheel = GetMouseWheelMove();
    if (wheel != 0.0f && !overUi) {
        if (session.view == GameView::Orbit) {
            const float globe = WorldRadius(session.focusWorld);
            const float minDist = session.cameraFocus != entt::null ? globe * 0.15f : globe * 1.8f;
            session.orbitDist = std::clamp(session.orbitDist - wheel * session.orbitDist * 0.08f, minDist, globe * 12.0f);
        } else if (session.view == GameView::Control) {
            session.controlDist *= std::pow(0.85f, wheel);
            if (IsSatellite(world, session.controlling)) session.controlDist = std::clamp(session.controlDist, 6.0f, 400.0f);
            else session.controlDist = std::clamp(session.controlDist, 5.0f, 8000.0f);
        }
    }

    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT) && !overUi) {
        if (session.view == GameView::Orbit) ResetOrbitCamera(session);
        else if (session.view == GameView::Control && !IsSatellite(world, session.controlling)) {
            StageGreenRemoval(world, session, session.controlling);
        }
    }

    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && session.dragging) {
        session.dragging = false;
        if (Vector2Distance(session.press, mouse) > 6.0f) return;
        if (session.view == GameView::Orbit) {
            const entt::entity dot = PickDot(world, camera, mouse, session.focusWorld);
            if (dot != entt::null) {
                const bool satellite = IsSatellite(world, dot);
                if (satellite && session.profile == dot) {
                    if (session.cameraFocus != dot) CenterOnCraft(world, session, dot);
                } else {
                    if (session.cameraFocus != entt::null && session.cameraFocus != dot) ResetOrbitCamera(session);
                    SelectCraft(world, session, dot, satellite);
                }
                return;
            }
            const float globe = WorldRadius(session.focusWorld);
            const entt::entity mark = PickLandmark(world, camera, mouse, session.focusWorld, globe);
            if (mark != entt::null) {
                session.profile = entt::null;
                session.draft.points.clear();
                session.draft.index = 0;
                session.orbitEdit = {};
                session.cutGreen = 0;
                if (session.cameraFocus != entt::null) ResetOrbitCamera(session);
                session.artefact = mark;
                return;
            }
            session.profile = entt::null;
            session.draft.points.clear();
            session.draft.index = 0;
            session.orbitEdit = {};
            session.cutGreen = 0;
            session.artefact = entt::null;
            session.message = "Select a craft, then Control.";
            if (RayHitsMars(GetScreenToWorldRay(mouse, camera), globe)) ResetOrbitCamera(session);
            return;
        }
        const entt::entity craft = session.controlling;
        if (craft == entt::null || !world.valid(craft) || !world.all_of<Body, Kind>(craft)) return;
        if (IsSatellite(world, craft)) return;
        const Body &body = world.get<Body>(craft);
        const entt::entity picked = PickArtefact(world, body, camera, mouse, HomeOf(world, craft), session.controlDist, assets);
        if (picked != entt::null) {
            session.artefact = picked;
            return;
        }
        if (session.cutGreen > 0) {
            session.message = "Press space to remove the waypoint, or cancel.";
            return;
        }
        float lat = 0.0f;
        float lon = 0.0f;
        if (!SnapLocalLandmark(world, body, camera, mouse, lat, lon, HomeOf(world, craft))) {
            Vector3 ground{};
            if (!RayGround(GetScreenToWorldRay(mouse, camera), ground)) return;
            const float horiz = std::sqrt(ground.x * ground.x + ground.z * ground.z);
            if (horiz > balance::kRouteMeters) {
                session.message = "That point is more than 50 km away.";
                return;
            }
            double outLat = 0.0;
            double outLon = 0.0;
            OffsetSurface(body.lat, body.lon, body.radius, ground.x, ground.z, outLat, outLon);
            lat = static_cast<float>(outLat);
            lon = static_cast<float>(outLon);
        }
        int queued = 0;
        if (world.all_of<ActiveOrder, PendingOrder>(craft)) {
            queued = MovePointCount(world.get<ActiveOrder>(craft), world.get<PendingOrder>(craft));
        }
        if (queued + static_cast<int>(session.draft.points.size()) >= balance::kMaxWaypoints) {
            session.message = "Route is full. Press space to confirm, or clear it.";
            return;
        }
        session.draft.points.push_back(Waypoint{lat, lon});
        session.message = "Waypoint " + std::to_string(queued + static_cast<int>(session.draft.points.size())) +
                          ". Press space to confirm.";
    }
}

void DrawGame(const entt::registry &world, const Session &session, const Clock &clock, const SceneAssets &assets) {
    using namespace detail;

    if (session.view == GameView::System) {
        DrawChart(world, session, clock);
        return;
    }
    if (session.view == GameView::Launch) {
        DrawLaunch(world, session, clock);
        return;
    }
    const bool showTools = session.view == GameView::Control && !IsSatellite(world, session.controlling);
    Layout layout = BuildLayout(GetScreenWidth(), GetScreenHeight(), session.view, session.profile != entt::null, showTools);
    ClearBackground({8, 10, 16, 255});
    if (session.view == GameView::Control) {
        if (IsSatellite(world, session.controlling)) DrawSatelliteCloseup(world, session, assets);
        else DrawRoverCloseup(world, session, assets);
    } else {
        const Camera3D camera = MakeOrbitCamera(world, session);
        const float globe = WorldRadius(session.focusWorld);
        const double nearClip = std::max(1.0, static_cast<double>(globe) * 0.02);
        const double farClip = std::max(nearClip * 50.0, static_cast<double>(globe) * 40.0);
        rlSetClipPlanes(nearClip, farClip);
        BeginMode3D(camera);
        DrawPlanet(world, &session);
        EndMode3D();
        DrawScreenLabels(world, camera, session.focusWorld, globe);
        DrawLandmarkIcons(world, camera, session, globe);
        const Vector3 forward = Vector3Subtract(camera.target, camera.position);
        for (auto entity : world.view<Body, Kind, Name>()) {
            if (HomeOf(world, entity) != session.focusWorld || world.all_of<Transit>(entity)) continue;
            const Vector3 pos = BodyPosition(world.get<Body>(entity));
            if (Vector3DotProduct(Vector3Subtract(pos, camera.position), forward) <= 0.0f) continue;
            const Vector2 screen = GetWorldToScreen(pos, camera);
            const bool selected = entity == session.profile;
            const Color color = CraftColor(world, entity);
            // Half the old 12 px selected ring and 8 px ring.
            const float extent = (selected ? 12.0f : 8.0f) * 0.5f;
            if (IsSatellite(world, entity)) {
                if (selected) DrawCircleV(screen, extent, color);
                else DrawCircleLinesV(screen, extent, color);
            } else {
                const Rectangle box{screen.x - extent, screen.y - extent, extent * 2.0f, extent * 2.0f};
                if (selected) DrawRectangleRec(box, color);
                else DrawRectangleLinesEx(box, 1.0f, color);
            }
            if (selected && IsSatellite(world, entity)) continue;
            DrawText(world.get<Name>(entity).text.c_str(), static_cast<int>(screen.x) + 12, static_cast<int>(screen.y) - 8, 16, RAYWHITE);
        }
        AnchorSatelliteCard(world, session, camera, layout, GetScreenWidth(), GetScreenHeight());
    }

    DrawHud(world, session, clock, layout);
    DrawFPS(GetScreenWidth() - 90, 46);
}

void DrawDebug(const entt::registry &world, const Clock &clock) {
    using namespace detail;

    const Camera3D camera = MakeFlyCamera(world);
    ClearBackground({8, 10, 16, 255});
    rlSetClipPlanes(1.0e4, 1.0e8);
    BeginMode3D(camera);
    DrawPlanet(world, nullptr);
    EndMode3D();
    DrawScreenLabels(world, camera);
    const std::string line = std::string("Debug camera   WASD  mouse  Shift  Space/Ctrl   F1 orbit view   t ") +
                             std::to_string(static_cast<int>(clock.elapsed)) + "s";
    DrawText(line.c_str(), 16, 16, 20, RAYWHITE);
}
