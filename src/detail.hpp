#pragma once

// Shared by the planet simulation, the orders, and the views. Not the public API.
// The frame loop in systems.hpp is what main.cpp calls.

#include "scene.hpp"
#include "session.hpp"
#include "worlds.hpp"
#include "geo.hpp"

#include "raymath.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

namespace detail {

struct CloseupTune {
    float dist;
    float pitch;
    float lookY;
};

// The time multiplier climbs this many times per real second, then falls at the
// same rate. The peak is whatever height makes the area under that triangle
// equal the sim wait, so a long wait peaks much higher than a short one.
constexpr float kAccelRampPerSec = 8000.0f;

// A route is yellow once a satellite has uplinked it. Until then it stays red.
// Green is on the craft. Yellow is planned and not confirmed. Red is confirmed and not beamed yet.
constexpr Color kRouteActive{80, 220, 110, 255};

constexpr Color kRoutePlanned{255, 210, 90, 255};

constexpr Color kRouteUnsent{214, 36, 32, 255};

struct OrderWatch {
    entt::entity entity{entt::null};
    OrderKind kind{OrderKind::None};
    bool aim{false};
    float fuel{0.0f};
    float energy{0.0f};
};

struct Layout {
    Rectangle top{};
    Rectangle list{};
    Rectangle profile{};
    Rectangle tools{};
};

struct CenterConfirm {
    Rectangle block{};
    Rectangle clear{};
    int textX{0};
    int textY{0};
    int font{28};
};

struct OrderBar {
    Rectangle view{};
};

struct LocalPoint {
    float east;
    float up;
    float north;
};

struct HoverLabel {
    Vector3 at;
    std::string text;
};

struct RouteCursor {
    Vector3 at{0.0f, 0.35f, 0.0f};
    bool onPlane{true};
};

struct RouteMark {
    Vector3 at;
    Color color;
};

struct LandmarkPlace {
    Vector3 at{};
    Vector3 center{};
    float scale{1.0f};
};

// Editable orbit rows, in list order: apoapsis, periapsis, inclination, node, argument of periapsis.
// Row numbers count StatLine rows after the ORBIT header. Altitude, speed, period, and eccentricity sit between them.
constexpr int kFieldApo = 0;

constexpr int kFieldPeri = 1;

constexpr int kFieldInc = 2;

constexpr int kFieldNode = 3;

constexpr int kFieldArg = 4;

constexpr int kFieldCount = 5;

constexpr int kFieldRow[kFieldCount] = {0, 1, 5, 7, 8};

struct OrbitNumbers {
    double periKm{0.0};
    double apoKm{0.0};
    double incDeg{0.0};
    double nodeDeg{0.0};
    double argDeg{0.0};
};

Vector3 SunDirection(double elapsed);
bool Lit(Vector3 position, Vector3 sun);
float MarsR();
float AtmoFloor();
float FootprintAngle(float orbitRadius, float surface = 0.0f);
Vector3 BodyPosition(const Body &body);
KeplerElements Elements(const Orbit &orbit);
Vector3 OrbitWorld(const Orbit &orbit);
const char *OrderName(OrderKind kind);
entt::entity NearestLandmark(const entt::registry &world, const Body &body, int home);
bool SatelliteSees(const entt::registry &world, entt::entity satellite, entt::entity rover);
bool RoverInContact(const entt::registry &world, entt::entity rover);
float NextPassSeconds(const entt::registry &world, entt::entity rover);
void SyncSatellites(entt::registry &world);
void DeliverPending(entt::registry &world);
void StepOrbitAim(Orbit &orbit, ActiveOrder &order, Stores &stores, float dt, Vector3 before, float surface,
                    float atmosphere);
void AdvanceSatellite(entt::registry &world, float dt);
void DriveRovers(entt::registry &world, float dt);
void WorkRovers(entt::registry &world, float dt);
float SourceFraction(bool solar, double ageSeconds);
float SourceOutput(const Generator &generator, double elapsed);
float HotelDraw(const entt::registry &world, entt::entity entity);
void GeneratePower(entt::registry &world, Vector3 sun, float dt, double elapsed);
double RouteDriveSeconds(float lat, float lon, const std::vector<Waypoint> &points, int index, double surface);
void ConsiderEvent(double &best, bool &any, double seconds);
float ProducingWatts(const entt::registry &world, entt::entity entity, Vector3 sun, double elapsed);
double BurnSeconds(const Orbit &orbit, const ActiveOrder &order, float fuel, float surface = 0.0f);
double TankSeconds(float fuel, float energy, float fuelRate, float energyRate, float generated);
std::optional<double> NextEventSeconds(const entt::registry &world, const Clock &clock);
std::vector<OrderWatch> WatchOrders(const entt::registry &world);
bool WatchedEvent(const entt::registry &world, const std::vector<OrderWatch> &before);
void DrainRadios(entt::registry &world, float dt);
entt::entity OrderTarget(const Session &session);
std::string CutPrompt(int count);
bool CutTargets(const Session &session, entt::entity entity);
Route CutPreview(const Route &route, int cut);
void SelectCraft(const entt::registry &world, Session &session, entt::entity craft, bool satellite);
void EnterControl(const entt::registry &world, Session &session);
void LeaveControl(Session &session, Clock &clock);
int MovePointCount(const ActiveOrder &active, const PendingOrder &pending);
std::string QueuedNote(const entt::registry &world, entt::entity craft);
void GiveOrder(entt::registry &world, Session &session, entt::entity craft, const ActiveOrder &order);
bool IssueWork(entt::registry &world, Session &session, entt::entity craft, entt::entity markEntity, OrderKind kind);
void AppendWaypoint(entt::registry &world, Session &session, entt::entity craft, Waypoint point);
int ActiveMoveCount(const entt::registry &world, entt::entity craft);
bool HasPendingMove(const entt::registry &world, entt::entity craft);
bool PopGreenPoint(entt::registry &world, Session &session, entt::entity craft);
void PopWaypoint(entt::registry &world, Session &session, entt::entity craft);
void ConfirmGreenCut(entt::registry &world, Session &session);
void CancelGreenCut(Session &session);
void StageGreenRemoval(entt::registry &world, Session &session, entt::entity craft);
void RefreshCut(const entt::registry &world, Session &session);
void ConfirmDraft(entt::registry &world, Session &session);
Color CraftColor(const entt::registry &world, entt::entity entity);
float SolsLeft(const Orbit &orbit, float floor);
float AtmoFloorOf(const entt::registry &world, entt::entity entity);
const char *LifeUnit(int home);
const char *ClassName(OrbitClass klass);
std::string PassText(float seconds);
Rectangle CraftRow(int index);
float AccelerateMultiplier(float current, double remaining, float frame);
Rectangle AccelerateRect();
void DrawFadeWash(float cx, float cy, float radiusX, float radiusY, Color inner);
void DrawAccelerateButton(bool hot);
bool IsSatellite(const entt::registry &world, entt::entity entity);
bool AccelerateView(const entt::registry &world, const Session &session);
std::vector<entt::entity> CraftsOf(const entt::registry &world, int focus);
Layout BuildLayout(int width, int height, GameView view, bool profileOpen, bool showTools);
bool ShowRouteConfirm(const entt::registry &world, const Session &session);
bool ShowCutConfirm(const entt::registry &world, const Session &session);
bool ShowOrbitConfirm(const entt::registry &world, const Session &session);
CenterConfirm MakeCenterConfirm(int width, int height);
bool SatelliteControl(const entt::registry &world, const Session &session);
Rectangle ProfileButton(const Layout &layout, float fromBottom);
Rectangle BackCorner(int width, int height);
void DrawBackButton(int width, int height);
void DrawProfileConfirm(const Layout &layout);
Rectangle ArtefactCardRect(const entt::registry &world, const Session &session);
void ArtefactButtons(Rectangle card, const Landmark &mark, Rectangle &primary, Rectangle &seismo);
bool LandmarkInReach(const entt::registry &world, entt::entity craft, const Landmark &mark);
bool OverUi(const Layout &layout, const Session &session, const entt::registry &world, Vector2 mouse, int width, int height);
std::string FormatClock(float scale);
OrderBar MakeOrderBar(const Layout &layout);
void AnchorSatelliteCard(const entt::registry &world, const Session &session, Camera3D camera, Layout &layout, int width,
                         int height);
void DrawBar(int x, int y, int width, float fraction, Color fill);
bool Button(Rectangle rect, const char *label, bool hot);
void DrawCenterConfirm(int width, int height, const char *button);
void DrawOverheadWarning(const entt::registry &world, const Session &session);
std::string FormatKm(double meters);
std::string FormatPeriod(double seconds);
std::string FormatDeg(double radians, bool wrap360);
std::string FormatLatLon(double radians, bool latitude);
std::string FormatSpeed(double radiusMeters, double semiMajorMeters, double mu = balance::kMu);
std::string FormatRate(float perSec, bool producing, const char *dark);
std::string FormatSun(bool lit, float elevationDeg, bool satellite);
int StatsOrigin(const Layout &layout);
Rectangle OrbitFieldRect(int field, int right, int origin, int limit);
double Wrap360(double degrees);
double WrapSigned180(double degrees);
OrbitNumbers ReadOrbit(const Orbit &orbit, double surface);
std::string PlainKmText(double km);
std::string PlainDegText(double degrees);
bool ParseEditNumber(const std::string &text, double &out);
std::string FieldLiveText(int field, const OrbitNumbers &numbers, bool plain);
std::string OrbitFieldShown(const Session &session, entt::entity entity, int field, const OrbitNumbers &numbers);
void SyncOrbitEdit(const entt::registry &world, Session &session);
void FocusOrbitField(const entt::registry &world, Session &session, int field);
void TypeOrbitField(Session &session);
void ConfirmOrbitEdit(entt::registry &world, Session &session);
void StatLine(int x, int right, int &y, int limit, const char *label, const std::string &value);
void StatEdit(int x, int right, int &y, int limit, const char *label, const std::string &value, bool focused);
void DrawCraftStats(const entt::registry &world, const Session &session, entt::entity entity, const Clock &clock, int x, int right,
                    int &y, int limit);
void DrawDriveReadout(const entt::registry &world, const Session &session, const Layout &layout);
void DrawWrapped(const std::string &text, int x, int y, int maxW, int font, int lineH, Color color, int maxLines);
const char *PrimaryLabel(const Landmark &mark);
void DrawArtefactCard(const entt::registry &world, const Session &session);
void DrawHud(const entt::registry &world, const Session &session, const Clock &clock, const Layout &layout);
Vector3 Forward(float yaw, float pitch);
Vector3 FlatForward(float yaw);
Vector3 FlatRight(float yaw);
Vector3 OrbitTarget(const entt::registry &world, const Session &session);
Camera3D MakeOrbitCamera(const entt::registry &world, const Session &session);
void CenterOnCraft(const entt::registry &world, Session &session, entt::entity craft);
void ResetOrbitCamera(Session &session);
bool RayHitsMars(Ray ray, double radius);
Camera3D MakeFlyCamera(const entt::registry &world);
void DrawSurfaceArc(Vector3 from, Vector3 to, float radius, Color color);
void DrawWireGlobe(float radius, Color wire);
void DrawFootprintRing(Vector3 satPos, Color color, float surface);
Color LandmarkColor(const Landmark &mark);
float SphereScreenRadius(const Camera3D &camera, Vector3 pos, float worldRadius);
void DrawLandmarkIcon(Vector2 screen, float extent, bool filled, Color color);
void DrawScreenLabels(const entt::registry &world, Camera3D camera, int focus = kWorldMars, float surface = 0.0f);
void DrawLandmarkIcons(const entt::registry &world, const Camera3D &camera, const Session &session, float globe);
void DrawPlanet(const entt::registry &world, const Session *session);
entt::entity PickDot(const entt::registry &world, Camera3D camera, Vector2 mouse, int focus);
entt::entity PickLandmark(const entt::registry &world, Camera3D camera, Vector2 mouse, int focus, float globe);
bool RayGround(Ray ray, Vector3 &hit);
CloseupTune TuneFor(const entt::registry &world, entt::entity craft);
const Model *CraftModel(const SceneAssets &assets, const std::string &name, bool satellite);
void DrawCraftMesh(const Model *model, Color color, bool rover);
Camera3D MakeControlCamera(const entt::registry &world, const Session &session);
LocalPoint PlaceOf(const Body &origin, float lat, float lon, double pointRadius);
void DrawGroundGrid(float cell, int halfCount, float y, Color color);
std::string MeterLabel(float meters);
void DrawRoverModel(Color color);
void DrawSatelliteModel(Color color);
RouteCursor WalkCursor(const Body &body, const Route &route, float reach, RouteCursor cursor);
float RouteHeading(const Body &body, const Route &route);
void DrawLocalRoute(const Body &body, const Route &route, Color color, float reach, float arrowLen,
                    std::vector<HoverLabel> &labels, std::vector<RouteMark> &marks, Vector3 cursor, bool cursorOnPlane);
void DrawRouteMarks(const std::vector<RouteMark> &marks, Camera3D camera);
void DrawHoverLabels(const std::vector<HoverLabel> &labels, Camera3D camera);
float SampleYard(const YardMap &yard, float east, float north);
bool LandingYard(const SceneAssets &assets, const Body &body, Vector3 &origin);
float GroundY(const SceneAssets &assets, bool showYard, Vector3 yardOrigin, float east, float north);
float ArtefactScale(float controlDist);
bool PlaceLandmark(const Body &body, const Landmark &mark, float controlDist, const SceneAssets &assets, bool showYard,
                   Vector3 yardOrigin, LandmarkPlace &place);
Color ArtefactTint(const Landmark &mark);
void DrawSeismometer(Vector3 at, float scale);
entt::entity PickArtefact(const entt::registry &world, const Body &body, Camera3D camera, Vector2 mouse, int home,
                          float controlDist, const SceneAssets &assets);
void DrawRoverCloseup(const entt::registry &world, const Session &session, const SceneAssets &assets);
void DrawSatelliteCloseup(const entt::registry &world, const Session &session, const SceneAssets &assets);
bool SnapLocalLandmark(const entt::registry &world, const Body &body, Camera3D camera, Vector2 mouse, float &lat, float &lon, int home);

}  // namespace detail
