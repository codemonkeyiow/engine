#include "systems.hpp"
#include "detail.hpp"

bool FleetSelfTest(std::string &error) {
    using namespace detail;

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

    entt::entity landing = entt::null;
    entt::entity dunes = entt::null;
    int markCount = 0;
    for (auto entity : world.view<Landmark>()) {
        const auto &mark = world.get<Landmark>(entity);
        if (mark.note.empty()) {
            error = "a landmark has no note";
            return false;
        }
        if (mark.name == "Landing") landing = entity;
        if (mark.name == "Dunes") dunes = entity;
        ++markCount;
    }
    if (markCount != 8 || landing == entt::null || dunes == entt::null || !world.get<Landmark>(landing).allowsDrill ||
        world.get<Landmark>(dunes).allowsDrill) {
        error = "landmark meshes were not spawned";
        return false;
    }
    Session work;
    const OrderKind kindBefore = world.get<ActiveOrder>(rover).kind;
    const bool pendingBefore = world.get<PendingOrder>(rover).waiting;
    world.get<Body>(rover).lat = world.get<Landmark>(landing).lat + 0.02f;
    world.get<Body>(rover).lon = world.get<Landmark>(landing).lon;
    if (IssueWork(world, work, rover, landing, OrderKind::Drill) || work.message.find("Drive to ") == std::string::npos ||
        world.get<ActiveOrder>(rover).kind != kindBefore || world.get<PendingOrder>(rover).waiting != pendingBefore) {
        error = "drill started away from the rock";
        return false;
    }
    world.get<Body>(rover).lat = world.get<Landmark>(landing).lat;
    world.get<Body>(rover).lon = world.get<Landmark>(landing).lon;
    world.get<Stores>(rover).energy = 100.0f;
    world.get<Stores>(rover).fuel = 80.0f;
    if (!IssueWork(world, work, rover, landing, OrderKind::Drill)) {
        error = "drill on the rock was refused";
        return false;
    }
    const bool drilling = world.get<ActiveOrder>(rover).kind == OrderKind::Drill ||
                          (world.get<PendingOrder>(rover).waiting && world.get<PendingOrder>(rover).kind == OrderKind::Drill);
    if (!drilling) {
        error = "drill on the rock did not start";
        return false;
    }
    world.get<Body>(rover).lat = world.get<Landmark>(dunes).lat;
    world.get<Body>(rover).lon = world.get<Landmark>(dunes).lon;
    if (IssueWork(world, work, rover, dunes, OrderKind::Drill) || work.message.find("Cannot drill") == std::string::npos) {
        error = "a crystal accepted a drill";
        return false;
    }
    if (!IssueWork(world, work, rover, dunes, OrderKind::Science)) {
        error = "scan on the crystal was refused";
        return false;
    }
    const bool scanning = world.get<ActiveOrder>(rover).kind == OrderKind::Science ||
                          (world.get<PendingOrder>(rover).waiting && world.get<PendingOrder>(rover).kind == OrderKind::Science);
    if (!scanning) {
        error = "scan on the crystal did not start";
        return false;
    }
    return true;
}
