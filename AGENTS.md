# Fleet

You are building a 3D fleet game in this repository. The player does not ride inside a vehicle and does not appear. The player operates the rovers and satellites that are still working. The simulation runs in real time, and the player can speed it up. Craft carry out their orders while the clock runs. The player spends each craft's fuel and energy, and can reach a rover only while a satellite on the same world is overhead.

The window title is Fleet. The starting operation is the Mars fleet. Mars is world 0.

## Player fantasy

It is the near future. Humans left Mars busy: automated rovers, automated satellites, and a couple of yards that build more of both. The people are gone. At the start, nothing else in the system is still working. The game never says this. No date, no epitaph, no narrator, no voice, no crew, no portrait, and no reply from Earth.

The player has no body. They are an eye above the fleet. They issue orders. The aim is to take material at the landmarks and have the yards build more rovers and satellites.

The fleet is already on Mars. Rovers are on the ground with a starting budget of fuel and energy. Satellites have already arrived, each in a starting orbit, with their own fuel and energy. The player watches them move, gives orders, and changes a satellite's orbit when a pass is at the wrong place or the wrong time.

The work is the landmarks. At a landmark a rover runs science equipment, drills rock, or deploys a seismometer. That product stays on the rover until a satellite passes overhead and contact is made. It is the material. The yards build. Do not add a screen that explains either.

The interesting failure is a rover doing the right work while nobody can hear it, or a tank hitting empty halfway between landmarks. Speed the clock up to cross the plain. Slow it down when a pass, a drill, or a low tank needs a decision.

The player has four views, plus a developer camera. System is the solar map and chooses which world the overview shows. Orbit view is the focused world from space, with that world's craft as squares and circles and its landmarks as triangles. It selects one craft or one landmark. It does not plan routes. Control view is a closeup of one craft, a few meters across, in a local frame. A rover's route is laid there. A satellite changes orbit there. Launch is where a pad builds a rover or a satellite and sends it into a local orbit or onto a transfer. The player does not steer with WASD. The craft execute the orders while the clock runs.

The fly camera already in the scene is a developer camera. Keep it behind F1. It is not one of the four game views.

## Time

There is one simulation clock. Driving, drilling, orbits, sunlight, power, and contact all advance with it.

The clock never pauses. The slowest speed is 1x. The overview, the rover closeup, and the solar map each have an Accelerate button. On the overview and the rover closeup it sits just under the top bar: a blue wash that fades out, with no border, clear of the list and the craft. On the solar map it sits in the top bar. The satellite closeup does not have one. Accelerate runs time forward to the next event: a satellite finishing a burn, a rover finishing a task or the last waypoint, a working craft emptying fuel or energy, or a craft arriving from a transfer. The multiplier starts at 1x, climbs at a constant rate, then falls at that same rate and is back at 1x when the event arrives. A long wait peaks much higher than a short one. It does not skip ahead to a results screen. The same systems run at every speed. Space confirms a rover route, a staged removal of a green waypoint, or a satellite orbit edit. Keys 1 through 6 do not change the clock; while an orbit field is focused they type the number.

Show the live multiplier and the day count on the HUD, with the focused world's name. On Mars the day is a sol, 88775 seconds. Other worlds use the day length and the day name on their catalog row. 1x is real time. A pass or a drive can be hours of real time; Accelerate is how the player crosses that wait. A selected craft's order keeps running through a speed change.

## Contact

A rover can receive a new order, and can return science, only while a satellite on the same world is overhead and that satellite has energy to run its radio. There is no direct link from the ground, including at the landing site. A craft in transit is not a contact.

Overhead means the rover is inside that satellite's footprint. The footprint comes from the satellite's altitude. While the radio is up, contact spends satellite energy.

Out of contact, a rover continues the order it already has. An order the player writes during a blackout waits, and is transmitted on the next pass. Science results wait on the rover until that pass. If the pass ends mid-transfer, the remainder waits for the next one.

