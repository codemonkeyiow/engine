#include "worlds.hpp"

#include "geo.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

constexpr double kAu = 1.495978707e11;
constexpr double kPi = 3.141592653589793;

const WorldDef kWorlds[kWorldCount] = {
    {kWorldMars, "Mars", kWorldSun, balance::kMarsRadiusMeters, balance::kMu, balance::kAtmosphereMeters, balance::kSolSeconds,
     "Sol", 2.2794e11, 2.4f, 0.0f, {210, 140, 90, 255}},
    {kWorldSun, "Sun", -1, 6.96e8, 1.32712440018e20, 0.0, 1.0, "Day", 0.0, 0.0f, 0.0f, {255, 196, 96, 255}},
    {kWorldMercury, "Mercury", kWorldSun, 2.4397e6, 2.2032e13, 0.0, 5.06736e6, "Day", 5.7909e10, 0.4f, 0.0f, {186, 176, 164, 255}},
    {kWorldVenus, "Venus", kWorldSun, 6.0518e6, 3.24859e14, 140000.0, 2.09952e7, "Day", 1.0821e11, 1.7f, 0.0f, {214, 176, 120, 255}},
    {kWorldEarth, "Earth", kWorldSun, 6.371e6, 3.986004418e14, 100000.0, 86400.0, "Day", kAu, 0.2f, 0.0f, {120, 176, 214, 255}},
    {kWorldMoon, "Moon", kWorldEarth, 1.7374e6, 4.9048695e12, 0.0, 2.360591e6, "Day", 3.844e8, 0.5f, 0.35f, {196, 196, 188, 255}},
    {kWorldPhobos, "Phobos", kWorldMars, 1.1267e4, 7.087e5, 0.0, 27540.0, "Day", 9.376e6, 1.0f, 0.22f, {176, 140, 110, 255}},
    {kWorldDeimos, "Deimos", kWorldMars, 6.2e3, 9.6e4, 0.0, 1.0908e5, "Day", 2.34632e7, 2.2f, 0.34f, {164, 148, 128, 255}},
    {kWorldJupiter, "Jupiter", kWorldSun, 6.9911e7, 1.26686534e17, 0.0, 35730.0, "Day", 7.7857e11, 3.5f, 0.0f, {214, 176, 130, 255}},
    {kWorldIo, "Io", kWorldJupiter, 1.8216e6, 5.959e12, 0.0, 1.52853e5, "Day", 4.217e8, 0.3f, 0.22f, {214, 196, 96, 255}},
    {kWorldEuropa, "Europa", kWorldJupiter, 1.5608e6, 3.203e12, 0.0, 3.06822e5, "Day", 6.711e8, 1.1f, 0.32f, {176, 196, 204, 255}},
    {kWorldGanymede, "Ganymede", kWorldJupiter, 2.6341e6, 9.888e12, 0.0, 6.18153e5, "Day", 1.0704e9, 2.0f, 0.44f, {168, 160, 150, 255}},
    {kWorldCallisto, "Callisto", kWorldJupiter, 2.4103e6, 7.179e12, 0.0, 1.441931e6, "Day", 1.8827e9, 4.0f, 0.56f, {140, 132, 120, 255}},
    {kWorldSaturn, "Saturn", kWorldSun, 5.8232e7, 3.7931187e16, 0.0, 38340.0, "Day", 1.4335e12, 5.1f, 0.0f, {214, 196, 150, 255}},
    {kWorldTitan, "Titan", kWorldSaturn, 2.5747e6, 8.978e12, 600000.0, 1.377648e6, "Day", 1.22187e9, 1.4f, 0.36f, {196, 164, 110, 255}},
};

const std::vector<Pad> kPads = {
    {kWorldEarth, "Kennedy", 28.6f, -80.6f, false},
    {kWorldEarth, "Kourou", 5.2f, -52.8f, false},
    {kWorldMars, "Landing", -18.0f, 12.0f, true},
    {kWorldMars, "Basin", -12.0f, 78.0f, true},
};

double CircularSpeed(double mu, double radius) { return std::sqrt(mu / std::max(radius, 1.0)); }

