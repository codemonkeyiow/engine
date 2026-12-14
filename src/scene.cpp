#include "scene.hpp"

#include "components.hpp"
#include "geo.hpp"
#include "worlds.hpp"

#include "raymath.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <utility>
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

void AddLandmark(entt::registry &world, const char *name, float latDeg, float lonDeg, bool drill, bool seismo,
                 const char *note) {
    const auto entity = world.create();
    Landmark mark;
    mark.name = name;
    mark.note = note;
    mark.lat = latDeg * DEG2RAD;
    mark.lon = lonDeg * DEG2RAD;
    mark.world = kWorldMars;
    mark.allowsDrill = drill;
    mark.allowsSeismometer = seismo;
    world.emplace<Landmark>(entity, mark);
}

struct MeshAccum {
    std::vector<float> pos;
    std::vector<float> nrm;
    std::vector<unsigned char> col;
};

void AddTri(MeshAccum &mesh, Vector3 a, Vector3 b, Vector3 c, Color ca, Color cb, Color cc, Vector3 hint) {
    Vector3 n = Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a));
    if (Vector3DotProduct(n, hint) < 0.0f) {
        std::swap(b, c);
        std::swap(cb, cc);
        n = Vector3Negate(n);
    }
    const float len = Vector3Length(n);
    if (len < 1.0e-6f) return;
    n = Vector3Scale(n, 1.0f / len);
    const Vector3 pts[3] = {a, b, c};
    const Color cols[3] = {ca, cb, cc};
    for (int i = 0; i < 3; ++i) {
        mesh.pos.push_back(pts[i].x);
        mesh.pos.push_back(pts[i].y);
        mesh.pos.push_back(pts[i].z);
        mesh.nrm.push_back(n.x);
        mesh.nrm.push_back(n.y);
        mesh.nrm.push_back(n.z);
        mesh.col.push_back(cols[i].r);
        mesh.col.push_back(cols[i].g);
        mesh.col.push_back(cols[i].b);
        mesh.col.push_back(cols[i].a);
    }
}

Model FinishMesh(const MeshAccum &mesh) {
    Mesh gpu{};
    const int verts = static_cast<int>(mesh.pos.size() / 3);
    gpu.vertexCount = verts;
    gpu.triangleCount = verts / 3;
    gpu.vertices = static_cast<float *>(MemAlloc(static_cast<unsigned int>(mesh.pos.size() * sizeof(float))));
    gpu.normals = static_cast<float *>(MemAlloc(static_cast<unsigned int>(mesh.nrm.size() * sizeof(float))));
    gpu.texcoords = static_cast<float *>(MemAlloc(static_cast<unsigned int>(static_cast<std::size_t>(verts) * 2 * sizeof(float))));
    gpu.colors = static_cast<unsigned char *>(MemAlloc(static_cast<unsigned int>(mesh.col.size())));
    std::memcpy(gpu.vertices, mesh.pos.data(), mesh.pos.size() * sizeof(float));
    std::memcpy(gpu.normals, mesh.nrm.data(), mesh.nrm.size() * sizeof(float));
    std::memcpy(gpu.colors, mesh.col.data(), mesh.col.size());
    std::memset(gpu.texcoords, 0, static_cast<std::size_t>(verts) * 2 * sizeof(float));
    return LoadModelFromMesh(gpu);
}

// About 1.8 m tall. One face is near-white so it reads as a glint under a flat shader.
Model BuildRock() {
    MeshAccum mesh;
    constexpr int kN = 7;
    constexpr int kRings = 5;
    const float ys[kRings] = {0.05f, 0.34f, 0.74f, 1.16f, 1.52f};
    const float rs[kRings] = {0.58f, 1.06f, 1.18f, 0.76f, 0.26f};
    Vector3 v[kRings * kN];
    for (int r = 0; r < kRings; ++r) {
        for (int i = 0; i < kN; ++i) {
            const float a = static_cast<float>(i) / static_cast<float>(kN) * PI * 2.0f;
            const float h = std::sin(static_cast<float>(r) * 12.9898f + static_cast<float>(i) * 78.233f) * 43758.5453f;
            const float f = h - std::floor(h);
            const float rad = rs[r] * (0.82f + 0.32f * f);
            const float y = std::max(0.0f, ys[r] + (f - 0.5f) * 0.14f);
            v[r * kN + i] = {std::cos(a) * rad, y, std::sin(a) * rad};
        }
    }
    const Color body{86, 68, 56, 255};
    const Color shade{58, 46, 40, 255};
    const Color shine{248, 250, 252, 255};
    const Color glint{206, 214, 222, 255};
    for (int r = 0; r < kRings - 1; ++r) {
        for (int i = 0; i < kN; ++i) {
            const int j = (i + 1) % kN;
            const Vector3 a = v[r * kN + i];
            const Vector3 b = v[r * kN + j];
            const Vector3 c = v[(r + 1) * kN + j];
            const Vector3 d = v[(r + 1) * kN + i];
            const Vector3 mid = Vector3Scale(Vector3Add(Vector3Add(a, b), Vector3Add(c, d)), 0.25f);
            const bool facet = (r == 2 && i == 1) || (r == 1 && i == 5);
            const bool edge = (r == 2 && i == 2) || (r == 1 && i == 4);
            const Color face = facet ? shine : (edge ? glint : ((r + i) % 2 == 0 ? body : shade));
            AddTri(mesh, a, b, c, face, face, face, {mid.x, 0.0f, mid.z});
            AddTri(mesh, a, c, d, face, face, face, {mid.x, 0.0f, mid.z});
        }
    }
    const Vector3 bottom{0.0f, 0.0f, 0.0f};
    const Vector3 top{0.06f, 1.74f, -0.04f};
    for (int i = 0; i < kN; ++i) {
        const int j = (i + 1) % kN;
        AddTri(mesh, bottom, v[j], v[i], shade, shade, shade, {0.0f, -1.0f, 0.0f});
        const Color cap = i == 3 ? shine : body;
        AddTri(mesh, top, v[(kRings - 1) * kN + i], v[(kRings - 1) * kN + j], cap, cap, cap, {0.0f, 1.0f, 0.0f});
    }
    return FinishMesh(mesh);
}