If no satellite can see the rover, the player can still watch it. They cannot change the leg it is already driving until a pass. Clicks during a blackout add waypoints to the end of its queue. Space confirms them. Those points stay red until the pass adds them and the line turns green. Unconfirmed points are yellow. Right click removes the last point one at a time: a yellow draft point first, then a red point waiting for the pass. Both come off immediately. A green point already beamed, including when the rover is out of contact, is only staged. The tail hides until Space confirms it, and Cancel or Esc puts it back.

## The fleet

Each craft is one entity. More craft are added as data, not by copying systems. Name them in data.

A rover is on the surface. It drives to landmarks and works there. It starts with a fuel budget and an energy budget. Both are finite. Fuel is spent and does not come back. Energy is spent by work and restored by the rover's power hardware.

A satellite starts in an orbit. The player does not place that orbit. The orbit moves on the clock. The player can adjust it. An adjustment spends satellite fuel and changes where the footprint will be, and when. A satellite does not land and does not drive. It also starts with a fuel budget and an energy budget.

The fleet is five rovers and eight satellites. Rovers: Pathfinder, Sojourner, and Opportunity start on solar panels. Surveyor and Curiosity start on RTGs. Each rover starts a few kilometers from a landmark, because cruise speed is 0.042 m/s. Satellites already occupy three kinds of orbit. Two are high and circular, with wide footprints and no decay. Two are Molniya: eccentricity about 0.62, inclination 63.4°, argument of perigee −90°, so apogee dwells in the north and perigee stays above the atmosphere. Four are low. Their semi-major axes shrink until periapsis hits the atmosphere, 50 km up, each on its own span of 140 to 320 sols, and a decayed satellite keeps its mark but loses its radio. Periods come from Mars' gravity, not from a stored toy period. The player types apoapsis, periapsis, inclination, node, or argument of periapsis. Space or the Confirm button spends fuel at the existing burn rate until the orbit matches. There is no click on the globe. A decayed satellite cannot. New craft come from the two Mars yards, Landing and Basin. The yard pays the transfer. The craft keeps its own tank for later burns.

## Power hardware

Generation is equipment on the craft, not a flat daily refund. A craft can carry more than one source. Energy added this tick is the sum of its sources. The source is always on. A rover and a satellite have no charge order. Solar panels and an RTG keep producing, and the output falls as the hardware ages.

Each source is data: a name, a nameplate rate per real second, whether it needs sunlight, and the sim time it was built. The profile lists the live rate and the percent of nameplate. It is not a real array wattage.

Output falls from the moment the hardware is built. The fraction eases toward a floor, so each sol takes less off than the one before. Solar dust and radiation fall faster. An RTG falls slower. A fresh source covers the craft's standby draw in sunlight. An old solar source does not, and a very old RTG does not either. The battery is what covers the gap until it cannot.

- Solar panels produce while the sun is on them and produce nothing at night or in eclipse.
- An RTG produces day and night, at its faded rate.
- Another source, present or added later, uses that same shape. A source that needs sun ages on the solar curve. One that does not ages on the RTG curve. Do not special-case a third generator in a system.

Night, eclipse, and a craft with no source are all the same situation: stored energy only goes down, and the standby draw keeps going.

## Resources

Every store and every cost is a number on a component. Tune the numbers in one place. Do not hide a cost inside a system.

- Fuel. One tank on the first craft. The component is a list of tanks, so a later craft can carry more than one fuel, each with a name and an amount. Driving, drilling, instruments, deployment, and orbit adjustments spend fuel. Nothing refills a tank.
- Energy. A battery gauge, not watt-hours. Work spends it. Power hardware adds it, up to the craft's storage. At zero energy the craft cannot keep working. A satellite at zero energy is not a contact, even when its footprint covers the rover.
- Science product. The result of an instrument, a drill, or a seismometer. It sits on the rover, with a size, until contact delivers it. A full store stops new science work.

