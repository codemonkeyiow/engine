#include "detail.hpp"
#include "systems.hpp"

namespace detail {

Vector3 SunDirection(double elapsed) {
    const float angle = static_cast<float>(elapsed / balance::kSolSeconds) * 2.0f * PI;
    return Vector3Normalize({std::cos(angle), 0.25f, std::sin(angle)});
}

bool Lit(Vector3 position, Vector3 sun) {
    return Vector3DotProduct(Vector3Normalize(position), sun) > 0.05f;
}

float MarsR() { return static_cast<float>(balance::kMarsRadiusMeters); }

float AtmoFloor() { return static_cast<float>(balance::kMarsRadiusMeters + balance::kAtmosphereMeters); }

float FootprintAngle(float orbitRadius, float surface) {
    if (surface <= 0.0f) surface = WorldRadius(kWorldMars);
    const float ratio = std::clamp(surface / std::max(orbitRadius, surface + 1000.0f), 0.0f, 1.0f);
    return std::acos(ratio) * 0.7f;
}

Vector3 BodyPosition(const Body &body) { return OnSphere(body.lat, body.lon, body.radius); }

KeplerElements Elements(const Orbit &orbit) {
    return {orbit.semiMajor, orbit.eccentricity, orbit.inclination, orbit.raan, orbit.argPerigee, orbit.meanAnomaly};
}

Vector3 OrbitWorld(const Orbit &orbit) { return KeplerPosition(Elements(orbit)); }

const char *OrderName(OrderKind kind) {
    switch (kind) {
    case OrderKind::Move: return "Move";
    case OrderKind::Science: return "Scan";
    case OrderKind::Drill: return "Drill";
    case OrderKind::Deploy: return "Seismometer";
    case OrderKind::Recharge: return "Recharge";
    case OrderKind::None: return "Idle";
    }
    return "Idle";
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

double RouteDriveSeconds(float lat, float lon, const std::vector<Waypoint> &points, int index, double surface) {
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
double BurnSeconds(const Orbit &orbit, const ActiveOrder &order, float fuel, float surface) {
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
    if (surface <= 0.0f) surface = WorldRadius(kWorldMars);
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
// or a working craft emptying a tank. Filling the battery is not an event.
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
                          row.kind == OrderKind::Deploy;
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

}  // namespace detail

void AdvanceClock(entt::registry &world, Session &session, Clock &clock, float frame) {
    using namespace detail;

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
    using namespace detail;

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
}
