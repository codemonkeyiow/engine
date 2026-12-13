#include "scene.hpp"

#include "components.hpp"
#include "geo.hpp"
#include "worlds.hpp"

#include "raymath.h"

#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace {

float ToMeters(float legacyRadius) {
    return static_cast<float>(static_cast<double>(legacyRadius) / 10.0 * balance::kMarsRadiusMeters);
}

float DecayToSols(float semiMajor, float eccentricity, float sols) {
    const float peri = semiMajor * (1.0f - eccentricity);
    const float floor = static_cast<float>(balance::kMarsRadiusMeters + balance::kAtmosphereMeters);
    return (peri - floor) / sols;
}

void Near(float latDeg, float lonDeg, float eastM, float northM, float &outLat, float &outLon) {
    double lat = 0.0;
    double lon = 0.0;
    OffsetSurface(latDeg * DEG2RAD, lonDeg * DEG2RAD, balance::kMarsRadiusMeters, eastM, northM, lat, lon);
    outLat = static_cast<float>(lat * RAD2DEG);
    outLon = static_cast<float>(lon * RAD2DEG);
}

void AddLandmark(entt::registry &world, const char *name, float latDeg, float lonDeg, bool drill, bool seismo) {
    const auto entity = world.create();
    Landmark mark;
    mark.name = name;
    mark.lat = latDeg * DEG2RAD;
    mark.lon = lonDeg * DEG2RAD;
    mark.world = kWorldMars;
    mark.allowsDrill = drill;
    mark.allowsSeismometer = seismo;
    world.emplace<Landmark>(entity, mark);
}

void AddRover(entt::registry &world, const char *name, Color color, float latDeg, float lonDeg, const char *source,
              float watts, bool needsSun) {
    const auto entity = world.create();
    world.emplace<Name>(entity, Name{name});
    world.emplace<Kind>(entity, Kind{CraftKind::Rover, color});
    world.emplace<Around>(entity, Around{kWorldMars});
    world.emplace<Body>(entity, Body{latDeg * DEG2RAD, lonDeg * DEG2RAD, static_cast<float>(balance::kMarsRadiusMeters)});
    world.emplace<Pose>(entity);
    world.emplace<Stores>(entity, Stores{120.0f, 120.0f, 100.0f, 100.0f});
    world.emplace<Generator>(entity, Generator{source, watts, needsSun});
    world.emplace<ActiveOrder>(entity);
    world.emplace<PendingOrder>(entity);
    world.emplace<Cargo>(entity);
}

void AddSatellite(entt::registry &world, const char *name, Color color, OrbitClass klass, float semiMajor,
                  float eccentricity, float incDeg, float raanDeg, float argDeg, float meanDeg, float decayPerSol,
                  float fuel) {
    const auto entity = world.create();
    world.emplace<Name>(entity, Name{name});
    world.emplace<Kind>(entity, Kind{CraftKind::Satellite, color});
    world.emplace<Around>(entity, Around{kWorldMars});
    Orbit orbit;
    orbit.klass = klass;
    orbit.semiMajor = semiMajor;
    orbit.eccentricity = eccentricity;
    orbit.inclination = incDeg * DEG2RAD;
    orbit.raan = raanDeg * DEG2RAD;
    orbit.argPerigee = argDeg * DEG2RAD;
    orbit.meanAnomaly = meanDeg * DEG2RAD;
    orbit.period = static_cast<float>(KeplerPeriod(orbit.semiMajor, balance::kMu));
    orbit.decayPerSol = decayPerSol;
    orbit.alive = true;
    const Vector3 pos = KeplerPosition(
        KeplerElements{orbit.semiMajor, orbit.eccentricity, orbit.inclination, orbit.raan, orbit.argPerigee, orbit.meanAnomaly});
    float lat = 0.0f;
    float lon = 0.0f;
    LatLonOf(pos, lat, lon);
    world.emplace<Body>(entity, Body{lat, lon, Vector3Length(pos)});
    world.emplace<Pose>(entity);
    world.emplace<Orbit>(entity, orbit);
    world.emplace<Stores>(entity, Stores{fuel, fuel, 100.0f, 100.0f});
    world.emplace<Generator>(entity, Generator{"Solar panels", balance::kSatSolar, true});
    world.emplace<ActiveOrder>(entity);
    world.emplace<PendingOrder>(entity);
    world.emplace<Radio>(entity, Radio{balance::kRadioPerSec});
}

