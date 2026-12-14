#pragma once

#include "session.hpp"
#include "worlds.hpp"

void EnterWorld(const entt::registry &world, Session &session, int id);
void OpenLaunch(Session &session);

void HandleChartInput(entt::registry &world, Session &session, Clock &clock);
void DrawChart(const entt::registry &world, const Session &session, const Clock &clock);
void HandleLaunchInput(entt::registry &world, Session &session, Clock &clock);
void DrawLaunch(const entt::registry &world, const Session &session, const Clock &clock);

Rectangle SystemButtonRect();
Rectangle LaunchButtonRect();