The HUD for the selected craft shows fuel, energy, contact, the current order, and a stat list. On the overview a satellite lists apoapsis, periapsis, altitude, speed, period, and inclination, all read-only. The closeup adds eccentricity, node, argument of periapsis, footprint, sun, radio, and the battery charge rate, and apoapsis, periapsis, inclination, node, and argument of periapsis are editable text boxes there. The other closeup rows are read-only. A rover lists latitude, longitude, cruise speed, fuel range, sun, and that same charge rate. Show the clock speed always.

## Orders

Orbit view does not take routes. Select a craft from its mark or from the list, open the profile, then choose Control. The rover order bar exists only in rover control. A satellite closeup has no bottom bar. A rover has one move queue. Each click on the local ground adds a waypoint to the end of that queue and holds it until confirm. A green "press space to confirm" sits in the middle of the screen, with Clear directly under it. Space confirms the addition and appends it to the same queue. Space does not pause or unpause. Do not start a second route, and do not replace the queue when the player confirms again. Right click removes the last point one at a time, yellow draft first, then red. Those come off immediately, and a draft still leaves the same prompt. A green point is staged instead: the same green sentence appears, the button under it says Cancel, and the tail stays on the route until Space. Esc cancels that removal and stays in control. During contact the confirmed points are sent immediately and the rover keeps its place in the queue. Points that are not confirmed yet draw yellow. Out of contact, confirmed points stay on that same queue, drawn red, until a satellite pass appends them after the points already beamed. The pass does not restart the route. After the uplink the line is green. A route point has to be within 50 km; the closeup is a local plain, not the far side of Mars. A satellite has no waypoint queue and no click on the globe. The overview does not take a satellite order. The player types the new orbit in the closeup profile. Space or the Confirm button starts the burn immediately. Drill, scan, and a seismometer are issued from the landmark card in the rover closeup. The rover bar is Back. A rover and a satellite have no charge button.

A route is an ordered list of waypoints. A direct move is a route of one point. The craft travels the points in order, spending fuel and energy over time, not in one lump at the start. For a rover, waypoints are positions on the surface, and a landmark may be one of them. A satellite has no waypoints. The player types apoapsis, periapsis, inclination, node, or argument of periapsis, and the burn spends fuel until the orbit matches. After the burn, contact happens only when that footprint covers a rover.

Rover orders:

- Move. A point on the surface, or a route of waypoints. The rover drives there.
- Scan. The landmark card offers this on a crystal, not on a rock. The rover runs an instrument for a duration. Spends fuel and energy. Produces a science result.
- Drill. The landmark card offers this on a rock. The rover drills for a duration. Spends more fuel and energy than a scan. Produces a science result.
- Deploy a seismometer. The card offers this only where that landmark allows it. The rover spends fuel and energy and leaves a seismometer there. One seismometer per landmark. The deployment is a science result. Solar panels and an RTG stay on during every order, and their output falls as the hardware ages.

Satellite orders:

- Change orbit. The closeup profile shows apoapsis, periapsis, inclination, node, and argument of periapsis as text boxes. The overview does not. The player types the desired number. Space, or the Confirm button under the green "press space to confirm", spends fuel at the existing burn rate until the orbit matches. There is no waypoint list and no click on the globe. A burn runs until the orbit matches or the fuel is gone. The panels keep producing during the burn.

A rover that runs out of fuel or energy mid-order stops. The order remains, unfinished, until the player changes it during a later contact. Say why it stopped, on the craft and in the profile.

## World

Mars is real size for the craft. Mean radius is 3,389,500 m. Gravity parameter μ is 4.2828372e13 m³/s². Distances in the simulation are meters and times are real seconds. The aim is still to visit named landmarks, not to render a whole-planet terrain mesh. Landmarks are data: a name, a short note, a position, and which kinds of work they allow. A rock accepts a drill. A crystal is scanned instead. Some accept a seismometer. The same work does not run twice. In the rover closeup each landmark is a mesh, about two meters across at the close camera and larger as the camera pulls back. A click on the mesh opens a card with that note and the actions for that object. The rover has to be within reach, or the card says to drive there. Orbit view still marks the landmarks on the globe.