bool HohmannDv(double mu, double r1, double r2, double &dv1, double &dv2, double &tof) {
    if (!(mu > 0.0) || !(r1 > 1.0) || !(r2 > 1.0)) return false;
    const double a = 0.5 * (r1 + r2);
    const double v1 = CircularSpeed(mu, r1);
    const double v2 = CircularSpeed(mu, r2);
    const double vp = std::sqrt(std::max(0.0, mu * (2.0 / r1 - 1.0 / a)));
    const double va = std::sqrt(std::max(0.0, mu * (2.0 / r2 - 1.0 / a)));
    dv1 = std::fabs(vp - v1);
    dv2 = std::fabs(va - v2);
    tof = kPi * std::sqrt((a * a * a) / mu);
    return std::isfinite(dv1) && std::isfinite(dv2) && std::isfinite(tof);
}

double ParkRadius(const WorldDef &body) { return body.radius + body.atmosphere + 300000.0; }

double Oberth(double mu, double park, double vInf) {
    const double burn = std::sqrt(vInf * vInf + 2.0 * mu / std::max(park, 1.0));
    return std::max(0.0, burn - CircularSpeed(mu, park));
}

float ChartPhase(int id, double elapsed) {
    const WorldDef &body = kWorlds[id];
    if (body.parent < 0) return 0.0f;
    const WorldDef &parent = kWorlds[body.parent];
    const double motion = std::sqrt(parent.mu / std::pow(std::max(body.semiMajor, 1.0), 3.0));
    return body.phase0 + static_cast<float>(motion * elapsed);
}

void GiveOrbit(entt::registry &world, entt::entity entity, int home, float radius) {
    Orbit orbit;
    orbit.klass = OrbitClass::Low;
    orbit.semiMajor = radius;
    orbit.eccentricity = 0.0f;
    orbit.inclination = 0.15f;
    orbit.period = static_cast<float>(KeplerPeriod(radius, WorldAt(home).mu));
    orbit.alive = true;
    const Vector3 pos = KeplerPosition(
        KeplerElements{orbit.semiMajor, orbit.eccentricity, orbit.inclination, orbit.raan, orbit.argPerigee, orbit.meanAnomaly});
    float lat = 0.0f;
    float lon = 0.0f;
    LatLonOf(pos, lat, lon);
    if (world.all_of<Orbit>(entity)) world.get<Orbit>(entity) = orbit;
    else world.emplace<Orbit>(entity, orbit);
    Body body{lat, lon, Vector3Length(pos)};
    if (world.all_of<Body>(entity)) world.get<Body>(entity) = body;
    else world.emplace<Body>(entity, body);
    world.get<Around>(entity).world = home;
}

void GiveSurface(entt::registry &world, entt::entity entity, int home, float lat, float lon) {
    if (world.all_of<Orbit>(entity)) world.remove<Orbit>(entity);
    Body body{lat, lon, WorldRadius(home)};
    if (world.all_of<Body>(entity)) world.get<Body>(entity) = body;
    else world.emplace<Body>(entity, body);
    if (!world.all_of<Cargo>(entity)) world.emplace<Cargo>(entity);
    if (!world.all_of<Generator>(entity)) {
        world.emplace<Generator>(entity, Generator{"Solar panels", balance::kSolar, true});
    }
    world.get<Around>(entity).world = home;
}

void Arrive(entt::registry &world, entt::entity entity) {
    const Transit trip = world.get<Transit>(entity);
    auto &order = world.get<ActiveOrder>(entity);
    order.kind = OrderKind::None;
    order.status = "Arrived";
    if (trip.rover) GiveSurface(world, entity, trip.to, 0.0f, 0.0f);
    else GiveOrbit(world, entity, trip.to, trip.capture);
    world.remove<Transit>(entity);
}

}  // namespace

const WorldDef &WorldAt(int id) {
    if (id < 0 || id >= kWorldCount) return kWorlds[kWorldMars];
    return kWorlds[id];
}

float WorldRadius(int id) { return static_cast<float>(WorldAt(id).radius); }

int HomeOf(const entt::registry &world, entt::entity entity) {
    if (!world.valid(entity) || !world.all_of<Around>(entity)) return kWorldMars;
    const int home = world.get<Around>(entity).world;
    if (home < 0 || home >= kWorldCount) return kWorldMars;
    return home;
}

