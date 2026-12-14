cmake_minimum_required(VERSION 3.16)
project(engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(raylib 6 REQUIRED)
find_package(OpenGL REQUIRED)

include(FetchContent)
FetchContent_Declare(
  entt
  GIT_REPOSITORY https://github.com/skypjack/entt.git
  GIT_TAG v3.16.0
  GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(entt)

add_executable(engine
  src/main.cpp
  src/scene.cpp
  src/sim.cpp
  src/orders.cpp
  src/hud.cpp
  src/orbit_view.cpp
  src/control_view.cpp
  src/fleet_test.cpp
  src/systems.cpp
  src/worlds.cpp
  src/chart.cpp
)
target_include_directories(engine PRIVATE src)
target_link_libraries(engine PRIVATE raylib EnTT::EnTT OpenGL::GL)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(engine PRIVATE -Wall -Wextra -Wpedantic)
endif()
