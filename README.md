# Su-27 Flanker Redux

An enhanced version of [Su-27 Flanker C++](https://github.com/Lost-Engines/su-27-flanker-cpp),
our reconstruction of Squadron Commander's Edition 1.5. Redux keeps its flight
and combat simulation while adding modern display options.

The game resources and missions are included. No separate installation is needed.

## Improvements

- Render the world at your window's resolution, including 4K and widescreen.
- Resize the window while playing, or choose a fixed rendering resolution.
- Set the field of view to suit your display.
- Inspect a crash site with camera rotation and zoom; press Escape to return to the mission editor.
- See aircraft and scenery farther away, with detail adjusted to their size on screen.

## Getting started

Download a package for your system from the
[latest release](https://github.com/Lost-Engines/su-27-flanker-redux/releases/latest),
extract the whole package and run `flanker` (`flanker.exe` on Windows), then
select a mission. Keep the accompanying `assets` folder beside the application.

## Building from source

Use GCC with C++26 support, CMake 3.30 or later and OpenGL development headers.
On Linux and Windows, install Boost.Program_options for your toolchain
(`libboost-program-options-dev` on Debian/Ubuntu or `mingw-w64-ucrt-x86_64-boost` on MSYS2 UCRT64).
On macOS, select the versioned `g++` from Homebrew GCC. CMake builds Boost.Program_options
with that compiler. CMake also fetches GLFW and miniaudio.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=g++
cmake --build build
ctest --test-dir build --output-on-failure
./build/flanker
```

The game starts with the **Open Mission** dialog, as in the original. Select a
mission and read its briefing, then choose **Run**. Choose **Cancel** to start
with an empty mission-planning workspace. The folder selector includes the SCE
bonus missions, your own missions, saved situations, recordings and debriefings.
Reopen the dialog with **File → Open Mission** (Ctrl+O).

`--mission FILE` launches directly; `--replay FILE` plays a supplied demo or saved
recording. `--no-sound` disables audio output.

Use `--mig-29` to fly Vladimir Kazakov's MiG-29 conversion for Squadron
Commander's Edition 1.5. It replaces the standard Su-27 slot, including
wingmen that use that slot. The MiG exterior has six weapon stations. The planner
offers the MiG's 4,000 kg fuel capacity and loadout presets. An existing mission
keeps its authored fuel and stores. Missions that specify a special Su-27 exterior
keep that model, including the Jupiter aircraft in `t_freef.mis`.
The mod retains the Su-27 cockpit and airborne flight model and adds wheels-up
landings. Redux saves the conversion choice in missions, situations and tracks.

```sh
./build/flanker --mig-29                    # Open the mission planner with the mod
./build/flanker --mig-29 --mission air1.mis
```

Use `--f-15` for a quick F-15 flight. With `--mission`, it converts the player's
formation, keeps the fuel percentage, and selects the F-15's gun-only or armed
loadout according to whether the original flight carried external stores. In an
observer mission it puts you in the earliest scheduled F-15 formation with its
authored fuel and stores. In the planner, choose **F-15** as the aircraft and
**Me** as the leader to fly a particular formation.

```sh
./build/flanker --f-15
./build/flanker --f-15 --mission general6.mis
```

The F-15 uses its original exterior, eight external stations, 13,000 kg empty
mass and 6,000 kg fuel capacity. It shares the Su-27 cockpit, avionics, engine
and aerodynamic model. Saved missions and recordings retain the F-15 selection.

To choose an opening camera in an observer mission, list its units, then pass a
number from the first column. The list includes every active object marked
viewable by the mission, including aircraft, ground units and ships. Both options
use the mission file's random seed so the numbers agree across launches.

```sh
./build/flanker --mission general6.mis --list-follow
./build/flanker --mission general6.mis --follow 14
./build/flanker --mission general6.mis --follow F6:3
```

A view prefix uses that key's own cycle order, counting from 1. F2 and F6
select aircraft, F4 ground units, and F8 ships. F5 and F7 track weapons and
their launching units. Each aircraft in a formation has its own number. You can change views normally
after launch. Units that spawn later join the live camera cycles.

## Graphics settings

By default the 3D view uses every pixel of the window, follows resizing and
accounts for desktop display scaling. Wider windows show more scenery at the
sides, preserving the original vertical field of view (about 60° horizontally
at 4:3).

Choose a fixed rendering resolution and an explicit horizontal field of view:

```sh
./build/flanker --resolution 3840x2160 --fov 90
```

`--resolution auto` restores window-sized rendering. Fixed resolutions support
320–8192 pixels per dimension and scale to fit the window with square pixels;
black bars appear when the aspect ratios differ. `--fov` accepts 30–150 degrees.
`--scale N` sets the initial window size as a multiple of the fixed resolution,
or of 640×480 in automatic mode; the default fits the desktop.

Use `--fullscreen` to start fullscreen at the desktop resolution. Press
**Alt+Enter** to switch between fullscreen and windowed mode in the editor,
during flight or in the inspector. A fixed `--resolution` applies in both modes.

Detail distance defaults to **12×** the original visibility range. Model detail
also follows resolution and field of view, so distant objects use simpler models
when their extra detail would be too small to see. Change it under
**File → Program Setup → Preferences → Graphics**, or use `--detail-distance 12`. Values from `0.25` to `16` are supported;
`1` restores the original distances. The menu saves your choice and applies it
when you return to flight. During flight, press **Ctrl+Q**, then **O** to open
Preferences. The setting also extends smoke trails, blast plumes and cloud coverage.
Higher values draw more scenery and can reduce performance.
Small ground-detail dots keep their original close-range cutoff. Each visible
mirror renders at the pixel density of its on-screen glass in both Flat and
Smooth. Mirrors use a quarter of the selected detail distance, with a floor of
the original range unless you select a lower main-view setting.

The small debris multiplier defaults to 4 and accepts whole numbers from 0 to 64.

```sh
./build/flanker --demo-dos --damage-fragment-multiplier 4
```

At 4×, a light direct hit throws four small chips and a heavy direct hit throws
sixteen. A complete aircraft breakup adds sixteen chips alongside its four
authored wreckage pieces. At 0×, only the four authored pieces remain at breakup.
Destroyed scenery also throws four chips at the default. Distant chips remain
visible as a single pixel at 640×480, scaled with the display resolution.
Chips and wreckage fall until they reach terrain or water. The demo video
recorder accepts the same option.

Redux draws HUD scale marks, pointers and targeting reticles at display
resolution in solid palette colours. The panel artwork, gauges and HUD
lettering use their original bitmaps, scaled proportionally with the view.
Very wide fields of view can reveal the edges of the original cockpit artwork.
Menus and the tactical map retain their original layout, centred and scaled to
fit. Both Flat and Smooth render the outside world at the selected resolution.

**File → Program Setup → Preferences** controls sound, mirrors, ground detail,
rendering mode and the editor's units and colours. Flat software rendering is
the default and can be faster at high resolutions. Smooth uses OpenGL to
interpolate model, terrain and sky colours. Rear-view mirrors are enabled by default.
`--renderer flat` or `--renderer smooth` overrides the saved choice for a launch.
Rendering changes apply to the next flight.

Keyboard is the default flight control. **File → Program Setup → Joystick**
selects a connected controller and shows its live position. Tick **Joystick**
under **Use** to fly with it. Use **Axes and buttons** to assign a modern
controller, then centre the stick and press **Centre**.
Rudder and thrust can remain on the keyboard. If the selected device is
unplugged, flight falls back to the keyboard.

Settings live in `~/.config/flanker-redux/settings` (or under `XDG_CONFIG_HOME`),
and `%APPDATA%/Lost Engines/flanker-redux/settings` on Windows.

## Creating and editing missions

Choose **File → New Mission** (Ctrl+N). The planning toolbar places aircraft,
ships, SAMs, radars, static objects and target markers. For a new aircraft,
click on the map to place its starting point and subsequent waypoints;
right-click or Escape ends placement. The aircraft, waypoint and payload
windows stay open together. Double-click an existing unit to edit it, or drag
a selected waypoint or ground unit to move it. The map supports wheel zoom,
right-drag panning and the original zoom/pan toolbar. Ctrl+Z undoes edits.

Flight routes mark the airfields they use for takeoff and landing. To see all
six runways, open **View → Hide Objects** (Ctrl+H), tick **Airfields** and click
**Apply**. This setting carries over when you open or create another mission
and starts unchecked the next time you launch the editor.

Set the player flight's leader to **Me**. New flights otherwise use the
original AI and half-fuel defaults. The aircraft window opens its route summary,
waypoints and payload presets. **Flight → Briefing** (Ctrl+B) edits the title,
instructions and mission start. **Options** contains failures, skill settings
and weather. Protected missions retain the original editing permissions and
require their password to be declassified.

Ctrl+S saves; Ctrl+F starts the flight. **Save As** defaults to **My missions**,
and bundled missions are read-only. Opening another mission, creating a new
one or closing the application offers to save or discard unsaved work.
**View → Preview Objects** (Ctrl+E) opens the original object encyclopedia,
with its 3D models and technical descriptions.

## Flight controls

| Keys | Action |
| --- | --- |
| Arrow keys | Pitch and roll |
| Z / X | Rudder |
| Keypad + / − | Adjust throttle |
| Page Up / Down | Step through throttle settings |
| G / F / B / W | Gear / flaps / airbrake / wheel brakes |
| P | Brake parachute |
| A / H | Autopilot / altitude hold |
| K | Cobra, when flight conditions permit |
| 1–6 | Navigation and combat modes |
| Backspace | Cycle mode or selected weapon |
| Tab / Space | Select or lock target / fire |
| I / O | Radar / electro-optical system |
| Q | Countermeasures |
| Ctrl+W | Jettison; rearm when stationary on the ground |
| Ctrl+E | Eject |
| T | Aerobatic smoke |
| S or Pause | Pause / resume |
| Ctrl+A | Increase time acceleration |
| Ctrl+S | Cycle all sound, effects only and silence |
| Ctrl+C | Recalibrate the selected joystick centres |
| Ctrl+J | Show/hide the stick and rudder position display |
| Ctrl+Q | Mission exit controls |

Keyboard pitch retains its position after release, following the original.
Ctrl+comma/slash trim roll, Ctrl+semicolon/period trim pitch, and Ctrl+Z/X trim
rudder. Ctrl+T clears trim.

F1 selects the cockpit; F2 aircraft, F3 tower/flyby, F4 ground units, F5 weapons,
F6 aircraft chase, F7 weapon chase, F8 ships and F9 the nearest aircraft.
Repeating a view key cycles
subjects; Shift filters the side. Mission permissions can disable external views.
F10 opens the tactical map; click a symbol for its details. Keypad 8/2/4/6 pans,
multiply/divide zooms, and 5 restores the overview. Ctrl or Alt speeds up map
movement. The map respects the mission's contact-visibility rules.
While the map is open, Ctrl+F10 toggles fast-forward. F11 shows the launch clock
and advances quickly until your aircraft appears; F1 returns to the cockpit.

Keypad 4/6 and 8/2 rotate external views; multiply/divide zoom. Keypad 1–9 moves
the cockpit view and 5 centres it. Hold keypad 0 to look down at the panel.
In the cockpit, multiply looks toward an aircraft, runway or ground aim point;
divide releases tracking. The helmet sight follows the selected head direction.
Views remain available while paused. Escape
opens the original Save / Recover / Quit / Cancel prompt while the player is
active; Ctrl+Q also works after ejection or loss of the aircraft. **Quit** returns
to the mission editor and **Cancel** resumes. **Save** writes a uniquely named
saved situation; **Recover** is available when the mission permits it.
The retained shortcuts O, D and R open preferences, show the debrief or restart.

The original demo flights are included. In **Open Mission**, select **Demo
missions** from the file type list and choose **Run**, or open one and choose
**Flight → Play** (Ctrl+Y). They include airmanship, solo and formation aerobatics,
and weapons demonstrations. You can change views during playback.

Press **Escape** during a single-player demo to take control. Choose **Yes** to
continue flying from its current state, or **No** to keep watching. **Ctrl+Q**
opens the flight menu. After takeover, you can save a situation; exporting a new
recording is unavailable.

Launch a specific demo directly by its bundled filename:

```sh
./build/flanker --replay aeros_s.trk   # Solo aerobatics
./build/flanker --replay air3.trk      # Landing approach and landing
./build/flanker --demo-dos            # September 1995 DOS showcase (11:54)
./build/flanker --demo-win            # October 1995 Windows showcase (31:54)
```

`--palette auto` uses the original edition’s palette for each showcase and
the retail time-of-day colours for ordinary missions. To compare the
same flight with another edition's colours, use `--palette dos-demo`,
`--palette windows-demo` or `--palette retail`. For example:

```sh
./build/flanker --demo-dos --palette retail
./build/flanker --mission t_freef.mis --palette dos-demo
```

The switch changes the colours independently of the mission's sun position
and shadows. The scenery and model inspectors show an explicitly selected
palette at noon.

`--demo-dos` includes the demo's terrain, startup settings, AI and weapon tuning,
and its earlier flight model. The October showcase uses the same mission and map,
with its own recorded inputs, noon start and flight dynamics. Escape opens the
playback menu in either showcase.

To try the earlier aircraft handling in a regular mission, use
`--flight-model dos-demo`. The default is `--flight-model retail`; an explicit
choice overrides the flight dynamics in either showcase. The September model has
different thrust and aerodynamic curves, stronger pitch stabilization, and the
original 16 Hz movement. These options apply to single-player flight.

Live missions default to `--waypoint-steering dos`. AI aircraft bank towards
their waypoints with the DOS 1.1 rules. The Windows 1.2/1.5 rules allow small
heading corrections without banking and can skip nearby waypoints. This
command runs the General 6 comparison with those rules.

```sh
./build/flanker --mission general6.mis --follow F6:3 --waypoint-steering windows
```

Both modes use the original terrain-height calculation. Redux recordings store
the steering mode. Original tracks use the rules for their recorded version.
An explicit `--waypoint-steering` choice also applies during playback.

F saves your own flight recording from the pause menu. Find it under
**Recordings** in the Open Mission folder selector, then choose **Run** or
**Flight → Play**. Files use `.trk` and go in the `recordings` subdirectory of
the application's user-data directory. Previously saved `.mis` recordings also
remain playable.

They replay the flight from its starting mission; they are not resumable saves.
Network recordings also load; the original format has weather and timing
limitations described in [validation](docs/validation.md#connected-multiplayer-missions).
Use the same ground-detail setting
and `--flight-model` when replaying: the original recording format does not
store these preferences. The bundled showcases can be replayed with `--demo-dos`
or `--demo-win`. Tactical saves from either showcase reopen as retail missions.

S saves the current situation from the pause menu. Load it from **Saved situations**
in the Open Mission dialog. These use the original tactical-save format: aircraft,
stores, routes, ground units and lasting damage survive; in-flight projectiles
and transient effects do not. Files go in the `saves` subdirectory alongside
recordings. Recover restores the aircraft after a crash or ejection when the mission
permits it. Recovery is not represented in the original recording format, so
recording export is unavailable afterwards; saving the situation still works.

## Multiplayer

Open a mission and choose **Flight → Network Play** (Ctrl+L) to host or join. Enter the host's IPv4 address or
hostname when joining. UDP port 10325 is the default. Each player needs a
local mission supplying their **Me** flight; use the editor
to choose distinct flights or starting positions. The host supplies the shared
world, weather and other units. Mission files are not transferred automatically.

The network dialog uses a free local port for clients; the host listens on
10325. An address such as `192.168.1.20:10326` selects another host port. Flight continues while multiplayer mission controls are open;
pause and time acceleration are disabled. Returning to mission selection leaves
the session. Clients are notified when the host leaves.

The same setup is available on the command line:

```sh
./build/flanker --mission host.mis --host
./build/flanker --mission client.mis --join 192.168.1.20
```

`--port N` selects the host port when joining. `--local-port N` changes the local
port; on the host this is the port clients should use. `--bind-address ADDRESS`
limits listening to one local IPv4 interface. No matchmaking service is used.
Compatibility with an original Windows peer has not yet been tested. IPX is not
implemented.

## Resource inspectors

`--inspect` opens the scenery inspector without simulation. WASD moves, Q/E
changes altitude, mouse dragging or arrow keys looks around, and Shift moves
faster. M switches between scenery and model inspection.

`--model NAME` opens a model directly. Drag to rotate, use the wheel to zoom,
Page Up/Down to change model and S to toggle shadows. Escape closes the inspector.
`--help` lists capture and testing options.

## Verification

The simulation retains the original integer arithmetic. Redux extends the
indexed-colour software renderer to the selected resolution. Selected original x86 routines run in isolated
emulation for comparison with the C++ implementation. Component tests and
retained mission comparisons are documented in [validation](docs/validation.md),
including what each check leaves untested.

To check the bundled resources without opening a window:

```sh
./build/flanker --check-data
```

CTest also checks the resource bundle and runs a short flight. See
[builds and releases](docs/build-release.md) for packaging and CI, and
[resource preparation](docs/assets.md) for the development conversion workflow.
The OpenGL scene uses the recovered screen-space submissions on a modern colour
target; historical driver pixels are not claimed to be identical.
The frontend uses the recovered SCE menus, dialog layouts, artwork and
shortcuts. Windows printing, WinHelp, bundled AVI playback, video editing and
IPX transport remain unavailable. The original flight interrupt dialog provides Save, Recover, Quit and Cancel. See [frontend coverage](docs/frontend.md) for
the remaining interface differences. The separate legacy graphics wrapper
is not reproduced. Original Windows-peer interoperability still needs testing.

[Lost Engines](https://lostengines.com/) ·
[Source](https://github.com/Lost-Engines/su-27-flanker-redux)

Game content and third-party code are credited in [NOTICE.md](NOTICE.md).