// A cluster of shards. The tips are white so a tint still leaves a glint.
Model BuildFind() {
    MeshAccum mesh;
    const Color body{176, 206, 220, 255};
    const Color tip{255, 255, 255, 255};
    const auto spike = [&](Vector3 base, float height, float radius, int sides, float yaw) {
        const Vector3 apex{base.x, base.y + height, base.z};
        Vector3 foot[6];
        for (int i = 0; i < sides; ++i) {
            const float a = yaw + static_cast<float>(i) / static_cast<float>(sides) * PI * 2.0f;
            foot[i] = {base.x + std::cos(a) * radius, 0.0f, base.z + std::sin(a) * radius};
        }
        for (int i = 0; i < sides; ++i) {
            const int j = (i + 1) % sides;
            const Vector3 mid{(foot[i].x + foot[j].x) * 0.5f, 0.0f, (foot[i].z + foot[j].z) * 0.5f};
            AddTri(mesh, foot[i], foot[j], apex, body, body, tip, {mid.x - base.x, 0.15f, mid.z - base.z});
            AddTri(mesh, base, foot[j], foot[i], body, body, body, {0.0f, -1.0f, 0.0f});
        }
    };
    spike({0.0f, 0.0f, 0.0f}, 1.9f, 0.32f, 5, 0.2f);
    spike({0.52f, 0.0f, 0.16f}, 1.12f, 0.18f, 4, 0.6f);
    spike({-0.34f, 0.0f, 0.42f}, 0.82f, 0.16f, 4, 1.1f);
    return FinishMesh(mesh);
}

void AddRover(entt::registry &world, const char *name, Color color, float latDeg, float lonDeg, const char *source,
              float watts, bool needsSun) {
    const auto entity = world.create();
    world.emplace<Name>(entity, Name{name});
    world.emplace<Kind>(entity, Kind{CraftKind::Rover, color});
    world.emplace<Around>(entity, Around{kWorldMars});
    world.emplace<Body>(entity, Body{latDeg * DEG2RAD, lonDeg * DEG2RAD, static_cast<float>(balance::kMarsRadiusMeters)});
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
    world.emplace<Orbit>(entity, orbit);
    world.emplace<Stores>(entity, Stores{fuel, fuel, 100.0f, 100.0f});
    world.emplace<Generator>(entity, Generator{"Solar panels", balance::kSatSolar, true});
    world.emplace<ActiveOrder>(entity);
    world.emplace<PendingOrder>(entity);
    world.emplace<Radio>(entity, Radio{balance::kRadioPerSec});
}

void SpawnDebugCamera(entt::registry &world) {
    const auto entity = world.create();
    auto &fly = world.emplace<FlyControl>(entity);
    const float pullback = WorldRadius(kWorldMars) * 4.0f;
    fly.position = {0.0f, pullback * 0.35f, pullback};
    world.emplace<CameraRig>(entity);
}

}  // namespace

void SpawnFleet(entt::registry &world) {
    AddLandmark(world, "Landing", -18.0f, 12.0f, true, true, "Pale breccia beside the yard. One face is light and broken.");
    AddLandmark(world, "Ridge", -6.0f, 38.0f, true, false, "Dark vesicular rock. The holes in it are open.");
    AddLandmark(world, "Crater", 14.0f, 24.0f, true, true, "Glassy impact melt. A bright face sits on the rim.");
    AddLandmark(world, "Dunes", 28.0f, -16.0f, false, true, "Wind-packed crust. A glint sits under the surface.");
    AddLandmark(world, "Canyon", -32.0f, -42.0f, true, true, "Layered outcrop. The beds step down the wall.");
    AddLandmark(world, "Ice", 6.0f, -58.0f, false, true, "Bright ice. The edge stays hard in the sun.");
    AddLandmark(world, "Peak", 40.0f, 48.0f, true, false, "Sintered stone. The surface is fused and dark.");
    AddLandmark(world, "Basin", -12.0f, 78.0f, true, true, "Pale yard stone. The same rock as the pad.");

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
    assets.rock = BuildRock();
    assets.find = BuildFind();
    assets.artefactsReady = assets.rock.meshCount > 0 && assets.find.meshCount > 0;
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
    if (assets.artefactsReady) {
        UnloadModel(assets.rock);
        UnloadModel(assets.find);
    }
    assets = {};
    world.clear();
}