void SpawnDebugCamera(entt::registry &world) {
    const auto entity = world.create();
    auto &transform = world.emplace<Pose>(entity);
    const float pullback = static_cast<float>(balance::kMarsRadiusMeters * 4.0);
    transform.position = {0.0f, pullback * 0.35f, pullback};
    world.emplace<FlyControl>(entity);
    world.emplace<CameraRig>(entity);
}

}  // namespace

void SpawnFleet(entt::registry &world) {
    AddLandmark(world, "Landing", -18.0f, 12.0f, true, true);
    AddLandmark(world, "Ridge", -6.0f, 38.0f, true, false);
    AddLandmark(world, "Crater", 14.0f, 24.0f, true, true);
    AddLandmark(world, "Dunes", 28.0f, -16.0f, false, true);
    AddLandmark(world, "Canyon", -32.0f, -42.0f, true, true);
    AddLandmark(world, "Ice", 6.0f, -58.0f, false, true);
    AddLandmark(world, "Peak", 40.0f, 48.0f, true, false);
    AddLandmark(world, "Basin", -12.0f, 78.0f, true, true);

    float lat = 0.0f;
    float lon = 0.0f;
    Near(-18.0f, 12.0f, 1800.0f, 400.0f, lat, lon);
    AddRover(world, "Rover Pathfinder", {242, 196, 90, 255}, lat, lon, "Solar panels", balance::kSolar, true);
    Near(-18.0f, 12.0f, -600.0f, 1500.0f, lat, lon);
    AddRover(world, "Rover Surveyor", {255, 140, 90, 255}, lat, lon, "RTG", balance::kRtg, false);
    Near(28.0f, -16.0f, 2200.0f, -500.0f, lat, lon);
    AddRover(world, "Rover Sojourner", {230, 210, 150, 255}, lat, lon, "Solar panels", balance::kSolar, true);
    Near(-32.0f, -42.0f, 900.0f, 1600.0f, lat, lon);
    AddRover(world, "Rover Opportunity", {190, 140, 90, 255}, lat, lon, "Solar panels", balance::kSolar, true);
    Near(6.0f, -58.0f, 2500.0f, 700.0f, lat, lon);
    AddRover(world, "Rover Curiosity", {210, 90, 70, 255}, lat, lon, "RTG", balance::kRtg, false);

    // Altitudes are the old scene's radii (Mars was 10) scaled onto the real planet.
    // Periods come from Mars' gravity, not from those legacy orbit times.
    const float skim = ToMeters(12.2f);
    const float drift = ToMeters(13.0f);
    const float wane = ToMeters(13.8f);
    const float ember = ToMeters(14.8f);
    const float molniyaA = ToMeters(13.2f / 0.38f);
    AddSatellite(world, "High Apex", {120, 210, 230, 255}, OrbitClass::High, ToMeters(24.0f), 0.0f, 18.0f, 15.0f, 0.0f,
                 50.0f, 0.0f, 100.0f);
    AddSatellite(world, "High Zenith", {90, 180, 220, 255}, OrbitClass::High, ToMeters(31.0f), 0.0f, 40.0f, 120.0f, 0.0f,
                 210.0f, 0.0f, 90.0f);
    AddSatellite(world, "Molniya North", {190, 150, 230, 255}, OrbitClass::Molniya, molniyaA, 0.62f, 63.4f, 25.0f, -90.0f,
                 180.0f, 0.0f, 70.0f);
    AddSatellite(world, "Molniya Dusk", {160, 120, 210, 255}, OrbitClass::Molniya, molniyaA, 0.62f, 63.4f, 140.0f, -90.0f,
                 30.0f, 0.0f, 70.0f);
    AddSatellite(world, "Low Skim", {150, 200, 170, 255}, OrbitClass::Low, skim, 0.0f, 12.0f, 5.0f, 0.0f, 15.0f,
                 DecayToSols(skim, 0.0f, 140.0f), 40.0f);
    AddSatellite(world, "Low Drift", {130, 186, 160, 255}, OrbitClass::Low, drift, 0.02f, 28.0f, 70.0f, 0.0f, 100.0f,
                 DecayToSols(drift, 0.02f, 200.0f), 40.0f);
    AddSatellite(world, "Low Wane", {120, 170, 150, 255}, OrbitClass::Low, wane, 0.0f, 50.0f, 150.0f, 0.0f, 190.0f,
                 DecayToSols(wane, 0.0f, 260.0f), 36.0f);
    AddSatellite(world, "Low Ember", {110, 160, 140, 255}, OrbitClass::Low, ember, 0.03f, 72.0f, 230.0f, 0.0f, 280.0f,
                 DecayToSols(ember, 0.03f, 320.0f), 36.0f);

    SpawnDebugCamera(world);
}