Movement is kinematic. A rover drives along its waypoint route at 0.042 m/s. It does not need a road graph and it does not need a physics engine. A satellite moves on a Kepler orbit. Do not integrate a flight simulator. Do not draw a craft mesh at a planet-center coordinate: float cannot hold a few-meter model on a coordinate of millions of meters.

The first map has eight landmarks. Rovers spawn a few kilometers from one of them, so a real cruise speed is a local trip. Add later landmarks as data.

The sun is a direction that turns with the clock, in the planet frame. Use it for light and for which solar panels are producing. One directional light is enough. Switching worlds does not move that clock.

Every body is one row in `src/worlds.cpp`. Index 0 is Mars and must keep the radius, μ, atmosphere, and sol from `balance::`. A missing `Around` component means Mars. A moon sets `parent` to its planet and `chartRing` to a small radius in AU so its ring is clickable beside the planet. Planets use `chartRing` 0 and draw at `semiMajor / 1 AU`. The chart is coplanar and circular on purpose: phase 0 is +Z, +90° is +X, Y is up. Do not put planets at true AU in the planet-origin scene. A float cannot hold an AU and a rover.

Pads are rows in that same file, not entities. `live` false means the site is recorded and does not run. Kennedy and Kourou stay that way. Mars has two live yards, Landing and Basin, on those landmarks. The chart says "Yard" or "Quiet" and does not explain. A world with no live yard draws no Launch control. Do not wake a yard off Mars to fill the map.

A transfer is a patched Hohmann quote. Same world and a rover places the rover on the pad. Same world and a satellite inserts a circular orbit 300 km above that world's atmosphere. A moon of the origin, or an origin that is a moon of the destination, uses a Hohmann inside that planet's μ. Anything else uses a heliocentric Hohmann plus an Oberth burn at each parking orbit, and an extra escape or capture when the endpoint is a moon. The Sun is not a destination. Phasing wait is not part of the flight. The craft in transit has no `Body` until arrival. Arrival gives the quoted capture orbit, or a surface position for a rover.

## Views

The game has four views. The cursor stays free in all of them. The clock keeps running through a view change. System and Launch are the buttons in the top bar.

### System

The solar map is a wireframe schematic. The Sun is a small wire ball. Each other body is three rings, and its orbit is one ring around its parent. Drag orbits the chart. Scroll zooms. Click a world in the list or on the chart to select it. Click it again, or press Overview, Space, or Esc, to open that world's overview. Launch on the card opens the planner when that world has a pad. Transits draw on the transfer arc. Accelerate on this view stops at the next arrival as well as the next fleet event.

### Launch

Pick a pad on the focused world, a satellite or a rover, and a destination. The card shows departure delta-v, arrival delta-v, flight time, and the capture altitude. A rover to its own world says it stays on the pad. Space or Commit builds the craft and returns to the solar map. Esc or Back returns to the overview. A world without a pad refuses to open this view.

### Orbit view

The focused world is a wire globe, fixed at the origin: a dark fill, twelve meridians, and parallels at ±60°, ±30°, and the equator. The camera orbits that center until a second click on a selected satellite centers it on that satellite. Dragging with the left button rotates the view, and mouse buttons 3, 4, and 5 do the same, around the world or around the centered satellite. The scroll wheel changes distance. A right click, a click on the globe, or Esc returns the camera to the orbit it had before that center. Clicking the globe does not give an order. Craft on other worlds, and craft in transit, are not drawn here.

Rovers and satellites are marks, not meshes. A rover is a hollow square, and the selected rover is a filled square. A satellite is an empty circle, and the selected satellite is a filled circle. Each mark is half the size of the old dot. The mark uses that craft's color and sits at the craft's real position, so a satellite moves along its orbit and a rover moves along its route. Landmarks are hollow triangles, and the selected landmark is a filled triangle. Selecting a landmark clears the craft, and selecting a rover or a satellite clears the landmark. Each triangle is half the old sphere, and no smaller than a few pixels so the outline stays a triangle at the starting camera. The selected satellite's footprint is a disc drawn on the planet.

