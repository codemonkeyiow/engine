#include "chart.hpp"

#include "geo.hpp"

#include "raymath.h"
#include "rlgl.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

Color kPaper{236, 228, 210, 255};
Color kDim{150, 162, 170, 255};
Color kPanel{16, 18, 24, 230};
Color kLine{232, 196, 110, 255};

Rectangle WorldRow(int index) { return {12.0f, 78.0f + static_cast<float>(index) * 30.0f, 226.0f, 26.0f}; }

Rectangle ChartCard() {
    const float width = static_cast<float>(std::max(GetScreenWidth(), 1));
    return {width - 304.0f, 52.0f, 284.0f, 250.0f};
}

Rectangle ChartAccelRect() { return {268.0f, 8.0f, 168.0f, 28.0f}; }

bool ChartUi(Vector2 mouse) {
    if (CheckCollisionPointRec(mouse, ChartAccelRect())) return true;
    if (CheckCollisionPointRec(mouse, ChartCard())) return true;
    if (mouse.x < 250.0f && mouse.y > 40.0f) return true;
    if (mouse.y < 40.0f) return true;
    return false;
}

Camera3D ChartCamera(const Session &session) {
    Camera3D camera{};
    camera.target = {0.0f, 0.0f, 0.0f};
    camera.position = OnSphere(session.systemPitch, session.systemYaw, session.systemDist);
    camera.up = {0.0f, 1.0f, 0.0f};
    camera.fovy = 45.0f;
    camera.projection = CAMERA_PERSPECTIVE;
    return camera;
}

void DrawOrbitRing(Vector3 origin, float radius, Color color) {
    Vector3 previous{};
    for (int i = 0; i <= 96; ++i) {
        const float phase = static_cast<float>(i) / 96.0f * PI * 2.0f;
        const Vector3 point{origin.x + radius * std::sin(phase), origin.y, origin.z + radius * std::cos(phase)};
        if (i > 0) DrawLine3D(previous, point, color);
        previous = point;
    }
}

void DrawWireBall(Vector3 center, float radius, Color color) {
    DrawCircle3D(center, radius, {1.0f, 0.0f, 0.0f}, 90.0f, color);
    DrawCircle3D(center, radius, {0.0f, 0.0f, 1.0f}, 90.0f, color);
    DrawCircle3D(center, radius, {0.0f, 1.0f, 0.0f}, 0.0f, color);
}

int PickChartBody(const Camera3D &camera, Vector2 mouse, double elapsed) {
    int best = -1;
    float bestDistance = 20.0f;
    const Vector3 forward = Vector3Subtract(camera.target, camera.position);
    for (int id = 0; id < kWorldCount; ++id) {
        const Vector3 pos = ChartPos(id, elapsed);
        if (Vector3DotProduct(Vector3Subtract(pos, camera.position), forward) <= 0.0f) continue;
        const Vector2 screen = GetWorldToScreen(pos, camera);
        const float distance = Vector2Distance(screen, mouse);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = id;
        }
    }
    return best;
}

bool Belongs(const entt::registry &world, entt::entity entity, int focus) {
    if (!world.valid(entity)) return false;
    if (world.all_of<Transit>(entity)) {
        const auto &trip = world.get<Transit>(entity);
        return trip.from == focus || trip.to == focus;
    }
    return HomeOf(world, entity) == focus;
}

std::string FlightText(double seconds) {
    if (!(seconds > 0.0)) return "on the pad";
    char buf[32];
    if (seconds < 3600.0) {
        std::snprintf(buf, sizeof(buf), "%.0f min", seconds / 60.0);
        return buf;
    }
    if (seconds < 86400.0 * 2.0) {
        std::snprintf(buf, sizeof(buf), "%.1f h", seconds / 3600.0);
        return buf;
    }
    std::snprintf(buf, sizeof(buf), "%.0f days", seconds / 86400.0);
    return buf;
}

std::string DvText(double metersPerSec) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f km/s", metersPerSec / 1000.0);
    return buf;
}

void DrawWrapped(const std::string &text, int x, int y, int maxWidth, int font, Color color) {
    std::string line;
    std::string word;
    auto flush = [&]() {
        if (line.empty()) return;
        DrawText(line.c_str(), x, y, font, color);
        y += font + 4;
        line.clear();
    };
    auto push = [&]() {
        if (word.empty()) return;
        const std::string trial = line.empty() ? word : line + " " + word;
        if (!line.empty() && MeasureText(trial.c_str(), font) > maxWidth) flush();
        if (!line.empty()) line += " ";
        line += word;
        word.clear();
    };
    for (char glyph : text) {
        if (glyph == ' ') push();
        else word.push_back(glyph);
    }
    push();
    flush();
}

