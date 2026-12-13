#include "systems.hpp"

#include "chart.hpp"
#include "geo.hpp"
#include "scene.hpp"

#include "raymath.h"
#include "rlgl.h"

#include <GL/gl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

namespace {

Vector3 Forward(float yaw, float pitch) {
    return {std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * -std::cos(yaw)};
}

Vector3 FlatForward(float yaw) { return {std::sin(yaw), 0.0f, -std::cos(yaw)}; }

Vector3 FlatRight(float yaw) { return {std::cos(yaw), 0.0f, std::sin(yaw)}; }

Vector3 SunDirection(double elapsed) {
    const float angle = static_cast<float>(elapsed / balance::kSolSeconds) * 2.0f * PI;
    return Vector3Normalize({std::cos(angle), 0.25f, std::sin(angle)});
}

bool Lit(Vector3 position, Vector3 sun) {
    return Vector3DotProduct(Vector3Normalize(position), sun) > 0.05f;
}

float MarsR() { return static_cast<float>(balance::kMarsRadiusMeters); }

float AtmoFloor() { return static_cast<float>(balance::kMarsRadiusMeters + balance::kAtmosphereMeters); }

float FootprintAngle(float orbitRadius, float surface = 0.0f) {
    if (surface <= 0.0f) surface = MarsR();
    const float ratio = std::clamp(surface / std::max(orbitRadius, surface + 1000.0f), 0.0f, 1.0f);
    return std::acos(ratio) * 0.7f;
}

Vector3 BodyPosition(const Body &body) { return OnSphere(body.lat, body.lon, body.radius); }

KeplerElements Elements(const Orbit &orbit) {
    return {orbit.semiMajor, orbit.eccentricity, orbit.inclination, orbit.raan, orbit.argPerigee, orbit.meanAnomaly};
}

Vector3 OrbitWorld(const Orbit &orbit) { return KeplerPosition(Elements(orbit)); }

Color CraftColor(const entt::registry &world, entt::entity entity) {
    if (world.all_of<Orbit>(entity) && !world.get<Orbit>(entity).alive) return {110, 110, 118, 255};
    return world.get<Kind>(entity).color;
}

float SolsLeft(const Orbit &orbit, float floor) {
    if (!orbit.alive || orbit.decayPerSol <= 0.0f) return -1.0f;
    const float peri = orbit.semiMajor * (1.0f - orbit.eccentricity);
    return (peri - floor) / orbit.decayPerSol;
}

float AtmoFloorOf(const entt::registry &world, entt::entity entity) {
    const WorldDef &home = WorldAt(HomeOf(world, entity));
    return static_cast<float>(home.radius + home.atmosphere);
}

const char *LifeUnit(int home) { return std::string(WorldAt(home).dayName) == "Sol" ? "sols" : "days"; }

const char *ClassName(OrbitClass klass) {
    switch (klass) {
    case OrbitClass::High: return "high";
    case OrbitClass::Molniya: return "molniya";
    case OrbitClass::Low: return "low";
    }
    return "orbit";
}

std::string PassText(float seconds) {
    if (seconds < 0.0f) return "No overhead pass";
    if (seconds >= balance::kSolSeconds) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "Next pass %.1f sols", seconds / balance::kSolSeconds);
        return buf;
    }
    return "Next pass " + std::to_string(static_cast<int>(seconds)) + "s";
}

struct CloseupTune {
    float dist;
    float pitch;
    float lookY;
};

CloseupTune TuneFor(const entt::registry &world, entt::entity craft);

entt::entity OrderTarget(const Session &session) {
    if (session.view == GameView::Control && session.controlling != entt::null) return session.controlling;
    return session.profile;
}

std::string CutPrompt(int count) {
    if (count <= 1) return "Remove the last waypoint. Press space to confirm.";
    return "Remove " + std::to_string(count) + " waypoints. Press space to confirm.";
}

// The staged green cut belongs to the rover in control, or to the open profile after Back.
bool CutTargets(const Session &session, entt::entity entity) {
    if (session.cutGreen <= 0 || entity == entt::null) return false;
    if (session.controlling != entt::null) return entity == session.controlling;
    return entity == session.profile;
}

Route CutPreview(const Route &route, int cut) {
    Route shown = route;
    if (cut <= 0 || shown.points.empty()) return shown;
    const int drop = std::min(cut, static_cast<int>(shown.points.size()));
    shown.points.resize(shown.points.size() - static_cast<std::size_t>(drop));
    return shown;
}

void SelectCraft(const entt::registry &world, Session &session, entt::entity craft, bool satellite) {
    const bool changed = session.profile != craft;
    if (changed) {
        session.draft.points.clear();
        session.draft.index = 0;
        session.orbitEdit = {};
        session.cutGreen = 0;
    }
    session.profile = craft;
    if (session.view == GameView::Control) {
        session.controlling = craft;
        if (changed) {
            const CloseupTune tune = TuneFor(world, craft);
            session.controlDist = tune.dist;
            session.controlPitch = tune.pitch;
        }
    }
    if (satellite) {
        session.tool = ControlTool::ChangeOrbit;
        session.message = session.view == GameView::Control ? "Type an orbit number, then press space to confirm."
                                                            : "Control this satellite to change its orbit.";
    } else {
        session.tool = ControlTool::Route;
        if (!changed && session.cutGreen > 0 && session.view == GameView::Control) {
            session.message = CutPrompt(session.cutGreen);
        } else {
            session.message = session.view == GameView::Control ? "Click the ground to add waypoints. Press space to confirm."
                                                                : "Control this rover to lay a route.";
        }
    }
}

Rectangle CraftRow(int index) { return {8.0f, 76.0f + static_cast<float>(index) * 40.0f, 234.0f, 36.0f}; }

// Local ground is the y = 0 plane. x is east, z is north, y is up.
bool RayGround(Ray ray, Vector3 &hit) {
    if (std::fabs(ray.direction.y) < 1.0e-6f) return false;
    const float t = -ray.position.y / ray.direction.y;
    if (t < 0.0f) return false;
    hit = Vector3Add(ray.position, Vector3Scale(ray.direction, t));
    return true;
}

// The time multiplier climbs this many times per real second, then falls at the
// same rate. The peak is whatever height makes the area under that triangle
// equal the sim wait, so a long wait peaks much higher than a short one.
constexpr float kAccelRampPerSec = 8000.0f;

// A route is yellow once a satellite has uplinked it. Until then it stays red.
// Green is on the craft. Yellow is planned and not confirmed. Red is confirmed and not beamed yet.
constexpr Color kRouteActive{80, 220, 110, 255};
constexpr Color kRoutePlanned{255, 210, 90, 255};
constexpr Color kRouteUnsent{214, 36, 32, 255};

// Multiplier for this frame. `remaining` is sim seconds until the event.
// On the way up it climbs at kAccelRampPerSec. On the way down it is the
// multiplier whose matching ramp still covers exactly the time that is left.
float AccelerateMultiplier(float current, double remaining, float frame) {
    const float alpha = kAccelRampPerSec;
    const float m = std::max(current, 1.0f);
    if (!(remaining > 0.0) || !(alpha > 0.0f)) return 1.0f;
    const double rampDown = (static_cast<double>(m) * m - 1.0) / (2.0 * alpha);
    if (remaining <= rampDown) {
        return std::max(1.0f, static_cast<float>(std::sqrt(2.0 * alpha * remaining + 1.0)));
    }
    const double peak2 = alpha * remaining + (static_cast<double>(m) * m + 1.0) / 2.0;
    const float peak = static_cast<float>(std::sqrt(std::max(1.0, peak2)));
    const float climbed = frame > 0.0f ? m + alpha * frame : m;
    return std::max(1.0f, std::min(peak, climbed));
}

// Just under the top bar, clear of the fleet list and the profile. The wash is larger than this hit target.
Rectangle AccelerateRect() {
    const float width = static_cast<float>(std::max(GetScreenWidth(), 1));
    const float viewLeft = 266.0f;
    const float viewRight = std::max(viewLeft + 220.0f, width - 316.0f);
    const float buttonW = 180.0f;
    const float buttonH = 32.0f;
    float cx = width * 0.30f;
    const float minCx = viewLeft + buttonW * 0.5f;
    const float maxCx = std::max(minCx, viewRight - buttonW * 0.5f);
    cx = std::clamp(cx, minCx, maxCx);
    return {cx - buttonW * 0.5f, 48.0f, buttonW, buttonH};
}

// Elliptical blue wash. Outer alpha is zero, so the shape has no edge.
void DrawFadeWash(float cx, float cy, float radiusX, float radiusY, Color inner) {
    if (radiusX < 1.0f || radiusY < 1.0f) return;
    Color outer = inner;
    outer.a = 0;
    rlDrawRenderBatchActive();
    rlPushMatrix();
    rlTranslatef(cx, cy, 0.0f);
    rlScalef(radiusX / radiusY, 1.0f, 1.0f);
    DrawCircleGradient({0.0f, 0.0f}, radiusY, inner, outer);
    rlDrawRenderBatchActive();
    rlPopMatrix();
}

void DrawAccelerateButton(bool hot) {
    const Rectangle rect = AccelerateRect();
    const bool hover = CheckCollisionPointRec(GetMousePosition(), rect);
    const float cx = rect.x + rect.width * 0.5f;
    const float cy = rect.y + rect.height * 0.5f;
    Color wash{86, 142, 186, 108};
    if (hot) wash = {118, 174, 214, 148};
    else if (hover) wash = {100, 158, 200, 128};
    // Centered a little below the word so the wash fades out before it reaches the top bar.
    DrawFadeWash(cx, cy + 6.0f, rect.width * 0.9f, 28.0f, wash);
    const char *label = hot ? "Accelerating" : "Accelerate";
    const int font = 18;
    const int textW = MeasureText(label, font);
    const int tx = static_cast<int>(cx) - textW / 2;
    const int ty = static_cast<int>(cy) - font / 2;
    DrawText(label, tx, ty, font, hot ? Color{220, 234, 244, 225} : Color{198, 210, 220, 190});
}

bool IsSatellite(const entt::registry &world, entt::entity entity) {
    return world.valid(entity) && world.all_of<Kind>(entity) && world.get<Kind>(entity).kind == CraftKind::Satellite;
}