The first click on a satellite selects it and floats its profile beside the mark. A second click on that same satellite centers the camera on it. A rover profile stays in the top-right corner. The list shows craft on the focused world, including a transit whose origin or destination is that world. Clicking a row opens the same profile without centering the camera. Clicking the globe returns the camera to orbiting the world and does not give an order. A click on empty space, or on the globe away from a craft or landmark, clears the selected craft or landmark. The profile shows the name, the kind of craft, the orbit class or sols of life left, fuel, energy, and the current order. On the overview a satellite lists apoapsis, periapsis, altitude, speed, period, and inclination as plain numbers, and it cannot be given an order from this view. A rover lists latitude, longitude, cruise speed, fuel range, sun, and that charge rate. It also shows contact, the current order, any queued order, and any science still aboard. It has a Control action. Choosing Control switches to control view for that craft. Choosing Control on a craft that is still in transit is refused. Closing the profile leaves the player in orbit view. The route on the globe is that one queue. Green means the points have been beamed. Red means they are waiting on the end of the same queue for the next pass. Unconfirmed points stay off the globe and draw yellow in control view.

Picking uses the marks and the list. Do not raycast against craft meshes in this view, because the craft are not rendered as meshes here.

### Control view

The selected rover or satellite stays at the origin of a local east-up-north frame. The camera orbits that origin from a few meters out, so the view is a closeup of the craft. Left drag and mouse buttons 3, 4, and 5 all rotate it. Scroll reaches a few kilometers for a rover and a few hundred meters for a satellite. Entering control resets that distance so a previous zoom does not open on a speck.

A rover stands on a tangent plane, not on a sphere the size of Mars. The ground is a few tens of kilometers of plain, with a fine grid near the rover and a kilometer grid when zoomed out. Waypoints farther than the plain are a short heading arrow and a distance label. A satellite is drawn in two passes: that craft's world, as the same wire globe, with the planet center one orbital radius below the craft, then a depth clear, then the craft with a near plane of a fraction of a meter. One shared near and far plane cannot hold both. The Landing yard mesh draws only while the controlled rover is on Mars and within 2 km of Landing. Other worlds, and other rovers, stay on the flat plain.

The rover bar is the route, with Back. Drill, scan, and a seismometer are on the landmark card, not on this bar. Confirm is the green "press space to confirm" in the middle of the screen, with Clear under that text. A click adds a waypoint to the end of the current route. Right click removes the last waypoint one at a time: yellow draft, then red waiting, both immediately. A green point already beamed is staged until Space, and Cancel or Esc puts it back. Space confirms an added route or that removal. A satellite closeup has no bar along the bottom. Orbit changes are typed in the profile, and the green "press space to confirm" with its Confirm button sits in that card. A green Back button in the bottom-right corner returns to the overview. Space, or that Confirm button, starts the burn. While an orbit field is focused, keys 1 through 6 type digits, and Esc unfocuses that field and leaves the typed text. The rover closeup has the same Accelerate button as the overview. Waypoint lines draw on top of the terrain, and each waypoint is a small hollow square. While the rover is driving to a waypoint, speed, eta waypoint, and eta finishline float in green at the bottom center, above the route bar. The satellite closeup has no Accelerate button. Drill, scan, and a seismometer are rover orders from the landmark card. A rover and a satellite have no charge button. Solar panels and an RTG stay on, and their output falls as the hardware ages. When the rover in focus has no satellite overhead, the top center of the screen flashes red: "No satellite overhead". Control view draws one class mesh at 1 m = 1 unit, tinted white so the glTF colors show. Curiosity and Surveyor use `assets/models/curiosity.glb`. Opportunity uses `opportunity.glb`. Pathfinder and Sojourner use `sojourner.glb`. High Apex, High Zenith, and both Molniya satellites use `mro.glb`. The four low satellites use `odyssey.glb`. The Sculta-Pipe sources are `assets/models/src/`, rebuilt by `assets/models/src/build.sh`. A missing file falls back to the code primitives. Orbit view never draws those meshes.

