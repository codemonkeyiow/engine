#include "detail.hpp"

#include "rlgl.h"

#include <GL/gl.h>

namespace detail {

// Local ground is the y = 0 plane. x is east, z is north, y is up.
bool RayGround(Ray ray, Vector3 &hit) {
    if (std::fabs(ray.direction.y) < 1.0e-6f) return false;
    const float t = -ray.position.y / ray.direction.y;
    if (t < 0.0f) return false;
    hit = Vector3Add(ray.position, Vector3Scale(ray.direction, t));
    return true;
}

// Distances frame the real craft: Sojourner is 0.65 m, MRO's panels span 13.6 m.
CloseupTune TuneFor(const entt::registry &world, entt::entity craft) {
    CloseupTune tune{16.0f, 0.55f, 0.9f};
    if (!world.valid(craft) || !world.all_of<Name, Kind>(craft)) return tune;
    const std::string &name = world.get<Name>(craft).text;
    if (world.get<Kind>(craft).kind == CraftKind::Satellite) {
        const bool low = name.rfind("Low ", 0) == 0;
        tune.dist = low ? 22.0f : 26.0f;
        tune.pitch = low ? 0.42f : 0.32f;
        tune.lookY = 0.0f;
        return tune;
    }
    if (name.find("Sojourner") != std::string::npos || name.find("Pathfinder") != std::string::npos) {
        return {5.5f, 0.95f, 0.16f};
    }
    if (name.find("Opportunity") != std::string::npos) return {7.5f, 0.62f, 0.65f};
    if (name.find("Curiosity") != std::string::npos || name.find("Surveyor") != std::string::npos) {
        return {9.0f, 0.55f, 1.0f};
    }
    return tune;
}

const Model *CraftModel(const SceneAssets &assets, const std::string &name, bool satellite) {
    if (satellite) {
        if (name.rfind("Low ", 0) == 0) return assets.odysseyReady ? &assets.odyssey : nullptr;
        return assets.mroReady ? &assets.mro : nullptr;
    }
    if (name.find("Opportunity") != std::string::npos) return assets.opportunityReady ? &assets.opportunity : nullptr;
    if (name.find("Sojourner") != std::string::npos || name.find("Pathfinder") != std::string::npos) {
        return assets.sojournerReady ? &assets.sojourner : nullptr;
    }
    if (name.find("Curiosity") != std::string::npos || name.find("Surveyor") != std::string::npos) {
        return assets.curiosityReady ? &assets.curiosity : nullptr;
    }
    return nullptr;
}

void DrawCraftMesh(const Model *model, Color color, bool rover) {
    if (model != nullptr) DrawModel(*model, {0.0f, 0.0f, 0.0f}, 1.0f, WHITE);
    else if (rover) DrawRoverModel(color);
    else DrawSatelliteModel(color);
}

// Control view is a local tangent frame, not planet-centered meters.
// +X east, +Y up, +Z north. Same basis as LocalMeters / TangentBasisD.
// Offset: east * dist * cos(pitch) * sin(yaw) + up * dist * sin(pitch) + north * dist * cos(pitch) * cos(yaw).
Camera3D MakeControlCamera(const entt::registry &world, const Session &session) {
    Camera3D camera{};
    const float lookY = TuneFor(world, session.controlling).lookY;
    const float dist = session.controlDist;
    const float pitch = session.controlPitch;
    const float yaw = session.controlYaw;
    camera.position = {dist * std::cos(pitch) * std::sin(yaw), dist * std::sin(pitch) + lookY,
                       dist * std::cos(pitch) * std::cos(yaw)};
    camera.target = {0.0f, lookY, 0.0f};
    camera.up = {0.0f, 1.0f, 0.0f};
    camera.fovy = 45.0f;
    camera.projection = CAMERA_PERSPECTIVE;
    return camera;
}

LocalPoint PlaceOf(const Body &origin, float lat, float lon, double pointRadius) {
    double east = 0.0;
    double up = 0.0;
    double north = 0.0;
    LocalMeters(origin.lat, origin.lon, origin.radius, OnSphereD(lat, lon, pointRadius), east, up, north);
    return {static_cast<float>(east), static_cast<float>(up), static_cast<float>(north)};
}

void DrawGroundGrid(float cell, int halfCount, float y, Color color) {
    const float extent = cell * static_cast<float>(halfCount);
    for (int i = -halfCount; i <= halfCount; ++i) {
        const float at = cell * static_cast<float>(i);
        DrawLine3D({-extent, y, at}, {extent, y, at}, color);
        DrawLine3D({at, y, -extent}, {at, y, extent}, color);
    }
}

std::string MeterLabel(float meters) {
    char buf[32];
    if (meters >= 1000.0f) std::snprintf(buf, sizeof(buf), "%.1f km", meters / 1000.0f);
    else std::snprintf(buf, sizeof(buf), "%.0f m", meters);
    return buf;
}

// Model faces +Z. A yaw of atan2(east, north) about +Y sends +Z toward that compass point.
void DrawRoverModel(Color color) {
    DrawCube({0.0f, 0.78f, 0.0f}, 2.2f, 0.72f, 2.7f, color);
    DrawCube({0.0f, 1.2f, -0.15f}, 1.5f, 0.16f, 1.7f, {226, 222, 214, 255});
    DrawCube({0.0f, 1.55f, 0.95f}, 0.1f, 1.15f, 0.1f, {198, 202, 206, 255});
    DrawCube({0.16f, 2.15f, 1.05f}, 0.22f, 0.14f, 0.28f, {32, 36, 40, 255});
    const Color wheel{42, 40, 38, 255};
    const float zs[] = {-1.0f, 0.0f, 1.0f};
    const float xs[] = {-1.12f, 1.12f};
    for (float z : zs) {
        for (float x : xs) {
            rlPushMatrix();
            rlTranslatef(x, 0.25f, z);
            rlRotatef(90.0f, 0.0f, 0.0f, 1.0f);
            DrawCylinder({0.0f, -0.15f, 0.0f}, 0.25f, 0.25f, 0.3f, 12, wheel);
            rlPopMatrix();
        }
    }
}

void DrawSatelliteModel(Color color) {
    DrawCube({0.0f, 0.0f, 0.0f}, 1.25f, 1.15f, 1.25f, color);
    DrawCube({1.9f, 0.08f, 0.0f}, 2.2f, 0.045f, 1.05f, {32, 48, 72, 255});
    DrawCube({-1.9f, 0.08f, 0.0f}, 2.2f, 0.045f, 1.05f, {32, 48, 72, 255});
    DrawCube({0.95f, 0.08f, 0.0f}, 0.55f, 0.08f, 0.1f, {180, 186, 190, 255});
    DrawCube({-0.95f, 0.08f, 0.0f}, 0.55f, 0.08f, 0.1f, {180, 186, 190, 255});
    DrawCube({0.0f, -0.7f, 0.0f}, 0.08f, 0.4f, 0.08f, {190, 194, 198, 255});
    DrawSphere({0.0f, -1.05f, 0.0f}, 0.42f, {210, 214, 216, 255});
    DrawCube({0.0f, 0.78f, 0.0f}, 0.06f, 0.4f, 0.06f, {200, 204, 206, 255});
}

// Last point of this route that still sits on the visible plain. The next piece of
// the same queue starts here, so a later click does not draw a second line from the rover.
RouteCursor WalkCursor(const Body &body, const Route &route, float reach, RouteCursor cursor) {
    const int begin = std::max(route.index, 0);
    for (int i = begin; i < static_cast<int>(route.points.size()); ++i) {
        const Waypoint point = route.points[static_cast<std::size_t>(i)];
        const LocalPoint local = PlaceOf(body, point.lat, point.lon, body.radius);
        const float distance = std::sqrt(local.east * local.east + local.north * local.north);
        if (distance > reach) break;
        cursor.at = {local.east, 0.4f, local.north};
        cursor.onPlane = true;
    }
    return cursor;
}

float RouteHeading(const Body &body, const Route &route) {
    if (route.index < 0 || route.index >= static_cast<int>(route.points.size())) return 0.0f;
    const Waypoint point = route.points[static_cast<std::size_t>(route.index)];
    const LocalPoint local = PlaceOf(body, point.lat, point.lon, body.radius);
    if (std::fabs(local.east) < 0.05f && std::fabs(local.north) < 0.05f) return 0.0f;
    return std::atan2(local.east, local.north);
}

void DrawLocalRoute(const Body &body, const Route &route, Color color, float reach, float arrowLen,
                    std::vector<HoverLabel> &labels, std::vector<RouteMark> &marks, Vector3 cursor, bool cursorOnPlane) {
    for (std::size_t i = static_cast<std::size_t>(std::max(route.index, 0)); i < route.points.size(); ++i) {
        const Waypoint point = route.points[i];
        const LocalPoint local = PlaceOf(body, point.lat, point.lon, body.radius);
        const float distance = std::sqrt(local.east * local.east + local.north * local.north);
        if (distance > reach || !cursorOnPlane) {
            if (cursorOnPlane && distance > 1.0f) {
                const float len = std::min(arrowLen, distance);
                const Vector3 tip{cursor.x + local.east / distance * len, 0.6f, cursor.z + local.north / distance * len};
                DrawLine3D(cursor, tip, color);
                marks.push_back(RouteMark{tip, color});
                labels.push_back(HoverLabel{tip, MeterLabel(distance)});
            }
            cursorOnPlane = false;
            continue;
        }
        const Vector3 next{local.east, 0.4f, local.north};
        DrawLine3D(cursor, next, color);
        marks.push_back(RouteMark{next, color});
        labels.push_back(HoverLabel{{local.east, 2.2f, local.north}, MeterLabel(distance)});
        cursor = next;
    }
}

void DrawRouteMarks(const std::vector<RouteMark> &marks, Camera3D camera) {
    const Vector3 forward = Vector3Subtract(camera.target, camera.position);
    for (const RouteMark &mark : marks) {
        if (Vector3DotProduct(Vector3Subtract(mark.at, camera.position), forward) <= 0.0f) continue;
        const Vector2 screen = GetWorldToScreen(mark.at, camera);
        DrawRectangleLinesEx({screen.x - 6.0f, screen.y - 6.0f, 12.0f, 12.0f}, 1.5f, mark.color);
    }
}

void DrawHoverLabels(const std::vector<HoverLabel> &labels, Camera3D camera) {
    const Vector3 forward = Vector3Subtract(camera.target, camera.position);
    for (const auto &label : labels) {
        if (Vector3DotProduct(Vector3Subtract(label.at, camera.position), forward) <= 0.0f) continue;
        const Vector2 screen = GetWorldToScreen(label.at, camera);
        DrawText(label.text.c_str(), static_cast<int>(screen.x) + 6, static_cast<int>(screen.y) - 8, 16, {245, 236, 220, 255});
    }
}

float SampleYard(const YardMap &yard, float east, float north) {
    const float span = static_cast<float>(yard.n - 1);
    const float u = (east + yard.size * 0.5f) / yard.size * span;
    const float v = (north + yard.size * 0.5f) / yard.size * span;
    const int x0 = std::clamp(static_cast<int>(std::floor(u)), 0, yard.n - 1);
    const int y0 = std::clamp(static_cast<int>(std::floor(v)), 0, yard.n - 1);
    const int x1 = std::min(x0 + 1, yard.n - 1);
    const int y1 = std::min(y0 + 1, yard.n - 1);
    const float tx = std::clamp(u - static_cast<float>(x0), 0.0f, 1.0f);
    const float ty = std::clamp(v - static_cast<float>(y0), 0.0f, 1.0f);
    const auto at = [&](int x, int y) { return yard.height[static_cast<std::size_t>(y * yard.n + x)]; };
    const float a = at(x0, y0) * (1.0f - tx) + at(x1, y0) * tx;
    const float b = at(x0, y1) * (1.0f - tx) + at(x1, y1) * tx;
    return a * (1.0f - ty) + b * ty;
}

// The yard is the Landing site, 4 km across. The rover stays at the origin, so the
// mesh is shifted until the ground under the rover is y = 0.
bool LandingYard(const SceneAssets &assets, const Body &body, Vector3 &origin) {
    if (!assets.yardReady || assets.yardMap.n < 2 || assets.yardMap.height.empty()) return false;
    const Pad *pad = nullptr;
    for (const Pad &candidate : Pads()) {
        if (candidate.live && candidate.world == kWorldMars && std::strcmp(candidate.name, "Landing") == 0) {
            pad = &candidate;
            break;
        }
    }
    if (pad == nullptr) return false;
    const double surface = body.radius > 1.0f ? static_cast<double>(body.radius) : static_cast<double>(WorldRadius(pad->world));
    const LocalPoint landing = PlaceOf(body, pad->latDeg * (PI / 180.0f), pad->lonDeg * (PI / 180.0f), surface);
    const float east = -landing.east;
    const float north = -landing.north;
    const float half = assets.yardMap.size * 0.5f;
    if (std::fabs(east) > half || std::fabs(north) > half) return false;
    origin = {landing.east, -SampleYard(assets.yardMap, east, north), landing.north};
    return true;
}

float GroundY(const SceneAssets &assets, bool showYard, Vector3 yardOrigin, float east, float north) {
    if (!showYard) return 0.0f;
    const float meshEast = east - yardOrigin.x;
    const float meshNorth = north - yardOrigin.z;
    const float half = assets.yardMap.size * 0.5f;
    if (std::fabs(meshEast) > half || std::fabs(meshNorth) > half) return 0.0f;
    return SampleYard(assets.yardMap, meshEast, meshNorth) + yardOrigin.y;
}

// About 2 m at the close camera. Grows as the camera pulls back so the mesh stays clickable.
float ArtefactScale(float controlDist) { return std::clamp(controlDist / 14.0f, 1.0f, 48.0f); }

bool PlaceLandmark(const Body &body, const Landmark &mark, float controlDist, const SceneAssets &assets, bool showYard,
                   Vector3 yardOrigin, LandmarkPlace &place) {
    const LocalPoint local = PlaceOf(body, mark.lat, mark.lon, body.radius);
    const float distance = std::sqrt(local.east * local.east + local.north * local.north);
    if (distance > 40000.0f) return false;
    place.scale = ArtefactScale(controlDist);
    const float base = GroundY(assets, showYard, yardOrigin, local.east, local.north);
    place.at = {local.east, base, local.north};
    place.center = {local.east, base + place.scale * 0.9f, local.north};
    return true;
}

Color ArtefactTint(const Landmark &mark) {
    if (mark.drilled) return {115, 104, 94, 255};
    if (!mark.allowsDrill && mark.surveyed) return {168, 184, 166, 255};
    if (!mark.allowsDrill) return mark.name == "Ice" ? Color{186, 214, 232, 255} : Color{214, 176, 122, 255};
    if (mark.name == "Ridge") return {150, 124, 112, 255};
    if (mark.name == "Crater") return {196, 204, 214, 255};
    if (mark.name == "Canyon") return {196, 148, 112, 255};
    if (mark.name == "Peak") return {168, 156, 146, 255};
    if (mark.name == "Basin") return {204, 176, 140, 255};
    return {214, 198, 176, 255};
}

void DrawSeismometer(Vector3 at, float scale) {
    const Vector3 p{at.x + scale * 1.35f, at.y, at.z + scale * 0.15f};
    DrawCube({p.x, p.y + scale * 0.48f, p.z}, scale * 0.08f, scale * 0.96f, scale * 0.08f, {214, 208, 190, 255});
    DrawCube({p.x, p.y + scale * 0.62f, p.z}, scale * 0.36f, scale * 0.22f, scale * 0.28f, {232, 196, 90, 255});
    DrawSphere({p.x, p.y + scale * 1.02f, p.z}, scale * 0.12f, {236, 232, 214, 255});
}

entt::entity PickArtefact(const entt::registry &world, const Body &body, Camera3D camera, Vector2 mouse, int home,
                          float controlDist, const SceneAssets &assets) {
    Vector3 yardOrigin{};
    const bool showYard = home == kWorldMars && LandingYard(assets, body, yardOrigin);
    const Ray ray = GetScreenToWorldRay(mouse, camera);
    entt::entity best = entt::null;
    float bestDist = 1.0e30f;
    for (auto entity : world.view<Landmark>()) {
        const auto &mark = world.get<Landmark>(entity);
        if (mark.world != home) continue;
        LandmarkPlace place;
        if (!PlaceLandmark(body, mark, controlDist, assets, showYard, yardOrigin, place)) continue;
        const RayCollision hit = GetRayCollisionSphere(ray, place.center, place.scale * 1.65f);
        if (!hit.hit || hit.distance >= bestDist) continue;
        bestDist = hit.distance;
        best = entity;
    }
    return best;
}

void DrawRoverCloseup(const entt::registry &world, const Session &session, const SceneAssets &assets) {
    const Camera3D camera = MakeControlCamera(world, session);
    const float nearPlane = std::clamp(session.controlDist * 0.03f, 0.15f, 200.0f);
    const float farPlane = std::clamp(session.controlDist * 40.0f, 200.0f, 160000.0f);
    rlSetClipPlanes(nearPlane, farPlane);
    BeginMode3D(camera);
    if (session.controlling == entt::null || !world.valid(session.controlling) || !world.all_of<Body, Kind>(session.controlling)) {
        EndMode3D();
        return;
    }
    const Body &body = world.get<Body>(session.controlling);
    const int home = HomeOf(world, session.controlling);
    Vector3 yardOrigin{};
    const bool showYard = home == kWorldMars && LandingYard(assets, body, yardOrigin);
    const float planeY = showYard ? assets.yardMap.minUp + yardOrigin.y - 2.0f : 0.0f;
    DrawPlane({0.0f, planeY, 0.0f}, {70000.0f, 70000.0f}, {176, 96, 58, 255});
    if (showYard) DrawModel(assets.yard, yardOrigin, 1.0f, WHITE);
    else {
        if (session.controlDist < 250.0f) DrawGroundGrid(10.0f, 6, 0.05f, {130, 82, 54, 255});
        if (session.controlDist > 40.0f) DrawGroundGrid(1000.0f, 30, 0.03f, {120, 70, 46, 255});
    }

    std::vector<HoverLabel> labels;
    if (assets.artefactsReady) {
        rlDisableBackfaceCulling();
        for (auto entity : world.view<Landmark>()) {
            const auto &mark = world.get<Landmark>(entity);
            if (mark.world != home) continue;
            LandmarkPlace place;
            if (!PlaceLandmark(body, mark, session.controlDist, assets, showYard, yardOrigin, place)) continue;
            const Model &mesh = mark.allowsDrill ? assets.rock : assets.find;
            DrawModel(mesh, place.at, place.scale, ArtefactTint(mark));
            if (mark.hasSeismometer) DrawSeismometer(place.at, place.scale);
            if (entity == session.artefact) {
                DrawCircle3D({place.at.x, place.at.y + place.scale * 0.12f, place.at.z}, place.scale * 1.5f, {1.0f, 0.0f, 0.0f},
                             90.0f, {232, 196, 110, 255});
            }
            labels.push_back(HoverLabel{{place.at.x, place.at.y + place.scale * 1.95f, place.at.z}, mark.name});
        }
        rlEnableBackfaceCulling();
    }

    for (auto entity : world.view<Body, Kind>()) {
        if (entity == session.controlling || world.get<Kind>(entity).kind != CraftKind::Rover) continue;
        if (HomeOf(world, entity) != home) continue;
        const auto &other = world.get<Body>(entity);
        const LocalPoint local = PlaceOf(body, other.lat, other.lon, other.radius);
        const float distance = std::sqrt(local.east * local.east + local.north * local.north);
        if (distance > 30000.0f) continue;
        const Model *nearby = nullptr;
        if (world.all_of<Name>(entity)) nearby = CraftModel(assets, world.get<Name>(entity).text, false);
        if (nearby != nullptr) {
            rlPushMatrix();
            rlTranslatef(local.east, GroundY(assets, showYard, yardOrigin, local.east, local.north), local.north);
            DrawModel(*nearby, {0.0f, 0.0f, 0.0f}, 1.0f, WHITE);
            rlPopMatrix();
        } else {
            DrawCube({local.east, 0.8f, local.north}, 2.2f, 1.2f, 2.6f, CraftColor(world, entity));
        }
    }

    const float reach = std::max(80.0f, session.controlDist * 6.0f);
    const float arrowLen = std::clamp(session.controlDist * 0.35f, 4.0f, 400.0f);
    Route activeShown;
    bool drawActive = false;
    bool headingFromActive = false;
    if (world.all_of<ActiveOrder>(session.controlling)) {
        const auto &order = world.get<ActiveOrder>(session.controlling);
        if (order.kind == OrderKind::Move) {
            activeShown = CutTargets(session, session.controlling) ? CutPreview(order.route, session.cutGreen) : order.route;
            drawActive = !activeShown.points.empty();
            headingFromActive = activeShown.index >= 0 && activeShown.index < static_cast<int>(activeShown.points.size());
        }
    }
    Route queued;
    bool drawQueued = false;
    if (world.all_of<PendingOrder>(session.controlling)) {
        const auto &pending = world.get<PendingOrder>(session.controlling);
        if (pending.waiting && pending.kind == OrderKind::Move) {
            queued = pending.route;
            queued.index = 0;
            drawQueued = true;
        }
    }
    Route draft = session.draft;
    draft.index = 0;

    float heading = 0.0f;
    if (headingFromActive) heading = RouteHeading(body, activeShown);
    else if (drawQueued) heading = RouteHeading(body, queued);
    else if (!draft.points.empty()) heading = RouteHeading(body, draft);
    rlPushMatrix();
    rlRotatef(heading * RAD2DEG, 0.0f, 1.0f, 0.0f);
    const Model *model = nullptr;
    if (world.all_of<Name>(session.controlling)) {
        model = CraftModel(assets, world.get<Name>(session.controlling).text, false);
    }
    DrawCraftMesh(model, CraftColor(world, session.controlling), true);
    rlPopMatrix();

    // The yard mesh covers a line that shares its depth. Draw the route after it, without the depth test.
    std::vector<RouteMark> marks;
    RouteCursor queueCursor;
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    rlDisableDepthTest();
    if (drawActive) {
        DrawLocalRoute(body, activeShown, kRouteActive, reach, arrowLen, labels, marks, queueCursor.at, queueCursor.onPlane);
        queueCursor = WalkCursor(body, activeShown, reach, queueCursor);
    }
    if (drawQueued) {
        DrawLocalRoute(body, queued, kRouteUnsent, reach, arrowLen, labels, marks, queueCursor.at, queueCursor.onPlane);
        queueCursor = WalkCursor(body, queued, reach, queueCursor);
    }
    if (!draft.points.empty()) {
        DrawLocalRoute(body, draft, kRoutePlanned, reach, arrowLen, labels, marks, queueCursor.at, queueCursor.onPlane);
    }
    rlDrawRenderBatchActive();
    rlEnableDepthTest();
    rlEnableDepthMask();
    EndMode3D();
    DrawRouteMarks(marks, camera);
    DrawHoverLabels(labels, camera);
}

void DrawSatelliteCloseup(const entt::registry &world, const Session &session, const SceneAssets &assets) {
    const Camera3D camera = MakeControlCamera(world, session);
    const bool haveCraft = session.controlling != entt::null && world.valid(session.controlling);
    const int home = haveCraft ? HomeOf(world, session.controlling) : kWorldMars;
    const float surface = WorldRadius(home);
    float orbitalRadius = surface + static_cast<float>(WorldAt(home).atmosphere);
    Color color{180, 190, 198, 255};
    const Body *body = nullptr;
    if (session.controlling != entt::null && world.valid(session.controlling) && world.all_of<Body>(session.controlling)) {
        body = &world.get<Body>(session.controlling);
        orbitalRadius = std::max(body->radius, surface + 1000.0f);
        color = CraftColor(world, session.controlling);
    }

    const double farClip = std::max(8.0e7, static_cast<double>(surface) * 30.0);
    rlSetClipPlanes(std::min(1000.0, static_cast<double>(surface) * 0.05), farClip);
    BeginMode3D(camera);
    rlPushMatrix();
    rlTranslatef(0.0f, -orbitalRadius, 0.0f);
    DrawWireGlobe(surface, WorldAt(home).wire);
    rlPopMatrix();
    if (body != nullptr && world.all_of<ActiveOrder>(session.controlling)) {
        const auto &order = world.get<ActiveOrder>(session.controlling);
        if (order.kind == OrderKind::Move) {
            for (const auto &point : order.route.points) {
                const LocalPoint local = PlaceOf(*body, point.lat, point.lon, surface);
                DrawSphere({local.east, local.up, local.north}, surface * 0.008f, kRouteActive);
            }
        }
    }
    EndMode3D();
    rlDrawRenderBatchActive();
    glClear(GL_DEPTH_BUFFER_BIT);

    const float nearPlane = std::clamp(session.controlDist * 0.02f, 0.15f, 20.0f);
    const float farPlane = std::clamp(session.controlDist * 30.0f, 80.0f, 2000.0f);
    rlSetClipPlanes(nearPlane, farPlane);
    BeginMode3D(camera);
    const Model *model = nullptr;
    if (body != nullptr && world.all_of<Name>(session.controlling)) {
        model = CraftModel(assets, world.get<Name>(session.controlling).text, true);
    }
    DrawCraftMesh(model, color, false);
    EndMode3D();
}

bool SnapLocalLandmark(const entt::registry &world, const Body &body, Camera3D camera, Vector2 mouse, float &lat, float &lon, int home) {
    float best = 18.0f;
    bool snapped = false;
    for (auto entity : world.view<Landmark>()) {
        const auto &mark = world.get<Landmark>(entity);
        if (mark.world != home) continue;
        const LocalPoint local = PlaceOf(body, mark.lat, mark.lon, body.radius);
        const float horiz = std::sqrt(local.east * local.east + local.north * local.north);
        if (horiz > balance::kRouteMeters) continue;
        const Vector2 screen = GetWorldToScreen({local.east, std::max(8.0f, local.up), local.north}, camera);
        const float distance = Vector2Distance(screen, mouse);
        if (distance < best) {
            best = distance;
            lat = mark.lat;
            lon = mark.lon;
            snapped = true;
        }
    }
    return snapped;
}

}  // namespace detail

