#include "detail.hpp"
#include "chart.hpp"

#include "rlgl.h"

namespace detail {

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

Rectangle CraftRow(int index) { return {8.0f, 76.0f + static_cast<float>(index) * 40.0f, 234.0f, 36.0f}; }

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

// Left of the profile, under the accelerate wash.
Rectangle ArtefactCardRect(const entt::registry &world, const Session &session) {
    if (session.view != GameView::Control || IsSatellite(world, session.controlling)) return {0.0f, 0.0f, 0.0f, 0.0f};
    if (session.artefact == entt::null || !world.valid(session.artefact) || !world.all_of<Landmark>(session.artefact)) {
        return {0.0f, 0.0f, 0.0f, 0.0f};
    }
    return {266.0f, 108.0f, 304.0f, 186.0f};
}

void ArtefactButtons(Rectangle card, const Landmark &mark, Rectangle &primary, Rectangle &seismo) {
    const float y = card.y + card.height - 44.0f;
    primary = {card.x + 12.0f, y, mark.allowsSeismometer ? 120.0f : 148.0f, 32.0f};
    seismo = {card.x + 144.0f, y, 120.0f, 32.0f};
}

bool LandmarkInReach(const entt::registry &world, entt::entity craft, const Landmark &mark) {
    if (!world.valid(craft) || !world.all_of<Body>(craft)) return false;
    if (mark.world != HomeOf(world, craft)) return false;
    const auto &body = world.get<Body>(craft);
    const float angle = AngularSeparation(OnSphere(body.lat, body.lon, 1.0f), OnSphere(mark.lat, mark.lon, 1.0f));
    return angle <= balance::kLandmarkReach;
}

bool OverUi(const Layout &layout, const Session &session, const entt::registry &world, Vector2 mouse, int width, int height) {
    if (AccelerateView(world, session) && CheckCollisionPointRec(mouse, AccelerateRect())) return true;
    if (CheckCollisionPointRec(mouse, layout.top)) return true;
    if (CheckCollisionPointRec(mouse, layout.list)) return true;
    if (session.profile != entt::null && CheckCollisionPointRec(mouse, layout.profile)) return true;
    if (CheckCollisionPointRec(mouse, ArtefactCardRect(world, session))) return true;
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

OrderBar MakeOrderBar(const Layout &layout) {
    OrderBar bar;
    const float y = layout.tools.y + 36.0f;
    bar.view = {layout.tools.x + 12.0f, y, 108.0f, 34.0f};
    return bar;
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

void DrawBar(int x, int y, int width, float fraction, Color fill) {
    DrawRectangle(x, y, width, 10, {18, 20, 24, 255});
    const int filled = static_cast<int>(static_cast<float>(width) * std::clamp(fraction, 0.0f, 1.0f));
    DrawRectangle(x, y, filled, 10, fill);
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

std::string FormatSpeed(double radiusMeters, double semiMajorMeters, double mu) {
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

int StatsOrigin(const Layout &layout) {
    return static_cast<int>(layout.profile.y) + 12 + 28 + 26 + 24 + 26;
}

Rectangle OrbitFieldRect(int field, int right, int origin, int limit) {
    if (field < 0 || field >= kFieldCount) return {0.0f, 0.0f, 0.0f, 0.0f};
    const int rowY = origin + 18 + kFieldRow[field] * 16;
    if (rowY + 14 > limit) return {0.0f, 0.0f, 0.0f, 0.0f};
    return {static_cast<float>(right - 118), static_cast<float>(rowY - 1), 118.0f, 15.0f};
}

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

OrbitNumbers ReadOrbit(const Orbit &orbit, double surface) {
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

void DrawWrapped(const std::string &text, int x, int y, int maxW, int font, int lineH, Color color, int maxLines) {
    std::string line;
    std::string word;
    int lines = 0;
    auto flush = [&]() {
        if (line.empty() || lines >= maxLines) {
            line.clear();
            return;
        }
        DrawText(line.c_str(), x, y + lines * lineH, font, color);
        ++lines;
        line.clear();
    };
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const char c = i == text.size() ? ' ' : text[i];
        if (c != ' ') {
            word.push_back(c);
            continue;
        }
        if (word.empty()) continue;
        const std::string trial = line.empty() ? word : line + " " + word;
        if (!line.empty() && MeasureText(trial.c_str(), font) > maxW) flush();
        if (!line.empty()) line += " ";
        line += word;
        word.clear();
    }
    flush();
}

const char *PrimaryLabel(const Landmark &mark) {
    if (mark.allowsDrill) return mark.drilled ? "Drilled" : "Drill";
    return mark.surveyed ? "Scanned" : "Scan";
}

void DrawArtefactCard(const entt::registry &world, const Session &session) {
    const Rectangle card = ArtefactCardRect(world, session);
    if (card.width <= 0.0f) return;
    const auto &mark = world.get<Landmark>(session.artefact);
    DrawRectangleRec(card, {18, 22, 28, 238});
    DrawRectangleLinesEx(card, 1.0f, {212, 170, 90, 255});
    const int x = static_cast<int>(card.x) + 12;
    DrawText(mark.name.c_str(), x, static_cast<int>(card.y) + 10, 22, {236, 228, 210, 255});
    const char *kind = mark.allowsDrill ? "Rock" : "Crystal";
    const int kindW = MeasureText(kind, 16);
    DrawText(kind, static_cast<int>(card.x + card.width) - kindW - 12, static_cast<int>(card.y) + 14, 16, {190, 186, 170, 255});
    DrawWrapped(mark.note, x, static_cast<int>(card.y) + 40, static_cast<int>(card.width) - 24, 16, 20, {220, 214, 200, 255}, 3);

    std::string done = "Intact.";
    if (mark.allowsDrill && mark.drilled && mark.hasSeismometer) done = "Drilled. Seismometer set.";
    else if (mark.allowsDrill && mark.drilled) done = "Drilled.";
    else if (!mark.allowsDrill && mark.surveyed && mark.hasSeismometer) done = "Scanned. Seismometer set.";
    else if (!mark.allowsDrill && mark.surveyed) done = "Scanned.";
    else if (mark.hasSeismometer) done = "Seismometer set.";
    const bool reach = LandmarkInReach(world, OrderTarget(session), mark);
    DrawText(done.c_str(), x, static_cast<int>(card.y) + 104, 16, {200, 206, 214, 255});
    DrawText(reach ? "Within reach." : "Drive there to work it.", x, static_cast<int>(card.y) + 124, 16,
             reach ? Color{140, 206, 164, 255} : Color{220, 170, 120, 255});

    Rectangle primary{};
    Rectangle seismo{};
    ArtefactButtons(card, mark, primary, seismo);
    const bool primaryReady = reach && (mark.allowsDrill ? !mark.drilled : !mark.surveyed);
    Button(primary, PrimaryLabel(mark), primaryReady);
    if (mark.allowsSeismometer) Button(seismo, mark.hasSeismometer ? "Set" : "Seismo", reach && !mark.hasSeismometer);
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
                                     : "Click the ground to add waypoints. Click a landmark to inspect it.";
    const std::string hint = session.message.empty() ? fallback : session.message;
    DrawText(hint.c_str(), static_cast<int>(layout.tools.x) + 110, static_cast<int>(layout.tools.y) + 10, 16, {236, 228, 210, 255});
    const OrderBar bar = MakeOrderBar(layout);
    Button(bar.view, "Back", false);
    DrawDriveReadout(world, session, layout);
    if (accelerate) DrawAccelerateButton(clock.accelerating);
    DrawArtefactCard(world, session);
}

}  // namespace detail