std::vector<int> PadsOn(int world) {
    std::vector<int> rows;
    const auto &pads = Pads();
    for (int i = 0; i < static_cast<int>(pads.size()); ++i) {
        if (pads[static_cast<std::size_t>(i)].live && pads[static_cast<std::size_t>(i)].world == world) rows.push_back(i);
    }
    return rows;
}

Rectangle PadRow(int index) { return {16.0f, 88.0f + static_cast<float>(index) * 42.0f, 240.0f, 36.0f}; }

Rectangle PayloadRect(int which) {
    return {292.0f, 88.0f + static_cast<float>(which) * 40.0f, 180.0f, 34.0f};
}

Rectangle DestRow(int index) { return {292.0f, 188.0f + static_cast<float>(index) * 26.0f, 220.0f, 24.0f}; }

Rectangle CommitRect() {
    const float width = static_cast<float>(std::max(GetScreenWidth(), 1));
    return {width - 292.0f, static_cast<float>(GetScreenHeight()) - 72.0f, 260.0f, 40.0f};
}

Rectangle LaunchBackRect() { return {16.0f, 8.0f, 120.0f, 28.0f}; }

void DrawPlainButton(Rectangle rect, const char *label, bool hot) {
    const bool hover = CheckCollisionPointRec(GetMousePosition(), rect);
    DrawRectangleRec(rect, hot ? Color{58, 78, 64, 255} : Color{24, 28, 34, 255});
    DrawRectangleLinesEx(rect, 1.0f, hover || hot ? kLine : Color{90, 98, 104, 255});
    const int font = 16;
    const int textW = MeasureText(label, font);
    DrawText(label, static_cast<int>(rect.x) + (static_cast<int>(rect.width) - textW) / 2,
             static_cast<int>(rect.y) + (static_cast<int>(rect.height) - font) / 2, font, kPaper);
}

}  // namespace

Rectangle SystemButtonRect() {
    const float width = static_cast<float>(std::max(GetScreenWidth(), 1));
    return {width - 224.0f, 6.0f, 100.0f, 28.0f};
}

Rectangle LaunchButtonRect() {
    const float width = static_cast<float>(std::max(GetScreenWidth(), 1));
    return {width - 116.0f, 6.0f, 100.0f, 28.0f};
}

void EnterWorld(const entt::registry &world, Session &session, int id) {
    if (id < 0 || id >= kWorldCount) id = kWorldMars;
    if (session.focusWorld != id) {
        session.orbitYaw = 0.5f;
        session.orbitPitch = 0.45f;
    }
    session.focusWorld = id;
    session.view = GameView::Orbit;
    session.controlling = entt::null;
    session.cameraFocus = entt::null;
    session.orbitHome = false;
    session.orbitDist = WorldRadius(id) * 7.0f;
    if (session.profile != entt::null && !Belongs(world, session.profile, id)) {
        session.profile = entt::null;
        session.draft.points.clear();
        session.draft.index = 0;
        session.cutGreen = 0;
        session.orbitEdit = {};
    }
    session.message = std::string(WorldAt(id).name) + ".";
}

void OpenLaunch(Session &session) {
    const int pad = FirstPad(session.focusWorld);
    if (pad < 0) {
        session.message = std::string(WorldAt(session.focusWorld).name) + ".";
        return;
    }
    session.view = GameView::Launch;
    session.launchDest = session.focusWorld;
    session.launchPayload = 0;
    const bool padHere = session.launchSite >= 0 && session.launchSite < static_cast<int>(Pads().size()) &&
                         Pads()[static_cast<std::size_t>(session.launchSite)].world == session.focusWorld;
    if (!padHere) session.launchSite = pad;
    session.message = "Choose a pad, a payload, and a destination. Space commits.";
}