A waypoint added out of contact is shown in red, with the time of the next overhead pass. The rover keeps driving the points already beamed. The pass appends the red points at the end of that route, and they turn green. Scan, drill, and a seismometer still wait as their own order and take over on that pass. A satellite order starts immediately.

A control on screen returns to orbit view. The craft keeps doing whatever it was doing.

### Reading the scene

Raylib text is enough for the list, the profile, and the order line. Do not add a second UI framework.

In control view, a selected route is a line through its waypoints, drawn on top of the terrain. Waypoint markers are small hollow squares. A seismometer left at a landmark stays visible beside the mesh. A landmark already drilled, already scanned, or already holding a seismometer reads as done: the mesh dulls, and that card button does not run the work again. The clock speed is on screen in both views.

The overview and the solar map are wireframe: dark fill, sparse lat/lon lines, three rings per body. Keep the lines thin and the labels short. Do not download planet meshes, height maps, or SPICE kernels for those views. Control view stays a physical closeup. The Landing yard is dusty ground under a Mars rover near Landing. Control-view craft are the meter-scale glTF files under `assets/models/` (curiosity, opportunity, sojourner, mro, odyssey), authored in Sculta at real meters and not scaled to a unit cube, tinted white. Textures may be generated locally and saved under `assets/textures/`. `assets/models/hero.glb` is not a character. Orbit view never draws those meshes. It draws a hollow or filled square for each rover, an empty or filled circle for each satellite, and a hollow or filled triangle for each landmark. The craft marks are half the old dot size. Each triangle is half the old sphere and no smaller than a few pixels.

No combat, no cities, no Earth politics, no crew portraits, no narrator. The drama is the clock, the tanks, and the passes. The absence of people is the setting. Do not write it on the screen.

## Code

This is C++20, raylib 6, and EnTT 3.16. The scene is one `entt::registry`. Components live in `src/components.hpp`. The planet loop is free functions over that registry. `src/systems.hpp` is the frame API `main.cpp` calls. `src/sim.cpp` advances the fleet. `src/orders.cpp` issues routes and landmark work. `src/hud.cpp` is the panels and the orbit fields. `src/orbit_view.cpp` is the globe, the marks, and the orbit camera. `src/control_view.cpp` is both closeups and the Landing yard. `src/fleet_test.cpp` is the self-test, still run before the window. `src/detail.hpp` is the private header those files share. The catalog, transfer quotes, commissioning, and transit arrival live in `src/worlds.cpp`. `Commission` returns the new craft and a message. The launch screen writes that onto the session. The solar map and the launch screen live in `src/chart.cpp`. Follow that split. Add a world by adding a catalog row. Add a component by adding a struct. Add planet behavior by adding a function in `sim.cpp`. Do not invent a second entity system, do not branch the simulation on a planet's name, and do not put game rules inside a draw function.

The developer camera stores its position on `FlyControl`. Yaw and pitch there are radians. There is no `Pose` component, because raylib already defines `Transform`. Route distances and the Landing yard read the catalog: the yard is the live pad named Landing, and a route step uses the craft's own body radius.

`MeshRenderer.ownsTextures` is false when several models share one albedo. Clear that texture id before `UnloadModel`, or the shared texture is freed twice.

Launch with `just engine` from `~/Work`, or `./run.sh`. Both set `__GLX_VENDOR_LIBRARY_NAME=nvidia`. Without that variable the window binds to the AMD APU. Do not enable `FLAG_MSAA_4X_HINT`. It blanked the 3D pass while the HUD still drew. Leave the exit key at `KEY_NULL`. Esc unfocuses an orbit field, cancels a staged green-waypoint removal, leaves control, or returns a centered camera to the world. It does not quit.

