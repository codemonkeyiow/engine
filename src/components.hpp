#pragma once

#include "raylib.h"

#include <string>
#include <vector>

// Pose is an entity's world transform. Rotation is degrees, XYZ.
// Named Pose because raylib already defines Transform.
struct Pose {
    Vector3 position{0.0f, 0.0f, 0.0f};
    Vector3 rotation{0.0f, 0.0f, 0.0f};
    Vector3 scale{1.0f, 1.0f, 1.0f};
};

// MeshRenderer draws a raylib model. When ownsTextures is false, the albedo
// texture is shared and must be cleared before UnloadModel.
struct MeshRenderer {
    Model model{};
    Color tint{255, 255, 255, 255};
    bool ownsTextures{true};
};

struct Spinner {
    float degreesPerSecond{25.0f};
};

// FlyControl is the developer camera. Yaw and pitch are radians.
struct FlyControl {
    float yaw{0.0f};
    float pitch{-0.25f};
    float walkSpeed{800000.0f};
    float sprintSpeed{3000000.0f};
};

struct CameraRig {
    float fovy{55.0f};
};

enum class CraftKind { Rover, Satellite };

enum class OrderKind { None, Move, Science, Drill, Deploy, Recharge };

struct Name {
    std::string text;
};

struct Kind {
    CraftKind kind{CraftKind::Rover};
    Color color{242, 196, 90, 255};
};

// Lat/lon are radians. radius is distance from the planet center.
// For a satellite this is derived from Orbit every tick.
struct Body {
    float lat{0.0f};
    float lon{0.0f};
    float radius{10.0f};
};

enum class OrbitClass { Low, High, Molniya };

// Kepler elements in the geo.hpp frame. period is sim-seconds for one revolution.
// decayPerSol shrinks semiMajor. alive is false after periapsis hits the atmosphere.
struct Orbit {
    OrbitClass klass{OrbitClass::Low};
    float semiMajor{15.0f};
    float eccentricity{0.0f};
    float inclination{0.0f};
    float raan{0.0f};
    float argPerigee{0.0f};
    float meanAnomaly{0.0f};
    float period{40.0f};
    float decayPerSol{0.0f};
    bool alive{true};
};

struct Stores {
    float fuel{100.0f};
    float fuelMax{100.0f};
    float energy{100.0f};
    float energyMax{100.0f};
};

struct Generator {
    std::string source;
    float watts{0.0f};
    bool needsSun{true};
    // Sim time the hardware was built. Output falls from this moment.
    double born{0.0};
};

struct Waypoint {
    float lat{0.0f};
    float lon{0.0f};
};

struct Route {
    std::vector<Waypoint> points;
    int index{0};
};

// Menu burn target. Radii are meters from the center of Mars. Angles are radians.
struct OrbitAim {
    bool set{false};
    float periRadius{0.0f};
    float apoRadius{0.0f};
    float inclination{0.0f};
    float raan{0.0f};
    float argPerigee{0.0f};
};

struct ActiveOrder {
    OrderKind kind{OrderKind::None};
    Route route{};
    OrbitAim aim{};
    float remaining{0.0f};
    std::string status;
};

struct PendingOrder {
    bool waiting{false};
    OrderKind kind{OrderKind::None};
    Route route{};
    float duration{0.0f};
};

struct Cargo {
    float science{0.0f};
    float capacity{40.0f};
};

struct Radio {
    float watts{6.0f};
};

// Which catalog world this craft is on or orbiting. 0 is Mars.
struct Around {
    int world{0};
};

// Heliocentric or planet-to-moon flight. Times are sim seconds on the clock.
// The craft has no Body until it arrives. The pad pays the delta-v.
struct Transit {
    int from{0};
    int to{0};
    double depart{0.0};
    double arrive{0.0};
    float capture{0.0f};
    bool rover{false};
};

struct Landmark {
    std::string name;
    int world{0};
    float lat{0.0f};
    float lon{0.0f};
    bool allowsDrill{true};
    bool allowsSeismometer{true};
    bool drilled{false};
    bool surveyed{false};
    bool hasSeismometer{false};
};

// Tuned in one place. Distances are meters. Time is real seconds.
// Energy numbers are a battery gauge, not SI watt-hours. Rates are per real second.
namespace balance {
constexpr double kMarsRadiusMeters = 3389500.0;
constexpr double kMu = 4.2828372e13;          // m^3/s^2
constexpr double kSolSeconds = 88775.244;     // one Martian day
constexpr double kAtmosphereMeters = 50000.0; // periapsis below this dies
constexpr double kDriveMetersPerSec = 0.042;  // Curiosity-class
constexpr float kOrbitViewDist = static_cast<float>(kMarsRadiusMeters * 7.0);
// 120 fuel lasts about 30 km. Science spends a few units on top of that.
constexpr float kDriveFuelPerSec = 0.00014f;
constexpr float kDriveEnergyPerSec = 0.012f;
constexpr float kScienceSeconds = 180.0f;
constexpr float kDrillSeconds = 600.0f;
constexpr float kDeploySeconds = 180.0f;
constexpr float kScienceFuel = 3.0f / 180.0f;
constexpr float kScienceEnergy = 6.0f / 180.0f;
constexpr float kDrillFuel = 8.0f / 600.0f;
constexpr float kDrillEnergy = 12.0f / 600.0f;
constexpr float kDeployFuel = 4.0f / 180.0f;
constexpr float kDeployEnergy = 6.0f / 180.0f;
constexpr float kScienceYield = 8.0f;
constexpr float kDrillYield = 12.0f;
constexpr float kDeployYield = 6.0f;
constexpr float kSolar = 0.005f;
constexpr float kRtg = 0.003f;
constexpr float kSatSolar = 0.01f;
constexpr float kRadioPerSec = 0.02f;
// Standby draw, always on. A fresh source covers it. An old one does not.
constexpr float kHotel = 0.0022f;
constexpr float kHotelSat = 0.0035f;
// Output fades toward a floor. The loss per sol shrinks as the source ages.
constexpr double kSolarTau = 90.0 * kSolSeconds;
constexpr double kSolarFloor = 0.16;
constexpr double kRtgTau = 520.0 * kSolSeconds;
constexpr double kRtgFloor = 0.55;
constexpr float kBurnFuelPerSec = 0.05f;
constexpr float kBurnRadPerSec = 0.002f; // about 0.1 deg/s of plane change
constexpr float kLandmarkReach = static_cast<float>(200.0 / kMarsRadiusMeters);
constexpr float kArrive = static_cast<float>(30.0 / kMarsRadiusMeters);
constexpr int kMaxWaypoints = 12;
constexpr float kRouteMeters = 50000.0f;
}  // namespace balance