// Overview and the rover closeup. The satellite closeup stays at 1x.
bool AccelerateView(const entt::registry &world, const Session &session) {
    if (session.view == GameView::Orbit || session.view == GameView::System) return true;
    return session.view == GameView::Control && !IsSatellite(world, session.controlling);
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

void DrawRoverModel(Color color);
void DrawSatelliteModel(Color color);

void DrawCraftMesh(const Model *model, Color color, bool rover) {
    if (model != nullptr) DrawModel(*model, {0.0f, 0.0f, 0.0f}, 1.0f, WHITE);
    else if (rover) DrawRoverModel(color);
    else DrawSatelliteModel(color);
}

void EnterControl(const entt::registry &world, Session &session) {
    if (session.profile == entt::null || !world.valid(session.profile)) {
        session.message = "Select a craft first.";
        return;
    }
    if (world.all_of<Transit>(session.profile)) {
        session.message = "It is still in transit.";
        return;
    }
    const bool satellite = IsSatellite(world, session.profile);
    session.view = GameView::Control;
    session.controlling = session.profile;
    session.tool = satellite ? ControlTool::ChangeOrbit : ControlTool::Route;
    const CloseupTune tune = TuneFor(world, session.profile);
    session.controlDist = tune.dist;
    session.controlPitch = tune.pitch;
    if (satellite) session.message = "Type an orbit number, then press space to confirm.";
    else if (session.cutGreen > 0) session.message = CutPrompt(session.cutGreen);
    else session.message = "Click the ground to add waypoints. Press space to confirm.";
}

const char *OrderName(OrderKind kind) {
    switch (kind) {
    case OrderKind::Move: return "Move";
    case OrderKind::Science: return "Science";
    case OrderKind::Drill: return "Drill";
    case OrderKind::Deploy: return "Seismometer";
    case OrderKind::Recharge: return "Recharge";
    case OrderKind::None: return "Idle";
    }
    return "Idle";
}

std::vector<entt::entity> CraftsOf(const entt::registry &world, int focus) {
    std::vector<entt::entity> crafts;
    for (auto entity : world.view<Kind, Name>()) {
        if (world.all_of<Transit>(entity)) {
            const auto &trip = world.get<Transit>(entity);
            if (trip.from != focus && trip.to != focus) continue;
        } else if (HomeOf(world, entity) != focus) {
            continue;
        }
        crafts.push_back(entity);
    }
    std::sort(crafts.begin(), crafts.end(), [&](entt::entity a, entt::entity b) {
        const auto ka = world.get<Kind>(a).kind;
        const auto kb = world.get<Kind>(b).kind;
        if (ka != kb) return ka == CraftKind::Rover;
        return world.get<Name>(a).text < world.get<Name>(b).text;
    });
    return crafts;
}

entt::entity NearestLandmark(const entt::registry &world, const Body &body, int home) {
    entt::entity best = entt::null;
    float bestAngle = balance::kLandmarkReach;
    const Vector3 at = OnSphere(body.lat, body.lon, 1.0f);
    for (auto entity : world.view<Landmark>()) {
        const auto &mark = world.get<Landmark>(entity);
        if (mark.world != home) continue;
        const float angle = AngularSeparation(at, OnSphere(mark.lat, mark.lon, 1.0f));
        if (angle < bestAngle) {
            bestAngle = angle;
            best = entity;
        }
    }
    return best;
}

bool SatelliteSees(const entt::registry &world, entt::entity satellite, entt::entity rover) {
    if (HomeOf(world, satellite) != HomeOf(world, rover)) return false;
    if (world.all_of<Orbit>(satellite) && !world.get<Orbit>(satellite).alive) return false;
    const auto &stores = world.get<Stores>(satellite);
    if (stores.energy <= 1.0f) return false;
    const auto &satBody = world.get<Body>(satellite);
    const auto &roverBody = world.get<Body>(rover);
    const float surface = WorldRadius(HomeOf(world, satellite));
    return AngularSeparation(BodyPosition(satBody), BodyPosition(roverBody)) < FootprintAngle(satBody.radius, surface);
}

bool RoverInContact(const entt::registry &world, entt::entity rover) {
    for (auto satellite : world.view<Radio, Body>()) {
        if (SatelliteSees(world, satellite, rover)) return true;
    }
    return false;
}

float NextPassSeconds(const entt::registry &world, entt::entity rover) {
    float best = -1.0f;
    const auto &roverBody = world.get<Body>(rover);
    const Vector3 roverPos = BodyPosition(roverBody);
    const int home = HomeOf(world, rover);
    const float surface = WorldRadius(home);
    for (auto satellite : world.view<Orbit, Radio>()) {
        const auto &orbit = world.get<Orbit>(satellite);
        if (!orbit.alive || HomeOf(world, satellite) != home) continue;
        const float period = std::max(orbit.period, 1.0f);
        const float step = std::max(1.0f, period / 90.0f);
        const float meanMotion = (2.0f * PI) / period;
        for (float t = step; t <= period; t += step) {
            Orbit sample = orbit;
            sample.meanAnomaly = orbit.meanAnomaly + meanMotion * t;
            const Vector3 pos = OrbitWorld(sample);
            if (AngularSeparation(pos, roverPos) < FootprintAngle(Vector3Length(pos), surface)) {
                if (best < 0.0f || t < best) best = t;
                break;
            }
        }
    }
    return best;
}

void SyncSatellites(entt::registry &world) {
    for (auto entity : world.view<Orbit, Body>()) {
        const auto &orbit = world.get<Orbit>(entity);
        auto &body = world.get<Body>(entity);
        const Vector3 pos = OrbitWorld(orbit);
        LatLonOf(pos, body.lat, body.lon);
        body.radius = Vector3Length(pos);
    }
}

void SyncPoses(entt::registry &world) {
    for (auto entity : world.view<Body, Pose>()) {
        const auto &body = world.get<Body>(entity);
        world.get<Pose>(entity).position = BodyPosition(body);
    }
}

void DeliverPending(entt::registry &world) {
    for (auto entity : world.view<Kind, PendingOrder, ActiveOrder>()) {
        if (world.get<Kind>(entity).kind != CraftKind::Rover) continue;
        auto &pending = world.get<PendingOrder>(entity);
        if (!pending.waiting || !RoverInContact(world, entity)) continue;
        auto &order = world.get<ActiveOrder>(entity);
        // A queued move extends the route already being driven. Replacing it would
        // drop the points the rover has not reached and start the route over.
        if (pending.kind == OrderKind::Move && order.kind == OrderKind::Move) {
            order.route.points.insert(order.route.points.end(), pending.route.points.begin(), pending.route.points.end());
            pending.waiting = false;
            pending.kind = OrderKind::None;
            pending.route.points.clear();
            pending.route.index = 0;
            continue;
        }
        order.kind = pending.kind;
        order.route = pending.route;
        order.route.index = 0;
        order.remaining = pending.duration;
        order.status = "Order received";
        pending.waiting = false;
        pending.kind = OrderKind::None;
        pending.route.points.clear();
        pending.route.index = 0;
    }
}

// Altitude changes use the same burn rate as a plane slew, turned into meters
// with Mars' radius. Fuel stays on kBurnFuelPerSec. No new balance number.
void StepOrbitAim(Orbit &orbit, ActiveOrder &order, Stores &stores, float dt, Vector3 before, float surface,
                    float atmosphere) {
    const OrbitAim &aim = order.aim;
    if (stores.fuel <= 0.0f) {
        order.kind = OrderKind::None;
        order.aim.set = false;
        order.status = "Stopped: no fuel";
        return;
    }
    const float peri = orbit.semiMajor * (1.0f - orbit.eccentricity);
    const float apo = orbit.semiMajor * (1.0f + orbit.eccentricity);
    const Vector3 fromN = OrbitPlaneNormal(orbit.inclination, orbit.raan);
    Vector3 toN = OrbitPlaneNormal(aim.inclination, aim.raan);
    float planeDot = Vector3DotProduct(fromN, toN);
    // A plane normal and its opposite are the same orbit plane.
    if (planeDot < 0.0f) {
        toN = Vector3Negate(toN);
        planeDot = -planeDot;
    }
    const float plane = std::acos(std::clamp(planeDot, -1.0f, 1.0f));
    const float dArg = WrapPi(aim.argPerigee - orbit.argPerigee);
    const float dPeri = aim.periRadius - peri;
    const float dApo = aim.apoRadius - apo;
    const float planeEps = 1.0e-4f;
    const float argEps = 1.0e-4f;
    const float radiusEps = 500.0f;
    auto finish = [&]() {
        const float sum = aim.periRadius + aim.apoRadius;
        orbit.inclination = aim.inclination;
        orbit.raan = aim.raan;
        orbit.argPerigee = aim.argPerigee;
        orbit.semiMajor = 0.5f * sum;
        orbit.eccentricity = sum > 1.0f ? std::clamp((aim.apoRadius - aim.periRadius) / sum, 0.0f, 0.95f) : 0.0f;
        orbit.meanAnomaly = MeanAnomalyOf(orbit.eccentricity, orbit.inclination, orbit.raan, orbit.argPerigee, before);
        order.kind = OrderKind::None;
        order.aim.set = false;
        order.status = "Orbit set.";
    };
    if (plane < planeEps && std::fabs(dArg) < argEps && std::fabs(dPeri) < radiusEps && std::fabs(dApo) < radiusEps) {
        finish();
        return;
    }
    if (dt <= 0.0f) return;
    const float angRate = balance::kBurnRadPerSec;
    const float radiusRate = angRate * surface;
    const float stepTime = std::min(dt, stores.fuel / balance::kBurnFuelPerSec);
    float used = 0.0f;
    if (plane >= planeEps) used = std::max(used, std::min(stepTime, plane / angRate));
    if (std::fabs(dArg) >= argEps) used = std::max(used, std::min(stepTime, std::fabs(dArg) / angRate));
    if (std::fabs(dPeri) >= radiusEps) used = std::max(used, std::min(stepTime, std::fabs(dPeri) / radiusRate));
    if (std::fabs(dApo) >= radiusEps) used = std::max(used, std::min(stepTime, std::fabs(dApo) / radiusRate));
    if (used <= 0.0f) return;

    if (plane >= planeEps) {
        const float step = std::min(plane, angRate * used);
        const Vector3 desired = toN;
        const float angle = plane;
        if (step > 1.0e-5f && angle > 1.0e-4f) {
            const float s = std::sin(angle);
            const Vector3 normal = Vector3Normalize(Vector3Add(Vector3Scale(fromN, std::sin(angle - step) / s),
                                                               Vector3Scale(desired, std::sin(step) / s)));
            PlaneFromNormal(normal, orbit.inclination, orbit.raan);
        }
    }
    if (std::fabs(dArg) >= argEps) {
        const float step = std::copysign(std::min(std::fabs(dArg), angRate * used), dArg);
        orbit.argPerigee = WrapPi(orbit.argPerigee + step);
    }
    float newPeri = peri;
    float newApo = apo;
    if (std::fabs(dPeri) >= radiusEps) newPeri += std::copysign(std::min(std::fabs(dPeri), radiusRate * used), dPeri);
    if (std::fabs(dApo) >= radiusEps) newApo += std::copysign(std::min(std::fabs(dApo), radiusRate * used), dApo);
    const float floor = surface + atmosphere + 1000.0f;
    if (newPeri < floor) newPeri = floor;
    if (newApo < newPeri + 1000.0f) newApo = newPeri + 1000.0f;
    const float sum = newApo + newPeri;
    orbit.semiMajor = 0.5f * sum;
    orbit.eccentricity = sum > 1.0f ? std::clamp((newApo - newPeri) / sum, 0.0f, 0.95f) : 0.0f;
    orbit.meanAnomaly = MeanAnomalyOf(orbit.eccentricity, orbit.inclination, orbit.raan, orbit.argPerigee, before);
    stores.fuel = std::max(0.0f, stores.fuel - balance::kBurnFuelPerSec * used);
    order.status = stores.fuel <= 0.0f ? "Stopped: no fuel" : "Adjusting orbit";
    if (stores.fuel <= 0.0f) {
        order.kind = OrderKind::None;
        order.aim.set = false;
    }
}

void AdvanceSatellite(entt::registry &world, float dt) {
    for (auto entity : world.view<Orbit, ActiveOrder, Stores>()) {
        auto &orbit = world.get<Orbit>(entity);
        auto &order = world.get<ActiveOrder>(entity);
        auto &stores = world.get<Stores>(entity);
        if (!orbit.alive) {
            if (order.kind != OrderKind::None) {
                order.kind = OrderKind::None;
                order.status = "Decayed";
            }
            continue;
        }

        const int home = HomeOf(world, entity);
        const float surface = WorldRadius(home);
        const float atmo = surface + static_cast<float>(WorldAt(home).atmosphere);
        if (orbit.decayPerSol > 0.0f && dt > 0.0f) {
            orbit.semiMajor -= orbit.decayPerSol * static_cast<float>(dt / WorldAt(home).daySeconds);
            const float peri = orbit.semiMajor * (1.0f - orbit.eccentricity);
            if (peri <= atmo) {
                orbit.alive = false;
                const float keep = std::max(0.05f, 1.0f - orbit.eccentricity);
                orbit.semiMajor = atmo / keep;
                order.kind = OrderKind::None;
                order.status = "Decayed";
                continue;
            }
        }

        const Vector3 before = OrbitWorld(orbit);
        if (order.kind == OrderKind::Move && order.aim.set) {
            StepOrbitAim(orbit, order, stores, dt, before, surface, static_cast<float>(WorldAt(home).atmosphere));
        } else if (order.kind == OrderKind::Move && stores.fuel > 0.0f &&
            order.route.index < static_cast<int>(order.route.points.size())) {
            const Waypoint target = order.route.points[static_cast<std::size_t>(order.route.index)];
            const Vector3 goal = OnSphere(target.lat, target.lon, 1.0f);
            Vector3 desired = Vector3CrossProduct(before, goal);
            if (Vector3Length(desired) > 1.0e-4f) {
                desired = Vector3Normalize(desired);
                Vector3 normal = OrbitPlaneNormal(orbit.inclination, orbit.raan);
                if (Vector3DotProduct(normal, desired) < 0.0f) desired = Vector3Negate(desired);
                const float angle = std::acos(std::clamp(Vector3DotProduct(normal, desired), -1.0f, 1.0f));
                const float step = std::min(angle, balance::kBurnRadPerSec * dt);
                if (step > 1.0e-5f && angle > 1.0e-4f) {
                    const float s = std::sin(angle);
                    normal = Vector3Normalize(Vector3Add(Vector3Scale(normal, std::sin(angle - step) / s),
                                                        Vector3Scale(desired, std::sin(step) / s)));
                    PlaneFromNormal(normal, orbit.inclination, orbit.raan);
                    orbit.meanAnomaly = MeanAnomalyOf(orbit.eccentricity, orbit.inclination, orbit.raan, orbit.argPerigee, before);
                    stores.fuel = std::max(0.0f, stores.fuel - balance::kBurnFuelPerSec * (step / balance::kBurnRadPerSec));
                    order.status = "Adjusting orbit";
                }
            }
            const Vector3 sub = OrbitWorld(orbit);
            if (AngularSeparation(sub, goal) < FootprintAngle(std::max(Vector3Length(sub), surface + 1000.0f), surface) * 0.55f) {
                order.route.index += 1;
                if (order.route.index >= static_cast<int>(order.route.points.size())) {
                    order.kind = OrderKind::None;
                    order.status = "Pass aligned";
                }
            }
        } else if (order.kind == OrderKind::Move && stores.fuel <= 0.0f) {
            order.kind = OrderKind::None;
            order.status = "Stopped: no fuel";
        }

        const double motion = KeplerMeanMotion(orbit.semiMajor, WorldAt(home).mu);
        orbit.period = static_cast<float>(6.283185307179586 / motion);
        orbit.meanAnomaly += static_cast<float>(motion * static_cast<double>(dt));
    }
}

void DriveRovers(entt::registry &world, float dt) {
    for (auto entity : world.view<Kind, Body, Stores, ActiveOrder>()) {
        if (world.get<Kind>(entity).kind != CraftKind::Rover) continue;
        auto &order = world.get<ActiveOrder>(entity);
        if (order.kind != OrderKind::Move) continue;
        auto &body = world.get<Body>(entity);
        auto &stores = world.get<Stores>(entity);
        float left = std::max(0.0f, dt);
        for (int guard = 0; guard < 16 && left > 1.0e-5f && order.kind == OrderKind::Move; ++guard) {
            if (order.route.index >= static_cast<int>(order.route.points.size())) {
                order.kind = OrderKind::None;
                order.status = "Arrived";
                break;
            }
            if (stores.fuel <= 0.0f) {
                order.kind = OrderKind::None;
                order.status = "Stopped: no fuel";
                break;
            }
            if (stores.energy <= 0.0f) {
                order.kind = OrderKind::None;
                order.status = "Stopped: no energy";
                break;
            }
            const Waypoint target = order.route.points[static_cast<std::size_t>(order.route.index)];
            const float before = AngularSeparation(OnSphere(body.lat, body.lon, 1.0f), OnSphere(target.lat, target.lon, 1.0f));
            const double omega = balance::kDriveMetersPerSec / static_cast<double>(WorldRadius(HomeOf(world, entity)));
            const float leg = omega > 0.0 ? static_cast<float>(before / omega) : left;
            const float step = std::min(left, std::max(leg, 0.0f));
            bool arrived = false;
            StepToward(body.lat, body.lon, target.lat, target.lon, static_cast<float>(omega * step), body.lat, body.lon, arrived);
            const float spent = arrived ? static_cast<float>(before / omega) : step;
            stores.fuel = std::max(0.0f, stores.fuel - balance::kDriveFuelPerSec * spent);
            stores.energy = std::max(0.0f, stores.energy - balance::kDriveEnergyPerSec * spent);
            order.status = "Driving";
            left -= std::max(spent, 0.0f);
            if (!arrived) break;
            order.route.index += 1;
            if (order.route.index >= static_cast<int>(order.route.points.size())) {
                order.kind = OrderKind::None;
                order.status = "Arrived";
            }
            if (spent <= 1.0e-6f) break;
        }
    }
}

void WorkRovers(entt::registry &world, float dt) {
    for (auto entity : world.view<Kind, Body, Stores, ActiveOrder, Cargo>()) {
        if (world.get<Kind>(entity).kind != CraftKind::Rover) continue;
        auto &order = world.get<ActiveOrder>(entity);
        if (order.kind != OrderKind::Science && order.kind != OrderKind::Drill && order.kind != OrderKind::Deploy) continue;
        auto &stores = world.get<Stores>(entity);
        auto &cargo = world.get<Cargo>(entity);
        const entt::entity markEntity = NearestLandmark(world, world.get<Body>(entity), HomeOf(world, entity));
        if (markEntity == entt::null) {
            order.kind = OrderKind::None;
            order.status = "Not at a landmark";
            continue;
        }
        auto &mark = world.get<Landmark>(markEntity);
        if (stores.fuel <= 0.0f) {
            order.kind = OrderKind::None;
            order.status = "Stopped: no fuel";
            continue;
        }
        if (stores.energy <= 0.0f) {
            order.kind = OrderKind::None;
            order.status = "Stopped: no energy";
            continue;
        }
        float fuelRate = balance::kScienceFuel;
        float energyRate = balance::kScienceEnergy;
        float yield = balance::kScienceYield;
        if (order.kind == OrderKind::Drill) {
            fuelRate = balance::kDrillFuel;
            energyRate = balance::kDrillEnergy;
            yield = balance::kDrillYield;
        } else if (order.kind == OrderKind::Deploy) {
            fuelRate = balance::kDeployFuel;
            energyRate = balance::kDeployEnergy;
            yield = balance::kDeployYield;
        }
        const float step = std::min(dt, std::max(0.0f, order.remaining));
        order.remaining -= step;
        stores.fuel = std::max(0.0f, stores.fuel - fuelRate * step);
        stores.energy = std::max(0.0f, stores.energy - energyRate * step);
        order.status = OrderName(order.kind);
        if (order.remaining > 0.0f) continue;
        cargo.science = std::min(cargo.capacity, cargo.science + yield);
        if (order.kind == OrderKind::Science) mark.surveyed = true;
        if (order.kind == OrderKind::Drill) mark.drilled = true;
        if (order.kind == OrderKind::Deploy) mark.hasSeismometer = true;
        order.kind = OrderKind::None;
        order.status = "Science stored";
    }
}

void RechargeCraft(entt::registry &world, Vector3 sun) {
    for (auto entity : world.view<ActiveOrder, Stores, Body, Generator>()) {
        auto &order = world.get<ActiveOrder>(entity);
        if (order.kind != OrderKind::Recharge) continue;
        const auto &body = world.get<Body>(entity);
        const auto &generator = world.get<Generator>(entity);
        const bool producing = !generator.needsSun || Lit(BodyPosition(body), sun);
        auto &stores = world.get<Stores>(entity);
        if (stores.energy >= stores.energyMax - 0.1f) {
            order.kind = OrderKind::None;
            order.status = "Charged";
        } else if (!producing) {
            order.status = "Waiting for sun";
        } else {
            order.status = "Recharging";
        }
    }
}

// 1 when new. Falls toward a floor, and each sol takes less off than the one before.
float SourceFraction(bool solar, double ageSeconds) {
    if (!(ageSeconds > 0.0)) return 1.0f;
    const double tau = solar ? balance::kSolarTau : balance::kRtgTau;
    const double floor = solar ? balance::kSolarFloor : balance::kRtgFloor;
    const double life = std::exp(-ageSeconds / tau);
    return static_cast<float>(floor + (1.0 - floor) * life);
}

float SourceOutput(const Generator &generator, double elapsed) {
    return generator.watts * SourceFraction(generator.needsSun, elapsed - generator.born);
}

float HotelDraw(const entt::registry &world, entt::entity entity) {
    if (!world.all_of<Kind>(entity)) return 0.0f;
    const bool satellite = world.get<Kind>(entity).kind == CraftKind::Satellite;
    return satellite ? balance::kHotelSat : balance::kHotel;
}

void GeneratePower(entt::registry &world, Vector3 sun, float dt, double elapsed) {
    for (auto entity : world.view<Generator, Stores, Body>()) {
        const auto &generator = world.get<Generator>(entity);
        const auto &body = world.get<Body>(entity);
        const bool producing = !generator.needsSun || Lit(BodyPosition(body), sun);
        const float supply = producing ? SourceOutput(generator, elapsed) : 0.0f;
        auto &stores = world.get<Stores>(entity);
        const float delta = (supply - HotelDraw(world, entity)) * dt;
        stores.energy = std::clamp(stores.energy + delta, 0.0f, stores.energyMax);
    }
}

double RouteDriveSeconds(float lat, float lon, const std::vector<Waypoint> &points, int index, double surface = balance::kMarsRadiusMeters) {
    const double omega = balance::kDriveMetersPerSec / surface;
    if (!(omega > 0.0)) return 0.0;
    double seconds = 0.0;
    for (int i = std::max(0, index); i < static_cast<int>(points.size()); ++i) {
        const Waypoint &point = points[static_cast<std::size_t>(i)];
        const float angle = AngularSeparation(OnSphere(lat, lon, 1.0f), OnSphere(point.lat, point.lon, 1.0f));
        seconds += static_cast<double>(angle) / omega;
        lat = point.lat;
        lon = point.lon;
    }
    return seconds;
}

void ConsiderEvent(double &best, bool &any, double seconds) {
    if (!(seconds > 0.25) || seconds > 1.0e11) return;
    if (!any || seconds < best) {
        best = seconds;
        any = true;
    }
}

float ProducingWatts(const entt::registry &world, entt::entity entity, Vector3 sun, double elapsed) {
    if (!world.all_of<Generator, Body>(entity)) return 0.0f;
    const auto &generator = world.get<Generator>(entity);
    if (generator.needsSun && !Lit(BodyPosition(world.get<Body>(entity)), sun)) return 0.0f;
    return std::max(0.0f, SourceOutput(generator, elapsed));
}

// Sim seconds until the burn reaches the typed orbit, or the tank runs out.
double BurnSeconds(const Orbit &orbit, const ActiveOrder &order, float fuel, float surface = 0.0f) {
    if (!order.aim.set || fuel <= 0.0f || !orbit.alive) return -1.0;
    const OrbitAim &aim = order.aim;
    const float peri = orbit.semiMajor * (1.0f - orbit.eccentricity);
    const float apo = orbit.semiMajor * (1.0f + orbit.eccentricity);
    Vector3 toN = OrbitPlaneNormal(aim.inclination, aim.raan);
    const Vector3 fromN = OrbitPlaneNormal(orbit.inclination, orbit.raan);
    float planeDot = Vector3DotProduct(fromN, toN);
    if (planeDot < 0.0f) planeDot = -planeDot;
    const float plane = std::acos(std::clamp(planeDot, -1.0f, 1.0f));
    const float dArg = std::fabs(WrapPi(aim.argPerigee - orbit.argPerigee));
    const float dPeri = std::fabs(aim.periRadius - peri);
    const float dApo = std::fabs(aim.apoRadius - apo);
    const float angRate = balance::kBurnRadPerSec;
    if (surface <= 0.0f) surface = MarsR();
    const float radiusRate = angRate * surface;
    double burn = 0.0;
    if (plane >= 1.0e-4f && angRate > 0.0f) burn = std::max(burn, static_cast<double>(plane / angRate));
    if (dArg >= 1.0e-4f && angRate > 0.0f) burn = std::max(burn, static_cast<double>(dArg / angRate));
    if (dPeri >= 500.0f && radiusRate > 0.0f) burn = std::max(burn, static_cast<double>(dPeri / radiusRate));
    if (dApo >= 500.0f && radiusRate > 0.0f) burn = std::max(burn, static_cast<double>(dApo / radiusRate));
    if (burn <= 0.0) return -1.0;
    return std::min(burn, static_cast<double>(fuel) / balance::kBurnFuelPerSec);
}

double TankSeconds(float fuel, float energy, float fuelRate, float energyRate, float generated) {
    double limit = 1.0e12;
    if (fuelRate > 1.0e-8f) limit = std::min(limit, static_cast<double>(std::max(0.0f, fuel)) / fuelRate);
    const float net = energyRate - generated;
    if (net > 1.0e-6f) limit = std::min(limit, static_cast<double>(std::max(0.0f, energy)) / net);
    return limit;
}

// Soonest of: a burn reaching its orbit, a rover finishing a task or its route,
// a recharge filling the battery, or a working craft emptying a tank.
std::optional<double> NextEventSeconds(const entt::registry &world, const Clock &clock) {
    const Vector3 sun = SunDirection(clock.elapsed);
    double best = 0.0;
    bool any = false;
    for (auto entity : world.view<Kind, Stores, ActiveOrder>()) {
        const auto &order = world.get<ActiveOrder>(entity);
        const auto &stores = world.get<Stores>(entity);
        const bool rover = world.get<Kind>(entity).kind == CraftKind::Rover;
        if (!rover) {
            if (world.all_of<Orbit>(entity)) {
                ConsiderEvent(best, any, BurnSeconds(world.get<Orbit>(entity), order, stores.fuel, WorldRadius(HomeOf(world, entity))));
            }
            continue;
        }
        if (!world.all_of<Body>(entity)) continue;
        if (stores.fuel <= 0.0f || stores.energy <= 0.0f) continue;
        const auto &body = world.get<Body>(entity);
        const float gen = ProducingWatts(world, entity, sun, clock.elapsed) - HotelDraw(world, entity);
        const bool contact = RoverInContact(world, entity);
        const PendingOrder *pending = world.all_of<PendingOrder>(entity) ? &world.get<PendingOrder>(entity) : nullptr;
        const bool pendingMove = pending != nullptr && pending->waiting && pending->kind == OrderKind::Move && !pending->route.points.empty();
        const bool pendingWork = pending != nullptr && pending->waiting &&
                                 (pending->kind == OrderKind::Science || pending->kind == OrderKind::Drill || pending->kind == OrderKind::Deploy);

        if (order.kind == OrderKind::Move) {
            const double surface = WorldRadius(HomeOf(world, entity));
            double drive = RouteDriveSeconds(body.lat, body.lon, order.route.points, order.route.index, surface);
            double extra = 0.0;
            if (pendingMove) {
                float lat = body.lat;
                float lon = body.lon;
                if (!order.route.points.empty()) {
                    lat = order.route.points.back().lat;
                    lon = order.route.points.back().lon;
                }
                const double tail = RouteDriveSeconds(lat, lon, pending->route.points, 0, surface);
                if (contact) {
                    extra = tail;
                } else {
                    const float pass = NextPassSeconds(world, entity);
                    if (pass > 0.0f) extra = std::max(0.0, static_cast<double>(pass) - drive) + tail;
                }
            }
            const double travel = drive + extra;
            const double tanks = TankSeconds(stores.fuel, stores.energy, balance::kDriveFuelPerSec, balance::kDriveEnergyPerSec, gen);
            ConsiderEvent(best, any, std::min(travel, tanks));
        } else if (order.kind == OrderKind::Science || order.kind == OrderKind::Drill || order.kind == OrderKind::Deploy) {
            float fuelRate = balance::kScienceFuel;
            float energyRate = balance::kScienceEnergy;
            if (order.kind == OrderKind::Drill) {
                fuelRate = balance::kDrillFuel;
                energyRate = balance::kDrillEnergy;
            } else if (order.kind == OrderKind::Deploy) {
                fuelRate = balance::kDeployFuel;
                energyRate = balance::kDeployEnergy;
            }
            const double work = std::max(0.0, static_cast<double>(order.remaining));
            ConsiderEvent(best, any, std::min(work, TankSeconds(stores.fuel, stores.energy, fuelRate, energyRate, gen)));
        } else if (order.kind == OrderKind::Recharge) {
            if (gen > 0.0f) {
                const double need = static_cast<double>(stores.energyMax - stores.energy);
                if (need > 0.2) ConsiderEvent(best, any, need / gen);
            }
        } else if (pendingMove || pendingWork) {
            const float pass = contact ? 0.0f : NextPassSeconds(world, entity);
            if (!contact && !(pass > 0.0f)) continue;
            double after = static_cast<double>(pass);
            if (pendingMove) {
                const double drive = RouteDriveSeconds(body.lat, body.lon, pending->route.points, 0, WorldRadius(HomeOf(world, entity)));
                const double tanks = TankSeconds(stores.fuel, stores.energy, balance::kDriveFuelPerSec, balance::kDriveEnergyPerSec, gen);
                after += std::min(drive, tanks);
            } else {
                after += std::max(0.0, static_cast<double>(pending->duration));
            }
            ConsiderEvent(best, any, after);
        }
    }
    for (auto entity : world.view<Transit>()) {
        const double left = world.get<Transit>(entity).arrive - clock.elapsed;
        ConsiderEvent(best, any, left);
    }
    if (!any) return std::nullopt;
    return best;
}

struct OrderWatch {
    entt::entity entity{entt::null};
    OrderKind kind{OrderKind::None};
    bool aim{false};
    float fuel{0.0f};
    float energy{0.0f};
};

std::vector<OrderWatch> WatchOrders(const entt::registry &world) {
    std::vector<OrderWatch> rows;
    for (auto entity : world.view<Kind, Stores, ActiveOrder>()) {
        const auto &order = world.get<ActiveOrder>(entity);
        const auto &stores = world.get<Stores>(entity);
        rows.push_back(OrderWatch{entity, order.kind, order.aim.set, stores.fuel, stores.energy});
    }
    return rows;
}

bool WatchedEvent(const entt::registry &world, const std::vector<OrderWatch> &before) {
    for (const OrderWatch &row : before) {
        if (!world.valid(row.entity) || !world.all_of<ActiveOrder, Stores>(row.entity)) continue;
        const auto &order = world.get<ActiveOrder>(row.entity);
        const auto &stores = world.get<Stores>(row.entity);
        const bool busy = row.kind == OrderKind::Move || row.kind == OrderKind::Science || row.kind == OrderKind::Drill ||
                          row.kind == OrderKind::Deploy || row.kind == OrderKind::Recharge;
        if (busy && order.kind == OrderKind::None) return true;
        if (row.aim && !order.aim.set) return true;
        if (busy && row.fuel > 0.5f && stores.fuel <= 0.05f) return true;
        if (busy && row.energy > 0.5f && stores.energy <= 0.05f) return true;
    }
    return false;
}

void DrainRadios(entt::registry &world, float dt) {
    for (auto satellite : world.view<Radio, Stores, Body>()) {
        bool talking = false;
        for (auto rover : world.view<Kind, Body>()) {
            if (world.get<Kind>(rover).kind != CraftKind::Rover) continue;
            if (SatelliteSees(world, satellite, rover)) talking = true;
        }
        if (!talking) continue;
        auto &stores = world.get<Stores>(satellite);
        stores.energy = std::max(0.0f, stores.energy - world.get<Radio>(satellite).watts * dt);
    }
}

struct Layout {
    Rectangle top{};
    Rectangle list{};
    Rectangle profile{};
    Rectangle tools{};
};

Layout BuildLayout(int width, int height, GameView view, bool profileOpen, bool showTools) {
    Layout layout;
    layout.top = {0.0f, 0.0f, static_cast<float>(width), 40.0f};
    layout.list = {0.0f, 40.0f, 250.0f, static_cast<float>(height) - 40.0f};
    // The orbit list needs a taller card. Keep it above the rover control bar.
    const bool tools = showTools && view == GameView::Control;
    const float toolsReserve = tools ? 96.0f : 8.0f;
    const float profileRoom = static_cast<float>(height) - 48.0f - toolsReserve;
    const float profileHeight = std::clamp(profileRoom, 280.0f, 520.0f);
    layout.profile = {static_cast<float>(width) - 300.0f, 48.0f, 284.0f, profileHeight};
    const float toolsHeight = tools ? 80.0f : 0.0f;
    const float toolsWidth = profileOpen ? static_cast<float>(width) - 250.0f - 308.0f
                                         : static_cast<float>(width) - 258.0f;
    layout.tools = {250.0f, static_cast<float>(height) - toolsHeight - 8.0f, std::max(0.0f, toolsWidth), toolsHeight};
    return layout;
}

struct CenterConfirm {
    Rectangle block{};
    Rectangle clear{};
    int textX{0};
    int textY{0};
    int font{28};
};

bool ShowRouteConfirm(const entt::registry &world, const Session &session) {
    if (session.view != GameView::Control || session.draft.points.empty()) return false;
    return !IsSatellite(world, session.controlling);
}

bool ShowCutConfirm(const entt::registry &world, const Session &session) {
    if (session.cutGreen <= 0 || session.view == GameView::Debug) return false;
    if (session.view == GameView::Control && !session.draft.points.empty()) return false;
    const entt::entity craft = session.controlling != entt::null ? session.controlling : session.profile;
    if (!world.valid(craft) || !world.all_of<Kind>(craft)) return false;
    return world.get<Kind>(craft).kind == CraftKind::Rover;
}

bool ShowOrbitConfirm(const entt::registry &world, const Session &session) {
    if (session.view != GameView::Control) return false;
    bool dirty = false;
    for (bool flag : session.orbitEdit.dirty) dirty = dirty || flag;
    if (!dirty || !world.valid(session.profile) || !world.all_of<Orbit>(session.profile)) return false;
    return world.get<Orbit>(session.profile).alive;
}

CenterConfirm MakeCenterConfirm(int width, int height) {
    const char *label = "press space to confirm";
    const int font = 28;
    const int textW = MeasureText(label, font);
    const float buttonW = 140.0f;
    const float buttonH = 36.0f;
    const float gap = 8.0f;
    const float blockH = static_cast<float>(font) + gap + buttonH;
    const float top = (static_cast<float>(height) - blockH) * 0.5f;
    CenterConfirm ui;
    ui.font = font;
    ui.textX = (width - textW) / 2;
    ui.textY = static_cast<int>(top);
    ui.clear = {(static_cast<float>(width) - buttonW) * 0.5f, top + static_cast<float>(font) + gap, buttonW, buttonH};
    const float left = std::min(static_cast<float>(ui.textX), ui.clear.x) - 12.0f;
    const float right = std::max(static_cast<float>(ui.textX) + static_cast<float>(textW), ui.clear.x + buttonW) + 12.0f;
    ui.block = {left, top - 8.0f, right - left, blockH + 16.0f};
    return ui;
}

bool SatelliteControl(const entt::registry &world, const Session &session) {
    return session.view == GameView::Control && IsSatellite(world, session.controlling);
}

Rectangle ProfileButton(const Layout &layout, float fromBottom) {
    return {layout.profile.x + 12.0f, layout.profile.y + layout.profile.height - fromBottom, 250.0f, 32.0f};
}

// Bottom-right corner of the satellite closeup. The profile ends well above this.
Rectangle BackCorner(int width, int height) {
    return {static_cast<float>(width) - 168.0f, static_cast<float>(height) - 60.0f, 152.0f, 44.0f};
}

void LeaveControl(Session &session, Clock &clock) {
    session.view = GameView::Orbit;
    session.controlling = entt::null;
    clock.accelerating = false;
    clock.scale = 1.0f;
    session.message = "Select a craft, then Control.";
}

void DrawBackButton(int width, int height) {
    const Rectangle rect = BackCorner(width, height);
    const bool hover = CheckCollisionPointRec(GetMousePosition(), rect);
    DrawRectangleRec(rect, hover ? Color{110, 214, 132, 255} : Color{58, 158, 86, 255});
    DrawRectangleLinesEx(rect, 2.0f, {186, 245, 198, 255});
    const char *label = "Back";
    const int font = 22;
    const int textW = MeasureText(label, font);
    DrawText(label, static_cast<int>(rect.x) + (static_cast<int>(rect.width) - textW) / 2, static_cast<int>(rect.y) + 11,
             font, {10, 32, 16, 255});
}

bool Button(Rectangle rect, const char *label, bool hot);

// Green sentence plus the Confirm button, inside the profile card.
void DrawProfileConfirm(const Layout &layout) {
    const char *label = "press space to confirm";
    int font = 16;
    while (font > 12 && MeasureText(label, font) > 250) --font;
    const int textW = MeasureText(label, font);
    const int x = static_cast<int>(layout.profile.x) + (static_cast<int>(layout.profile.width) - textW) / 2;
    const int y = static_cast<int>(layout.profile.y + layout.profile.height) - 116;
    DrawText(label, x + 1, y + 1, font, {8, 28, 14, 230});
    DrawText(label, x, y, font, {72, 220, 104, 255});
    Button(ProfileButton(layout, 86.0f), "Confirm", false);
}

bool OverUi(const Layout &layout, const Session &session, const entt::registry &world, Vector2 mouse, int width, int height) {
    if (AccelerateView(world, session) && CheckCollisionPointRec(mouse, AccelerateRect())) return true;
    if (CheckCollisionPointRec(mouse, layout.top)) return true;
    if (CheckCollisionPointRec(mouse, layout.list)) return true;
    if (session.profile != entt::null && CheckCollisionPointRec(mouse, layout.profile)) return true;
    if (layout.tools.height > 0.0f && CheckCollisionPointRec(mouse, layout.tools)) return true;
    if (SatelliteControl(world, session) && CheckCollisionPointRec(mouse, BackCorner(width, height))) return true;
    if ((ShowRouteConfirm(world, session) || ShowCutConfirm(world, session) || ShowOrbitConfirm(world, session)) &&
        CheckCollisionPointRec(mouse, MakeCenterConfirm(width, height).block)) {
        return true;
    }
    return false;
}

std::string FormatClock(float scale) {
    if (scale < 1.05f) return "1x";
    char buf[32];
    if (scale < 10.0f) {
        std::snprintf(buf, sizeof(buf), "%.1fx", scale);
        return buf;
    }
    const long rounded = std::lround(scale);
    if (rounded < 1000) {
        std::snprintf(buf, sizeof(buf), "%ldx", rounded);
        return buf;
    }
    std::string digits = std::to_string(rounded);
    std::string grouped;
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && (digits.size() - i) % 3 == 0) grouped.push_back(',');
        grouped.push_back(digits[i]);
    }
    return grouped + "x";
}

