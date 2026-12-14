#include "detail.hpp"

namespace detail {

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
        session.artefact = entt::null;
    } else if (session.view != GameView::Control) {
        session.artefact = entt::null;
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
    session.artefact = entt::null;
    session.tool = satellite ? ControlTool::ChangeOrbit : ControlTool::Route;
    const CloseupTune tune = TuneFor(world, session.profile);
    session.controlDist = tune.dist;
    session.controlPitch = tune.pitch;
    if (satellite) session.message = "Type an orbit number, then press space to confirm.";
    else if (session.cutGreen > 0) session.message = CutPrompt(session.cutGreen);
    else session.message = "Click the ground to add waypoints. Click a landmark to inspect it.";
}

void LeaveControl(Session &session, Clock &clock) {
    session.view = GameView::Orbit;
    session.controlling = entt::null;
    session.artefact = entt::null;
    clock.accelerating = false;
    clock.scale = 1.0f;
    session.message = "Select a craft, then Control.";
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

bool IssueWork(entt::registry &world, Session &session, entt::entity craft, entt::entity markEntity, OrderKind kind) {
    if (!world.valid(craft) || !world.all_of<Body, Cargo>(craft)) {
        session.message = "Science, drill, and seismometers are rover orders.";
        return false;
    }
    const auto &cargo = world.get<Cargo>(craft);
    if (cargo.science >= cargo.capacity) {
        session.message = "Science store is full.";
        return false;
    }
    if (!world.valid(markEntity) || !world.all_of<Landmark>(markEntity)) {
        session.message = "Not at a landmark.";
        return false;
    }
    const auto &mark = world.get<Landmark>(markEntity);
    if (mark.world != HomeOf(world, craft)) {
        session.message = "Not at a landmark.";
        return false;
    }
    if (!LandmarkInReach(world, craft, mark)) {
        session.message = "Drive to " + mark.name + " first.";
        return false;
    }
    ActiveOrder order;
    order.kind = kind;
    order.status = OrderName(kind);
    if (kind == OrderKind::Science) {
        if (mark.allowsDrill) {
            session.message = "Drill this rock.";
            return false;
        }
        if (mark.surveyed) {
            session.message = "This landmark is already scanned.";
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

}  // namespace detail