float ChartRadius(int id) {
    if (id < 0 || id >= kWorldCount) return 0.0f;
    const WorldDef &body = kWorlds[id];
    if (body.parent < 0) return 0.0f;
    if (body.chartRing > 0.0f) return body.chartRing;
    return static_cast<float>(body.semiMajor / kAu);
}

int Heliocentric(int id) {
    if (id < 0 || id >= kWorldCount || id == kWorldSun) return -1;
    const int parent = kWorlds[id].parent;
    if (parent == kWorldSun) return id;
    if (parent >= 0 && kWorlds[parent].parent == kWorldSun) return parent;
    return -1;
}

Vector3 ChartPos(int id, double elapsed) {
    if (id < 0 || id >= kWorldCount) return {0.0f, 0.0f, 0.0f};
    const WorldDef &body = kWorlds[id];
    if (body.parent < 0) return {0.0f, 0.0f, 0.0f};
    const Vector3 origin = ChartPos(body.parent, elapsed);
    const float phase = ChartPhase(id, elapsed);
    const float radius = ChartRadius(id);
    return {origin.x + radius * std::sin(phase), origin.y, origin.z + radius * std::cos(phase)};
}

Vector3 ChartTransfer(int from, int to, double depart, double arrive, double now) {
    const float span = static_cast<float>(std::max(arrive - depart, 1.0));
    const float u = std::clamp(static_cast<float>((now - depart) / span), 0.0f, 1.0f);
    const int a = Heliocentric(from);
    const int b = Heliocentric(to);
    if (a < 0 || b < 0 || a == b) {
        const Vector3 start = ChartPos(from, now);
        const Vector3 end = ChartPos(to, now);
        return {start.x + (end.x - start.x) * u, 0.0f, start.z + (end.z - start.z) * u};
    }
    const Vector3 start = ChartPos(a, depart);
    const double r1 = std::sqrt(static_cast<double>(start.x) * start.x + static_cast<double>(start.z) * start.z);
    const double r2 = kWorlds[b].semiMajor / kAu;
    const float ang = std::atan2(start.x, start.z);
    const double e = std::fabs(r2 - r1) / std::max(r1 + r2, 1.0);
    const double sma = 0.5 * (r1 + r2);
    const bool outward = r2 >= r1;
    const float nu = outward ? u * static_cast<float>(kPi) : static_cast<float>(kPi) * (1.0f - u);
    const double radius = sma * (1.0 - e * e) / std::max(1.0e-6, 1.0 + e * std::cos(nu));
    const float heading = ang + (outward ? u : -u) * static_cast<float>(kPi);
    return {static_cast<float>(radius * std::sin(heading)), 0.0f, static_cast<float>(radius * std::cos(heading))};
}