void HandleChartInput(entt::registry &world, Session &session, Clock &clock) {
    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_SPACE)) {
        EnterWorld(world, session, session.focusWorld);
        return;
    }
    const Vector2 mouse = GetMousePosition();
    const bool over = ChartUi(mouse);
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        session.press = mouse;
        session.dragging = !over;
        if (CheckCollisionPointRec(mouse, ChartAccelRect())) {
            clock.accelerating = !clock.accelerating;
            if (!clock.accelerating) clock.scale = 1.0f;
            session.message = clock.accelerating ? "Accelerating to the next event." : "Back at 1x.";
        }
        for (int id = 0; id < kWorldCount; ++id) {
            if (!CheckCollisionPointRec(mouse, WorldRow(id))) continue;
            if (session.focusWorld == id) EnterWorld(world, session, id);
            else session.focusWorld = id;
            return;
        }
        const Rectangle card = ChartCard();
        const Rectangle overview{card.x + 12.0f, card.y + card.height - 78.0f, card.width - 24.0f, 28.0f};
        const Rectangle launch{card.x + 12.0f, card.y + card.height - 42.0f, card.width - 24.0f, 28.0f};
        if (CheckCollisionPointRec(mouse, overview)) EnterWorld(world, session, session.focusWorld);
        if (WorldHasPad(session.focusWorld) && CheckCollisionPointRec(mouse, launch)) OpenLaunch(session);
    }
    if (session.dragging && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        const Vector2 delta = GetMouseDelta();
        session.systemYaw += delta.x * 0.005f;
        session.systemPitch = std::clamp(session.systemPitch - delta.y * 0.005f, -1.15f, 1.15f);
    }
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
        const bool click = Vector2Distance(session.press, mouse) <= 6.0f;
        session.dragging = false;
        if (click && !over) {
            const int picked = PickChartBody(ChartCamera(session), mouse, clock.elapsed);
            if (picked >= 0) {
                if (session.focusWorld == picked) EnterWorld(world, session, picked);
                else session.focusWorld = picked;
            }
        }
    }
    const float wheel = GetMouseWheelMove();
    if (wheel != 0.0f && !over) session.systemDist = std::clamp(session.systemDist * std::pow(0.9f, wheel), 1.2f, 28.0f);
}

void DrawChart(const entt::registry &world, const Session &session, const Clock &clock) {
    ClearBackground({8, 10, 16, 255});
    const Camera3D camera = ChartCamera(session);
    rlSetClipPlanes(0.02, 80.0);
    BeginMode3D(camera);
    DrawWireBall({0.0f, 0.0f, 0.0f}, 0.08f, WorldAt(kWorldSun).wire);
    for (int id = 0; id < kWorldCount; ++id) {
        if (id == kWorldSun) continue;
        const WorldDef &body = WorldAt(id);
        const bool selected = id == session.focusWorld;
        Color ring = body.wire;
        ring.a = selected ? 220 : 70;
        DrawOrbitRing(ChartPos(body.parent, clock.elapsed), ChartRadius(id), ring);
    }
    for (int id = 0; id < kWorldCount; ++id) {
        if (id == kWorldSun) continue;
        const bool moon = WorldAt(id).chartRing > 0.0f;
        const bool selected = id == session.focusWorld;
        DrawWireBall(ChartPos(id, clock.elapsed), selected ? (moon ? 0.05f : 0.09f) : (moon ? 0.03f : 0.055f),
                     selected ? kLine : WorldAt(id).wire);
    }
    for (auto entity : world.view<Transit, Name>()) {
        const auto &trip = world.get<Transit>(entity);
        const Vector3 pos = ChartTransfer(trip.from, trip.to, trip.depart, trip.arrive, clock.elapsed);
        DrawWireBall(pos, 0.04f, {255, 210, 90, 255});
    }
    EndMode3D();

    const Vector3 forward = Vector3Subtract(camera.target, camera.position);
    for (int id = 0; id < kWorldCount; ++id) {
        const Vector3 pos = ChartPos(id, clock.elapsed);
        if (id != kWorldSun && Vector3DotProduct(Vector3Subtract(pos, camera.position), forward) <= 0.0f) continue;
        const Vector2 screen = GetWorldToScreen(pos, camera);
        const bool selected = id == session.focusWorld;
        DrawText(WorldAt(id).name, static_cast<int>(screen.x) + 8, static_cast<int>(screen.y) - 8, selected ? 18 : 14,
                 selected ? kLine : kPaper);
    }
    for (auto entity : world.view<Transit, Name>()) {
        const auto &trip = world.get<Transit>(entity);
        const Vector3 pos = ChartTransfer(trip.from, trip.to, trip.depart, trip.arrive, clock.elapsed);
        const Vector2 screen = GetWorldToScreen(pos, camera);
        DrawText(world.get<Name>(entity).text.c_str(), static_cast<int>(screen.x) + 8, static_cast<int>(screen.y) - 8, 14,
                 kLine);
    }

    DrawRectangle(0, 0, GetScreenWidth(), 40, {14, 16, 20, 230});
    DrawText("Solar system", 16, 10, 20, kPaper);
    DrawRectangle(0, 40, 250, GetScreenHeight() - 40, kPanel);
    DrawText("Worlds", 16, 48, 16, kDim);
    for (int id = 0; id < kWorldCount; ++id) {
        const Rectangle row = WorldRow(id);
        const bool selected = id == session.focusWorld;
        DrawRectangleRec(row, selected ? Color{48, 56, 48, 255} : Color{28, 32, 40, 255});
        DrawText(WorldAt(id).name, static_cast<int>(row.x) + 10, static_cast<int>(row.y) + 5, 16, selected ? kLine : kPaper);
    }

    const Rectangle card = ChartCard();
    DrawRectangleRec(card, kPanel);
    DrawRectangleLinesEx(card, 1.0f, {90, 98, 104, 255});
    const WorldDef &focus = WorldAt(session.focusWorld);
    int y = static_cast<int>(card.y) + 12;
    const int x = static_cast<int>(card.x) + 12;
    DrawText(focus.name, x, y, 22, focus.wire);
    y += 30;
    char line[80];
    std::snprintf(line, sizeof(line), "Radius %.0f km", focus.radius / 1000.0);
    DrawText(line, x, y, 16, kPaper);
    y += 22;
    if (focus.parent >= 0) {
        std::snprintf(line, sizeof(line), "Around %s", WorldAt(focus.parent).name);
        DrawText(line, x, y, 16, kDim);
        y += 22;
    }
    std::snprintf(line, sizeof(line), WorldHasPad(focus.id) ? "Yard" : "Quiet");
    DrawText(line, x, y, 16, kDim);
    const Rectangle overview{card.x + 12.0f, card.y + card.height - 78.0f, card.width - 24.0f, 28.0f};
    const Rectangle launch{card.x + 12.0f, card.y + card.height - 42.0f, card.width - 24.0f, 28.0f};
    DrawPlainButton(overview, "Overview", true);
    if (WorldHasPad(focus.id)) DrawPlainButton(launch, "Launch", false);
    DrawPlainButton(ChartAccelRect(), clock.accelerating ? "Accelerating" : "Accelerate", clock.accelerating);
    DrawText("Drag to orbit. Scroll to zoom. Click a world, then click it again for the overview.", 268,
             GetScreenHeight() - 28, 16, kDim);
    if (!session.message.empty()) DrawText(session.message.c_str(), 268, GetScreenHeight() - 52, 16, kPaper);
}

