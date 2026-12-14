# Fleet

The player is an eye over a robot fleet. They give orders. They do not appear, and they do not steer.

The setting is for the people building the game. It is not printed on screen. It is the near future. Humans left Mars busy with automated rovers, satellites, and two yards that still build both. The people are gone. Nothing else in the system is still working. The player takes material at landmarks and has those yards build more craft.

The starting fleet is five rovers and eight satellites already on Mars. Craft carry out orders while one clock runs.

The simulation is real size. Mars is world 0: radius 3,389,500 m, the same μ, atmosphere, and sol as `balance::`. Rover cruise is 0.042 m/s. A satellite's period comes from the gravity of the world it orbits. Fuel is spent and does not come back. A rover can take a new order, and can return science, only while a living satellite on that same world is overhead and has energy for its radio.

`AGENTS.md` is the design spec. This file is how to build and play the current loop.

## Requirements

- C++20 compiler
- CMake 3.16 or newer
- raylib 6
- OpenGL

EnTT 3.16 is fetched at configure time.

## Build

From this directory:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j --target engine
```

The binary is `build/engine`. Debug keeps symbols for the debugger. The generator is Unix Makefiles. `build/compile_commands.json` is written for clangd.

The process runs `FleetSelfTest` before it opens a window. That test calls `WorldSelfTest` first. A failure prints `self-test failed:` and exits 1.

## Run

Assets are resolved from the working directory, so start from this directory.

```bash
./run.sh
```

From `~/Work`, `just engine` runs the same script. Both set `__GLX_VENDOR_LIBRARY_NAME=nvidia` so the window uses the RTX 3060. Without that variable this machine binds the window to the AMD APU.

The window opens at 1280×720 and can be resized. The title is "Fleet". The exit key is disabled. Close the window to quit.

Do not set `FLAG_MSAA_4X_HINT`. On this GPU it blanks the 3D pass while the HUD still draws.

## How to play

The clock never pauses. The slowest speed is 1x. Accelerate eases the multiplier up and back down to 1x until the next event: a burn finishing, a rover finishing a task or its route, a tank running dry, or a transfer arriving. It is on the planet overview, the rover closeup, and the solar map. It is not on the satellite closeup.

Space confirms a rover route, a staged removal of a green waypoint, or a satellite orbit edit. Keys 1 through 6 type into a focused orbit field. They do not set the clock.

The top bar shows the clock, the focused world's day and name, System, and Launch. On Mars the day is a sol of 88775 seconds.

### Solar map

System opens a wireframe schematic. The Sun is a small ball of three rings. Each other body is three rings on a circular orbit around its parent. Moons sit on a short ring beside their planet so they can be clicked. Drag orbits the chart. Scroll zooms. Click a world to select it. Click it again, or press Overview, Space, or Esc, to open that world's overview. Transits draw on the transfer. Accelerate on this map also stops when a craft arrives.

### Planet overview

The focused world is a dark sphere with twelve meridians and parallels at ±60°, ±30°, and the equator. Craft on other worlds are not drawn. Drag orbits the camera. Mouse buttons 3, 4, and 5 do the same. Scroll changes distance. A second click on a selected satellite centers the camera on it. A right click, a click on the globe, or Esc returns that camera to the world. Clicking the globe does not give an order. A click on empty space, or on the globe away from a craft or landmark, clears the selected craft or landmark.

A rover is a hollow square, and the selected rover is filled. A satellite is an empty circle, and the selected satellite is filled. The marks are half the size of the old dots. A landmark is a hollow triangle, and the selected landmark is filled. The triangles are half the old spheres, and no smaller than a few pixels. Click a landmark to select it. That clears the selected craft, and selecting a rover or a satellite clears the landmark. Click a mark or a row to open that craft's profile. The list is the craft on this world, plus a transit bound to or from it. A transit row shows the destination and the time left. **Control** opens the closeup. Control on a craft still in transit is refused. **Close** clears the profile. Esc leaves a centered camera on the world before it clears the profile.

### Rover control

The rover stays at the origin of a local east-up-north frame. Drag orbits the camera. Scroll zooms from a few meters out to a few kilometers.

- Left click on the ground adds a waypoint, up to 50 km away and 12 points on the route. A click that misses a landmark mesh and lands near it still snaps the waypoint to that landmark.
- Right click removes the last yellow draft point, then the last red point, immediately.
- A green point already beamed is only staged. Space removes it. Cancel or Esc puts it back and stays in control.
- Space confirms a yellow draft and appends those points to the current move queue. Space does not pause.

Unconfirmed points are yellow. Confirmed points that have not been beamed are red. After a satellite pass appends them, the route is green. Out of contact the rover keeps driving what was already sent. Landmarks in this view are meshes: a rock with a bright face, or a crystal where a drill does not apply. Click the mesh to open its card. The card describes the object and offers **Drill** on a rock, **Scan** on a crystal, and **Seismo** only where that landmark allows it. The rover has to be within reach, or the card says to drive there. A finished action stays on the card and does not run again. A seismometer that was set stays beside the mesh. **Back** is the button along the bottom. Solar panels and the RTG stay on, and their output falls as the rover ages. **Back** returns to the overview. Esc does the same and keeps the draft. While the rover is driving, speed, eta waypoint, and eta finishline sit in green at the bottom center.

Pathfinder and Surveyor, on Mars and within 2 km of Landing, draw the 4 km yard. Every other rover stands on a flat plain.

### Satellite control

The profile boxes are apoapsis, periapsis, inclination, node, and argument of periapsis. The overview lists the first numbers read-only. Type a new value in the closeup. Space or Confirm spends fuel at the existing burn rate until the orbit matches. Periapsis has to stay above that world's atmosphere. There is no click on the globe, and there is no charge button. The panels or the RTG stay on, and their output falls as they age. **Back** returns to the overview. Esc unfocuses a field before it leaves the closeup. The craft keeps its order. The world behind the craft is the same wire globe, one orbital radius below it.

### Launch

Launch is on the screen only for a world that still has a yard. On the solar map that world reads "Yard". Every other world reads "Quiet" and has no Launch control. Mars has Landing and Basin. Choose a yard, a satellite or a rover, and a destination. The card quotes departure delta-v, arrival delta-v, flight time, and capture altitude. The yard pays that delta-v. The craft keeps its tank.

- Same world, rover: the rover is placed on the pad.
- Same world, satellite: a circular orbit 300 km above the atmosphere, inserted immediately.
- Another world: a transit. On arrival a satellite receives the quoted capture orbit and a rover is placed on the surface.
- The Sun is not a destination.

Space or Commit builds the craft and returns to the solar map. Esc or Back returns to the overview. The quote is a patched Hohmann. It does not wait for the planets to line up, and it is not an n-body flight.

### Debug camera

F1 switches to the developer fly camera. WASD moves, the mouse looks, Shift sprints, Space rises, and Ctrl descends. F1 returns to the overview. This camera is not part of play.

## Adding a world

Add one row to the catalog in `src/worlds.cpp`. Do not add a branch on the planet's name.

- Index 0 stays Mars and keeps the `balance::` radius, μ, atmosphere, and sol.
- A planet sets `parent` to the Sun and `chartRing` to 0. It draws at `semiMajor / 1 AU`.
- A moon sets `parent` to its planet and `chartRing` to a small AU radius so the ring is clickable beside the planet.
- A pad is another row in that file. A world with no pad has no Launch screen.
- Mean circular elements are enough. Do not download SPICE kernels, planet meshes, or height maps. The wireframe does not use them.
- Add one assertion to `WorldSelfTest` when the new row changes a quote. `FleetSelfTest` already calls that test.

`src/chart.cpp` owns the solar map and the launch screen. `src/sim.cpp` owns contact, driving, burns, and power. `src/orders.cpp` issues routes and landmark work. `src/hud.cpp` is the list, the profile, and the orbit fields. `src/orbit_view.cpp` owns the planet overview. `src/control_view.cpp` owns the closeup. `src/systems.cpp` is input and the view switch. `src/fleet_test.cpp` is the self-test. `src/detail.hpp` is the private header those files share. Planet-local coordinates stay at the origin of the focused world. The solar map is a separate schematic. Do not draw a craft mesh on a planet-center coordinate.

## Fleet

| Craft | Role |
| --- | --- |
| Rover Pathfinder | Solar, near Landing |
| Rover Surveyor | RTG, near Landing |
| Rover Sojourner | Solar, near Dunes |
| Rover Opportunity | Solar, near Canyon |
| Rover Curiosity | RTG, near Ice |
| High Apex, High Zenith | High circular orbits, no decay |
| Molniya North, Molniya Dusk | Eccentric northern dwell |
| Low Skim, Drift, Wane, Ember | Decay over 140, 200, 260, and 320 sols, then lose radio |

Landmarks, all on Mars: Landing, Ridge, Crater, Canyon, Peak, and Basin are rocks. Dunes and Ice are crystals. Drill and a seismometer are allowed only where that landmark says so. An action that has already run there will not run again.

The catalog also has the Sun, Mercury, Venus, Earth, the Moon, Phobos, Deimos, Jupiter, Io, Europa, Ganymede, Callisto, Saturn, and Titan. Kennedy and Kourou are recorded and do not run. Only Landing and Basin build.

## Layout

| Path | What it is |
| --- | --- |
| `src/main.cpp` | Window, self-test, frame loop |
| `src/scene.cpp` | Starting fleet, model loading |
| `src/sim.cpp` | Fleet tick: orbits, driving, work, power, radio |
| `src/orders.cpp` | Routes, landmark work, confirm and remove |
| `src/hud.cpp` | List, profile, orbit fields, accelerate |
| `src/orbit_view.cpp` | Globe, craft marks, landmark triangles, orbit camera |
| `src/control_view.cpp` | Rover and satellite closeups, Landing yard |
| `src/fleet_test.cpp` | Self-test, run before the window |
| `src/systems.cpp` | Input and the view switch |
| `src/worlds.cpp` | Catalog, transfer quotes, commissioning, arrivals |
| `src/chart.cpp` | Solar map and launch screen |
| `src/components.hpp` | Components and the `balance::` numbers |
| `src/geo.hpp` | Planet frame and Kepler |
| `src/session.hpp` | View, cameras, focused world, launch choices |
| `src/detail.hpp` | Private declarations shared by the planet files |
| `assets/models/*.glb` | Control-view craft meshes |
| `assets/models/mars_landing_yard.glb` | 4 km Landing ground and rocks |
| `assets/models/mars_landing_yard.hgt` | Height sidecar, magic `YARD`, 255² floats |
| `assets/models/mars_landing_yard.blend` | Blender source for that yard |
| `assets/models/src/*.sculta` | Sculta sources for the craft meshes |

Orbit view draws a square for each rover and a circle for each satellite, never meshes. An unselected rover is hollow and the selected one is filled. An unselected satellite is empty and the selected one is filled. The marks are half the size of the old dots. Control view draws one mesh at 1 m = 1 unit:

| Mesh | Craft |
| --- | --- |
| `curiosity.glb` | Curiosity, Surveyor |
| `opportunity.glb` | Opportunity |
| `sojourner.glb` | Pathfinder, Sojourner |
| `mro.glb` | High Apex, High Zenith, both Molniya |
| `odyssey.glb` | The four low satellites |

A missing file falls back to a code primitive. Rebuild the craft meshes with `assets/models/src/build.sh`. That script calls the local Sculta CLI and writes the glb next to a preview PNG. The Landing yard is the Blender mesh. Its ground is 255² because raylib mesh indices are 16-bit. The finer surface stays in the blend file. Leave that yard as it is.