TransferQuote QuoteTransfer(int from, int to, bool rover) {
    TransferQuote quote;
    if (from < 0 || to < 0 || from >= kWorldCount || to >= kWorldCount) {
        quote.note = "Unknown world.";
        return quote;
    }
    if (to == kWorldSun) {
        quote.note = "The Sun is not a destination.";
        return quote;
    }
    const WorldDef &src = kWorlds[from];
    const WorldDef &dst = kWorlds[to];
    if (from == to && rover) {
        quote.ok = true;
        quote.place = true;
        quote.note = "Built at the pad. It stays on the surface.";
        return quote;
    }
    if (from == to) {
        const double radius = ParkRadius(src);
        quote.ok = true;
        quote.departDv = CircularSpeed(src.mu, radius);
        quote.capture = radius;
        quote.seconds = 600.0;
        quote.note = "Circular orbit, 300 km above the atmosphere. The pad pays the insertion.";
        return quote;
    }
    const bool toMoon = dst.parent == from;
    const bool fromMoon = src.parent == to;
    if (toMoon || fromMoon) {
        const WorldDef &planet = toMoon ? src : dst;
        const WorldDef &moon = toMoon ? dst : src;
        const double inner = toMoon ? ParkRadius(planet) : moon.semiMajor;
        const double outer = toMoon ? moon.semiMajor : ParkRadius(planet);
        double dv1 = 0.0;
        double dv2 = 0.0;
        double tof = 0.0;
        if (!HohmannDv(planet.mu, inner, outer, dv1, dv2, tof)) {
            quote.note = "No transfer inside that gravity.";
            return quote;
        }
        quote.ok = true;
        quote.departDv = dv1;
        quote.arriveDv = dv2;
        quote.seconds = tof;
        quote.capture = rover ? dst.radius : ParkRadius(dst);
        quote.note = "Hohmann inside one planet's gravity. The pad pays it.";
        return quote;
    }
    const int origin = Heliocentric(from);
    const int dest = Heliocentric(to);
    if (origin < 0 || dest < 0) {
        quote.note = "No route between those bodies.";
        return quote;
    }
    double dv1 = 0.0;
    double dv2 = 0.0;
    double tof = 0.0;
    if (!HohmannDv(kWorlds[kWorldSun].mu, kWorlds[origin].semiMajor, kWorlds[dest].semiMajor, dv1, dv2, tof)) {
        quote.note = "No transfer.";
        return quote;
    }
    double depart = Oberth(kWorlds[origin].mu, ParkRadius(kWorlds[origin]), dv1);
    double arrive = Oberth(kWorlds[dest].mu, ParkRadius(kWorlds[dest]), dv2);
    if (from != origin) depart += CircularSpeed(src.mu, ParkRadius(src)) * 0.41421356237;
    if (to != dest) arrive += CircularSpeed(dst.mu, ParkRadius(dst)) * 0.41421356237;
    quote.ok = true;
    quote.departDv = depart;
    quote.arriveDv = arrive;
    quote.seconds = tof;
    quote.capture = rover ? dst.radius : ParkRadius(dst);
    quote.note = "Hohmann between the planets, patched at each end. Phasing wait is not included. The pad pays it.";
    return quote;
}

const std::vector<Pad> &Pads() { return kPads; }

int FirstPad(int world) {
    for (int i = 0; i < static_cast<int>(kPads.size()); ++i) {
        const Pad &pad = kPads[static_cast<std::size_t>(i)];
        if (pad.live && pad.world == world) return i;
    }
    return -1;
}

bool WorldHasPad(int world) { return FirstPad(world) >= 0; }

Commissioned Commission(entt::registry &world, int padIndex, bool rover, int dest, double elapsed, int built) {
    Commissioned out;
    out.built = built;
    if (padIndex < 0 || padIndex >= static_cast<int>(kPads.size())) return out;
    const Pad &pad = kPads[static_cast<std::size_t>(padIndex)];
    if (!pad.live) return out;
    const TransferQuote quote = QuoteTransfer(pad.world, dest, rover);
    if (!quote.ok) {
        out.message = quote.note;
        return out;
    }
    const int serial = ++out.built;
    const auto entity = world.create();
    const std::string name = (rover ? "Rover " : "Sat ") + std::to_string(serial);
    const Color palette[] = {{242, 196, 90, 255}, {120, 210, 230, 255}, {190, 150, 230, 255}, {150, 200, 170, 255},
                              {255, 140, 90, 255}};
    world.emplace<Name>(entity, Name{name});
    world.emplace<Kind>(entity, Kind{rover ? CraftKind::Rover : CraftKind::Satellite, palette[serial % 5]});
    world.emplace<Around>(entity, Around{pad.world});
    world.emplace<Stores>(entity, Stores{100.0f, 100.0f, 100.0f, 100.0f});
    world.emplace<ActiveOrder>(entity);
    world.emplace<PendingOrder>(entity);
    if (rover) {
        world.emplace<Cargo>(entity);
        world.emplace<Generator>(entity, Generator{"Solar panels", balance::kSolar, true, elapsed});
    } else {
        world.emplace<Radio>(entity, Radio{balance::kRadioPerSec});
        world.emplace<Generator>(entity, Generator{"Solar panels", balance::kSatSolar, true, elapsed});
    }
    if (quote.place) {
        const float lat = pad.latDeg * (PI / 180.0f);
        const float lon = pad.lonDeg * (PI / 180.0f);
        GiveSurface(world, entity, pad.world, lat, lon);
        world.get<ActiveOrder>(entity).status = "On the pad";
        out.message = name + " is on the pad at " + pad.name + ".";
        out.craft = entity;
        return out;
    }
    if (pad.world == dest) {
        if (rover) {
            world.destroy(entity);
            out.message = "A rover stays on the pad. Pick the same world.";
            return out;
        }
        GiveOrbit(world, entity, dest, static_cast<float>(quote.capture));
        world.get<ActiveOrder>(entity).status = "In orbit";
        out.message = name + " is in orbit of " + std::string(WorldAt(dest).name) + ".";
        out.craft = entity;
        return out;
    }
    Transit trip;
    trip.from = pad.world;
    trip.to = dest;
    trip.depart = elapsed;
    trip.arrive = elapsed + quote.seconds;
    trip.capture = static_cast<float>(quote.capture);
    trip.rover = rover;
    world.emplace<Transit>(entity, trip);
    world.get<ActiveOrder>(entity).status = "In transit";
    out.message = name + " is bound for " + std::string(WorldAt(dest).name) + ".";
    out.craft = entity;
    return out;
}