void HandleLaunchInput(entt::registry &world, Session &session, Clock &clock) {
    if (IsKeyPressed(KEY_ESCAPE)) {
        session.view = GameView::Orbit;
        session.message = std::string(WorldAt(session.focusWorld).name) + ".";
        return;
    }
    const auto pads = PadsOn(session.focusWorld);
    const Pad *pad = nullptr;
    if (session.launchSite >= 0 && session.launchSite < static_cast<int>(Pads().size())) {
        pad = &Pads()[static_cast<std::size_t>(session.launchSite)];
    }
    const int origin = pad != nullptr ? pad->world : session.focusWorld;
    auto commit = [&]() {
        const TransferQuote live = QuoteTransfer(origin, session.launchDest, session.launchPayload != 0);
        if (!live.ok) {
            session.message = live.note;
            return;
        }
        const Commissioned made = Commission(world, session.launchSite, session.launchPayload != 0, session.launchDest,
                                             clock.elapsed, session.built);
        session.built = made.built;
        if (made.craft != entt::null || !made.message.empty()) session.message = made.message;
        if (made.craft != entt::null) session.view = GameView::System;
    };
    if (IsKeyPressed(KEY_SPACE)) commit();

    if (!IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) return;
    const Vector2 mouse = GetMousePosition();
    if (CheckCollisionPointRec(mouse, LaunchBackRect())) {
        session.view = GameView::Orbit;
        session.message = std::string(WorldAt(session.focusWorld).name) + ".";
        return;
    }
    for (int i = 0; i < static_cast<int>(pads.size()); ++i) {
        if (CheckCollisionPointRec(mouse, PadRow(i))) session.launchSite = pads[static_cast<std::size_t>(i)];
    }
    if (CheckCollisionPointRec(mouse, PayloadRect(0))) session.launchPayload = 0;
    if (CheckCollisionPointRec(mouse, PayloadRect(1))) session.launchPayload = 1;
    int row = 0;
    for (int id = 0; id < kWorldCount; ++id) {
        if (id == kWorldSun) continue;
        if (CheckCollisionPointRec(mouse, DestRow(row))) session.launchDest = id;
        ++row;
    }
    if (CheckCollisionPointRec(mouse, CommitRect())) commit();
}

