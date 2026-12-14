#pragma once

// One catalog for every planet and moon. Index 0 is Mars, so a craft with no
// Around component is still on Mars. Planet overview draws the focused world
// at the origin in the geo.hpp frame. The solar map uses a separate schematic
// and never shares those coordinates: a float cannot hold an AU and a rover.

#include "components.hpp"

#include <entt/entt.hpp>

#include <string>
#include <vector>

constexpr int kWorldMars = 0;
constexpr int kWorldSun = 1;
constexpr int kWorldMercury = 2;
constexpr int kWorldVenus = 3;
constexpr int kWorldEarth = 4;
constexpr int kWorldMoon = 5;
constexpr int kWorldPhobos = 6;
constexpr int kWorldDeimos = 7;
constexpr int kWorldJupiter = 8;
constexpr int kWorldIo = 9;
constexpr int kWorldEuropa = 10;
constexpr int kWorldGanymede = 11;
constexpr int kWorldCallisto = 12;
constexpr int kWorldSaturn = 13;
constexpr int kWorldTitan = 14;
constexpr int kWorldCount = 15;

struct WorldDef {
    int id{0};
    const char *name{"Mars"};
    int parent{-1};
    double radius{0.0};
    double mu{0.0};
    double atmosphere{0.0};
    double daySeconds{1.0};
    const char *dayName{"Sol"};
    double semiMajor{0.0};
    float phase0{0.0f};
    // 0 draws the orbit at semiMajor / 1 AU. A positive value is the moon's
    // ring on the schematic, in AU, so the moon is clickable beside its planet.
    float chartRing{0.0f};
    Color wire{210, 140, 90, 255};
};

struct Pad {
    int world{kWorldMars};
    const char *name{"Pad"};
    float latDeg{0.0f};
    float lonDeg{0.0f};
    // A recorded site that does not run. The chart does not explain why.
    bool live{false};
};

// Patched Hohmann. The pad pays it. The craft's tank is for later burns.
// Phasing wait is not part of the flight time.
struct TransferQuote {
    bool ok{false};
    bool place{false};
    double departDv{0.0};
    double arriveDv{0.0};
    double seconds{0.0};
    double capture{0.0};
    std::string note;
};

const WorldDef &WorldAt(int id);
float WorldRadius(int id);
int HomeOf(const entt::registry &world, entt::entity entity);
int Heliocentric(int id);

float ChartRadius(int id);
Vector3 ChartPos(int id, double elapsed);
Vector3 ChartTransfer(int from, int to, double depart, double arrive, double now);

TransferQuote QuoteTransfer(int from, int to, bool rover);
const std::vector<Pad> &Pads();
int FirstPad(int world);
bool WorldHasPad(int world);

// The launch screen writes the message and the serial onto the session.
struct Commissioned {
    entt::entity craft{entt::null};
    std::string message;
    int built{0};
};

Commissioned Commission(entt::registry &world, int padIndex, bool rover, int dest, double elapsed, int built);
void AdvanceTransits(entt::registry &world, double elapsed);
bool WorldSelfTest(std::string &error);
