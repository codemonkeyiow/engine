#pragma once

#include "session.hpp"

#include <entt/entt.hpp>

#include <string>

bool FleetSelfTest(std::string &error);

void UpdateFleet(entt::registry &world, Clock &clock, float simDt);
// Runs the fleet for this frame. In orbit view, Accelerate eases the clock up and
// back to 1x across the wait until the next event. Everywhere else the clock is 1x.
void AdvanceClock(entt::registry &world, Session &session, Clock &clock, float frame);
void UpdateFlyCameras(entt::registry &world, float dt);
void UpdateSpinners(entt::registry &world, float dt);

struct SceneAssets;

void HandleGameInput(entt::registry &world, Session &session, Clock &clock);
void DrawGame(const entt::registry &world, const Session &session, const Clock &clock, const SceneAssets &assets);
void DrawDebug(const entt::registry &world, const Clock &clock);
