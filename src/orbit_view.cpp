#include "detail.hpp"

#include "rlgl.h"

namespace detail {

Vector3 Forward(float yaw, float pitch) {
    return {std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * -std::cos(yaw)};
}

Vector3 FlatForward(float yaw) { return {std::sin(yaw), 0.0f, -std::cos(yaw)}; }

Vector3 FlatRight(float yaw) { return {std::cos(yaw), 0.0f, std::sin(yaw)}; }

Vector3 OrbitTarget(const entt::registry &world, const Session &session) {
    if (session.cameraFocus != entt::null && world.valid(session.cameraFocus) && world.all_of<Body>(session.cameraFocus)) {
        return BodyPosition(world.get<Body>(session.cameraFocus));
    }
    return {0.0f, 0.0f, 0.0f};
}

Camera3D MakeOrbitCamera(const entt::registry &world, const Session &session) {
    Camera3D camera{};
    camera.target = OrbitTarget(world, session);
    camera.position = Vector3Add(camera.target, OnSphere(session.orbitPitch, session.orbitYaw, session.orbitDist));
    camera.up = {0.0f, 1.0f, 0.0f};
    camera.fovy = 45.0f;
    camera.projection = CAMERA_PERSPECTIVE;
    return camera;
}

// Keep the camera where it is and aim it at the craft. Home angles are the Mars framing.
void CenterOnCraft(const entt::registry &world, Session &session, entt::entity craft) {
    if (!world.valid(craft) || !world.all_of<Body>(craft)) return;
    if (!session.orbitHome) {
        session.homeYaw = session.orbitYaw;
        session.homePitch = session.orbitPitch;
        session.homeDist = session.orbitDist;
        session.orbitHome = true;
    }
    const Vector3 target = BodyPosition(world.get<Body>(craft));
    const Vector3 position = Vector3Add(OrbitTarget(world, session), OnSphere(session.orbitPitch, session.orbitYaw, session.orbitDist));
    Vector3 offset = Vector3Subtract(position, target);
    float dist = Vector3Length(offset);
    const float surface = WorldRadius(HomeOf(world, craft));
    if (dist < surface * 0.05f) {
        dist = surface * 0.5f;
        offset = OnSphere(session.orbitPitch, session.orbitYaw, dist);
    }
    LatLonOf(offset, session.orbitPitch, session.orbitYaw);
    session.orbitDist = dist;
    session.cameraFocus = craft;
}

void ResetOrbitCamera(Session &session) {
    if (session.orbitHome) {
        session.orbitYaw = session.homeYaw;
        session.orbitPitch = session.homePitch;
        session.orbitDist = session.homeDist;
    }
    session.cameraFocus = entt::null;
    session.orbitHome = false;
}

// Float squares of positions near 2e7 are sloppy, so the Mars test stays in double.
bool RayHitsMars(Ray ray, double radius) {
    const double dx = ray.direction.x;
    const double dy = ray.direction.y;
    const double dz = ray.direction.z;
    const double ox = ray.position.x;
    const double oy = ray.position.y;
    const double oz = ray.position.z;
    const double a = dx * dx + dy * dy + dz * dz;
    if (a < 1.0e-18) return false;
    const double b = 2.0 * (ox * dx + oy * dy + oz * dz);
    const double c = ox * ox + oy * oy + oz * oz - radius * radius;
    const double disc = b * b - 4.0 * a * c;
    if (disc < 0.0) return false;
    const double root = std::sqrt(disc);
    const double tNear = (-b - root) / (2.0 * a);
    const double tFar = (-b + root) / (2.0 * a);
    return tNear > 0.0 || tFar > 0.0;
}

Camera3D MakeFlyCamera(const entt::registry &world) {
    Camera3D camera{};
    const float pullback = WorldRadius(kWorldMars) * 4.0f;
    camera.position = {0.0f, pullback * 0.35f, pullback};
    camera.target = {0.0f, 0.0f, 0.0f};
    camera.up = {0.0f, 1.0f, 0.0f};
    camera.fovy = 55.0f;
    camera.projection = CAMERA_PERSPECTIVE;
    for (auto entity : world.view<FlyControl, CameraRig>()) {
        const auto &fly = world.get<FlyControl>(entity);
        const auto &rig = world.get<CameraRig>(entity);
        camera.position = fly.position;
        camera.target = Vector3Add(fly.position, Forward(fly.yaw, fly.pitch));
        camera.fovy = rig.fovy;
        break;
    }
    return camera;
}

void DrawSurfaceArc(Vector3 from, Vector3 to, float radius, Color color) {
    const int steps = 12;
    const float angle = AngularSeparation(from, to);
    Vector3 previous = Vector3Scale(Vector3Normalize(from), radius);
    if (angle < 1.0e-4f) return;
    const float s = std::sin(angle);
    const Vector3 a = Vector3Normalize(from);
    const Vector3 b = Vector3Normalize(to);
    for (int i = 1; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        const Vector3 point = Vector3Normalize(Vector3Add(Vector3Scale(a, std::sin((1.0f - t) * angle) / s),
                                                         Vector3Scale(b, std::sin(t * angle) / s)));
        const Vector3 next = Vector3Scale(point, radius);
        DrawLine3D(previous, next, color);
        previous = next;
    }
}

void DrawWireGlobe(float radius, Color wire) {
    DrawSphere({0.0f, 0.0f, 0.0f}, radius * 0.985f, {10, 12, 16, 255});
    const Color faint{wire.r, wire.g, wire.b, 80};
    const Color strong{wire.r, wire.g, wire.b, 220};
    auto meridian = [&](float lon, Color color) {
        Vector3 previous{};
        for (int i = 0; i <= 48; ++i) {
            const float lat = -PI * 0.5f + PI * static_cast<float>(i) / 48.0f;
            const Vector3 point = OnSphere(lat, lon, radius);
            if (i > 0) DrawLine3D(previous, point, color);
            previous = point;
        }
    };
    auto parallel = [&](float lat, Color color) {
        Vector3 previous{};
        for (int i = 0; i <= 64; ++i) {
            const float lon = PI * 2.0f * static_cast<float>(i) / 64.0f;
            const Vector3 point = OnSphere(lat, lon, radius);
            if (i > 0) DrawLine3D(previous, point, color);
            previous = point;
        }
    };
    for (int i = 0; i < 12; ++i) meridian(static_cast<float>(i) / 12.0f * PI * 2.0f, i % 3 == 0 ? strong : faint);
    for (int i = -2; i <= 2; ++i) parallel(static_cast<float>(i) * 30.0f * DEG2RAD, i == 0 ? strong : faint);
}

void DrawFootprintRing(Vector3 satPos, Color color, float surface) {
    const Vector3 radial = Vector3Normalize(satPos);
    const float angle = FootprintAngle(Vector3Length(satPos), surface);
    Vector3 east{};
    Vector3 north{};
    TangentBasis(radial, east, north);
    Vector3 previous{};
    for (int i = 0; i <= 40; ++i) {
        const float a = static_cast<float>(i) / 40.0f * PI * 2.0f;
        const Vector3 dir = Vector3Add(Vector3Add(Vector3Scale(radial, std::cos(angle)),
                                                  Vector3Scale(east, std::sin(angle) * std::cos(a))),
                                       Vector3Scale(north, std::sin(angle) * std::sin(a)));
        const Vector3 point = Vector3Scale(Vector3Normalize(dir), surface * 1.02f);
        if (i > 0) DrawLine3D(previous, point, color);
        previous = point;
    }
}

Color LandmarkColor(const Landmark &mark) {
    if (mark.hasSeismometer) return {230, 220, 140, 255};
    if (mark.drilled) return {120, 90, 70, 255};
    if (mark.surveyed) return {170, 190, 160, 255};
    return {214, 176, 130, 255};
}

// Screen radius of the old landmark sphere (globe * 0.008).
float SphereScreenRadius(const Camera3D &camera, Vector3 pos, float worldRadius) {
    const float dist = std::max(1.0f, Vector3Distance(camera.position, pos));
    const float tanHalf = std::tan(camera.fovy * DEG2RAD * 0.5f);
    if (!(tanHalf > 1.0e-4f)) return 1.0f;
    return (worldRadius / dist) / tanHalf * (static_cast<float>(GetScreenHeight()) * 0.5f);
}

void DrawLandmarkIcon(Vector2 screen, float extent, bool filled, Color color) {
    const float side = extent * 0.8660254f;
    const Vector2 top{screen.x, screen.y - extent};
    const Vector2 left{screen.x - side, screen.y + extent * 0.5f};
    const Vector2 right{screen.x + side, screen.y + extent * 0.5f};
    if (filled) DrawTriangle(top, left, right, color);
    else DrawTriangleLinesEx(top, left, right, 1.0f, color);
}

void DrawScreenLabels(const entt::registry &world, Camera3D camera, int focus, float surface) {
    if (surface <= 0.0f) surface = WorldRadius(focus);
    const Vector3 forward = Vector3Subtract(camera.target, camera.position);
    for (auto entity : world.view<Landmark>()) {
        const auto &mark = world.get<Landmark>(entity);
        if (mark.world != focus) continue;
        const Vector3 pos = OnSphere(mark.lat, mark.lon, surface * 1.02f);
        if (Vector3DotProduct(Vector3Subtract(pos, camera.position), forward) <= 0.0f) continue;
        const Vector2 screen = GetWorldToScreen(pos, camera);
        DrawText(mark.name.c_str(), static_cast<int>(screen.x) + 6, static_cast<int>(screen.y) - 6, 16, {245, 236, 220, 255});
    }
}

void DrawLandmarkIcons(const entt::registry &world, const Camera3D &camera, const Session &session, float globe) {
    const Vector3 forward = Vector3Subtract(camera.target, camera.position);
    for (auto entity : world.view<Landmark>()) {
        const auto &mark = world.get<Landmark>(entity);
        if (mark.world != session.focusWorld) continue;
        const Vector3 pos = OnSphere(mark.lat, mark.lon, globe * 1.012f);
        if (Vector3DotProduct(Vector3Subtract(pos, camera.position), forward) <= 0.0f) continue;
        const Vector2 screen = GetWorldToScreen(pos, camera);
        // Half the old sphere. A 4 px floor keeps the outline a triangle at the starting camera.
        const float extent = std::max(4.0f, SphereScreenRadius(camera, pos, globe * 0.008f) * 0.5f);
        DrawLandmarkIcon(screen, extent, entity == session.artefact, LandmarkColor(mark));
    }
}

void DrawPlanet(const entt::registry &world, const Session *session) {
    const int focus = session != nullptr ? session->focusWorld : kWorldMars;
    const float globe = WorldRadius(focus);
    DrawWireGlobe(globe, WorldAt(focus).wire);

    // Orbit view draws screen triangles. The debug camera keeps the spheres.
    if (session == nullptr) {
        for (auto entity : world.view<Landmark>()) {
            const auto &mark = world.get<Landmark>(entity);
            if (mark.world != focus) continue;
            const Vector3 pos = OnSphere(mark.lat, mark.lon, globe * 1.012f);
            DrawSphere(pos, globe * 0.008f, LandmarkColor(mark));
        }
    }

    for (auto entity : world.view<Orbit, Body, Kind>()) {
        if (HomeOf(world, entity) != focus || world.all_of<Transit>(entity)) continue;
        const auto &orbit = world.get<Orbit>(entity);
        const bool selected = session != nullptr && (session->profile == entity || session->controlling == entity);
        Color path = CraftColor(world, entity);
        path.a = selected ? 210 : 70;
        if (orbit.alive || selected) {
            Vector3 previous{};
            for (int i = 0; i <= 48; ++i) {
                Orbit sample = orbit;
                sample.meanAnomaly = static_cast<float>(i) / 48.0f * PI * 2.0f;
                const Vector3 point = OrbitWorld(sample);
                if (i > 0) DrawLine3D(previous, point, path);
                previous = point;
            }
        }
        if (!orbit.alive) continue;
        const Vector3 pos = BodyPosition(world.get<Body>(entity));
        Color color = CraftColor(world, entity);
        color.a = selected ? 220 : 50;
        if (selected) DrawFootprintRing(pos, color, globe);
        DrawLine3D(pos, Vector3Scale(Vector3Normalize(pos), globe * 1.012f), color);
    }

    auto drawRoute = [&](const Route &route, Vector3 from, Color color) {
        Vector3 cursor = from;
        for (std::size_t i = static_cast<std::size_t>(std::max(route.index, 0)); i < route.points.size(); ++i) {
            const Vector3 next = OnSphere(route.points[i].lat, route.points[i].lon, globe * 1.02f);
            DrawSurfaceArc(cursor, next, globe * 1.02f, color);
            DrawSphere(next, globe * 0.004f, color);
            cursor = next;
        }
    };

    for (auto entity : world.view<Body, ActiveOrder>()) {
        if (HomeOf(world, entity) != focus) continue;
        const auto &order = world.get<ActiveOrder>(entity);
        if (order.kind != OrderKind::Move) continue;
        const bool cut = session != nullptr && CutTargets(*session, entity);
        const Route shown = cut ? CutPreview(order.route, session->cutGreen) : order.route;
        if (shown.points.empty()) continue;
        drawRoute(shown, BodyPosition(world.get<Body>(entity)), kRouteActive);
    }
    for (auto entity : world.view<Body, PendingOrder>()) {
        if (HomeOf(world, entity) != focus) continue;
        const auto &pending = world.get<PendingOrder>(entity);
        if (!pending.waiting || pending.kind != OrderKind::Move) continue;
        Vector3 from = BodyPosition(world.get<Body>(entity));
        if (world.all_of<ActiveOrder>(entity)) {
            const auto &order = world.get<ActiveOrder>(entity);
            if (order.kind == OrderKind::Move && !order.route.points.empty()) {
                const bool cut = session != nullptr && CutTargets(*session, entity);
                const Route shown = cut ? CutPreview(order.route, session->cutGreen) : order.route;
                if (!shown.points.empty()) {
                    const Waypoint &tip = shown.points.back();
                    from = OnSphere(tip.lat, tip.lon, globe * 1.02f);
                }
            }
        }
        Route queued = pending.route;
        queued.index = 0;
        drawRoute(queued, from, kRouteUnsent);
    }
}

entt::entity PickDot(const entt::registry &world, Camera3D camera, Vector2 mouse, int focus) {
    entt::entity best = entt::null;
    float bestDistance = 16.0f;
    const Vector3 forward = Vector3Subtract(camera.target, camera.position);
    for (auto entity : world.view<Body, Kind>()) {
        if (HomeOf(world, entity) != focus || world.all_of<Transit>(entity)) continue;
        const Vector3 pos = BodyPosition(world.get<Body>(entity));
        if (Vector3DotProduct(Vector3Subtract(pos, camera.position), forward) <= 0.0f) continue;
        const Vector2 screen = GetWorldToScreen(pos, camera);
        const float distance = Vector2Distance(screen, mouse);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = entity;
        }
    }
    return best;
}

entt::entity PickLandmark(const entt::registry &world, Camera3D camera, Vector2 mouse, int focus, float globe) {
    entt::entity best = entt::null;
    float bestDistance = 12.0f;
    const Vector3 forward = Vector3Subtract(camera.target, camera.position);
    for (auto entity : world.view<Landmark>()) {
        const auto &mark = world.get<Landmark>(entity);
        if (mark.world != focus) continue;
        const Vector3 pos = OnSphere(mark.lat, mark.lon, globe * 1.012f);
        if (Vector3DotProduct(Vector3Subtract(pos, camera.position), forward) <= 0.0f) continue;
        const float distance = Vector2Distance(GetWorldToScreen(pos, camera), mouse);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = entity;
        }
    }
    return best;
}

}  // namespace detail