struct OrderBar {
    Rectangle science{};
    Rectangle drill{};
    Rectangle seismo{};
    Rectangle charge{};
    Rectangle view{};
};

OrderBar MakeOrderBar(const Layout &layout) {
    OrderBar bar;
    const float y = layout.tools.y + 36.0f;
    bar.science = {layout.tools.x + 12.0f, y, 86.0f, 34.0f};
    bar.drill = {layout.tools.x + 104.0f, y, 74.0f, 34.0f};
    bar.seismo = {layout.tools.x + 184.0f, y, 86.0f, 34.0f};
    bar.charge = {layout.tools.x + 276.0f, y, 80.0f, 34.0f};
    bar.view = {layout.tools.x + 364.0f, y, 108.0f, 34.0f};
    return bar;
}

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

// Overview satellite card sits beside the dot. Rovers and the closeup keep the corner card.
void AnchorSatelliteCard(const entt::registry &world, const Session &session, Camera3D camera, Layout &layout, int width,
                         int height) {
    if (session.view != GameView::Orbit || !IsSatellite(world, session.profile) || !world.all_of<Body>(session.profile)) return;
    const float cardW = 284.0f;
    const float cardH = 360.0f;
    const Vector3 pos = BodyPosition(world.get<Body>(session.profile));
    const Vector3 forward = Vector3Subtract(camera.target, camera.position);
    const bool behind = Vector3DotProduct(Vector3Subtract(pos, camera.position), forward) <= 0.0f;
    if (behind) {
        layout.profile = {static_cast<float>(width) - 300.0f, 48.0f, cardW, cardH};
        return;
    }
    const Vector2 screen = GetWorldToScreen(pos, camera);
    const float gap = 22.0f;
    const float margin = 8.0f;
    const float listEdge = 258.0f;
    const float rightX = screen.x + gap;
    const float leftX = screen.x - gap - cardW;
    const float maxX = static_cast<float>(width) - margin - cardW;
    const auto fits = [&](float x) { return x >= listEdge && x <= maxX; };
    float x = rightX;
    if (!fits(rightX) && fits(leftX)) x = leftX;
    else if (!fits(rightX)) x = std::clamp(rightX, std::min(listEdge, std::max(margin, maxX)), std::max(listEdge, maxX));
    const float maxY = static_cast<float>(height) - margin - cardH;
    const float minY = maxY >= 48.0f ? 48.0f : margin;
    const float y = std::clamp(screen.y - cardH * 0.5f, minY, std::max(minY, maxY));
    layout.profile = {x, y, cardW, cardH};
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

Camera3D MakeFlyCamera(const entt::registry &world) {
    Camera3D camera{};
    const float pullback = static_cast<float>(balance::kMarsRadiusMeters * 4.0);
    camera.position = {0.0f, pullback * 0.35f, pullback};
    camera.target = {0.0f, 0.0f, 0.0f};
    camera.up = {0.0f, 1.0f, 0.0f};
    camera.fovy = 55.0f;
    camera.projection = CAMERA_PERSPECTIVE;
    for (auto entity : world.view<Pose, FlyControl, CameraRig>()) {
        const auto &transform = world.get<Pose>(entity);
        const auto &fly = world.get<FlyControl>(entity);
        const auto &rig = world.get<CameraRig>(entity);
        camera.position = transform.position;
        camera.target = Vector3Add(transform.position, Forward(fly.yaw, fly.pitch));
        camera.fovy = rig.fovy;
        break;
    }
    return camera;
}

void DrawBar(int x, int y, int width, float fraction, Color fill) {
    DrawRectangle(x, y, width, 10, {18, 20, 24, 255});
    const int filled = static_cast<int>(static_cast<float>(width) * std::clamp(fraction, 0.0f, 1.0f));
    DrawRectangle(x, y, filled, 10, fill);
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

void DrawScreenLabels(const entt::registry &world, Camera3D camera, int focus = kWorldMars, float surface = 0.0f) {
    if (surface <= 0.0f) surface = MarsR();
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

void DrawPlanet(const entt::registry &world, const Session *session) {
    const int focus = session != nullptr ? session->focusWorld : kWorldMars;
    const float globe = WorldRadius(focus);
    DrawWireGlobe(globe, WorldAt(focus).wire);

    for (auto entity : world.view<Landmark>()) {
        const auto &mark = world.get<Landmark>(entity);
        if (mark.world != focus) continue;
        Color color{214, 176, 130, 255};
        if (mark.hasSeismometer) color = {230, 220, 140, 255};
        else if (mark.drilled) color = {120, 90, 70, 255};
        else if (mark.surveyed) color = {170, 190, 160, 255};
        const Vector3 pos = OnSphere(mark.lat, mark.lon, globe * 1.012f);
        DrawSphere(pos, globe * 0.008f, color);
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

struct LocalPoint {
    float east;
    float up;
    float north;
};

LocalPoint PlaceOf(const Body &origin, float lat, float lon, double pointRadius) {
    double east = 0.0;
    double up = 0.0;
    double north = 0.0;
    LocalMeters(origin.lat, origin.lon, origin.radius, OnSphereD(lat, lon, pointRadius), east, up, north);
    return {static_cast<float>(east), static_cast<float>(up), static_cast<float>(north)};
}

struct HoverLabel {
    Vector3 at;
    std::string text;
};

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

struct RouteCursor {
    Vector3 at{0.0f, 0.35f, 0.0f};
    bool onPlane{true};
};

// Last point of this route that still sits on the visible plain. The next piece of
// the same queue starts here, so a later click does not draw a second line from the rover.
RouteCursor WalkCursor(const Body &body, const Route &route, float reach, RouteCursor cursor) {
    const int begin = std::max(route.index, 0);
    for (int i = begin; i < static_cast<int>(route.points.size()); ++i) {
        const Waypoint point = route.points[static_cast<std::size_t>(i)];
        const LocalPoint local = PlaceOf(body, point.lat, point.lon, balance::kMarsRadiusMeters);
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
    const LocalPoint local = PlaceOf(body, point.lat, point.lon, balance::kMarsRadiusMeters);
    if (std::fabs(local.east) < 0.05f && std::fabs(local.north) < 0.05f) return 0.0f;
    return std::atan2(local.east, local.north);
}

struct RouteMark {
    Vector3 at;
    Color color;
};

void DrawLocalRoute(const Body &body, const Route &route, Color color, float reach, float arrowLen,
                    std::vector<HoverLabel> &labels, std::vector<RouteMark> &marks, Vector3 cursor, bool cursorOnPlane) {
    for (std::size_t i = static_cast<std::size_t>(std::max(route.index, 0)); i < route.points.size(); ++i) {
        const Waypoint point = route.points[i];
        const LocalPoint local = PlaceOf(body, point.lat, point.lon, balance::kMarsRadiusMeters);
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
    const LocalPoint landing = PlaceOf(body, -18.0f * (PI / 180.0f), 12.0f * (PI / 180.0f), balance::kMarsRadiusMeters);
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
    for (auto entity : world.view<Landmark>()) {
        const auto &mark = world.get<Landmark>(entity);
        if (mark.world != home) continue;
        const LocalPoint local = PlaceOf(body, mark.lat, mark.lon, body.radius);
        const float distance = std::sqrt(local.east * local.east + local.north * local.north);
        if (distance > 40000.0f) continue;
        Color color{214, 176, 130, 255};
        if (mark.hasSeismometer) color = {230, 220, 140, 255};
        else if (mark.drilled) color = {120, 90, 70, 255};
        else if (mark.surveyed) color = {170, 190, 160, 255};
        const float height = std::max(6.0f, session.controlDist * 0.04f);
        const float bulb = std::max(1.5f, session.controlDist * 0.012f);
        const float base = GroundY(assets, showYard, yardOrigin, local.east, local.north);
        DrawLine3D({local.east, base, local.north}, {local.east, base + height, local.north}, color);
        DrawSphere({local.east, base + height, local.north}, bulb, color);
        labels.push_back(HoverLabel{{local.east, base + height + bulb, local.north}, mark.name});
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
    const float surface = session.controlling != entt::null && world.valid(session.controlling)
                              ? WorldRadius(HomeOf(world, session.controlling))
                              : MarsR();
    float orbitalRadius = surface + static_cast<float>(balance::kAtmosphereMeters);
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
    DrawWireGlobe(surface, WorldAt(HomeOf(world, session.controlling)).wire);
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

bool Button(Rectangle rect, const char *label, bool hot) {
    const Vector2 mouse = GetMousePosition();
    const bool hover = CheckCollisionPointRec(mouse, rect);
    Color fill{36, 42, 52, 255};
    if (hot) fill = {64, 104, 86, 255};
    else if (hover) fill = {58, 66, 78, 255};
    DrawRectangleRec(rect, fill);
    DrawRectangleLinesEx(rect, 1.0f, {150, 158, 168, 255});
    DrawText(label, static_cast<int>(rect.x) + 8, static_cast<int>(rect.y) + 8, 16, RAYWHITE);
    return hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

int MovePointCount(const ActiveOrder &active, const PendingOrder &pending) {
    int count = 0;
    if (active.kind == OrderKind::Move) count += static_cast<int>(active.route.points.size());
    if (pending.waiting && pending.kind == OrderKind::Move) count += static_cast<int>(pending.route.points.size());
    return count;
}

std::string QueuedNote(const entt::registry &world, entt::entity craft) {
    const float pass = NextPassSeconds(world, craft);
    if (pass < 0.0f) return "Queued. No overhead pass on the current orbits.";
    if (pass >= balance::kSolSeconds) {
        char buf[80];
        std::snprintf(buf, sizeof(buf), "Queued. Uplinks in %.1f sols.", pass / balance::kSolSeconds);
        return buf;
    }
    return "Queued. Uplinks in " + std::to_string(static_cast<int>(pass)) + "s.";
}

void GiveOrder(entt::registry &world, Session &session, entt::entity craft, const ActiveOrder &order) {
    if (!world.valid(craft) || !world.all_of<Kind, ActiveOrder, PendingOrder>(craft)) return;
    const bool satellite = world.get<Kind>(craft).kind == CraftKind::Satellite;
    if (satellite && world.all_of<Orbit>(craft) && !world.get<Orbit>(craft).alive) {
        session.message = "Decayed. It cannot take an order.";
        return;
    }
    if (satellite || RoverInContact(world, craft)) {
        world.get<ActiveOrder>(craft) = order;
        world.get<PendingOrder>(craft).waiting = false;
        session.message = satellite ? "Order sent to the satellite." : "Order sent.";
        return;
    }
    auto &pending = world.get<PendingOrder>(craft);
    pending.waiting = true;
    pending.kind = order.kind;
    pending.route = order.route;
    pending.duration = order.remaining;
    session.message = QueuedNote(world, craft);
}

bool IssueWork(entt::registry &world, Session &session, entt::entity craft, OrderKind kind) {
    if (!world.valid(craft) || !world.all_of<Body, Cargo>(craft)) {
        session.message = "Science, drill, and seismometers are rover orders.";
        return false;
    }
    const auto &cargo = world.get<Cargo>(craft);
    if (cargo.science >= cargo.capacity) {
        session.message = "Science store is full.";
        return false;
    }
    const entt::entity markEntity = NearestLandmark(world, world.get<Body>(craft), HomeOf(world, craft));
    if (markEntity == entt::null) {
        session.message = "Not at a landmark.";
        return false;
    }
    const auto &mark = world.get<Landmark>(markEntity);
    ActiveOrder order;
    order.kind = kind;
    order.status = OrderName(kind);
    if (kind == OrderKind::Science) {
        if (mark.surveyed) {
            session.message = "This landmark is already surveyed.";
            return false;
        }
        order.remaining = balance::kScienceSeconds;
    } else if (kind == OrderKind::Drill) {
        if (!mark.allowsDrill || mark.drilled) {
            session.message = mark.drilled ? "This landmark is already drilled." : "Cannot drill here.";
            return false;
        }
        order.remaining = balance::kDrillSeconds;
    } else if (kind == OrderKind::Deploy) {
        if (!mark.allowsSeismometer || mark.hasSeismometer) {
            session.message = mark.hasSeismometer ? "A seismometer is already here." : "Cannot deploy here.";
            return false;
        }
        order.remaining = balance::kDeploySeconds;
    }
    GiveOrder(world, session, craft, order);
    return true;
}

// Adds one point at the end of the rover's move queue. A later click extends that
// same queue. It does not open a second route that would replace the first.
void AppendWaypoint(entt::registry &world, Session &session, entt::entity craft, Waypoint point) {
    if (!world.valid(craft) || !world.all_of<Kind, ActiveOrder, PendingOrder>(craft)) return;
    if (world.get<Kind>(craft).kind != CraftKind::Rover) return;
    session.draft.points.clear();
    session.draft.index = 0;
    auto &active = world.get<ActiveOrder>(craft);
    auto &pending = world.get<PendingOrder>(craft);
    if (MovePointCount(active, pending) >= balance::kMaxWaypoints) {
        session.message = "Route is full. Press space to confirm, or clear it.";
        return;
    }
    const bool contact = RoverInContact(world, craft);
    const bool pendingMove = pending.waiting && pending.kind == OrderKind::Move;
    const bool activeMove = active.kind == OrderKind::Move;
    if (pendingMove) {
        pending.route.points.push_back(point);
    } else if (activeMove && contact) {
        active.route.points.push_back(point);
    } else if (activeMove) {
        pending.waiting = true;
        pending.kind = OrderKind::Move;
        pending.duration = 0.0f;
        pending.route.points.clear();
        pending.route.index = 0;
        pending.route.points.push_back(point);
    } else if (contact) {
        ActiveOrder order;
        order.kind = OrderKind::Move;
        order.route.points.push_back(point);
        order.status = "Moving";
        GiveOrder(world, session, craft, order);
        if (world.get<ActiveOrder>(craft).kind == OrderKind::Move) {
            const int count = MovePointCount(world.get<ActiveOrder>(craft), world.get<PendingOrder>(craft));
            session.message = "Waypoint " + std::to_string(count) + ".";
        }
        return;
    } else {
        pending.waiting = true;
        pending.kind = OrderKind::Move;
        pending.duration = 0.0f;
        pending.route.points.clear();
        pending.route.index = 0;
        pending.route.points.push_back(point);
    }
    const int count = MovePointCount(world.get<ActiveOrder>(craft), world.get<PendingOrder>(craft));
    const bool onTheRover = contact && world.get<ActiveOrder>(craft).kind == OrderKind::Move && !world.get<PendingOrder>(craft).waiting;
    if (onTheRover) session.message = "Waypoint " + std::to_string(count) + ".";
    else session.message = "Waypoint " + std::to_string(count) + ". " + QueuedNote(world, craft);
}

int ActiveMoveCount(const entt::registry &world, entt::entity craft) {
    if (!world.valid(craft) || !world.all_of<ActiveOrder>(craft)) return 0;
    const auto &active = world.get<ActiveOrder>(craft);
    if (active.kind != OrderKind::Move) return 0;
    return static_cast<int>(active.route.points.size());
}

bool HasPendingMove(const entt::registry &world, entt::entity craft) {
    if (!world.valid(craft) || !world.all_of<PendingOrder>(craft)) return false;
    const auto &pending = world.get<PendingOrder>(craft);
    return pending.waiting && pending.kind == OrderKind::Move && !pending.route.points.empty();
}

// Pops one beamed point. The self-test calls this through PopWaypoint and expects it immediately.
bool PopGreenPoint(entt::registry &world, Session &session, entt::entity craft) {
    if (!world.valid(craft) || !world.all_of<ActiveOrder>(craft)) {
        session.message = "No waypoint to remove.";
        return false;
    }
    auto &active = world.get<ActiveOrder>(craft);
    if (active.kind != OrderKind::Move || active.route.points.empty()) {
        session.message = "No waypoint to remove.";
        return false;
    }
    active.route.points.pop_back();
    if (active.route.points.empty() || active.route.index >= static_cast<int>(active.route.points.size())) {
        active.kind = OrderKind::None;
        active.route.index = 0;
        active.route.points.clear();
        active.status = "Waypoint removed.";
        session.message = "Waypoint removed.";
        return true;
    }
    session.message = "Removed the last waypoint.";
    return true;
}

void PopWaypoint(entt::registry &world, Session &session, entt::entity craft) {
    if (!world.valid(craft) || !world.all_of<ActiveOrder, PendingOrder>(craft)) {
        session.message = "No waypoint to remove.";
        return;
    }
    auto &active = world.get<ActiveOrder>(craft);
    auto &pending = world.get<PendingOrder>(craft);
    if (pending.waiting && pending.kind == OrderKind::Move && !pending.route.points.empty()) {
        pending.route.points.pop_back();
        if (pending.route.points.empty()) {
            pending.waiting = false;
            pending.kind = OrderKind::None;
            pending.route.index = 0;
        }
        session.message = MovePointCount(active, pending) > 0 ? "Removed the last waypoint." : "Waypoint removed.";
        return;
    }
    if (active.kind == OrderKind::Move && !active.route.points.empty()) {
        PopGreenPoint(world, session, craft);
        return;
    }
    if (!session.draft.points.empty()) {
        session.draft.points.pop_back();
        session.message = session.draft.points.empty() ? "Waypoint removed." : "Removed the last waypoint.";
        return;
    }
    session.message = "No waypoint to remove.";
}

void ConfirmGreenCut(entt::registry &world, Session &session) {
    const entt::entity craft = session.controlling != entt::null ? session.controlling : session.profile;
    const int cuts = session.cutGreen;
    session.cutGreen = 0;
    for (int i = 0; i < cuts; ++i) {
        if (!PopGreenPoint(world, session, craft)) break;
    }
}

void CancelGreenCut(Session &session) {
    session.cutGreen = 0;
    session.message = "Removal cancelled.";
}

// Yellow and red come off now. A green tail is only counted until Space.
void StageGreenRemoval(entt::registry &world, Session &session, entt::entity craft) {
    if (!session.draft.points.empty()) {
        session.draft.points.pop_back();
        session.message = session.draft.points.empty() ? "Waypoint removed."
                                                       : "Removed the last waypoint. Press space to confirm.";
        return;
    }
    if (HasPendingMove(world, craft)) {
        PopWaypoint(world, session, craft);
        return;
    }
    const int have = ActiveMoveCount(world, craft);
    if (session.cutGreen < have) {
        session.cutGreen += 1;
        session.message = CutPrompt(session.cutGreen);
        return;
    }
    session.message = "No waypoint to remove.";
}

void RefreshCut(const entt::registry &world, Session &session) {
    if (session.cutGreen <= 0) return;
    const entt::entity craft = session.controlling != entt::null ? session.controlling : session.profile;
    const int have = ActiveMoveCount(world, craft);
    if (session.cutGreen > have) session.cutGreen = std::max(have, 0);
}

void ConfirmDraft(entt::registry &world, Session &session) {
    const entt::entity craft = OrderTarget(session);
    if (craft == entt::null || !world.valid(craft)) {
        session.message = "Select a craft first.";
        return;
    }
    if (session.draft.points.empty()) {
        session.message = "Click the ground to add waypoints.";
        return;
    }
    const Route route = session.draft;
    session.draft.points.clear();
    session.draft.index = 0;
    for (const Waypoint &point : route.points) AppendWaypoint(world, session, craft, point);
}

void DrawCenterConfirm(int width, int height, const char *button) {
    const CenterConfirm ui = MakeCenterConfirm(width, height);
    const char *label = "press space to confirm";
    DrawText(label, ui.textX + 1, ui.textY + 1, ui.font, {8, 28, 14, 230});
    DrawText(label, ui.textX, ui.textY, ui.font, {72, 220, 104, 255});
    Button(ui.clear, button, false);
}

void DrawOverheadWarning(const entt::registry &world, const Session &session) {
    entt::entity rover = entt::null;
    if (session.view == GameView::Control && world.valid(session.controlling) && world.all_of<Kind>(session.controlling) &&
        world.get<Kind>(session.controlling).kind == CraftKind::Rover) {
        rover = session.controlling;
    } else if (world.valid(session.profile) && world.all_of<Kind>(session.profile) &&
               world.get<Kind>(session.profile).kind == CraftKind::Rover) {
        rover = session.profile;
    }
    if (rover == entt::null || RoverInContact(world, rover)) return;
    // On for about a second, off for the rest of a 1.8 s cycle.
    if (std::fmod(GetTime(), 1.8) >= 1.05) return;
    const char *text = "No satellite overhead";
    const int font = 24;
    const int x = (GetScreenWidth() - MeasureText(text, font)) / 2;
    const int y = 48;
    DrawText(text, x + 1, y + 1, font, {28, 8, 8, 220});
    DrawText(text, x, y, font, {230, 42, 36, 255});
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

std::string FormatKm(double meters) {
    const double km = meters / 1000.0;
    if (std::fabs(km) < 100.0) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%.1f km", km);
        return buf;
    }
    const long rounded = std::lround(km);
    const bool neg = rounded < 0;
    const std::string digits = std::to_string(neg ? -rounded : rounded);
    std::string grouped;
    if (neg) grouped.push_back('-');
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && (digits.size() - i) % 3 == 0) grouped.push_back(',');
        grouped.push_back(digits[i]);
    }
    return grouped + " km";
}

std::string FormatPeriod(double seconds) {
    if (seconds < 0.0) seconds = 0.0;
    const int total = static_cast<int>(std::lround(seconds));
    const int hours = total / 3600;
    const int minutes = (total % 3600) / 60;
    const int secs = total % 60;
    char buf[32];
    if (hours >= 1) std::snprintf(buf, sizeof(buf), "%dh %02dm", hours, minutes);
    else std::snprintf(buf, sizeof(buf), "%dm %02ds", minutes, secs);
    return buf;
}

// wrap360 is the ascending node. Argument of periapsis stays signed, so Molniya remains −90.
std::string FormatDeg(double radians, bool wrap360) {
    double deg = radians * static_cast<double>(RAD2DEG);
    if (wrap360) {
        deg = std::fmod(deg, 360.0);
        if (deg < 0.0) deg += 360.0;
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f deg", deg);
    return buf;
}

std::string FormatLatLon(double radians, bool latitude) {
    double deg = radians * static_cast<double>(RAD2DEG);
    if (!latitude) {
        deg = std::fmod(deg + 180.0, 360.0);
        if (deg < 0.0) deg += 360.0;
        deg -= 180.0;
    }
    char buf[32];
    const char hemisphere = latitude ? (deg >= 0.0 ? 'N' : 'S') : (deg >= 0.0 ? 'E' : 'W');
    std::snprintf(buf, sizeof(buf), "%.2f deg %c", std::fabs(deg), hemisphere);
    return buf;
}

std::string FormatSpeed(double radiusMeters, double semiMajorMeters, double mu = balance::kMu) {
    const double radius = std::max(radiusMeters, 1.0);
    const double semiMajor = std::max(semiMajorMeters, 1.0);
    const double specific = mu * (2.0 / radius - 1.0 / semiMajor);
    const double speed = specific > 0.0 ? std::sqrt(specific) : 0.0;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f km/s", speed / 1000.0);
    return buf;
}

// Battery gauge per real second. Not a solar-array wattage.
std::string FormatRate(float perSec, bool producing, const char *dark) {
    if (!producing) return std::string("0  ") + dark;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%+.3f/s", perSec);
    return buf;
}

std::string FormatSun(bool lit, float elevationDeg, bool satellite) {
    const char *word = lit ? (satellite ? "light" : "day") : (satellite ? "eclipse" : "night");
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%s  %+.0f deg", word, elevationDeg);
    return buf;
}

// Editable orbit rows, in list order: apoapsis, periapsis, inclination, node, argument of periapsis.
// Row numbers count StatLine rows after the ORBIT header. Altitude, speed, period, and eccentricity sit between them.
constexpr int kFieldApo = 0;
constexpr int kFieldPeri = 1;
constexpr int kFieldInc = 2;
constexpr int kFieldNode = 3;
constexpr int kFieldArg = 4;
constexpr int kFieldCount = 5;
constexpr int kFieldRow[kFieldCount] = {0, 1, 5, 7, 8};

int StatsOrigin(const Layout &layout) {
    return static_cast<int>(layout.profile.y) + 12 + 28 + 26 + 24 + 26;
}

Rectangle OrbitFieldRect(int field, int right, int origin, int limit) {
    if (field < 0 || field >= kFieldCount) return {0.0f, 0.0f, 0.0f, 0.0f};
    const int rowY = origin + 18 + kFieldRow[field] * 16;
    if (rowY + 14 > limit) return {0.0f, 0.0f, 0.0f, 0.0f};
    return {static_cast<float>(right - 118), static_cast<float>(rowY - 1), 118.0f, 15.0f};
}

struct OrbitNumbers {
    double periKm{0.0};
    double apoKm{0.0};
    double incDeg{0.0};
    double nodeDeg{0.0};
    double argDeg{0.0};
};

double Wrap360(double degrees) {
    degrees = std::fmod(degrees, 360.0);
    if (degrees < 0.0) degrees += 360.0;
    return degrees;
}

double WrapSigned180(double degrees) {
    degrees = std::fmod(degrees + 180.0, 360.0);
    if (degrees < 0.0) degrees += 360.0;
    return degrees - 180.0;
}

OrbitNumbers ReadOrbit(const Orbit &orbit, double surface = balance::kMarsRadiusMeters) {
    const double semiMajor = orbit.semiMajor;
    const double eccentricity = orbit.eccentricity;
    OrbitNumbers numbers;
    numbers.periKm = (semiMajor * (1.0 - eccentricity) - surface) / 1000.0;
    numbers.apoKm = (semiMajor * (1.0 + eccentricity) - surface) / 1000.0;
    numbers.incDeg = orbit.inclination * static_cast<double>(RAD2DEG);
    numbers.nodeDeg = Wrap360(orbit.raan * static_cast<double>(RAD2DEG));
    numbers.argDeg = orbit.argPerigee * static_cast<double>(RAD2DEG);
    return numbers;
}

std::string PlainKmText(double km) {
    char buf[32];
    if (std::fabs(km) < 100.0) std::snprintf(buf, sizeof(buf), "%.1f", km);
    else std::snprintf(buf, sizeof(buf), "%ld", std::lround(km));
    return buf;
}

std::string PlainDegText(double degrees) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", degrees);
    return buf;
}

bool ParseEditNumber(const std::string &text, double &out) {
    std::string clean;
    clean.reserve(text.size());
    for (char c : text) {
        if (c == ',' || c == ' ') continue;
        clean.push_back(c);
    }
    if (clean.empty() || clean == "-" || clean == "." || clean == "-.") return false;
    char *end = nullptr;
    out = std::strtod(clean.c_str(), &end);
    return end != clean.c_str() && *end == '\0' && std::isfinite(out);
}

std::string FieldLiveText(int field, const OrbitNumbers &numbers, bool plain) {
    if (field == kFieldApo) return plain ? PlainKmText(numbers.apoKm) : FormatKm(numbers.apoKm * 1000.0);
    if (field == kFieldPeri) return plain ? PlainKmText(numbers.periKm) : FormatKm(numbers.periKm * 1000.0);
    if (field == kFieldInc) return plain ? PlainDegText(numbers.incDeg) : FormatDeg(numbers.incDeg * DEG2RAD, false);
    if (field == kFieldNode) return plain ? PlainDegText(numbers.nodeDeg) : FormatDeg(numbers.nodeDeg * DEG2RAD, true);
    return plain ? PlainDegText(numbers.argDeg) : FormatDeg(numbers.argDeg * DEG2RAD, false);
}

std::string OrbitFieldShown(const Session &session, entt::entity entity, int field, const OrbitNumbers &numbers) {
    const OrbitEdit &edit = session.orbitEdit;
    if (edit.craft == entity && (edit.dirty[field] || edit.focus == field)) {
        std::string text = edit.text[field];
        if (edit.focus == field && std::fmod(GetTime(), 1.0) < 0.5) text.push_back('_');
        return text;
    }
    return FieldLiveText(field, numbers, false);
}

void SyncOrbitEdit(const entt::registry &world, Session &session) {
    if (!world.valid(session.profile) || !world.all_of<Orbit>(session.profile)) {
        session.orbitEdit = {};
        return;
    }
    if (session.orbitEdit.craft != session.profile) {
        session.orbitEdit = {};
        session.orbitEdit.craft = session.profile;
    }
}

void FocusOrbitField(const entt::registry &world, Session &session, int field) {
    if (session.view != GameView::Control) return;
    if (field < 0 || field >= kFieldCount || !world.all_of<Orbit>(session.profile)) return;
    if (!world.get<Orbit>(session.profile).alive) return;
    SyncOrbitEdit(world, session);
    OrbitEdit &edit = session.orbitEdit;
    edit.focus = field;
    edit.fresh = true;
    const double surface = WorldAt(HomeOf(world, session.profile)).radius;
    if (!edit.dirty[field]) edit.text[field] = FieldLiveText(field, ReadOrbit(world.get<Orbit>(session.profile), surface), true);
}

void TypeOrbitField(Session &session) {
    OrbitEdit &edit = session.orbitEdit;
    if (edit.focus < 0 || edit.focus >= kFieldCount) {
        while (GetCharPressed() != 0) {
        }
        return;
    }
    std::string &text = edit.text[edit.focus];
    if (IsKeyPressed(KEY_BACKSPACE)) {
        if (edit.fresh || text.empty()) text.clear();
        else text.pop_back();
        edit.fresh = false;
        edit.dirty[edit.focus] = true;
    }
    int code = 0;
    while ((code = GetCharPressed()) != 0) {
        if (code < 32 || code > 126) continue;
        const char c = static_cast<char>(code);
        const bool digit = c >= '0' && c <= '9';
        const bool minus = c == '-' && edit.focus == kFieldArg;
        const bool dot = c == '.';
        if (!digit && !minus && !dot) continue;
        if (edit.fresh) {
            text.clear();
            edit.fresh = false;
        }
        if (minus && !text.empty()) continue;
        if (dot && text.find('.') != std::string::npos) continue;
        if (text.size() >= 10) continue;
        text.push_back(c);
        edit.dirty[edit.focus] = true;
    }
}

void ConfirmOrbitEdit(entt::registry &world, Session &session) {
    if (session.view != GameView::Control) {
        session.message = "Control this satellite to change its orbit.";
        return;
    }
    SyncOrbitEdit(world, session);
    const entt::entity craft = session.profile;
    if (craft == entt::null || !world.valid(craft) || !world.all_of<Orbit, Stores, ActiveOrder>(craft)) {
        session.message = "Select a satellite first.";
        return;
    }
    const Orbit &orbit = world.get<Orbit>(craft);
    if (!orbit.alive) {
        session.message = "Decayed. It cannot take an order.";
        return;
    }
    if (world.get<Stores>(craft).fuel <= 0.0f) {
        session.message = "No fuel for that burn.";
        return;
    }
    const double surface = WorldAt(HomeOf(world, craft)).radius;
    const OrbitNumbers live = ReadOrbit(orbit, surface);
    double value[kFieldCount] = {live.apoKm, live.periKm, live.incDeg, live.nodeDeg, live.argDeg};
    const char *names[kFieldCount] = {"Apoapsis", "Periapsis", "Inclination", "Node", "Arg. peri"};
    for (int field = 0; field < kFieldCount; ++field) {
        if (!session.orbitEdit.dirty[field]) continue;
        double parsed = 0.0;
        if (!ParseEditNumber(session.orbitEdit.text[field], parsed)) {
            session.message = std::string(names[field]) + " needs a number.";
            return;
        }
        value[field] = parsed;
    }
    const double atmoKm = WorldAt(HomeOf(world, craft)).atmosphere / 1000.0;
    if (value[kFieldPeri] < atmoKm) {
        char floor[64];
        std::snprintf(floor, sizeof(floor), "Periapsis has to stay above %.0f km.", atmoKm);
        session.message = floor;
        return;
    }
    if (value[kFieldApo] < value[kFieldPeri]) {
        session.message = "Apoapsis is below periapsis.";
        return;
    }
    const double apoRadius = value[kFieldApo] * 1000.0 + surface;
    const double periRadius = value[kFieldPeri] * 1000.0 + surface;
    if ((apoRadius - periRadius) / (apoRadius + periRadius) >= 0.95) {
        session.message = "That orbit is too stretched.";
        return;
    }
    if (value[kFieldInc] < 0.0 || value[kFieldInc] > 180.0) {
        session.message = "Inclination is 0 to 180 deg.";
        return;
    }
    const double node = Wrap360(value[kFieldNode]);
    const double arg = WrapSigned180(value[kFieldArg]);
    const auto near = [](double a, double b, double tol) { return std::fabs(a - b) <= tol; };
    if (near(value[kFieldApo], live.apoKm, 0.5) && near(value[kFieldPeri], live.periKm, 0.5) &&
        near(value[kFieldInc], live.incDeg, 0.05) && near(node, Wrap360(live.nodeDeg), 0.05) &&
        std::fabs(WrapSigned180(arg - live.argDeg)) <= 0.05) {
        session.message = "That is the current orbit.";
        session.orbitEdit.focus = -1;
        for (bool &flag : session.orbitEdit.dirty) flag = false;
        return;
    }
    ActiveOrder order;
    order.kind = OrderKind::Move;
    order.status = "Adjusting orbit";
    order.aim.set = true;
    order.aim.apoRadius = static_cast<float>(apoRadius);
    order.aim.periRadius = static_cast<float>(periRadius);
    order.aim.inclination = static_cast<float>(value[kFieldInc] * DEG2RAD);
    order.aim.raan = static_cast<float>(node * DEG2RAD);
    order.aim.argPerigee = static_cast<float>(arg * DEG2RAD);
    GiveOrder(world, session, craft, order);
    session.message = "Burning to the new orbit.";
    session.orbitEdit.focus = -1;
    session.orbitEdit.fresh = false;
    for (bool &flag : session.orbitEdit.dirty) flag = false;
}

void StatLine(int x, int right, int &y, int limit, const char *label, const std::string &value) {
    if (y + 14 > limit) return;
    DrawText(label, x, y, 14, {168, 178, 172, 255});
    const int valueWidth = MeasureText(value.c_str(), 14);
    DrawText(value.c_str(), right - valueWidth, y, 14, {236, 228, 210, 255});
    y += 16;
}

void StatEdit(int x, int right, int &y, int limit, const char *label, const std::string &value, bool focused) {
    if (y + 14 > limit) return;
    DrawText(label, x, y, 14, {168, 178, 172, 255});
    const Rectangle box{static_cast<float>(right - 118), static_cast<float>(y - 1), 118.0f, 15.0f};
    DrawRectangleRec(box, focused ? Color{46, 40, 22, 255} : Color{12, 14, 18, 255});
    DrawRectangleLinesEx(box, 1.0f, focused ? Color{232, 196, 110, 255} : Color{140, 148, 156, 255});
    const int valueWidth = MeasureText(value.c_str(), 14);
    DrawText(value.c_str(), right - 4 - valueWidth, y, 14, {236, 228, 210, 255});
    y += 16;
}

void DrawCraftStats(const entt::registry &world, const Session &session, entt::entity entity, const Clock &clock, int x, int right,
                    int &y, int limit) {
    if (y + 14 > limit) return;
    const bool satellite = world.all_of<Orbit>(entity);
    DrawText(satellite ? "ORBIT" : "SURFACE", x, y, 14, {232, 196, 110, 255});
    y += 18;

    const bool hasBody = world.all_of<Body>(entity);
    Vector3 sun = SunDirection(clock.elapsed);
    bool lit = false;
    float elevation = 0.0f;
    if (hasBody) {
        const Vector3 position = BodyPosition(world.get<Body>(entity));
        const float dot = Vector3DotProduct(Vector3Normalize(position), sun);
        lit = Lit(position, sun);
        elevation = std::asin(std::clamp(dot, -1.0f, 1.0f)) * RAD2DEG;
    }

    if (satellite) {
        const auto &orbit = world.get<Orbit>(entity);
        const double semiMajor = orbit.semiMajor;
        const double eccentricity = orbit.eccentricity;
        const OrbitNumbers numbers = ReadOrbit(orbit, WorldAt(HomeOf(world, entity)).radius);
        // The overview lists a few read-only numbers. The boxes and the rest of the
        // orbit card belong to the closeup, which is where a burn is ordered.
        const bool commands = session.view == GameView::Control;
        const bool editable = commands && orbit.alive;
        const bool editing = session.orbitEdit.craft == entity;
        auto editLine = [&](int field, const char *label) {
            const bool focused = editing && session.orbitEdit.focus == field;
            if (editable) StatEdit(x, right, y, limit, label, OrbitFieldShown(session, entity, field, numbers), focused);
            else StatLine(x, right, y, limit, label, FieldLiveText(field, numbers, false));
        };
        editLine(kFieldApo, "Apoapsis");
        editLine(kFieldPeri, "Periapsis");
        if (hasBody) {
            const auto &body = world.get<Body>(entity);
            const double surface = WorldAt(HomeOf(world, entity)).radius;
            StatLine(x, right, y, limit, "Altitude", FormatKm(static_cast<double>(body.radius) - surface));
            StatLine(x, right, y, limit, "Speed", FormatSpeed(body.radius, semiMajor, WorldAt(HomeOf(world, entity)).mu));
        }
        StatLine(x, right, y, limit, "Period", FormatPeriod(orbit.period));
        editLine(kFieldInc, "Inclination");
        if (commands) {
            char eccentricityText[32];
            std::snprintf(eccentricityText, sizeof(eccentricityText), "%.3f", orbit.eccentricity);
            StatLine(x, right, y, limit, "Eccentricity", eccentricityText);
            editLine(kFieldNode, "Node");
            editLine(kFieldArg, "Arg. peri");
            if (hasBody) StatLine(x, right, y, limit, "Sun", FormatSun(lit, elevation, true));
            if (world.all_of<Radio>(entity)) {
                std::string radio = "off";
                if (orbit.alive) {
                    bool linked = false;
                    for (auto rover : world.view<Kind, Body>()) {
                        if (world.get<Kind>(rover).kind != CraftKind::Rover) continue;
                        if (SatelliteSees(world, entity, rover)) linked = true;
                    }
                    char buf[40];
                    std::snprintf(buf, sizeof(buf), "%+.3f/s%s", -world.get<Radio>(entity).watts, linked ? "" : " idle");
                    radio = buf;
                }
                StatLine(x, right, y, limit, "Radio", radio);
            }
            if (hasBody) {
                const double surface = WorldAt(HomeOf(world, entity)).radius;
                const double ground = static_cast<double>(FootprintAngle(world.get<Body>(entity).radius, static_cast<float>(surface))) * surface;
                StatLine(x, right, y, limit, "Footprint", FormatKm(ground));
            }
            if (orbit.klass == OrbitClass::Low) {
                if (!orbit.alive) {
                    StatLine(x, right, y, limit, "Life", "decayed");
                } else {
                    char life[32];
                    std::snprintf(life, sizeof(life), "%d %s", static_cast<int>(SolsLeft(orbit, AtmoFloorOf(world, entity))),
                                  LifeUnit(HomeOf(world, entity)));
                    StatLine(x, right, y, limit, "Life", life);
                    StatLine(x, right, y, limit, "Decay", FormatKm(orbit.decayPerSol * (1.0 - eccentricity)) + "/sol");
                }
            }
        }
    } else if (hasBody) {
        const auto &body = world.get<Body>(entity);
        StatLine(x, right, y, limit, "Latitude", FormatLatLon(body.lat, true));
        StatLine(x, right, y, limit, "Longitude", FormatLatLon(body.lon, false));
        const double kmPerSol = balance::kDriveMetersPerSec * balance::kSolSeconds / 1000.0;
        char cruise[64];
        std::snprintf(cruise, sizeof(cruise), "%.3f m/s (%.1f km/sol)", balance::kDriveMetersPerSec, kmPerSol);
        StatLine(x, right, y, limit, "Cruise", cruise);
        if (world.all_of<Stores>(entity) && balance::kDriveFuelPerSec > 0.0f) {
            const double range = static_cast<double>(world.get<Stores>(entity).fuel) / balance::kDriveFuelPerSec *
                                 balance::kDriveMetersPerSec;
            StatLine(x, right, y, limit, "Fuel range", FormatKm(range));
        }
        const Waypoint *leg = nullptr;
        if (world.all_of<ActiveOrder>(entity)) {
            const auto &order = world.get<ActiveOrder>(entity);
            if (order.kind == OrderKind::Move && order.route.index >= 0 &&
                order.route.index < static_cast<int>(order.route.points.size())) {
                leg = &order.route.points[static_cast<std::size_t>(order.route.index)];
            }
        }
        if (leg == nullptr && world.all_of<PendingOrder>(entity)) {
            const auto &pending = world.get<PendingOrder>(entity);
            if (pending.waiting && pending.kind == OrderKind::Move && !pending.route.points.empty()) {
                leg = &pending.route.points.front();
            }
        }
        if (leg != nullptr) {
            const float angle = AngularSeparation(OnSphere(body.lat, body.lon, 1.0f), OnSphere(leg->lat, leg->lon, 1.0f));
            StatLine(x, right, y, limit, "Next leg", FormatKm(static_cast<double>(angle) * WorldAt(HomeOf(world, entity)).radius));
        }
        StatLine(x, right, y, limit, "Sun", FormatSun(lit, elevation, false));
    }

    if (world.all_of<Generator>(entity)) {
        const auto &generator = world.get<Generator>(entity);
        const float rated = std::max(generator.watts, 1.0e-6f);
        const float now = SourceOutput(generator, clock.elapsed);
        const bool producing = !generator.needsSun || lit;
        const int percent = static_cast<int>(std::lround(100.0 * static_cast<double>(now) / rated));
        char life[16];
        std::snprintf(life, sizeof(life), "%d%%", percent);
        StatLine(x, right, y, limit, "Source", generator.source);
        StatLine(x, right, y, limit, "Output", FormatRate(now, producing, satellite ? "eclipse" : "night") + "  " + life);
    }
}

// Cruise time at 0.042 m/s. The top bar is the clock multiplier, not this speed.
void DrawDriveReadout(const entt::registry &world, const Session &session, const Layout &layout) {
    if (session.view != GameView::Control) return;
    if (!world.valid(session.controlling) || !world.all_of<Kind, Body, ActiveOrder>(session.controlling)) return;
    if (world.get<Kind>(session.controlling).kind != CraftKind::Rover) return;
    const auto &order = world.get<ActiveOrder>(session.controlling);
    const Route &route = order.route;
    if (order.kind != OrderKind::Move || route.index < 0 || route.index >= static_cast<int>(route.points.size())) return;

    const Body &body = world.get<Body>(session.controlling);
    const Waypoint &next = route.points[static_cast<std::size_t>(route.index)];
    const double omega = balance::kDriveMetersPerSec / static_cast<double>(WorldRadius(HomeOf(world, session.controlling)));
    double leg = 0.0;
    if (omega > 0.0) {
        const float angle = AngularSeparation(OnSphere(body.lat, body.lon, 1.0f), OnSphere(next.lat, next.lon, 1.0f));
        leg = static_cast<double>(angle) / omega;
    }
    const double finish = RouteDriveSeconds(body.lat, body.lon, route.points, route.index,
                                            WorldRadius(HomeOf(world, session.controlling)));

    char speed[32];
    std::snprintf(speed, sizeof(speed), "%.3f m/s", balance::kDriveMetersPerSec);
    const std::string waypoint = FormatPeriod(leg);
    const std::string finishLine = FormatPeriod(finish);
    const char *labels[3] = {"speed", "eta waypoint", "eta finishline"};
    const char *values[3] = {speed, waypoint.c_str(), finishLine.c_str()};

    const int font = 32;
    const int leading = 42;
    const int gap = 36;
    const int labelW = MeasureText(labels[2], font);
    int valueW = 0;
    for (const char *value : values) valueW = std::max(valueW, MeasureText(value, font));
    const int blockW = labelW + gap + valueW;
    const int blockH = leading * 3;
    const int screenW = GetScreenWidth();
    const int screenH = GetScreenHeight();
    const int floorY = layout.tools.height > 0.0f ? static_cast<int>(layout.tools.y) : screenH;
    int y = floorY - 28 - blockH;
    const int belowRover = screenH / 2 + 72;
    if (y < belowRover && belowRover + blockH + 20 < floorY) y = belowRover;
    const int x = std::max(16, (screenW - blockW) / 2);

    const Color ink{126, 255, 176, 255};
    const Color shadow{6, 22, 12, 240};
    for (int i = 0; i < 3; ++i) {
        const int lineY = y + i * leading;
        const int valueX = x + labelW + gap;
        DrawText(labels[i], x + 2, lineY + 2, font, shadow);
        DrawText(labels[i], x + 1, lineY + 1, font, shadow);
        DrawText(labels[i], x, lineY, font, ink);
        DrawText(values[i], valueX + 2, lineY + 2, font, shadow);
        DrawText(values[i], valueX + 1, lineY + 1, font, shadow);
        DrawText(values[i], valueX, lineY, font, ink);
    }
}

void DrawHud(const entt::registry &world, const Session &session, const Clock &clock, const Layout &layout) {
    DrawRectangleRec(layout.top, {14, 16, 20, 230});
    DrawRectangleRec(layout.list, {16, 18, 24, 220});
    const bool accelerate = AccelerateView(world, session);
    const std::string speed = FormatClock(std::max(clock.scale, 1.0f));
    DrawText(speed.c_str(), 16, 10, 20, clock.accelerating ? Color{232, 196, 110, 255} : Color{236, 228, 210, 255});
    const WorldDef &focus = WorldAt(session.focusWorld);
    char sol[48];
    std::snprintf(sol, sizeof(sol), "%s %.1f  %s", focus.dayName, clock.elapsed / focus.daySeconds, focus.name);
    DrawText(sol, 200, 12, 20, {236, 228, 210, 255});
    Button(SystemButtonRect(), "System", false);
    if (WorldHasPad(session.focusWorld)) Button(LaunchButtonRect(), "Launch", false);

    const auto crafts = CraftsOf(world, session.focusWorld);
    DrawText("Fleet", 16, 48, 20, RAYWHITE);
    for (std::size_t i = 0; i < crafts.size(); ++i) {
        const auto entity = crafts[i];
        const Rectangle row = CraftRow(static_cast<int>(i));
        const bool selected = entity == session.profile || entity == session.controlling;
        DrawRectangleRec(row, selected ? Color{48, 62, 58, 255} : Color{28, 32, 40, 255});
        const auto &kind = world.get<Kind>(entity);
        const Color swatch = CraftColor(world, entity);
        DrawRectangle(static_cast<int>(row.x) + 8, static_cast<int>(row.y) + 6, 10, 10, swatch);
        DrawText(world.get<Name>(entity).text.c_str(), static_cast<int>(row.x) + 24, static_cast<int>(row.y) + 3, 16, RAYWHITE);
        std::string line;
        if (world.all_of<Transit>(entity)) {
            const auto &trip = world.get<Transit>(entity);
            const double left = std::max(0.0, trip.arrive - clock.elapsed);
            char eta[32];
            std::snprintf(eta, sizeof(eta), left >= 86400.0 ? "%.0fd" : "%.0fh", left >= 86400.0 ? left / 86400.0 : left / 3600.0);
            line = std::string("to ") + WorldAt(trip.to).name + " · " + eta;
        } else if (kind.kind == CraftKind::Rover) {
            line = RoverInContact(world, entity) ? "in contact" : "no contact";
        } else if (world.all_of<Orbit>(entity)) {
            const auto &orbit = world.get<Orbit>(entity);
            if (!orbit.alive) line = "decayed";
            else if (orbit.klass == OrbitClass::Low && orbit.decayPerSol > 0.0f) {
                line = "low · " + std::to_string(static_cast<int>(SolsLeft(orbit, AtmoFloorOf(world, entity)))) + " " +
                       LifeUnit(HomeOf(world, entity));
            } else line = ClassName(orbit.klass);
        }
        if (world.all_of<PendingOrder>(entity) && world.get<PendingOrder>(entity).waiting) line += " · queued";
        if (entity == session.profile && !session.draft.points.empty()) {
            line += " · draft " + std::to_string(session.draft.points.size());
        }
        DrawText(line.c_str(), static_cast<int>(row.x) + 8, static_cast<int>(row.y) + 20, 14, {180, 196, 190, 255});
    }

    if (session.profile != entt::null && world.valid(session.profile) && world.all_of<Name, Kind, Stores>(session.profile)) {
        DrawRectangleRec(layout.profile, {18, 22, 28, 235});
        DrawRectangleLinesEx(layout.profile, 1.0f, {140, 148, 156, 255});
        const auto entity = session.profile;
        const auto &kind = world.get<Kind>(entity);
        const auto &stores = world.get<Stores>(entity);
        int y = static_cast<int>(layout.profile.y) + 12;
        const int x = static_cast<int>(layout.profile.x) + 12;
        const bool satControl = session.view == GameView::Control && kind.kind == CraftKind::Satellite;
        const bool showConfirm = satControl && ShowOrbitConfirm(world, session);
        const int limit = static_cast<int>(layout.profile.y + layout.profile.height) - (showConfirm ? 124 : 96);
        DrawText(world.get<Name>(entity).text.c_str(), x, y, 22, CraftColor(world, entity));
        y += 28;
        std::string kindLine = kind.kind == CraftKind::Rover ? "Rover" : "Satellite";
        if (world.all_of<Transit>(entity)) kindLine = std::string("In transit to ") + WorldAt(world.get<Transit>(entity).to).name;
        else if (world.all_of<Orbit>(entity)) {
            const auto &orbit = world.get<Orbit>(entity);
            if (!orbit.alive) kindLine = "Decayed satellite";
            else if (orbit.klass == OrbitClass::Low)
                kindLine = "Low orbit · " + std::to_string(static_cast<int>(SolsLeft(orbit, AtmoFloorOf(world, entity)))) + " " +
                           LifeUnit(HomeOf(world, entity)) + " left";
            else if (orbit.klass == OrbitClass::Molniya) kindLine = "Molniya orbit";
            else kindLine = "High orbit";
        }
        DrawText(kindLine.c_str(), x, y, 18, RAYWHITE);
        y += 26;
        if (y < limit) {
            DrawText("Fuel", x, y, 16, {220, 210, 190, 255});
            DrawBar(x + 70, y + 4, 180, stores.fuel / std::max(stores.fuelMax, 1.0f), {220, 160, 70, 255});
            y += 24;
        }
        if (y < limit) {
            DrawText("Energy", x, y, 16, {220, 210, 190, 255});
            DrawBar(x + 70, y + 4, 180, stores.energy / std::max(stores.energyMax, 1.0f), {110, 196, 140, 255});
            y += 26;
        }
        if (y < limit) {
            const int right = static_cast<int>(layout.profile.x + layout.profile.width) - 12;
            DrawCraftStats(world, session, entity, clock, x, right, y, limit);
        }
        if (y < limit && kind.kind == CraftKind::Rover) {
            const bool contact = RoverInContact(world, entity);
            DrawText(contact ? "In contact" : "No contact", x, y, 18, contact ? Color{140, 220, 170, 255} : Color{220, 150, 130, 255});
            y += 22;
            if (!contact && y < limit) {
                DrawText(PassText(NextPassSeconds(world, entity)).c_str(), x, y, 16, {190, 196, 188, 255});
                y += 20;
            }
        }
        if (y < limit) {
            const auto &order = world.get<ActiveOrder>(entity);
            const std::string doing = std::string("Now: ") + (order.status.empty() ? OrderName(order.kind) : order.status);
            DrawText(doing.c_str(), x, y, 16, RAYWHITE);
            y += 20;
        }
        if (y < limit && world.all_of<PendingOrder>(entity) && world.get<PendingOrder>(entity).waiting) {
            const auto &pending = world.get<PendingOrder>(entity);
            std::string queued = std::string("Queued: ") + OrderName(pending.kind);
            if (pending.kind == OrderKind::Move) queued += " (" + std::to_string(pending.route.points.size()) + ")";
            DrawText(queued.c_str(), x, y, 16, kRouteUnsent);
            y += 20;
        }
        if (y < limit && !session.draft.points.empty() && OrderTarget(session) == entity) {
            const std::string draft = "Draft route: " + std::to_string(session.draft.points.size()) + " waypoints";
            DrawText(draft.c_str(), x, y, 16, kRoutePlanned);
            y += 20;
        }
        if (y < limit && session.cutGreen > 0 && CutTargets(session, entity)) {
            const std::string removing = session.cutGreen == 1 ? "Removing 1 waypoint"
                                                                : "Removing " + std::to_string(session.cutGreen) + " waypoints";
            DrawText(removing.c_str(), x, y, 16, kRouteActive);
            y += 20;
        }
        if (y < limit && world.all_of<Cargo>(entity)) {
            const auto &cargo = world.get<Cargo>(entity);
            const std::string science = "Science " + std::to_string(static_cast<int>(cargo.science)) + " / " +
                                        std::to_string(static_cast<int>(cargo.capacity));
            DrawText(science.c_str(), x, y, 16, {200, 206, 220, 255});
        }
        if (showConfirm) DrawProfileConfirm(layout);

        if (session.view == GameView::Orbit) {
            Button({layout.profile.x + 12.0f, layout.profile.y + layout.profile.height - 86.0f, 250.0f, 32.0f}, "Control", false);
        }
        Button({layout.profile.x + 12.0f, layout.profile.y + layout.profile.height - 44.0f, 250.0f, 32.0f}, "Close", false);
    }

    DrawOverheadWarning(world, session);

    // Rover confirm stays in the middle. A satellite closeup keeps its confirm in the profile.
    if (ShowRouteConfirm(world, session)) DrawCenterConfirm(GetScreenWidth(), GetScreenHeight(), "Clear");
    else if (ShowCutConfirm(world, session)) DrawCenterConfirm(GetScreenWidth(), GetScreenHeight(), "Cancel");

    if (layout.tools.height <= 0.0f) {
        if (SatelliteControl(world, session)) DrawBackButton(GetScreenWidth(), GetScreenHeight());
        const bool clockNote = session.message == "Nothing coming up." || session.message == "Back at 1x." ||
                               session.message == "Accelerating to the next event.";
        const bool satelliteNote = world.valid(session.profile) && IsSatellite(world, session.profile);
        if (!session.message.empty() && (clockNote || satelliteNote)) {
            const int messageY = SatelliteControl(world, session) ? GetScreenHeight() - 72 : GetScreenHeight() - 28;
            DrawText(session.message.c_str(), 260, messageY, 16, {236, 228, 210, 255});
        }
        if (accelerate) DrawAccelerateButton(clock.accelerating);
        return;
    }
    const bool satellite = IsSatellite(world, OrderTarget(session));
    DrawRectangleRec(layout.tools, {28, 24, 18, 235});
    DrawRectangleLinesEx(layout.tools, 2.0f, {212, 170, 90, 255});
    DrawText(satellite ? "ORBIT" : "ROUTE", static_cast<int>(layout.tools.x) + 14, static_cast<int>(layout.tools.y) + 8, 18,
             {232, 196, 110, 255});
    const char *fallback = satellite ? "Type an orbit number, then press space to confirm."
                                     : "Click the ground to add waypoints. Press space to confirm.";
    const std::string hint = session.message.empty() ? fallback : session.message;
    DrawText(hint.c_str(), static_cast<int>(layout.tools.x) + 110, static_cast<int>(layout.tools.y) + 10, 16, {236, 228, 210, 255});
    const OrderBar bar = MakeOrderBar(layout);
    if (!satellite) {
        Button(bar.science, "Science", false);
        Button(bar.drill, "Drill", false);
        Button(bar.seismo, "Seismo", false);
    }
    Button(bar.charge, "Charge", false);
    Button(bar.view, "Back", false);
    DrawDriveReadout(world, session, layout);
    if (accelerate) DrawAccelerateButton(clock.accelerating);
}

}  // namespace

void AdvanceClock(entt::registry &world, Session &session, Clock &clock, float frame) {
    if (frame < 0.0f) frame = 0.0f;
    if (!AccelerateView(world, session) || !clock.accelerating) {
        if (!AccelerateView(world, session)) clock.accelerating = false;
        clock.scale = 1.0f;
        UpdateFleet(world, clock, frame);
        return;
    }
    const std::optional<double> next = NextEventSeconds(world, clock);
    if (!next || *next < 0.5) {
        clock.accelerating = false;
        clock.scale = 1.0f;
        session.message = "Back at 1x.";
        UpdateFleet(world, clock, frame);
        return;
    }
    clock.scale = AccelerateMultiplier(clock.scale, *next, frame);
    float sim = frame * clock.scale;
    if (static_cast<double>(sim) > *next) sim = static_cast<float>(*next);
    const std::vector<OrderWatch> watch = WatchOrders(world);
    constexpr float kChunk = 5.0f;
    while (sim > 1.0e-4f) {
        const float step = std::min(sim, kChunk);
        UpdateFleet(world, clock, step);
        sim -= step;
        if (WatchedEvent(world, watch)) {
            clock.accelerating = false;
            clock.scale = 1.0f;
            session.message = "Back at 1x.";
            break;
        }
    }
}

void UpdateFleet(entt::registry &world, Clock &clock, float simDt) {
    if (simDt < 0.0f) simDt = 0.0f;
    clock.elapsed += simDt;
    const Vector3 sun = SunDirection(clock.elapsed);
    AdvanceTransits(world, clock.elapsed);
    DeliverPending(world);
    AdvanceSatellite(world, simDt);
    SyncSatellites(world);
    DriveRovers(world, simDt);
    WorkRovers(world, simDt);
    GeneratePower(world, sun, simDt, clock.elapsed);
    DrainRadios(world, simDt);
    RechargeCraft(world, sun);
    SyncPoses(world);
}

bool FleetSelfTest(std::string &error) {
    if (!GeoSelfTest(error)) return false;
    if (!WorldSelfTest(error)) return false;

    entt::registry world;
    SpawnFleet(world);
    auto named = [&](const char *name) {
        for (auto entity : world.view<Name>()) {
            if (world.get<Name>(entity).text == name) return entity;
        }
        return entt::entity{entt::null};
    };
    const entt::entity rover = named("Rover Pathfinder");
    const entt::entity apex = named("High Apex");
    const entt::entity molniya = named("Molniya North");
    const entt::entity skim = named("Low Skim");
    if (rover == entt::null || apex == entt::null || molniya == entt::null || skim == entt::null) {
        error = "fleet did not spawn";
        return false;
    }
    const float fresh = SourceFraction(true, 0.0);
    const float mid = SourceFraction(true, balance::kSolarTau);
    const float later = SourceFraction(true, balance::kSolarTau * 2.0);
    const double span = 200.0 * balance::kSolSeconds;
    if (std::fabs(fresh - 1.0f) > 1.0e-4f || !(fresh - mid > mid - later + 0.02f)) {
        error = "solar output does not fade with diminishing loss";
        return false;
    }
    if (!(SourceFraction(true, span) < SourceFraction(false, span))) {
        error = "an RTG faded as fast as a solar panel";
        return false;
    }
    if (!(balance::kSatSolar > balance::kHotelSat)) {
        error = "a fresh satellite cannot cover its standby draw in sunlight";
        return false;
    }
    if (!(balance::kSatSolar * SourceFraction(true, 400.0 * balance::kSolSeconds) < balance::kHotelSat)) {
        error = "an old satellite still covers its standby draw";
        return false;
    }
    if (!(balance::kRtg * SourceFraction(false, span) > balance::kHotel)) {
        error = "an RTG rover lost its standby margin too soon";
        return false;
    }
    const auto &apexOrbit = world.get<Orbit>(apex);
    const auto &molOrbit = world.get<Orbit>(molniya);
    const double apexApo = static_cast<double>(apexOrbit.semiMajor) * (1.0 + apexOrbit.eccentricity) - balance::kMarsRadiusMeters;
    const double molPeri = static_cast<double>(molOrbit.semiMajor) * (1.0 - molOrbit.eccentricity) - balance::kMarsRadiusMeters;
    const std::string charge = FormatRate(balance::kSatSolar, true, "eclipse");
    if (FormatKm(apexApo) != "4,745 km" || FormatKm(molPeri) != "1,085 km" || FormatKm(84500.0) != "84.5 km" ||
        FormatPeriod(apexOrbit.period) != "6h 11m" || FormatPeriod(90.0) != "1m 30s" ||
        FormatDeg(molOrbit.argPerigee, false) != "-90.0 deg" || FormatDeg(apexOrbit.inclination, false) != "18.0 deg" ||
        charge != "+0.010/s") {
        error = "profile orbit text " + FormatKm(apexApo) + " peri " + FormatKm(molPeri) + " period " +
                FormatPeriod(apexOrbit.period) + " arg " + FormatDeg(molOrbit.argPerigee, false) + " inc " +
                FormatDeg(apexOrbit.inclination, false) + " charge " + charge;
        return false;
    }

    int rovers = 0;
    int high = 0;
    int mol = 0;
    int low = 0;
    for (auto entity : world.view<Kind>()) {
        if (world.get<Kind>(entity).kind == CraftKind::Rover) {
            rovers += 1;
            continue;
        }
        const auto &orbit = world.get<Orbit>(entity);
        if (orbit.klass == OrbitClass::High) high += 1;
        else if (orbit.klass == OrbitClass::Molniya) mol += 1;
        else low += 1;
        if (orbit.klass == OrbitClass::Low) {
            const float peri = orbit.semiMajor * (1.0f - orbit.eccentricity);
            const float life = (peri - AtmoFloor()) / orbit.decayPerSol;
            if (orbit.decayPerSol <= 0.0f || life < 100.0f || life > 400.0f) {
                error = "low satellite does not decay over hundreds of sols";
                return false;
            }
        } else if (orbit.decayPerSol != 0.0f) {
            error = "high or molniya orbit decays";
            return false;
        }
        const double expectPeriod = KeplerPeriod(orbit.semiMajor, balance::kMu);
        if (orbit.period < 3000.0f || orbit.period > 200000.0f ||
            std::fabs(static_cast<double>(orbit.period) - expectPeriod) > expectPeriod * 0.02) {
            error = "satellite period is not a real Kepler period";
            return false;
        }
    }
    if (rovers < 5 || high < 2 || mol < 2 || low < 4) {
        error = "fleet is missing rovers or orbit classes";
        return false;
    }

    double eastM = 0.0;
    double upM = 0.0;
    double northM = 0.0;
    LocalMeters(0.0, 0.0, balance::kMarsRadiusMeters,
                OnSphereD(0.0, 1000.0 / balance::kMarsRadiusMeters, balance::kMarsRadiusMeters), eastM, upM, northM);
    const float heading = std::atan2(static_cast<float>(eastM), static_cast<float>(northM));
    const float faceX = std::sin(heading);
    const float faceZ = std::cos(heading);
    if (eastM < 900.0 || std::fabs(northM) > 30.0 || std::fabs(upM) > 2.0 || std::fabs(heading - PI / 2.0f) > 0.05f ||
        faceX < 0.9f || std::fabs(faceZ) > 0.1f) {
        error = "local east does not match the model heading";
        return false;
    }
    const float park = AngularSeparation(OnSphere(world.get<Body>(rover).lat, world.get<Body>(rover).lon, 1.0f),
                                        OnSphere(-18.0f * DEG2RAD, 12.0f * DEG2RAD, 1.0f)) *
                       MarsR();
    if (park < 1500.0f || park > 2500.0f) {
        error = "rover is not parked a few kilometers from its landmark";
        return false;
    }

    KeplerElements periEl{molOrbit.semiMajor, molOrbit.eccentricity, molOrbit.inclination, molOrbit.raan, molOrbit.argPerigee, 0.0f};
    KeplerElements apoEl = periEl;
    apoEl.meanAnomaly = PI;
    const Vector3 peri = KeplerPosition(periEl);
    const Vector3 apo = KeplerPosition(apoEl);
    if (!(apo.y > 0.0f) || !(peri.y < 0.0f) || Vector3Length(apo) < Vector3Length(peri) * 1.8f) {
        error = "molniya does not dwell north at apogee";
        return false;
    }
    if (Vector3Length(peri) <= AtmoFloor()) {
        error = "molniya perigee hits the atmosphere";
        return false;
    }

    Clock clock;
    if (NextEventSeconds(world, clock)) {
        error = "idle fleet invented an event";
        return false;
    }
    const float climbed = AccelerateMultiplier(1.0f, 40.0, 0.016f);
    const float climbedLong = AccelerateMultiplier(1.0f, 80000.0, 0.016f);
    if (climbed <= 1.0f || std::fabs(climbed - climbedLong) > 0.05f) {
        error = "accelerate did not ramp up from 1x";
        return false;
    }
    const float shortPeak = std::sqrt(kAccelRampPerSec * 40.0f + 1.0f);
    const float longPeak = std::sqrt(kAccelRampPerSec * 80000.0f + 1.0f);
    if (!(longPeak > shortPeak * 10.0f)) {
        error = "a long accelerate did not peak much higher";
        return false;
    }
    const float held = 40.0f;
    const double rampDown = (static_cast<double>(held) * held - 1.0) / (2.0 * kAccelRampPerSec);
    if (std::fabs(AccelerateMultiplier(held, rampDown, 0.016f) - held) > 0.5f) {
        error = "accelerate ramp down left the curve";
        return false;
    }
    if (AccelerateMultiplier(80.0f, 1.0e-4, 0.016f) > 2.0f || AccelerateMultiplier(1.0f, 5.0, 0.016f) < 1.0f) {
        error = "accelerate left the 1x floor";
        return false;
    }

    const auto &apexBody = world.get<Body>(apex);
    const Vector3 satBefore = OnSphere(apexBody.lat, apexBody.lon, apexBody.radius);
    UpdateFleet(world, clock, 0.05f);
    const auto &apexAfter = world.get<Body>(apex);
    const Vector3 satAfter = OnSphere(apexAfter.lat, apexAfter.lon, apexAfter.radius);
    const float satStep = Vector3Distance(satBefore, satAfter);
    const float expected = static_cast<float>(std::sqrt(balance::kMu / apexOrbit.semiMajor) * 0.05);
    if (satStep < expected * 0.5f || satStep > expected * 2.0f) {
        error = "satellite jumped or did not move along its orbit";
        return false;
    }
    if (std::fabs(Vector3Length(satAfter) - apexOrbit.semiMajor) > apexOrbit.semiMajor * 0.001f) {
        error = "circular satellite left its orbital radius";
        return false;
    }

    auto &skimOrbit = world.get<Orbit>(skim);
    const float semi0 = skimOrbit.semiMajor;
    const float decay = skimOrbit.decayPerSol;
    UpdateFleet(world, clock, 50.0f * static_cast<float>(balance::kSolSeconds));
    const float dropped = semi0 - skimOrbit.semiMajor;
    if (!skimOrbit.alive || std::fabs(dropped - decay * 50.0f) > 5.0f) {
        char buf[160];
        std::snprintf(buf, sizeof(buf), "low satellite did not decay with the sol clock (dropped %.1f, want %.1f)", dropped,
                      decay * 50.0f);
        error = buf;
        return false;
    }
    UpdateFleet(world, clock, 120.0f * balance::kSolSeconds);
    if (skimOrbit.alive || world.get<Orbit>(apex).alive == false) {
        error = "decay did not retire the low satellite";
        return false;
    }

    for (auto satellite : world.view<Stores, Orbit>()) world.get<Stores>(satellite).energy = 0.0f;
    auto &pending = world.get<PendingOrder>(rover);
    auto &active = world.get<ActiveOrder>(rover);
    const float latHeld = world.get<Body>(rover).lat;
    const float lonHeld = world.get<Body>(rover).lon;
    pending.waiting = true;
    pending.kind = OrderKind::Move;
    pending.route.points.clear();
    pending.route.points.push_back(Waypoint{latHeld, lonHeld + 0.2f});
    pending.route.index = 0;
    active.kind = OrderKind::None;
    active.route.points.clear();
    UpdateFleet(world, clock, 0.05f);
    if (!pending.waiting || active.kind != OrderKind::None || std::fabs(world.get<Body>(rover).lat - latHeld) > 1.0e-4f) {
        error = "rover took an order with no satellite contact";
        return false;
    }

    auto &link = world.get<Orbit>(apex);
    link.alive = true;
    link.eccentricity = 0.0f;
    link.inclination = 0.0f;
    link.raan = 0.0f;
    link.argPerigee = 0.0f;
    const float linkA = static_cast<float>(2.4 * balance::kMarsRadiusMeters);
    link.semiMajor = linkA;
    link.period = static_cast<float>(KeplerPeriod(linkA, balance::kMu));
    link.decayPerSol = 0.0f;
    link.meanAnomaly = lonHeld;
    const Vector3 overhead = KeplerPosition(KeplerElements{linkA, 0.0f, 0.0f, 0.0f, 0.0f, lonHeld});
    float linkLat = 0.0f;
    float linkLon = 0.0f;
    LatLonOf(overhead, linkLat, linkLon);
    world.get<Body>(apex).lat = linkLat;
    world.get<Body>(apex).lon = linkLon;
    world.get<Body>(apex).radius = Vector3Length(overhead);
    world.get<Stores>(apex).energy = 100.0f;
    world.get<Stores>(rover).energy = 100.0f;
    UpdateFleet(world, clock, 0.05f);
    if (pending.waiting || active.kind != OrderKind::Move) {
        error = "queued route was not delivered on the pass";
        return false;
    }

    auto &body = world.get<Body>(rover);
    const float lat0 = body.lat;
    const float lon0 = body.lon;
    world.get<Stores>(rover).energy = 1000.0f;
    const float fuel0 = world.get<Stores>(rover).fuel;
    active.kind = OrderKind::Move;
    active.route.points.clear();
    active.route.points.push_back(Waypoint{lat0, lon0 + 0.4f});
    active.route.index = 0;
    active.status = "Driving";
    UpdateFleet(world, clock, 18000.0f);
    const auto &movedBody = world.get<Body>(rover);
    const Vector3 start = OnSphere(lat0, lon0, 1.0f);
    const Vector3 now = OnSphere(movedBody.lat, movedBody.lon, 1.0f);
    const Vector3 goal = OnSphere(lat0, lon0 + 0.4f, 1.0f);
    const float moved = AngularSeparation(start, now);
    if (!(moved > 1.0e-4f && moved < 4.0e-4f && AngularSeparation(now, goal) < AngularSeparation(start, goal) - 1.0e-4f)) {
        error = "rover did not move toward its waypoint";
        return false;
    }
    if (!(world.get<Stores>(rover).fuel < fuel0 - 1.0f)) {
        error = "driving did not spend fuel";
        return false;
    }

    for (auto satellite : world.view<Stores, Orbit>()) world.get<Stores>(satellite).energy = 0.0f;
    Session queueSession;
    queueSession.view = GameView::Control;
    queueSession.controlling = rover;
    const float queueLat = world.get<Body>(rover).lat;
    const float queueLon = world.get<Body>(rover).lon;
    const Waypoint first{queueLat, queueLon + 0.05f};
    const Waypoint second{queueLat, queueLon + 0.10f};
    const Waypoint third{queueLat, queueLon + 0.15f};
    const Waypoint fourth{queueLat, queueLon + 0.20f};
    active.kind = OrderKind::Move;
    active.route.points = {first, second};
    active.route.index = 1;
    active.status = "Driving";
    pending.waiting = false;
    pending.kind = OrderKind::None;
    pending.route.points.clear();
    pending.route.index = 0;
    AppendWaypoint(world, queueSession, rover, third);
    AppendWaypoint(world, queueSession, rover, fourth);
    if (active.route.points.size() != 2 || active.route.index != 1 || active.route.points[0].lon != first.lon ||
        active.route.points[1].lon != second.lon) {
        error = "a click replaced the rover's move queue";
        return false;
    }
    if (!pending.waiting || pending.kind != OrderKind::Move || pending.route.points.size() != 2 ||
        pending.route.points[0].lon != third.lon || pending.route.points[1].lon != fourth.lon) {
        error = "clicks did not append to the end of the unsent queue";
        return false;
    }
    PopWaypoint(world, queueSession, rover);
    if (pending.route.points.size() != 1 || active.route.points.size() != 2 || active.route.index != 1) {
        error = "right click did not remove the last queued waypoint";
        return false;
    }
    AppendWaypoint(world, queueSession, rover, fourth);

    auto &queueLink = world.get<Orbit>(apex);
    queueLink.alive = true;
    queueLink.eccentricity = 0.0f;
    queueLink.inclination = 0.0f;
    queueLink.raan = 0.0f;
    queueLink.argPerigee = 0.0f;
    queueLink.decayPerSol = 0.0f;
    const float queueRadius = static_cast<float>(2.4 * balance::kMarsRadiusMeters);
    queueLink.semiMajor = queueRadius;
    queueLink.period = static_cast<float>(KeplerPeriod(queueRadius, balance::kMu));
    queueLink.meanAnomaly = queueLon;
    const Vector3 queueOverhead = KeplerPosition(KeplerElements{queueRadius, 0.0f, 0.0f, 0.0f, 0.0f, queueLon});
    float queueOverLat = 0.0f;
    float queueOverLon = 0.0f;
    LatLonOf(queueOverhead, queueOverLat, queueOverLon);
    world.get<Body>(apex).lat = queueOverLat;
    world.get<Body>(apex).lon = queueOverLon;
    world.get<Body>(apex).radius = Vector3Length(queueOverhead);
    world.get<Stores>(apex).energy = 100.0f;
    for (auto satellite : world.view<Stores, Orbit>()) {
        if (satellite != apex) world.get<Stores>(satellite).energy = 0.0f;
    }
    UpdateFleet(world, clock, 0.05f);
    if (pending.waiting || active.kind != OrderKind::Move || active.route.points.size() != 4 || active.route.index != 1 ||
        active.route.points[0].lon != first.lon || active.route.points[3].lon != fourth.lon) {
        error = "uplink replaced the queue instead of extending it";
        return false;
    }
    world.get<Body>(apex).lat = queueOverLat;
    world.get<Body>(apex).lon = queueOverLon;
    world.get<Body>(apex).radius = Vector3Length(queueOverhead);
    world.get<Stores>(apex).energy = 100.0f;
    const Waypoint fifth{queueLat, queueLon + 0.25f};
    AppendWaypoint(world, queueSession, rover, fifth);
    if (pending.waiting || active.route.points.size() != 5 || active.route.index != 1 || active.route.points[4].lon != fifth.lon) {
        error = "a click in contact started a new route";
        return false;
    }
    queueSession.draft.points.push_back(Waypoint{queueLat, queueLon + 0.30f});
    queueSession.draft.points.push_back(Waypoint{queueLat, queueLon + 0.35f});
    ConfirmDraft(world, queueSession);
    if (!queueSession.draft.points.empty() || pending.waiting || active.route.points.size() != 7 || active.route.index != 1 ||
        active.route.points[0].lon != first.lon || active.route.points[6].lon != queueLon + 0.35f) {
        error = "confirm replaced the queue instead of appending";
        return false;
    }
    PopWaypoint(world, queueSession, rover);
    if (active.route.points.size() != 6 || active.route.index != 1 || active.route.points.back().lon == queueLon + 0.35f) {
        error = "right click did not remove the last green waypoint";
        return false;
    }
    const std::size_t heldGreen = active.route.points.size();
    StageGreenRemoval(world, queueSession, rover);
    if (queueSession.cutGreen != 1 || active.route.points.size() != heldGreen ||
        queueSession.message.find("Press space") == std::string::npos) {
        error = "right click removed a green waypoint without confirm";
        return false;
    }
    CancelGreenCut(queueSession);
    if (queueSession.cutGreen != 0 || active.route.points.size() != heldGreen || queueSession.message != "Removal cancelled.") {
        error = "cancelling a green removal changed the route";
        return false;
    }
    StageGreenRemoval(world, queueSession, rover);
    StageGreenRemoval(world, queueSession, rover);
    ConfirmGreenCut(world, queueSession);
    if (queueSession.cutGreen != 0 || active.route.points.size() != heldGreen - 2 || active.route.index != 1 ||
        active.route.points.back().lon == queueLon + 0.30f) {
        error = "confirming a green removal did not drop the staged tail";
        return false;
    }

    const entt::entity zenith = named("High Zenith");
    if (zenith == entt::null || !world.all_of<Orbit, Stores>(zenith)) {
        error = "high zenith missing";
        return false;
    }
    const Orbit &zenithBefore = world.get<Orbit>(zenith);
    const double zenithApo = (static_cast<double>(zenithBefore.semiMajor) * (1.0 + zenithBefore.eccentricity) -
                              balance::kMarsRadiusMeters) /
                             1000.0;
    const double zenithTarget = static_cast<double>(std::lround(zenithApo)) + 200.0;
    Session orbitSession;
    orbitSession.view = GameView::Control;
    orbitSession.controlling = zenith;
    orbitSession.profile = zenith;
    orbitSession.orbitEdit.craft = zenith;
    orbitSession.orbitEdit.dirty[0] = true;
    orbitSession.orbitEdit.text[0] = std::to_string(static_cast<int>(zenithTarget));
    const float zenithFuel = world.get<Stores>(zenith).fuel;
    ConfirmOrbitEdit(world, orbitSession);
    if (!world.get<ActiveOrder>(zenith).aim.set) {
        error = "orbit edit did not start a burn";
        return false;
    }
    const std::optional<double> burnWait = NextEventSeconds(world, clock);
    const double burnExpect = 200000.0 / (balance::kBurnRadPerSec * balance::kMarsRadiusMeters);
    if (!burnWait || *burnWait < burnExpect * 0.5 || *burnWait > burnExpect * 1.5) {
        error = "the burn was not the next event";
        return false;
    }
    UpdateFleet(world, clock, 40.0f);
    UpdateFleet(world, clock, 0.05f);
    const Orbit &zenithAfter = world.get<Orbit>(zenith);
    const double zenithNow = (static_cast<double>(zenithAfter.semiMajor) * (1.0 + zenithAfter.eccentricity) -
                              balance::kMarsRadiusMeters) /
                             1000.0;
    if (std::fabs(zenithNow - zenithTarget) > 1.0 || world.get<ActiveOrder>(zenith).aim.set ||
        world.get<Stores>(zenith).fuel >= zenithFuel - 0.2f) {
        error = "orbit edit did not raise apoapsis to " + std::to_string(zenithTarget) + " (now " + std::to_string(zenithNow) +
                ", fuel " + std::to_string(world.get<Stores>(zenith).fuel) + ")";
        return false;
    }
    orbitSession.orbitEdit.craft = zenith;
    orbitSession.orbitEdit.dirty[1] = true;
    orbitSession.orbitEdit.text[1] = "10";
    const float periHeld = zenithAfter.semiMajor;
    ConfirmOrbitEdit(world, orbitSession);
    if (world.get<ActiveOrder>(zenith).aim.set || world.get<Orbit>(zenith).semiMajor != periHeld ||
        orbitSession.message.find("50 km") == std::string::npos) {
        error = "periapsis below the atmosphere was accepted";
        return false;
    }

    Session cameraSession;
    const float homeYaw = cameraSession.orbitYaw;
    const float homePitch = cameraSession.orbitPitch;
    const float homeDist = cameraSession.orbitDist;
    CenterOnCraft(world, cameraSession, apex);
    const Camera3D centered = MakeOrbitCamera(world, cameraSession);
    const Vector3 apexPos = BodyPosition(world.get<Body>(apex));
    const Vector3 towardCraft = Vector3Normalize(Vector3Subtract(apexPos, centered.position));
    const Vector3 towardTarget = Vector3Normalize(Vector3Subtract(centered.target, centered.position));
    if (cameraSession.cameraFocus != apex || Vector3Distance(centered.target, apexPos) > 1.0f ||
        Vector3DotProduct(towardCraft, towardTarget) < 0.999f) {
        error = "orbit camera did not center on the satellite";
        return false;
    }
    ResetOrbitCamera(cameraSession);
    if (cameraSession.cameraFocus != entt::null || std::fabs(cameraSession.orbitYaw - homeYaw) > 1.0e-4f ||
        std::fabs(cameraSession.orbitPitch - homePitch) > 1.0e-4f || std::fabs(cameraSession.orbitDist - homeDist) > 1.0f) {
        error = "reset did not restore the mars orbit";
        return false;
    }
    return true;
}

void UpdateFlyCameras(entt::registry &world, float dt) {
    const Vector2 mouse = GetMouseDelta();
    constexpr float look = 0.0025f;
    for (auto entity : world.view<Pose, FlyControl>()) {
        auto &transform = world.get<Pose>(entity);
        auto &fly = world.get<FlyControl>(entity);
        if (IsCursorHidden()) {
            fly.yaw += mouse.x * look;
            fly.pitch = std::clamp(fly.pitch - mouse.y * look, -1.4f, 1.4f);
        }
        const float speed = (IsKeyDown(KEY_LEFT_SHIFT) ? fly.sprintSpeed : fly.walkSpeed) * dt;
        const Vector3 forward = FlatForward(fly.yaw);
        const Vector3 right = FlatRight(fly.yaw);
        if (IsKeyDown(KEY_W)) transform.position = Vector3Add(transform.position, Vector3Scale(forward, speed));
        if (IsKeyDown(KEY_S)) transform.position = Vector3Subtract(transform.position, Vector3Scale(forward, speed));
        if (IsKeyDown(KEY_D)) transform.position = Vector3Add(transform.position, Vector3Scale(right, speed));
        if (IsKeyDown(KEY_A)) transform.position = Vector3Subtract(transform.position, Vector3Scale(right, speed));
        if (IsKeyDown(KEY_SPACE)) transform.position.y += speed;
        if (IsKeyDown(KEY_LEFT_CONTROL)) transform.position.y -= speed;
    }
}

void UpdateSpinners(entt::registry &world, float dt) {
    for (auto entity : world.view<Pose, Spinner>()) {
        auto &transform = world.get<Pose>(entity);
        transform.rotation.y += world.get<Spinner>(entity).degreesPerSecond * dt;
    }
}

void HandleGameInput(entt::registry &world, Session &session, Clock &clock) {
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
        } else if (layout.tools.height > 0.0f) {
            const OrderBar bar = MakeOrderBar(layout);
            const entt::entity craft = OrderTarget(session);
            const bool satellite = IsSatellite(world, craft);
            if (!satellite && CheckCollisionPointRec(mouse, bar.science) && craft != entt::null) {
                IssueWork(world, session, craft, OrderKind::Science);
            }
            if (!satellite && CheckCollisionPointRec(mouse, bar.drill) && craft != entt::null) {
                IssueWork(world, session, craft, OrderKind::Drill);
            }
            if (!satellite && CheckCollisionPointRec(mouse, bar.seismo) && craft != entt::null) {
                IssueWork(world, session, craft, OrderKind::Deploy);
            }
            if (!satellite && CheckCollisionPointRec(mouse, bar.charge) && craft != entt::null) {
                ActiveOrder order;
                order.kind = OrderKind::Recharge;
                order.status = "Recharging";
                GiveOrder(world, session, craft, order);
            }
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
            if (RayHitsMars(GetScreenToWorldRay(mouse, camera), WorldRadius(session.focusWorld))) ResetOrbitCamera(session);
            return;
        }
        const entt::entity craft = session.controlling;
        if (craft == entt::null || !world.valid(craft) || !world.all_of<Body, Kind>(craft)) return;
        if (IsSatellite(world, craft)) return;
        if (session.cutGreen > 0) {
            session.message = "Press space to remove the waypoint, or cancel.";
            return;
        }
        const Body &body = world.get<Body>(craft);
        float lat = 0.0f;
        float lon = 0.0f;
        if (!SnapLocalLandmark(world, body, camera, mouse, lat, lon, HomeOf(world, craft))) {
            Vector3 hit{};
            if (!RayGround(GetScreenToWorldRay(mouse, camera), hit)) return;
            const float horiz = std::sqrt(hit.x * hit.x + hit.z * hit.z);
            if (horiz > balance::kRouteMeters) {
                session.message = "That point is more than 50 km away.";
                return;
            }
            double outLat = 0.0;
            double outLon = 0.0;
            OffsetSurface(body.lat, body.lon, body.radius, hit.x, hit.z, outLat, outLon);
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
        const Vector3 forward = Vector3Subtract(camera.target, camera.position);
        for (auto entity : world.view<Body, Kind, Name>()) {
            if (HomeOf(world, entity) != session.focusWorld || world.all_of<Transit>(entity)) continue;
            const Vector3 pos = BodyPosition(world.get<Body>(entity));
            if (Vector3DotProduct(Vector3Subtract(pos, camera.position), forward) <= 0.0f) continue;
            const Vector2 screen = GetWorldToScreen(pos, camera);
            const bool dead = world.all_of<Orbit>(entity) && !world.get<Orbit>(entity).alive;
            const Color color = CraftColor(world, entity);
            const float radius = dead ? 4.5f : (entity == session.profile ? 9.0f : 6.5f);
            DrawCircleV(screen, radius, color);
            DrawCircleLinesV(screen, entity == session.profile ? 12.0f : 8.0f, RAYWHITE);
            if (entity == session.profile && IsSatellite(world, entity)) continue;
            DrawText(world.get<Name>(entity).text.c_str(), static_cast<int>(screen.x) + 12, static_cast<int>(screen.y) - 8, 16, RAYWHITE);
        }
        AnchorSatelliteCard(world, session, camera, layout, GetScreenWidth(), GetScreenHeight());
    }

    DrawHud(world, session, clock, layout);
    DrawFPS(GetScreenWidth() - 90, 46);
}

void DrawDebug(const entt::registry &world, const Clock &clock) {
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