Build type stays Debug while the game is being made, so F12 and F5 keep working. F12 is clangd. F5 is the C/C++ debugger on `build/engine`. The CMake generator is Unix Makefiles and the build directory is `build/`.

Asset paths are resolved from the working directory, from beside the binary, and from the directory above the binary. Run from the project root.

## Current fleet

This is the playable loop:

1. A clock that never goes below 1x, with the focused world's day readout and an Accelerate button on the overview, the rover closeup, and the solar map. Accelerate eases up and back down to the next burn, task, route end, empty tank, or arrival. On Mars one day is a sol, 88775 seconds. 1x is real time.
2. Eight landmarks on a Mars of radius 3,389.5 km.
3. Five rovers with starting fuel, starting energy, and a power source. Three have solar panels. Two have RTGs. Cruise is 0.042 m/s, and each rover starts a few kilometers from a landmark.
4. Two high circular satellites, two Molniya satellites, and four low satellites that decay over 140 to 320 sols and then lose radio. Periods come from μ.
5. Orbit view selects one craft or one landmark. Rover routes are laid in control view. A click adds a waypoint to the end of the current route. Space confirms it and does not pause. In contact the confirmed points are sent immediately. Out of contact they wait on that same route until the next satellite pass appends them. Unconfirmed waypoints draw yellow. Waypoints waiting for a satellite draw red. Beamed waypoints draw green. Right click removes the last yellow or red point immediately. Removing a green point already beamed waits for Space, and Cancel or Esc puts it back.
6. A satellite changes orbit from the closeup profile, not from the overview. The player types apoapsis, periapsis, inclination, node, or argument of periapsis, then Space or Confirm spends fuel until the orbit matches. There is no click on the globe. Drill, scan, and a seismometer stay rover orders, issued from the landmark card. Contact still requires a living satellite on the same world, overhead, with energy for its radio.
7. Orbit view: the focused world is a wire globe at the origin until a second click centers a satellite. An unselected rover is a hollow square and the selected rover is filled. An unselected satellite is an empty circle and the selected satellite is filled. Landmarks are hollow triangles, and the selected landmark is filled. Selecting one clears the others. A click on empty space, or on the globe away from a mark, clears the selection. A click on the globe also returns the camera to the world and does not give an order. Orbit paths are drawn, and the fleet list is on screen. The satellite profile floats beside the mark. A right click or Esc returns a centered camera to the world.
8. Control view is a meter-scale closeup. The route stays on the craft when leaving control, and an unconfirmed draft survives that too. Esc backs out without clearing it. While a green removal is staged, the first Esc cancels that removal and stays. In orbit view, when the camera is on a satellite, Esc returns it to the world and leaves the profile open.
9. The HUD shows speed, sol, fuel, energy, contact, the current order, and the profile stat list. The overview satellite card is apoapsis, periapsis, altitude, speed, period, and inclination, read-only. The closeup adds the rest, and apoapsis, periapsis, inclination, node, and argument of periapsis are editable text boxes there.
10. The developer fly camera still works from F1, fast enough to cross a real-size planet.
11. System opens the solar map. A world with a live yard reads "Yard" and offers Launch. Every other world reads "Quiet" and has no Launch control. Launch lists Landing and Basin, quotes a local insertion or a transfer, and commits it with Space.

Play a queued route, a sped-up drive, and a low satellite through decay before adding another generator type. Add a world as one catalog row and one assertion in `WorldSelfTest`. `FleetSelfTest` calls that test before it checks the Mars fleet.

## Out of scope

A physics engine, an n-body integrator, SPICE kernels, twitch driving, multiplayer, procedural whole-planet terrain, downloaded planet meshes, a second renderer, a second UI framework, a cloud backend, an intro that states the premise, and any link to a rover that does not go through a satellite overhead. The solar map and the launch planner are in scope. They stay a schematic and a quote. Simulation state stays in the registry and in components. If a number matters to the player, it is on a component and it is shown on the HUD.