bool FindAsset(const char *file, std::string &out) {
    const std::string direct = std::string("assets/models/") + file;
    const std::string fromBuild = std::string("../assets/models/") + file;
    if (FileExists(direct.c_str())) {
        out = direct;
        return true;
    }
    if (FileExists(fromBuild.c_str())) {
        out = fromBuild;
        return true;
    }
    return false;
}

bool LoadCraftModel(Model &model, const char *file) {
    std::string path;
    if (!FindAsset(file, path)) {
        std::fprintf(stderr, "craft model not found: %s\n", file);
        return false;
    }
    model = LoadModel(path.c_str());
    if (model.meshCount <= 0) {
        std::fprintf(stderr, "craft model failed to load: %s\n", path.c_str());
        return false;
    }
    return true;
}

// mars_landing_yard.hgt: magic "YARD", uint32 n, float size, then n*n float heights.
// Column is east, row is north, both linspace(-size/2, size/2, n). Little endian.
bool LoadYardMap(YardMap &yard, const char *file) {
    std::string path;
    if (!FindAsset(file, path)) {
        std::fprintf(stderr, "landing yard heights not found: %s\n", file);
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    char magic[4] = {};
    std::uint32_t n = 0;
    float size = 0.0f;
    in.read(magic, 4);
    in.read(reinterpret_cast<char *>(&n), sizeof(n));
    in.read(reinterpret_cast<char *>(&size), sizeof(size));
    if (!in || magic[0] != 'Y' || magic[1] != 'A' || magic[2] != 'R' || magic[3] != 'D' || n < 2 || n > 1024 ||
        size < 100.0f) {
        std::fprintf(stderr, "landing yard heights are unreadable: %s\n", path.c_str());
        return false;
    }
    const std::size_t count = static_cast<std::size_t>(n) * static_cast<std::size_t>(n);
    std::vector<float> height(count);
    in.read(reinterpret_cast<char *>(height.data()), static_cast<std::streamsize>(count * sizeof(float)));
    if (!in) {
        std::fprintf(stderr, "landing yard heights are short: %s\n", path.c_str());
        return false;
    }
    float minUp = height[0];
    float maxUp = height[0];
    for (float value : height) {
        if (value < minUp) minUp = value;
        if (value > maxUp) maxUp = value;
    }
    yard.n = static_cast<int>(n);
    yard.size = size;
    yard.minUp = minUp;
    yard.maxUp = maxUp;
    yard.height = std::move(height);
    return true;
}

SceneAssets LoadScene(entt::registry &world) {
    SpawnFleet(world);
    SceneAssets assets;
    assets.note = "Select a craft, then Control. System opens the solar map.";
    // Meter-scale glTF. Sculta is Z-up; the exporter writes glTF Y-up as (x, z, -y),
    // so a nose along -Y lands on +Z and the wheels sit on Y = 0.
    assets.curiosityReady = LoadCraftModel(assets.curiosity, "curiosity.glb");
    assets.opportunityReady = LoadCraftModel(assets.opportunity, "opportunity.glb");
    assets.sojournerReady = LoadCraftModel(assets.sojourner, "sojourner.glb");
    assets.mroReady = LoadCraftModel(assets.mro, "mro.glb");
    assets.odysseyReady = LoadCraftModel(assets.odyssey, "odyssey.glb");
    // Landing yard only. X is east, Y is up, Z is north, origin is the Landing site.
    // Raylib keeps mesh indices in 16 bits, so the ground is a 255^2 heightfield.
    assets.yardReady = LoadCraftModel(assets.yard, "mars_landing_yard.glb") && LoadYardMap(assets.yardMap, "mars_landing_yard.hgt");
    if (!assets.yardReady && assets.yard.meshCount > 0) UnloadModel(assets.yard);
    return assets;
}

void UnloadScene(entt::registry &world, SceneAssets &assets) {
    auto meshes = world.view<MeshRenderer>();
    for (auto entity : meshes) {
        auto &rendered = meshes.get<MeshRenderer>(entity);
        if (!rendered.ownsTextures && rendered.model.materialCount > 0) {
            rendered.model.materials[0].maps[MATERIAL_MAP_ALBEDO].texture.id = 0;
        }
        UnloadModel(rendered.model);
    }
    if (assets.curiosityReady) UnloadModel(assets.curiosity);
    if (assets.opportunityReady) UnloadModel(assets.opportunity);
    if (assets.sojournerReady) UnloadModel(assets.sojourner);
    if (assets.mroReady) UnloadModel(assets.mro);
    if (assets.odysseyReady) UnloadModel(assets.odyssey);
    if (assets.yardReady) UnloadModel(assets.yard);
    assets = {};
    world.clear();
}