void DrawLaunch(const entt::registry &world, const Session &session, const Clock &clock) {
    (void)world;
    (void)clock;
    ClearBackground({8, 10, 16, 255});
    DrawRectangle(0, 0, GetScreenWidth(), 44, {14, 16, 20, 255});
    const std::string title = std::string("Launch from ") + WorldAt(session.focusWorld).name;
    DrawText(title.c_str(), 148, 12, 22, kPaper);
    DrawPlainButton(LaunchBackRect(), "Back", false);

    DrawText("Pad", 16, 60, 16, kDim);
    const auto pads = PadsOn(session.focusWorld);
    for (int i = 0; i < static_cast<int>(pads.size()); ++i) {
        const Pad &pad = Pads()[static_cast<std::size_t>(pads[static_cast<std::size_t>(i)])];
        const bool selected = pads[static_cast<std::size_t>(i)] == session.launchSite;
        const Rectangle row = PadRow(i);
        DrawRectangleRec(row, selected ? Color{48, 56, 48, 255} : Color{24, 28, 34, 255});
        DrawRectangleLinesEx(row, 1.0f, selected ? kLine : Color{70, 76, 82, 255});
        DrawText(pad.name, static_cast<int>(row.x) + 10, static_cast<int>(row.y) + 8, 18, kPaper);
    }

    DrawText("Payload", 292, 60, 16, kDim);
    DrawPlainButton(PayloadRect(0), "Satellite", session.launchPayload == 0);
    DrawPlainButton(PayloadRect(1), "Rover", session.launchPayload == 1);
    DrawText("Destination", 292, 166, 16, kDim);
    int row = 0;
    for (int id = 0; id < kWorldCount; ++id) {
        if (id == kWorldSun) continue;
        const Rectangle rect = DestRow(row);
        const bool selected = id == session.launchDest;
        if (selected) DrawRectangleRec(rect, {48, 56, 48, 255});
        const std::string label = id == session.focusWorld ? std::string(WorldAt(id).name) + "  (here)" : WorldAt(id).name;
        DrawText(label.c_str(), static_cast<int>(rect.x) + 8, static_cast<int>(rect.y) + 4, 16, selected ? kLine : kPaper);
        ++row;
    }

    const Pad *pad = nullptr;
    if (session.launchSite >= 0 && session.launchSite < static_cast<int>(Pads().size())) {
        pad = &Pads()[static_cast<std::size_t>(session.launchSite)];
    }
    const int origin = pad != nullptr ? pad->world : session.focusWorld;
    const bool rover = session.launchPayload != 0;
    const TransferQuote quote = QuoteTransfer(origin, session.launchDest, rover);
    const float width = static_cast<float>(GetScreenWidth());
    const Rectangle card{width - 304.0f, 52.0f, 284.0f, static_cast<float>(GetScreenHeight()) - 140.0f};
    DrawRectangleRec(card, kPanel);
    DrawRectangleLinesEx(card, 1.0f, {90, 98, 104, 255});
    int y = static_cast<int>(card.y) + 14;
    const int x = static_cast<int>(card.x) + 12;
    DrawText("Plan", x, y, 22, kLine);
    y += 34;
    DrawText(quote.place ? "Stay" : (rover ? "Lander" : "Orbiter"), x, y, 16, kPaper);
    y += 24;
    if (quote.ok && !quote.place) {
        DrawText(("Depart  " + DvText(quote.departDv)).c_str(), x, y, 16, kPaper);
        y += 22;
        DrawText(("Arrive  " + DvText(quote.arriveDv)).c_str(), x, y, 16, kPaper);
        y += 22;
        DrawText(("Flight  " + FlightText(quote.seconds)).c_str(), x, y, 16, kPaper);
        y += 22;
        char cap[64];
        if (rover) std::snprintf(cap, sizeof(cap), "Touchdown");
        else std::snprintf(cap, sizeof(cap), "Capture  %.0f km", (quote.capture - WorldAt(session.launchDest).radius) / 1000.0);
        DrawText(cap, x, y, 16, kPaper);
        y += 28;
    }
    DrawWrapped(quote.note, x, y, static_cast<int>(card.width) - 24, 16, kDim);
    DrawPlainButton(CommitRect(), quote.ok ? "Commit" : "No route", quote.ok);
    DrawText("Space commits. Esc returns to the overview.", 16, GetScreenHeight() - 28, 16, kDim);
    if (!session.message.empty()) DrawText(session.message.c_str(), 280, GetScreenHeight() - 28, 16, kPaper);
}