void AdvanceTransits(entt::registry &world, double elapsed) {
    std::vector<entt::entity> due;
    for (auto entity : world.view<Transit>()) {
        const auto &trip = world.get<Transit>(entity);
        if (elapsed + 1.0e-3 >= trip.arrive) due.push_back(entity);
    }
    for (entt::entity entity : due) {
        if (world.valid(entity) && world.all_of<Transit, ActiveOrder, Around>(entity)) Arrive(world, entity);
    }
}

bool WorldSelfTest(std::string &error) {
    if (std::string(WorldAt(kWorldMars).name) != "Mars") {
        error = "world 0 is not Mars";
        return false;
    }
    if (WorldAt(kWorldMars).radius != balance::kMarsRadiusMeters || WorldAt(kWorldMars).mu != balance::kMu) {
        error = "Mars catalog does not match balance";
        return false;
    }
    if (WorldAt(kWorldMars).atmosphere != balance::kAtmosphereMeters) {
        error = "Mars atmosphere does not match balance";
        return false;
    }
    const TransferQuote earth = QuoteTransfer(kWorldEarth, kWorldMars, false);
    const double days = earth.seconds / 86400.0;
    const double dv = earth.departDv + earth.arriveDv;
    if (!earth.ok || days < 150.0 || days > 400.0 || dv < 3000.0 || dv > 20000.0) {
        error = "Earth to Mars quote is outside a Hohmann";
        return false;
    }
    const TransferQuote phobos = QuoteTransfer(kWorldMars, kWorldPhobos, false);
    if (!phobos.ok || !(phobos.seconds > 100.0) || !(phobos.seconds < 86400.0) || !(phobos.departDv > 1.0)) {
        error = "Mars to Phobos quote failed";
        return false;
    }
    const TransferQuote pad = QuoteTransfer(kWorldMars, kWorldMars, true);
    if (!pad.ok || !pad.place) {
        error = "a rover on its own pad should stay there";
        return false;
    }
    if (QuoteTransfer(kWorldEarth, kWorldSun, false).ok) {
        error = "the Sun accepted a landing";
        return false;
    }
    if (WorldHasPad(kWorldEarth) || !WorldHasPad(kWorldMars)) {
        error = "a yard is awake off Mars, or Mars has none";
        return false;
    }
    int marsYards = 0;
    for (const Pad &pad : Pads()) {
        if (pad.world == kWorldMars && pad.live) marsYards += 1;
    }
    if (marsYards != 2) {
        error = "Mars does not have two yards";
        return false;
    }

    entt::registry world;
    const int padIndex = FirstPad(kWorldMars);
    const entt::entity craft = Commission(world, padIndex, false, kWorldEarth, 0.0, 0).craft;
    if (craft == entt::null || !world.all_of<Transit>(craft)) {
        error = "commission did not start a transit";
        return false;
    }
    const double arrive = world.get<Transit>(craft).arrive;
    AdvanceTransits(world, arrive + 1.0);
    if (world.all_of<Transit>(craft) || HomeOf(world, craft) != kWorldEarth || !world.all_of<Orbit>(craft)) {
        error = "transit did not arrive in Earth orbit";
        return false;
    }
    const TransferQuote outbound = QuoteTransfer(kWorldMars, kWorldEarth, false);
    const double capture = world.get<Orbit>(craft).semiMajor;
    if (std::fabs(capture - outbound.capture) > 1000.0) {
        error = "arrival orbit is not the quoted capture radius";
        return false;
    }
    return true;
}
