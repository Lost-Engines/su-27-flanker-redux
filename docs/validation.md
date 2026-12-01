# Validation

Tests use synthetic malformed files and the bundled SCE 1.5 resources. CTest
checks all models, both terrain libraries, cockpit images/fonts, sounds, editor
labels and 208 missions, plus resource discovery and a short simulation run.
Original executable captures used for the historical comparisons remain local
to the analysis project. Comparison tools take the bundled `assets` directory.

The complete application now connects flight and combat, mission selection and
authoring, live cockpit instruments, flat and smooth rendering, sound, saved
situations, recordings and IPv4 multiplayer. The original editor resources now drive the portable frontend; its coverage
and remaining differences are listed in [frontend coverage](frontend.md).
IPX and the legacy graphics wrapper remain unavailable. Physical joystick
hardware and interoperability with an original Windows multiplayer peer remain
untested.

The sections below record successive investigation checkpoints. Their early
integration notes describe the work at that stage; the later assembled-frame,
whole-flight audio, authoring and multiplayer sections report the connected
application. A component's native comparison totals apply to that component,
not every possible game state.

The first resource comparison against the independent Python decoders covered
Squadron Commander’s Edition 1.5:

- Four BSGLIB archives, 1,773 members, every stored CRC checked.
- 364 model files, 3,096 nodes, 136,111 vertices and 44,021 surfaces.
- 208 missions, 2,298 aircraft groups and 11,201 waypoints; three recording tails.
- Eight palette-bearing cockpit images, 1,058,251 opaque pixels.

These totals match the independent decoders. Four bonus missions have known
LF-to-CRLF corruption; the validation tool accepts only the exact reversible
conversion, repairs in memory and reports each affected file. Installation
files are never rewritten. Raw images needing an external palette are not
included in the eight palette-bearing image checks.

This validates resource decoding, not a complete flight session.

## September 1995 DOS showcase

`flanker_dos_demo_check` runs the showcase from the runway to the final landing.
A trace from the September 1995 DOS executable supplies all 11,425 player
samples, including the initial state. The test compares position and speed over
the entire trace, damage on each tick, and aircraft mass at 22 checkpoints.
The two hits reduce the player's health from 640 to 627 and then to 607.

At 3:54 a surface unit sweeps past a formation of four Su-25s. The retail
contact calculation used to alert the lead Su-25 on that sweep. With the
demo's model sizes and contact calculation, its first alert comes at 4:14.
The demo also keeps the formation in its runway order after takeoff. An order
at 4:09 passes to the fourth aircraft, and the ship survives the flight at
its original 200 health.

The friendly Su-27 launches four X35s on ticks 3373, 5168, 6335 and 7089.
The test checks both the aircraft and the missile positions at each launch.
The camera picks up the third X35 on tick 6336 and follows it through 6:43.
The demo updates the chase camera on the 16 Hz mission clock. At 6:40 the
test compares its following distance, position, orientation and velocity with
the DOS camera state. At 6:43 the test checks that the renderer draws the
missile at its position on that tick and compares the entire status strip
with the DOS video frame. Its `Clm` column reads −21 degrees, the angle of
the missile's path.
The fourth launch is at 7:23.

The 1:43 cockpit shot follows the recorded head movement to the left and down,
then back to centre. Redux draws the retail cockpit with the selected palette.
At native resolution the DOS palette gives the daytime HUD bright green ink
and the instrument faces their original grey.

At 5:30 the outside camera picks up the player's wingman after his rejoin
order. His speed and position match the DOS trace on that cut. The next
sequence follows a 9M330. A message to that object arrived while its expiry
flag was set. Retail keeps that flag, while September replaces the whole state
word. With the September transition its position and speed agree for all 210
ticks. The recording then cycles back to the player, an X35 and an F-15. The demo
returns to that F-15 at 10:19 and cycles past the other three in the formation.
On the landing roll the tower keeps its zoom when it changes position. The
test checks the new tower coordinates and both zoom settings.

The test follows all ten player-fired missiles from launch through removal.
It compares the tick, all three position coordinates and speed against 1,663
samples from the DOS active-object list. The three shots in the second fight
used to depart from the trace four ticks after launch. The retail update reads
an equipment field on the target that the September executable never consults.
The September contact search also clears an expired contact on an empty scan.
This matters in the first fight, where the old target box used to linger on the
HUD and the radar after the F-16 broke up.

The demo's R-77 impact record gives the first F-16 52 points of damage.
It sheds four pieces on tick 3485, four seconds earlier than it did with the
retail impact record. The earlier side-by-side movie used 1× detail on the
Redux side. At 3:36.95 two smoke puffs are 5.52 and 6.90 km from the camera.
The retail rule drops this model past 5 km at 1×. At the 12× gameplay
default the cutoff is 60 km and both puffs are visible. September draws
their models out to twice the table distance and uses the trail's stored
palette index. The native-distance test checks the debris, smoke and trail
colours in that cockpit shot.

`flanker_render_dos_demo ASSETS FRAME_STEPS.txt` writes RGBA frames to stdout
with the game's fresh-install graphics settings. The default frame size is
640×480. Use `--resolution 1920x1440` to render the scene at that size.
`--print-settings` reports the renderer, visibility multiplier, mirrors and
scenery detail for the movie metadata.

The timing file supplies one absolute DOS substep per VGA refresh
(9801/140 Hz). Repeated entries hold the previous picture. With
`--audio-u8 FILE`, each refresh also advances the Redux mission mixer and
writes its native 11,025 Hz unsigned mono samples to the given file.
`--complete` checks the clock through landing. The capture checks the
player's health each tick and verifies the trajectory at the end.

Some of the bright specks are chaff. At the same tick, swapping just
`chaff.ssh` for the September model produces 32 white pixels in the breakup
area. The DOS capture has 35. By DOS 1.1 the chaff lines use a shaded material,
and the smoke puff in `expl_05.ssh` has fewer layers and a shaded centre.
Windows 1.5 ships the same two models. Redux uses that later artwork.

In the second fight the first MiG has 19 health after the first hit and
4 after the second. The third hit is fatal. Its breakup is visible to the left
of the HUD at 7:12. At 7:33 the cockpit still has the other MiG selected,
just as it does in the DOS recording.

At 5:56 both local radar scans are empty. Seven shared contacts have the same
positions and symbols, and Redux has two additional friendly Su-25 reports.
Their formation has already diverged by this point. Aircraft 14 sends an order
to 15 seven ticks early, and 15 then sends 13 an order absent from the DOS
trace. By the time of the cockpit shot, aircraft 14 has broken up in DOS and
is still flying in Redux. Aircraft 13 is alive in both games. It releases
its next store 89 ticks later in Redux and survives to appear after the four
F-15s in the later camera cycle.

## October 1995 Windows showcase

The Windows release ships the same `DEMO.MIS` and terrain as September and a
different `DEMO.TRK`. `--demo-win` plays its 30,630 input ticks from noon.
`flanker_windows_demo_check` compares the player's position, orientation, speed
and mass across all 30,631 states against a trace of the original `SU27.EXE`,
including the parked aircraft at the end.

The demo compares the mission's aircraft start times to its absolute clock.
All seven flights are due at startup. Its flight tables match retail, with
earlier rules for terrain height, aircraft mass and fast rolls. The input
file contains trigger presses but omits their outcomes. During recorded
playback Redux uses the six releases confirmed in the Windows executable to
reproduce the original pylon inventory and weight. Other aircraft and combat
effects run in the simulation and can differ. Taking the controls returns
release decisions to the live simulation. When the ejected pilot lands, the
tower camera picks the first remaining viewable actor, as in October’s executable.

The October trace contains 95,352 AI aircraft positions through 08:13. The
regression checks their identities and positions at every tick. At 08:13 the
display shows a friendly Su-27 and Su-25, a selected F-15 and the friendly
Su-27’s Kh-35. The test checks all four symbols. The October archive’s
`FONT8X8.FNT` has thinner digits than the retail font Redux uses for the
numeric readouts. Earlier checks cover the six lit pylons at 02:49,
the MiG-29 tracked at 04:58, the steady helmet cue
at 05:48, the 06:04 damage flash and the Su-25 camera cut at 06:51.

The regression also follows the two F-15s around the eight- and nine-minute
marks. It checks the forward cockpit at 08:03, both player-launched R-77s and
the camera’s handoff to the second one. At 09:09 it checks the two visible
symbols on the cockpit display. The F-15’s position and the cockpit yaw and
pitch match all 1,201 ticks from 09:09 through 10:24. The check also compares
the positions of both incoming missiles at 09:16 and the damage they cause.
These reference values come from the October executable.

At 09:32 the F-15 leader (aircraft 9) stays on course while its wingmen are
occupied. At 11:12 aircraft 16 orders its wingman (aircraft 10) to engage the
player. The player's Su-27 wingman fires an R-77 at aircraft 10 at 11:55 and
destroys it at 11:59.5. The 12:23 tower view follows the player with 446 of
640 damage points remaining. The regression checks both formation decisions,
the launch and the hit. It also compares the player's total and all 15
subsystem damage pools with the original at every tick through landing.

`flanker_render_dos_demo ASSETS --demo-win --resolution 1920x1440 --audio-u8 FILE`
writes four Redux frames per 16 Hz mission tick, using the normal capture
settings and mission mixer. The original Windows capture has one frame per
tick. Both recordings include the initial and final states.

## Actual window presentation

The original launch tests exercised X11 with software OpenGL and checked internal
images. They missed a black-window failure on NVIDIA Wayland: even an OpenGL
framebuffer readback was correct while the compositor received black. Submitting
commands with `glFlush` before swapping fixes this; `glFinish` is unnecessary.

`scripts/check_wayland_display.py` starts a private headless Sway compositor and
uses Grim to capture the displayed mission browser. It compares all 307,200
pixels with the application’s source image after closing the window. It does
not read back OpenGL pixels during presentation, which could hide this failure.
The pre-fix binary failed on all pixels; the corrected binary matched exactly on
NVIDIA (550.163.01) and Mesa software rendering. Flat and smooth flight windows
were also captured and visually checked on the NVIDIA path.

With `sway` and `grim` installed, run:

```sh
python3 scripts/check_wayland_display.py build/flanker
python3 scripts/check_wayland_display.py build/flanker --software
```

This check uses temporary display sockets and preferences; it does not connect
to the running desktop. It supplements the CTest checks and runs separately
because a hardware-driver regression needs a machine with the affected driver.

## Software model renderer

All 364 SCE models were rendered at one fixed orientation and animated state,
with and without projected shadows. All 728 indexed 640×480 frames matched the
independent reference, covering 57,585 drawing commands. Twelve frames also
matched retained captures from the original x86 software renderer. This includes
model hierarchy, clipping, materials, authored ordering, stipple and light sprites.

An isolated X11 session exercised window creation, display presentation, rotation,
shadow toggling, model switching and clean exit. In flat mode, the window presents the completed CPU-rendered image through
OpenGL. The optional smooth
backend and its comparison boundaries are described at the end of this document.

Additional viewing angles, LOD states and world scenes are separate checks.

## Terrain and outdoor scenes

The C++ decoder reads 1,354 map members across MAP.LBB and MAP0.LBB, including
38,484 geometry nodes, 166,341 placements and 1,763 mesh records. These totals
match the independent decoder; shared content across the two libraries is
counted in each occurrence. The renderer uses MAP.LBB.

Twenty-seven complete 640×480 indexed frames match original x86 captures exactly:
six terrain/scenery views, the same six with sky bands, three with ground
speckles, six with time-of-day lighting and clouds, and six adding aircraft,
smoke ribbons and the sun. These exercise recursive terrain coverage, mesh detail selection,
scenery projection, painter ordering, shadows, runway marks and sky bands.

The current C++ scene inspector uses the original base palette. Time-of-day
updates remain in the flight preview. Mission actor simulation, target-camera focus traversal and the original
render-arena capacity policy remain integration work. Its movement keys move the
camera; they are not a substitute flight model.

## Flight routines

The C++ input, atmosphere, coefficient interpolation, engine response and aircraft
movement routines, flight preparation, startup, actuator timing, control mixing
and all seven force regimes pass 48,642
comparisons. Of these, 1,787 compare complete before/after states captured from
the original during neutral and controlled flight, runway startup and a takeoff.
The remaining cases use independent Python ports already checked against the
original x86 code. These include 2,400 complete player-state
comparisons each for body conversion, 128 Hz movement and legacy 16 Hz movement.
The fixtures combine recorded flight states with boundary and constructed cases.
AddressSanitizer and UndefinedBehaviorSanitizer also pass the complete suite.
These comparisons do not yet validate a complete interactive flight session.

`flanker_flight_check ASSETS FIXTURES` reads a local FFC1 conformance file.
Each record contains a 32-bit operation, input length, output length, input bytes
and expected output bytes, all little endian. Test material is generated in the
analysis workspace and is not shipped. It retains no executable code and never
runs the original executable. The internal compatibility record in
`flight/detail` exists for whole-state comparisons; presentation code will use
semantic player accessors.

## Connected player and geography

The mission-based player combines input accumulation, automatic/manual control
mixing, actuator drag/lift changes, atmospheric preparation, forces and eight
movement steps per main tick. A local comparison runs these same connected stages
in the original x86 engine: 388 neutral airborne ticks, 275 sustained-turn ticks
and 1,600 takeoff/climb ticks match complete player records and the tracked flight
globals. The last sequence includes gear retraction. Each starts from the C++
initial state; startup is checked separately with 1,000 original-code cases.

Terrain and airport comparisons cover 2,334 segment traces, 10,008 height/bound
queries and 6,000 airport lookups. The port preserves edge acceptance, signed
interpolation, first-airfield-within-range selection and the 1.5 km landing area.
All 18,342 match the independently x86-verified reference. The full flight and
geography fixture suites, a 100-second takeoff sequence and repository checks
also pass AddressSanitizer and UndefinedBehaviorSanitizer.

`flanker_simulate ASSETS MISSION TICKS [neutral|takeoff|turn] [STATE_FILE]`
runs these flight stages without a window and prints CSV telemetry. Its optional
FPT1 trace records the player state, mapped globals and events once per main tick.
`flanker_geography_check ASSETS` accepts line-based height, segment and
airport queries for the local comparison harness.

This runner is a flight integration tool. Formation startup, runway reservations,
predictive actor/scenery collision scheduling, sensors, combat,
mission completion and full cockpit integration are still separate work. Terrain
segment testing is available but not yet connected to the complete actor collision
scheduler. The current player uses the original periodic terrain-height query
and landing-state checks. No claim of complete game parity follows from these
flight-only sequences.


## Cockpit instruments and flight window

The six-mode HUD composer matches 3,600 original-code cases and 85,113 ordered
drawing commands. Another 11,520 cases and 113,559 commands cover all scalar
needle widgets, compass/ILS, attitude, warning lamps and turn/slip instruments.
Filter state is compared as well as geometry. These cases run the original
x86 routines and the independent Python composer before testing C++.

The head-down display matches another 3,600 original-code cases and 77,379
commands across navigation, radar and TV modes. These compare the contact cache,
camera/frustum state, target coordinates and zoom selection as well as drawing
commands.

A separate 325-frame comparison checks all indexed pixels against the previously
native-verified rasterisers. It covers HUD font changes, nested clips, partial
offscreen widgets, bitmap and polygon drawing, all five panoramic cockpit
panels at night, twilight and daylight brightness, the attitude strip and head-down route/airport/contact displays. The component suites and pixel comparisons pass
AddressSanitizer and UndefinedBehaviorSanitizer. The normal resource checks and
a connected airborne cockpit render also pass those sanitizers.

The original attitude indicator reads an unwritten stack word before selecting
its slip filter. We use the smoothing branch explicitly; the comparator checks
both original outcomes. This is a defined reconstruction choice, not a claim
that the original always smooths it.

`--flight` connects keyboard input, 16 Hz main updates, 128 Hz movement, the world
renderer and live cockpit instruments. An isolated software-OpenGL X11 test
checks opening the flight window, controls, pause, keypad look, capture and exit.
`flanker_render_flight ASSETS MISSION TICKS OUTPUT.ppm [X_STEPS Y_STEPS]`
provides a deterministic local capture path. `flanker_hud_check`,
`flanker_instrument_check`, `flanker_hdd_check` and `flanker_instrument_pixels`
read local HDC1, GDC1, HDD1 and IPX2 fixture files respectively; none of those fixtures are distributed.

The flight window connects route guidance, airport symbols, steering cues and
ILS needles to the live flight and selected navigation mode. Radar contacts,
weapon selection, mirrors and head tracking still need mission integration. TV camera commands are checked, but complete TV images,
including target-focus traversal and moving actors, have not been validated.


## Navigation and automatic flight

Approach construction, initialisation, mode changes, altitude/heading control,
localiser control, waypoint geometry and full guidance updates match 5,500
original-code cases. Comparisons include the complete navigation record and all
supplied globals, covering 19 combinations of initial and final mode/phase.
AddressSanitizer and UndefinedBehaviorSanitizer pass these cases and a connected
2,000-tick automatic flight.

Continuous original-code comparisons add 2,000 route-guidance ticks, 2,000 return
ticks and 601 ticks cycling navigation modes through to impact. Together with the
manual and takeoff profiles, 6,864 ticks match complete aircraft, guidance,
automatic-controller and tracked global records. An isolated X11 test also
exercises the navigation keys, waypoint selection, pause and cockpit look-down.
These checks still stop short of actor collision, combat and mission completion.

The comparison caught a write-width mistake in our earlier Python reference:
the original resets the landing phase with a byte write. A wider write also
cleared the neighbouring HUD steering cue when the navigation controller used
its normal global location. Both ports are corrected, and the independent cases
now seed those neighbouring bytes as well as checking continuous flights.

The original waypoint-skip loop can run forever if a route contains only takeoff
and landing points. This reconstruction reports that invalid route instead.
`flanker_navigation_check ASSETS FIXTURES` reads the local NAV1 fixtures.
The simulation tool also accepts `route`, `return` and `modes` profiles;
`flanker_render_flight` accepts a final navigation mode after its two look offsets.


## Time of day and palette effects

Lighting interpolation, cockpit brightness, palette tinting and per-frame G/glare
composition match 12,000 original-code cases. These compare all supplied globals,
colour records, callback decisions and uploaded palette bytes, including boundary
times around midnight, dawn and dusk. Both the complete fixture suite and the
325 cockpit pixel frames pass AddressSanitizer and UndefinedBehaviorSanitizer.
`flanker_lighting_check ASSETS FIXTURES` reads the local LIT1 fixtures.

The flight preview now uses the mission clock for sky and terrain colours,
sun direction, building lights and cockpit brightness. Positive and negative G
apply the original filtered palette effects. The sun image and cloud visibility gate are also connected to the scene.
The original lighting refresh countdown is preserved, including a helper that
overwrites its intended four-update delay.


## Clouds, sun and actor visibility

Another 13,346 cases compare actor projection and distant substitutes (6,000),
sun visibility and glare (4,000), cloud creation (1,846) and cloud repetition
(1,500). The latter checks all 94,500 poses handed to actor rendering, plus the
retained final poses. This suite, all 21 scene frames and the 325 cockpit frames
also pass AddressSanitizer and UndefinedBehaviorSanitizer. These cases use native-verified fixtures; the C++ comparison
covers the rendering fields rather than the original allocator's bookkeeping.
`flanker_environment_check ASSETS FIXTURES` reads the local ENV1 file.

The flight renderer reads cloud type, altitude and random seed from the mission.
As in the original, only light-cloud weather creates this seven-model layer;
its base is clamped to 2–4 km and the same models repeat around the camera.
The seed is mission-header offset 6, passed to the original cloud constructor at
`0x427b0a` and `0x42b5f2`. Below the layer, clouds suppress the sun image and glare.
The combined actor-frame comparisons below exercise parameter callbacks and
smoke ribbons in the complete scene queue.


## Aircraft animation and smoke ribbons

Common aircraft parameters, AI appearance and player appearance each match 2,000
native cases, including actuator updates, store models, side colours, control
surfaces, exhaust and the player pose cache. Another 2,500 cases check effect age
and scaling, and 4,000 check surface-mount slew and muzzle-flash consumption. The
comparison retains every supplied record byte, including fields left untouched.
Aircraft turret aiming and complete surface weapon-mount integration are separate.
`flanker_animation_check ASSETS FIXTURES` reads the local APM1 fixtures.

The smoke renderer matches 4,000 native cases and 7,928 queued polygons: strip
vertices, clipping, material colours, depth, fade patterns and draw-time shortening
of the 40-point history. `flanker_trail_check` reads the local TRL1 fixtures.

Six additional whole-scene captures combine five aircraft, animated surfaces,
two smoke trails, mission lighting, clouds and the sun. All pixels match the
original, bringing the outdoor comparison to 27 frames. These frames and both
new fixture suites also pass AddressSanitizer and UndefinedBehaviorSanitizer.
The actors are deterministic comparison subjects; mission AI, weapon firing and
persistent effect creation still need to drive these rendering interfaces.


## External cameras and live player appearance

The C++ outside, chase and tower controllers match 16,000 captured original
state transitions. This compares all supplied actor, controller and global
record bytes, world-draw calls and launch-clock digit positions. It includes
subject filtering, reference ownership, weapon handoff, destroyed-subject delays,
orbit and zoom limits, chase damping, tower search and fallback flyby placement.
The original x86 entry points are `0x426f60`, `0x427010`, `0x40b840`, `0x40b4d0`,
`0x42d690`, `0x42d150`, `0x42ce90`, `0x42cd00` and `0x4459b3`.
`flanker_camera_check ASSETS FIXTURES` reads the local CAM1 fixture.

The interactive flight preview now connects F1/F2/F3/F6 and the external-view
keypad controls. Player geometry uses the verified appearance writer with live
actuators, control outputs, engine values, side colours and installed stores.
The simulation's 128 Hz movement clock feeds chase damping. A virtual-display
check exercises view changes, orbit, zoom, gear and paused viewing. Camera
component comparisons also pass address and undefined-behaviour sanitizers.

The preview still has only the player actor. Tower searches therefore use the
original fallback placement until mission actors are connected. Destroyed-subject
handoffs are tested at the controller boundary; the preview currently freezes
flight at impact, retaining the aircraft for inspection. Its ejection flag stays
clear until player-system integration. Full countdown-screen presentation,
tactical-map interaction and mission camera restrictions remain open.

The shared bounded state reader was also checked against all 18,720 HUD/gauge/HDD
cases and 325 cockpit pixel fixtures after extraction from the instrument code.


## Payloads and actor lifecycle

All 5,424 original payload cases match C++: 1,524 loads, 1,800 class selections
and 2,100 definition selections. They cover all 68 weapon definitions, empty
launchers, signed quantities, selection priority and the different failure rules
of the two selectors. Aircraft rendering now respects the pylon layout's slot
count. Numbered Su-27 liveries use the base Su-27 definition and their own models.
`flanker_payload_check ASSETS FIXTURES` reads PYL1 fixtures.

The actor registry and offline main-tick coordinator match 12,144 native-backed
cases. These include 64 registration/removal sequences with every intermediate
lookup and enumeration, 4,000 target-ownership checks and 2,000 main ticks.
All supplied actor, global, task and list-node bytes are compared, together with
allocation counts, returned actor IDs and ordered callbacks. Spawn during a tick,
retirement, mission-status changes, broadcast and recursively queued events are
covered. Both suites also pass address and undefined-behaviour sanitizers.
`flanker_world_state_check ASSETS FIXTURES` reads WST1 fixtures.

Actor-specific tick, movement, placement, logging and event handlers are supplied
at the test boundary. The coordinator is ready for those implementations; this
check does not yet establish a complete mission or network simulation. Cyclic
lists and unbounded recursive event delivery produce an error instead of hanging.


## Shared aircraft startup and movement

The common aircraft initialiser matches 2,500 original-code cases across all
14 base definitions. Every supplied actor, leader and mutable table byte is
checked, including ground/airborne setup, route indices, reference ownership,
gear state, payload slots and initial ECM selection. The input records contain
nonzero data so that untouched fields are tested too.

AI movement matches another 4,800 original cases: 1,600 each for legacy Q14
movement, fine Q17 movement and display interpolation. These retain the original
angular damping, integer wrapping and basis correction. Both fixture suites pass
address and undefined-behaviour sanitizers. `flanker_aircraft_check ASSETS
FIXTURES` reads the local ASU1 and AIM1 files. All 16,000 camera cases also pass
after extending the shared state reader to support Q17 bases.

A startup sweep reaches the first player tick in all 46 installed missions that
contain a player slot. The remaining six missions have no player slot. This
checks loading and player setup, rather than mission completion. Mission population still needs to connect the shared routines.


## AI construction and route steering

Complete base-actor, moving-actor and aircraft constructors match 500 native
cases each. The full AI constructor and standalone waypoint entry each match
1,200 more cases, for 3,900 comparisons of every supplied record byte. These
include dirty storage, the original reference-count sentinel, all aircraft
families, linked leaders, payload choices, ground starts and route commands.
The original constructor chain and waypoint functions execute without hooks.
`flanker_aircraft_check` also accepts the local ACC1 fixtures.

AI bank control, levelling, altitude changes, turns, waypoint passage and route
following match 9,600 original cases. The comparisons cover complete actor
records, including both precision levels of the orientation basis, phase changes,
steering requests and return values. `flanker_ai_navigation_check ASSETS
FIXTURES` reads AIN1 fixtures. Both suites pass address and undefined-behaviour
sanitizers. Mission placement still needs integration; these results cover the named routines.


## AI preparation, terrain avoidance and airport procedures

The AI speed, endurance, skill and atmosphere preparation matches 5,000
constructed original-code cases and all 1,296 preparation snapshots captured
from AIR6 and GENERAL3 in the running original game. Complete actor/global bytes
and endurance/waypoint callback events are compared. Terrain maximum traversal
and climb lookahead match another 8,000 cases across both MAP and MAP0.
`flanker_ai_update_check ASSETS FIXTURES` reads AIP1 and ATT1 fixtures.

Runway reservation, approach alignment, takeoff and landing match 7,800 native
cases, covering 77 combinations of phases and transitions. These include runway
occupancy, go-arounds and brake-parachute requests. Terrain and reservation
queries execute their real implementations; group events, waypoint re-entry and
effect spawning are compared at their interfaces. `flanker_ai_airport_check`
reads AIA1 fixtures. Player and AI share the approach-geometry routine; all 5,500
player navigation comparisons still pass after extracting it.

Formation roots, tails, followers, depth, leaving and splitting match 6,000
original-backed cases. Another 6,000 cover linked takeoff handovers, release
orders, the special manoeuvre and sending an order to an eligible wingman.
Actor records, reference counts, ordered events and return values are compared.
The original tests supply actor ID lookup; C++ seeds its tested registry for
that boundary. `flanker_formation_check` reads FCH1 fixtures. Close formation
steering and combat have their own comparisons below.

These preparation, terrain, airport and formation suites also pass address and
undefined-behaviour sanitizers. They establish the component behaviour; complete
mission population remains separate from the continuous flight checks below.

## Pursuit and formation flight

Pursuit steering, terrain-recovery decisions, pull-up phases, tactic execution
and tactic selection match 2,200 original-code cases each (11,000 total). All
supplied actor and target bytes, mutable tables and return values are checked.
Terrain queries run their actual implementations; line-of-sight results are
controlled inputs. `flanker_ai_pursuit_check` reads the local AIPU fixtures.

Relative geometry, target geometry and steady formation each match 2,000 native
cases. Another 6,000 cover the complete formation routine: rendezvous, recovery,
gear-dependent spacing, task hand-off and reference changes. Player leaders use
their flight-path orientation while AI leaders use their body orientation, as in
the original. Both Q14 and Q17 bases are compared. `flanker_ai_formation_check`
reads AIF1 fixtures. Waypoint entry and parachute creation are recorded at the
interface; the full formation cases execute the real chain manipulation.

Both suites pass address and undefined-behaviour sanitizers. Complete AI ticks
and combat are checked separately below; mission population remains integration work.

## AI air combat decisions

Payload-class selection, target acquisition, missile firing decisions and the
five air-combat phases each match 4,000 original-code cases (16,000 total).
Checks cover all supplied actors and tables, reference ownership, weapon slots,
lock timers and ordered events. Target searches execute real list traversal and
formation exclusions. Controlled visibility/random inputs and recorded gun,
missile and projectile-creation interfaces isolate decision behaviour from the
remaining weapons integration. `flanker_ai_combat_check ASSETS FIXTURES`
reads AIC1 fixtures. This suite also passes address and undefined-behaviour
sanitizers.

## Ground attack and ballistic estimates

The sea-level bomb-impact predictor and cannon/rocket target-lead calculation
each match 5,000 original-code cases. These retain the original drag variants,
cluster-store second impact, gravity compensation and turning-target allowance.
`flanker_ballistics_check FIXTURES` reads BAL1 fixtures without game data.

Weapon aiming and cannon firing each match 2,000 cases; ground-missile and rocket
release each match 3,000; direct ground attack matches 4,000 and the nine bombing
phases match 6,000 (20,000 total). Full actor records and ordered world requests
are compared, including muzzle position, release orientation, paired-store choice,
target reservations and timeout wrapping. Terrain, prediction, steering and
payload selection execute their implementations. Spatial search results,
visibility and random draws are controlled; creation, store removal and claim
scheduling are recorded at interfaces. `flanker_ai_ground_attack_check` reads
AIG1 fixtures. Both suites pass address and undefined-behaviour sanitizers.

Formation-order comparisons still pass after adding the optional event-delivery
interface used by combat. These checks establish decisions and ballistic estimates;
projectile actors and the complete mission remain separate integration work.

## Threat response and AWACS

Shared-contact updates match 3,000 original cases, AWACS scans 2,500, incoming
threat decisions 4,000, evasive flight 6,000 and post-manoeuvre defensive work
4,000 (19,500 total). These compare every supplied actor/table byte and ordered
events, including coordinated breaks, formation relinking, deferred threats,
countermeasure timing and defensive-gun requests. Original list traversal,
radar-range calculation and steering run within the comparison. Visibility,
randomness and spatial target results are controlled; waypoint entry and effect
creation are recorded. Contact recording/network output is disabled in these
offline checks. `flanker_ai_defence_check` reads AID1 fixtures. The suite also
passes address and undefined-behaviour sanitizers.


## Continuous AI flights and native-game capture

The complete outer AI tick now joins preparation, behaviour dispatch, waypoint
advancement, defensive work and collision scheduling. Six solo flights match
33,252 original ticks and every intervening movement call: 16,625 legacy steps
and 133,000 fine steps. Takeoff, route loops and landing run for up to 6,400 ticks
per flight. State is seeded once at each flight's beginning; C++ then advances
its own state continuously. Full actor/global bytes, return values and ordered
side effects are compared. These fixtures execute the original waypoint,
airport, terrain and movement routines without replacing them.

The same C++ implementation also matches all 256 complete AI ticks from the
native AIR6 capture and 255 between-tick movement intervals. Tick comparisons
check all captured actor bytes; movement comparisons cover simulation pose and
angular rates, excluding display/animation writes performed elsewhere in the
original frame. `flanker_ai_sequence_check` reads both local AIS1 datasets.
Both continuous and native-capture checks pass address and undefined-behaviour
sanitizers.

These are solo flight scenarios. The collision branch handles terrain; scenery
and other-aircraft queries are deliberately not due, and are rejected if they
reach this isolated scheduler. Threat search has no targets; group/audio/effect
requests are recorded. Full mission population, object collision and projectile integration still need their own checks. Actor
event routing has the separate comparisons below.


## Aircraft orders and event routing

Ground-target assignment matches 3,000 native cases, direct threat handling 4,000,
wingman reassignment 4,000 and the complete event handler 22,000, including all
22 event codes. These compare every supplied actor and table byte and ordered
messages, claims, waypoint changes, ejection requests and forwarded events.
AI-to-AI forwarding executes recursively; player forwarding and effect creation
are recorded interfaces. Spatial search and random draws are controlled.
`flanker_ai_event_check` reads local AIE1 fixtures; all 33,000 cases also pass
address and undefined-behaviour sanitizers.

The port preserves two unusual original behaviours: ordered ground attacks can
claim a target with the target itself as reservation owner, and an unsuccessful
wingman reassignment can restore the wingman's previous weapon on the aircraft
handling the order. Neither rule has been silently corrected. Complete mission
combat still needs integration beyond these component comparisons.


## Mission flight creation and timed tasks

The mission loader's flight preparation matches 6,000 original calls, including
random starts, skill restrictions, player selection and generated interception
routes. Another 6,000 cases compare timed spawning with real AI constructors,
actor registration, formation links, model substitutions and contact searches.
Player construction, camera/sensor startup, country registration and logging
are recorded interfaces. Network transport is not exercised. Runway selection,
reservation, occupancy and starting positions execute separately in 4,000 native
comparisons. All 16,000 cases pass sanitizers. `flanker_mission_spawn_check` reads
MSP1 fixtures. Invalid routes and oversized flight groups are rejected safely.

`flanker_task_check` matches 40,000 insertions and 22,500 dispatch operations from
2,500 original queue sequences. It checks every supplied task byte, next deadline
and ordered callbacks, including equal deadlines, rescheduling and unsigned tick
wrap. Callback delays are supplied inputs; storage is retained after release for
comparison. All 62,500 operations pass sanitizers. TSK1 and MSP1 fixtures remain
local; these checks do not yet establish a complete populated combat mission.

## Shared player state and systems

The local player now uses the mission address space for flight, navigation,
damage, warnings and instrument data. Full startup at `0x420c80` matches **3,000**
original calls, including ground/airborne starts, payloads, weather, route choice
and formation leaders. Only device and sensor reset callbacks are supplied.

The player coordinator, damage handler and system keys match another **17,000**
original calls: 4,000 system ticks, 6,000 events, 1,000 failure-mask updates and
6,000 key actions. Comparisons include complete mapped state, reference counts,
ordered interface calls and random requests. This covers warning/radio expiry,
RWR sectors, subsystem damage, gear/flaps/brakes, countermeasures, ejection
requests, sensor switches and manual wingman target selection. Navigation,
sensors, autopilot, collision and effect callbacks are observed at their
interfaces in this suite; it does not establish a complete combat mission.

Both suites pass address/undefined-behaviour sanitizers. The shared flight-state
change also passes the existing 48,642 flight fixtures in ordinary and sanitizer
builds, and the core/resource tests. The interactive application remains the
single-player flight preview while mission integration continues.

Local fixture checksums:

- `player-start.pst` (`PST1`): `b193d55656309932a140b7fc56c69f9651e11423ffce96aee5e665f8e5cdff34`.
- `player-systems.psy` (`PSY1`): `a1f37232373421b7e6096d225f1f4227e9c440bdf3845bf5b6c11a4bfcb324f8`.

The checkers are `flanker_player_start_check` and `flanker_player_systems_check`;
both accept the bundled asset directory and a local fixture path.
Original captures remain in the separate analysis project; the required game resources are now bundled.


## Complete player updates and object contact

Nine continuous player sequences match **6,551 main ticks and 48,482 movement
steps**, comparing the complete shared state and ordered external requests after
each update. The original executes the full player coordinator, flight forces,
actuators, automatic control, navigation and terrain queries. Sequences cover
manual turns, automatic flight, system keys, ground starts and crash exits.
Sensors, scenery contact, runway eligibility and sound/effect delivery remain
supplied interfaces in this suite. The routine at `0x404e30` predicts terrain
clearance during recovery from a descent; it is a ground warning, not a stall
warning.

Another **11,000** native cases cover swept bounding boxes and oriented object
contact, including the player's five contact points, movement to the impact
fraction and delayed rechecks. The complete collision scheduler matches **6,000**
cases with real terrain tests, actor enumeration and object contact. The spatial
scenery iterator supplies candidate objects at its interface. These cases include
534 terrain hits, 609 scenery hits and 500 aircraft hits. The closing-speed
estimate uses the original approximate distance calculation.

All three suites pass address and undefined-behaviour sanitizers. These are
component and continuous-state comparisons; the interactive application still
uses the earlier single-player flight preview.

Local checkers and fixtures:

- `flanker_player_tick_check`: PTC1, SHA256 `2782fbf6b00a869698939a05e60b29c0ada8987a3c54f375e0eb02fa676f4256`.
- `flanker_object_contact_check`: OBC1, SHA256 `f3f4fc54cc2204498724b675ada5e07b0b28e6bc9d40cfde61ced5d924a1329f`.
- `flanker_collision_schedule_check`: CQS1, SHA256 `bf1db8ab72183b11162ea596307f6b38dea10c5c74d59e9aa944a8f35a6d8b08`.

Each takes the bundled asset directory and a fixture path. Fixtures remain in the
local analysis workspace.


## Mutable scenery and complete scenery collision

The C++ placement store, static-object constructor and spatial iterator match
**19,500** native cases. Coverage includes adding/reusing/growing slots, moving
objects between cells, removing/detaching actors, crater insertion, lazy creation
of actors, model filters and collision candidate rejection. Of these, 1,500 run
the complete original search and contact scheduler together; only the map-cache
lookup and allocation interfaces are supplied.

Another **2,048** comparisons load placements from 512 real map cells at all four
scenery-detail settings. They compare the filtered slot bytes, initial health,
headings and counts against the original loader. Both suites pass address and
undefined-behaviour sanitizers.

The reconstruction preserves the search's sea-level altitude component and its
strict range boundary. It also retains the different legacy/SCE rotations when
creating an object's collision basis. Rendering and collision poses are distinct
in that path. The in-memory cache keeps changed cells for the mission; original
disk-cache eviction and save-file integration are separate work.

`flanker_scenery_check ASSETS FIXTURES` reads local SCY1 captures:

- `scenery.scy`: `3c279d243808c4794ea38694a7e7a4b566a15bc5160e0838f0ca2a0fc9e6eecb`.
- `scenery-resources.scy`: `c6571d160c92899deb53c9bea988c7bac9ea76fcc93a13d18ac26f043da21e01`.


## Bombs, cannon rounds and unguided rockets

Bomb release and update match **11,000** native operations across all twelve
bomb definitions, including targeted release, retarded descent and the special
code `0x224` downward steering phase. Full state and ordered collision/explosion
requests are compared. Another **144 continuous flights** match 123,384 updates
and 554,580 movement steps, through terrain or sea-level impact. Each flight
moves for at least sixteen ticks and finishes with an explosion request. These
trajectories exclude scenery/aircraft contact; damage delivery is a separate
interface, not inferred from a matching explosion request.

Cannon and unguided-rocket actors match **8,000** native operations: 2,000 aircraft
launches, 2,000 surface launches and 4,000 updates. The checks cover launch velocity,
gravity accumulators, collision countdowns, impact victims and expiry. Initial
speed uses integer square root; subsequent updates use the original approximate
distance. Collision outcomes are supplied and explosion requests recorded.

All these comparisons pass address and undefined-behaviour sanitizers. Local
checkers take the bundled asset directory and fixture path:

- `flanker_bomb_check`: BMB1, SHA256 `a0c5753d0d625f0ae2455efd5f03c6aed48d9faba98820cfb673e2269a3b1590`.
- `flanker_bomb_sequence_check`: BMS1, SHA256 `065c3833de203b72449374a59d486f846a8a98a3f4762d8479a7f133806adcc6`.
- `flanker_ballistic_actor_check`: BLC1, SHA256 `5049b93c96bbd6910e992f19dc22126eeec2e7701536275ed2f4ea90ae473c7d`.

The interactive application still uses the single-player flight preview. The
new projectile actors are ready for the shared mission runtime; their component
checks do not yet establish interactive combat.


## Guided missiles and seekers

The complete missile constructor, tick and lock-loss handler match **19,000**
original operations: 4,000 launches, 12,000 updates and 3,000 events. The seeker
runs against an actual linked actor list, including countermeasure candidates.
Comparisons include all supplied actor/table bytes, references, target warnings,
launcher-illumination calls, explosion requests and motor pointers. Collision
outcomes, terrain-ahead results and launcher illumination are supplied inputs;
secondary effects are recorded at their creation boundary.

Another **132 continuous flights** match **19,320 ticks and 172,692 movement
calls**, covering all 33 missile definitions, both movement schemes, and retained
or lost launcher illumination. The original terrain collision and terrain-ahead
queries execute. Targets move at constant velocity; scenery/aircraft collision
is excluded. Every captured run ends with an explosion request and actor removal.
These are controlled encounters, not a complete mission-combat validation.

Both suites pass address and undefined-behaviour sanitizers. The port retains
sun distraction for infrared missiles and the original distinction between
semi-active and active radar guidance. It also preserves the observed motor
record overrun through bounded reads of the selected executable's data, rather
than reading beyond a host array. Corrupt or unbounded record walks are rejected.

- `flanker_missile_check`: MSL1, SHA256 `0f0efaae890b7a748baebbc73a23c167bec2fa8250828ca94f85f26017885c89`.
- `flanker_missile_sequence_check`: MSS1, SHA256 `aade5c1cd415af228a909a58c9b9e8b81f0bf4d70c0e0c0f08e5a8e645b63766`.

Each checker takes an installation directory and a local fixture path. Captures
remain in the analysis workspace.


## Blast damage and explosion dispatch

Direct damage matches **4,000** native cases and scenery blast damage another
**2,500**, including the real spatial iterator, health changes, aircraft breakup
requests, runway closure timers and destruction phases. Logs, actor events and
destruction scheduling are recorded interfaces. Network delivery is disabled.

The explosion dispatcher matches **6,000** native cases covering all ten effect
kinds, sound attenuation, crater selection, direct versus area damage and nearby
aircraft recipients. Comparisons include ordered random draws and effect
requests, the player self-blast special case and mutation of the impact position.
Effect construction, sound playback, persistence and damage delivery are recorded
at their interfaces; these tests do not substitute for the later coupled runtime.

Both suites pass address and undefined-behaviour sanitizers. Local fixtures:

- `flanker_damage_check`: DMG1, SHA256 `da771066b37bc4d5fcc138cdb2ae2ab33f736d9eab7965399f629cc10a8910d6`.
- `flanker_explosion_check`: EXP1, SHA256 `46e935d9c0443aecbd5480c6e0385200a70d4d09261410db36edb92c3e9b54bf`.


## Effect actors, smoke trails and timed destruction

Shape-effect construction, updates and model parameters match **12,500** original
operations. Coverage includes directed, moving and stationary effects, gravity
and drag accumulators, ground contact, ageing and the signature changes at
ages 80 and 96. Random draws are supplied and their order compared.

Smoke-trail actors match **124,954** transitions, including 240 continuous
sequences with 114,954 updates. The C++ actor retains its state between sequence
ticks. These comparisons cover the circular history buffer, rebasing, offset
attachment, missile motor transitions, speed-dependent detachment and the
240-tick lifetime after detachment. Trail drawing has its own earlier frame
comparisons; these checks exercise the actors that produce those histories.

Aircraft and scenery destruction match another **6,000** phases, including
registry removal, delayed fire and smoke, debris velocities and persistent
destroyed-placement records. Effect creation and placement changes are recorded
interfaces in this suite. The interactive mission runtime remains separate work.

All three suites pass address and undefined-behaviour sanitizers. Local checkers
take an installation directory and fixture path:

- `flanker_effect_check`: EFX1, SHA256 `c900a2ffdea6bf7723ab66433c5069fec41573fedc1ddbeffdb8c2da9736f103`.
- `flanker_trail_actor_check`: TRA1, SHA256 `c6be686e9ca4e8c9604c1edb961bbe2e48ebcd6e281cadc6330c5b6edf6e09a2`.
- `flanker_destruction_check`: DST1, SHA256 `5671e4c0ce24fb45e56612241c573362e5e712d1e6c3fbcada495e86b24974e6`.


## Procedural fire and smoke plumes

Blast-actor constructors and lifetime handling, plume projection and octagonal
outline construction match **11,000** native calls. The projection cases produce
7,077 queued discs, with matching positions, radii, depth, colours and stipple
patterns. Coverage includes attached and stationary plumes, delayed starts,
clipping, distance scaling and the stationary actor's 4,800-tick lifetime.
Allocation and final drawing are observed boundaries; this suite checks geometry
and queue records rather than final pixels. Both normal and sanitizer builds pass.

`flanker_plume_check ASSETS FIXTURES` reads local PLM1 captures, SHA256
`a160455c946b60577a11fce65300b3aa9954392730fde9d76eea84e25d47541d`.

## Player sensors and weapon deployment

Player radar and infrared search, close-combat acquisition, tracking, launch
cues and weapon selection match **38,300** original operations. Comparisons
include all supplied state bytes, reference counts, random state, ordered
visibility requests and target warnings. Terrain visibility is a supplied input
in this suite. Manual acquisition and every navigation mode are covered;
complete mission sensor and firing updates remain integration work.

Weapon deployment matches another **8,000** original operations: missile launch,
bomb and gun/rocket release, and chaff/flare deployment. Cases use the original
weapon definitions, both player and AI aircraft, rotated launchers, empty stores
and the final round on a pylon. Aircraft weight, drag, payload flags, positions,
velocities and ordered construction/registration requests are compared.
Allocation and projectile/effect construction are recorded interfaces here;
the constructed actors have separate continuous-flight comparisons.

Both suites pass address and undefined-behaviour sanitizers. Local captures:

- `flanker_player_sensor_check`: PSC1, SHA256 `495ce41938deaff98447809d70055c0201455e59ef0314a498c19f818f6901bd`.
- `flanker_weapon_deployment_check`: WDP1, SHA256 `c29a312fedd532756553664b8f5651bad0f88e9ffdc551ab1a7e9d4f353ed31c`.

## Ground sights and the complete player sensor update

Ground-sight initialisation, slew, point tracking and object acquisition match
**12,000** native calls. The original sight projects onto the horizontal ground
plane; terrain visibility is checked separately. The comparison retains that
behaviour, including the boundary angles and held-point transitions.

Weapon-specific aiming matches **39,000** calls across thirteen routines:
boresight acquisition, object launch cues, ground missile and emitter targeting,
gun lead, impact-point bombing, release-point guidance and cluster-weapon
footprints. The actual bomb prediction and gun-lead calculations execute in
these captures. Terrain visibility and ground-object selection are supplied
interfaces, with their arguments and call order compared.

A further **8,000** cases exercise initialisation, cue clearing and the complete
sensor/firing coordinator. Its scanner and weapon routines execute together,
as do payload removal and aircraft mass/drag changes. The cases request 465
ballistic projectiles, 19 bombs and 10 missiles. Projectile constructors, final
registration, sound and camera commands are observed interfaces. This covers
firing cadence, paired releases, the salvo switch and reselection after stores
are exhausted; moving targets and subsequent projectile flight are tested
separately from these update passes.

All three suites pass address and undefined-behaviour sanitizers. Local fixtures:

- `flanker_ground_sensor_check`: GSC1, SHA256 `ce5474d5ade90dc750f303fd2a4bc433c57703c1b45eee9763ea6b4d65a33fcb`.
- `flanker_weapon_aim_check`: WAM1, SHA256 `aa90d170becb42b9b760270726691b832d683452b33a1cb4bac3034923e4601e`.
- `flanker_sensor_tick_check`: STK1, SHA256 `486646f0fe95dbd50946d5964ec6092576ec16aa67efbd86f3dae0df4fa4ad7f`.

## Ground selection and surface defences

The nearest-ground-object selector (`0x403a90`) matches 5,000 cases with live
references, lazily constructed scenery, occupied target reservations, include
and exclude masks, equal-distance candidates and empty searches. The selector
measures from sea level, removes the reservation bit from the scenery mask, and
keeps the first candidate at an equal distance. Temporary and output references
follow the original ownership order.

`flanker_surface_sensor_check` matches 19,500 calls covering all fourteen sensor
definitions: search initialisation, channel resets, tracker construction,
tracking direction, search, periodic illumination and acquisition. Byte records,
reference counts, shared contact reports and ordered warning/visibility calls
are compared. The first-direction weighting in the original tracker is retained.
Shared contacts use the same implementation as airborne early warning; its
existing 19,500 AI-defence comparisons also pass after that extraction.

`flanker_surface_weapon_check` matches 27,500 calls covering all 82 mount layouts
and nineteen mount definitions. This includes gun and missile lead, elevation
and sector limits, firing gates, sixteen-shot bursts, ammunition, visible-store
bits, shared launch cooldown and delayed reload requests. The direct firing
cases produce 768 gun shots and 475 missile launches; the combined mount update
adds 531 shots/launches. Projectile and trail constructors, world registration
and task scheduling are observed interfaces here. Their physics are tested in
the separate projectile checks; these mount fixtures do not integrate a flight.

Fixtures remain local and are not included in this repository:

| Fixture | SHA-256 |
| --- | --- |
| Ground selector (SCY1) | `44dadcd4678541193a69741d7e58a6cc8294fcb7a142306f2e084fda59e94500` |
| Surface sensors (SSF1) | `a7f18823e4349a41e284a10c47895cb847e9e7fd7a9a8a9b9653e15c044f4891` |
| Surface mounts (SWF1) | `85c932e1397a8b864b951c710b4ddd1459c5e2e81580f5168e96e109251f5fbe` |

The self-contained unit wrapper matches a further 8,500 calls: 2,000 constructors,
2,500 scans/assignments and 4,000 complete ticks. These execute the sensor and
mount code together, with real unit definitions and seeded engagement phases.
They cover contention, expiry, failed launches and the original mission-format
and owner-ID branches. The constructor's literal skill-zero argument and the
successively accumulated mount offsets are preserved. Normal and sanitizer
builds match all four new fixture sets.

The SUF1 fixture SHA-256 is
`6da0593cee8475171d4b9a693371853e3015f3e4212934bd7445f36366c076ce`.

## Multi-vehicle SAM batteries

The separate search, tracking and launcher vehicles and their invisible battery
controller match 12,900 original-code cases, producing 28,444 checked operations
when channel iteration is expanded. These include construction, discovery, shared
contacts, acquisition, engagement phases, ownership and the periodic retirement
of destroyed components. The tick cases include 280 launch requests.

Nine Kub, Buk and S-300 engagements add 4,868 matching ticks; 4,859 continue from
the previous C++ result, with moving targets and search-radar or tracker loss.
Projectile construction, registration and reload scheduling are observed
interfaces; these sequences do not yet integrate the projectile flight.

There is one deliberate safety correction. An earlier tracking channel can
remove a destroyed launcher from the shared array while a later channel still
holds its index. The original then dereferences a null pointer. The C++ version
returns the affected channel to launcher selection. Two isolated recovery cases
exercise this fault; undefined original behaviour is not an equivalence target.

Normal and address/undefined-behaviour sanitizer builds pass. Local SBF1 captures:

| Fixture | SHA-256 |
| --- | --- |
| Constructors and individual operations | `d59e0388b142b1173870d7446cc0bb01a4c4d01e152fbe06a09fcb5db637897a` |
| Continuing engagements | `9ffe9afb025052b9b3d6ecd2846c464eca407e3ac2551b940416ba227cffbc71` |
| Missing-launcher recovery | `567741e48911b78e6a314862bbbdff187d93cddfed16a1a18d720c8fe91c629e` |

## Ejection and parachutes

Seat and parachutist construction, phase updates, model parameters, camera
handover and detached brake chutes match **39,624** native operations. The
24 complete descents cover both models, different starting attitudes and
altitudes, and legacy/fine movement. **26,900** operations continue from the
previous C++ state. Allocation, registration and camera reset are observed
interfaces; creating the child parachutist is observed during isolated seat
descent. Full world integration remains a separate validation step.

The ordinary and sanitizer builds pass the same local EJC1 fixture, SHA-256
`aaf584188d8b50755f9fd323aeea3cb1e98577771ede85d58009c92f327afbdd`.

## Joined mission runtime

`flanker_run_mission ASSETS MISSION [TICKS]` runs the complete offline actor
world without a window. Player flight, timed mission launches, AI, surface
batteries, weapon deployment, projectile flight, collision, damage, destruction,
ejection and scenery changes now share one state and one allocation/lifetime
model. Each main tick has eight movement steps, giving 16 Hz and 128 Hz.
Presentation requests are emitted as events. Audio playback, camera changes,
recording and debrief screens are not exercised by this runner.

All 52 supplied SCE missions complete 9,600 ticks (ten simulated minutes), with
no player input. This is a stability check, not proof of successful objectives
or equivalence throughout those ten minutes. Three representative missions also
complete 1,600 ticks under address/undefined-behaviour sanitizers.

Three retained native comparisons start from the C++ mission's initial state:
T_FREEF, NC_A2G1 and S_LEAD_5 each match 160 complete main ticks and 1,280 fine
movement intervals. They compare all live allocation bytes and the selected
shared simulation records after each tick. The original executes actors, task
callbacks, spatial queries, damage and object retirement. Only resource/cache,
allocator and presentation/recording interfaces are supplied. The S_LEAD_5 run
includes the player's crash, explosion and persistent crater. Mission startup
itself is not established by these comparisons; constructor and spawner checks
cover its components separately.

Joining the components exposed eager reads of exhausted AI routes, reads of
non-aircraft angular rates, a short bomb allocation and local scenery references
released too early. These have been corrected to follow the original access and
ownership order. Model collision dimensions use the loader's X/Y/Z table order;
heap actor records receive its allocation sentinel. Temporary native-stack data
uses a separate scratch arena and does not consume persistent actor addresses.
The player, continuous AI, scenery, damage, aiming and surface-weapon/battery
regression suites continue to pass, including sanitizer runs on affected paths.

`flanker_mission_trace` writes local comparison snapshots containing original
data. These are ignored by Git and must not be distributed. The snapshots and
native harness remain in the local investigation workspace.

## Live mission scenes

The scene adapter now reads the running actor lists, render-time poses, smoke
histories and modified terrain cells. Aircraft and surface animation state
matches **7,000** native cases, including every supplied state byte after the
pose writer. This covers player aircraft, turret-capable AI and all 30 surface
definitions; it does not establish whole-frame equivalence.

`flanker_render_mission ASSETS MISSION TICKS OUTPUT.ppm [CAMERA [HUD_MODE]]`
advances and renders the joined simulation without a display. All 52 missions
pass startup captures with four cameras and all six combat/navigation HUD modes
(**468 cases**). Delayed player launches display a waiting clock until their
scheduled spawn. The placeholder waiting-screen labels are not yet a complete
reconstruction of the original UI. A 160-tick S_LEAD_5 capture exercises the
player crash, smoke and changed scenery under address/undefined-behaviour
sanitizers. Captures remain local.

HUD/HDD drawing receives the shared mission state and returns its targeting and
instrument-state changes. Camera controllers currently cover cockpit, outside,
chase and flyby views. Camera-held snapshots and the complete set of original
view controllers still need integration checks.

## Keyboard dispatcher

All 256 translated scan codes are covered across **8,192** native comparisons.
The checks compare supplied state bytes and ordered calls after dispatch and
held-action latching. They include modifier/release handling, sensor controls,
time acceleration, camera routing and rearm/jettison gates. Player-system,
payload, smoke, calibration, sound UI and camera operations are observed at
interfaces in this suite; their implementations have separate checks.

## Interactive mission input and sound

The desktop flight mode now uses the shared mission runtime, with ordered
platform press/release events translated to original scan codes. Mission header
flags set external-view permissions, hard-landing/recovery options and training
classification. Flight, sensor, weapon, trim and time controls reach the same
state used by the headless runner. The original jettison routine adds **6,000**
comparisons, including selected pylons, dropped-store requests, ECM state and
mass/drag changes. A new retained S_LEAD_5 comparison still matches all 160 ticks
and 1,280 movement intervals after this connection.

An isolated X display exercises real window input through combat modes, sensor
and weapon keys, all eight connected views, smoke, pause, jettison and ejection.
The temporary exit controls support resume, restart and quit. These controls are
an interim shell; the original editor remains pending; debrief integration is described below.

The C++ sound mixer matches **150 continuous sequences, 9,600 blocks and 28,761
requests** against the independently native-checked implementation. Comparisons
include each output byte, engine resampling/gain, every voice cursor, warning
priority, deduplication, delays and stop counters. Another **129** native-backed
cases cover normalisation, gain and resampling directly. Input dispatch, jettison,
mixer and sample comparisons pass address/undefined-behaviour sanitizers.

Miniaudio receives the original 4,096-sample blocks at 11,025 Hz, unsigned mono;
it converts this stream for the selected host device. Live simulation events
request samples, and the player state supplies RPM and warning flags. The null
playback backend allows callback integration checks without opening a physical
sound device. Whole-flight audio equivalence, device latency and the complete
editor sound/preferences workflow are not established by the mixer fixtures.

### Cockpit head tracking and overlays

The original keypad selector and automatic head tracker now operate on live
mission state. All 8,000 captured native transitions match, including target
cycling, airport/ground look points, field-of-view limits, legacy timeouts and
reference counts. Another 3,771 cases match 11,340 mini-HUD and helmet-cue drawing
commands. Both suites and a live helmet-sight mission render pass ASan/UBSan.

Keypad 0 temporarily looks down while held and restores the preceding view on
release. Multiply selects an aircraft, landing runway or ground aim point;
divide releases tracking. The held-key shell is integrated with the native
dispatcher; its full window/message loop is not part of the isolated comparison.
Mirror checks and the remaining widget work are described below.

## Tactical map

The F10 controller matches 3,000 original key operations, 6,000 symbol/projection/
picking states and 1,000 complete contact-list traversals. These include player
radar and EO contacts, RWR, shared side contacts, friendly actors and the mission
flag that reveals all objects. The original overlapping-symbol selection order
is retained. `flanker_tactical_map_check ASSETS FIXTURE` reads the local MAP1
fixture (SHA-256 `9c2f3a1c73bc0c23d3159adc455da216b2c7ef0377021b731908d4cc7e60f5c5`).
All 10,000 cases also pass ASan and UBSan.

Map palette initialiser locations were independently checked against all 708
colour bytes produced by the original palette routine. The clock face and digit
sprites are read from the bundled resources, including the Windows palette
offset on the embedded clock bitmap. A live mission map frame passes sanitizers;
full map framebuffer equality, object-label text and the native accelerated map
clock have not yet been compared. Terrain rendering has its own original-code
comparisons.

## Desktop mission selection

The portable browser reads the 52 original missions and 156 bonus missions in the bundle,
including original title, full briefing and header classification. A virtual X11
display check selects a training mission, enters flight, returns to the browser
and exits normally. This replaces the Windows editor's mission-opening step; it
does not yet provide the editor's mission-authoring controls. The same desktop
check also exercises F10, map zoom and mouse selection.

## Rear-view mirrors and remaining cockpit widgets

`flanker_mirror_check ASSETS FIXTURE` matches 1,200 native cases across seven
retained mirror resources. The comparison covers projection, reflected camera
position/basis, inverse transforms, clipped placement and every masked output
pixel. Its MIR1 fixture has SHA-256
`dee06c210f8cc321903b0855be6b29fcad30a969c5bb3bbc616264eaaf038854`.
The source image in these comparisons is deterministic; the world renderer is
checked separately. A live reflected-world cockpit capture also passes ASan/UBSan.
The original airport-specific mirror terrain shortcut is not yet connected.

Another 2,940 original-routine cases match 5,090 drawing commands for the view
heading strip, three compiled numeric formatters and all three indicator bars.
Their fixture has SHA-256
`dcc90170fdbc13eed40a3c4f12b44bca9e15eb550ba7ece99d9efbef0643dbe3`.
Both suites pass Release and ASan/UBSan. Composition follows the two original
widget visibility groups, including hiding the lower panel instruments during
automatic target tracking. Whole-cockpit framebuffer equality and the original
widget cache behaviour are not established by these component comparisons.

## Mission debrief

The C++ event constructor and FM10 codec match 5,000 native actor snapshots and
200 complete files. Another 1,600 native editor sequences match participants,
weapon ownership, damage and expiry rows, player-flight membership, filters and
all eight totals. `flanker_debrief_check ASSETS FIXTURE` uses the local DBF1
fixture (SHA-256 `37e4072bb079033afa0384ed79639467bef8f5d35f760a68bf8f4128711fbbce`).
The full suite and a live S_LEAD_5 flight pass ASan/UBSan. All 52 installed missions
complete ten simulated minutes with live log capture and file round trips.

Events snapshot actors before removal. The portable debrief screen uses original
editor names and classification bytes, reads the captured events, and supports
summary/event views and the original side, initiator and outcome filters. Its
window test enters and leaves the debrief and returns to mission selection.
This checks integration, not pixel equality with the Windows MFC dialog.
The original friendly-fire counting quirk is retained: a friendly initiator can
increase Destroyed even when its victim is friendly. These counters do not alone
establish mission success. `flanker_run_mission` optionally exports a debrief to
an explicitly supplied path; the installation is never used for output.


## Flight recording and continuous native replay

The recording codec matches 28,000 original writer ticks, 50,129 key requests,
42 streams, 43,511 playback ticks and all 256 recorded-camera filter inputs.
`flanker_recording_check FIXTURE` reads the local REC1 fixture, SHA-256
`82c73d7ddd53ef1fe8687158e38e59fc7c3f3a6438a630378e191ce16cb5b431`.
The suite also passes ASan/UBSan. Mission encoding preserves the original header,
briefing, ordered records and recording tail; the retained valid files round-trip.

Two complete supplied flights now match native execution on every simulation
tick: Antiradar/T_S300 (9,833 ticks) and RUNWAY/TIMED1 (5,676 ticks). The comparison
executes the original recording decoder, scheduler, actors, terrain queries,
collision, damage and movement. It checks all retained heap records and selected
simulation globals, including player/AI state and random-generator state. It
starts from C++ initialisation and supplies the original file/cache, allocation
and presentation interfaces. It establishes neither native mission-loader
identity nor framebuffer/audio equality. FM10 playback selects MAP0.LBB and the
original 16 Hz movement path; newer flights use 128 Hz movement.

These longer runs exposed integration mistakes missed by the isolated checks:
terrain visibility used a collision test that also included the sea-level plane;
mode changes used an incomplete sensor reset; navigation bearing/distance clears
used byte writes instead of 16/32-bit writes; destroyed scenery lacked its saved
list nodes; and AI landing selected the nearest airport to the aircraft instead
of its landing waypoint. Those connections are corrected. The player-system
fixture now starts navigation values nonzero and catches the incomplete clears.

The original scheduler frees a completed task without calling its virtual
destructor (`0x4567ed`). Its retained scenery reference therefore remains counted.
The reconstruction preserves that count, with mission-owned storage released at
mission teardown. Releasing it early changed subsequent destruction and actor
lifetimes in the runway recording.

A sweep of the 208 installed mission files completed 201 live-record/replay
comparisons of 1,600 ticks each, plus both complete original recordings. The
scripts exercise flight controls, weapons, smoke, trim, menu resume and focus
loss. Debrief events match as well. Four known newline-damaged bonus files are
rejected by the strict reader, as is the malformed LST_KILL recording tail; the
resource inspector's explicit repair path remains separate. The comparison
excludes one original replay limitation: the trim-neutral lamp. Native playback
bypasses trim accumulation and stores only the resulting axes, so the lamp can
show neutral after a flight was trimmed. No other compared simulation bits are
masked. A trim/focus scenario also passes ASan/UBSan.

A virtual-display test verifies normal-speed startup, saves a flight containing
nonzero ticks, returns to mission selection, watches that fresh recording to
completion and checks that Enter cannot resume it past the end. The timer is
initialised as at `0x416c30`; leaving its compiled zero value had started new
flights paused. Files go only to the user's recordings
directory, with exclusive creation to prevent overwriting an existing file.
The original look-angle change-mask error is preserved by the default writer:
a second-angle-only change is written as bit 6. A corrected codec option exists
for experiments, but reading existing recordings always follows their bytes.
Network packet framing is decoded; playback rejects network recordings until
network simulation is available. A recording is not a suspended world-state save.


## Joystick integration and saved preferences

The input adapter samples an explicitly selected GLFW device, then runs the
original trim, quadratic axis response, piecewise throttle curve and button-mask
merge. `flanker_joystick_check FIXTURE` matches 8,000 native calls to `0x411620`
and `0x411280`, with only WinMM hardware polling replaced. The fixture includes
optional rudder/throttle axes, varied calibration and throttle knots, mixed
keyboard/joystick commands and unchanged button states. JOY1 SHA-256:
`d043aff5dc9b6b911851dc1b519b3f7d67bb1237873fa53f55e38fad7c420fab`.
The original skips button merging when the mapped mask is unchanged; unconditionally
restoring it would repeat actions the simulation had already consumed.

The fixture and a 1,600-tick joystick/disconnection/record/replay scenario pass
ASan/UBSan. The existing 48,642 keyboard/flight cases still pass. A separate
virtual-display test uses a simulated device to exercise selection, calibration,
saving, cancellation, reload, and flight without the remembered device. It
checks the portable adapter and UI, not a physical joystick or its driver.

The joystick setup selector lists connected controllers only and previews the
remembered controller, or the first connected one, as soon as it opens. The
original Use checkbox enables joystick flight independently. A local check with
simulated GLFW devices verifies the rendered gauges before enabling flight,
controller switching, cancellation, save/reload, reordered connection indices,
identical controllers, and fallback when the remembered device is absent. With
no connected devices, setup shows the DOS "Joystick not present" message.

The portable options file is separate from original SU27.INI and JOYWIN.INI;
original installations are never changed. Writes use an exclusively created
temporary file and atomic rename. Sound, mirrors and input changes take effect
on Apply; ground detail takes effect on the next flight and filters both mutable
scenery and drawing. The null sound backend verifies saved mute/effects/all
settings survive player startup and Ctrl+S cycling. Playback does not overwrite
saved host preferences or recalibrate hardware from recorded keys.


## Saved scenery history

Saved blast/crater records and destroyed surface restoration match 7,000 original
operations: 1,000 reads/writes of each history format, 4,000 saved blast
applications and 1,000 destroyed-object restores. These pass Release and
ASan/UBSan. File streams and cell retrieval are supplied; the original constructors,
placement and blast calculation execute. The last cell update is observed at its
interface in the destroyed-object cases.

The mission runtime now records this history during combat and accepts it on
load. The native blast loader's differing radius units for cell bounds and object
tests are retained. `flanker_scenery_history_check ASSETS FIXTURE` reads local
HST1 captures, SHA256
`f5f99117ff4b43a7b1a7d76a3ae560c81ba643a5dd79fc76c8ac9d4116141d8a`.
These component checks do not establish complete saved-mission export.


## Mission clock, timed tasks and tactical saving

The mission clock starts at the header's absolute time, using the original
millisecond/fine-clock conversion and even-tick rounding. Recordings and public
elapsed-tick counters use a separate origin. Header permissions, random seed,
system health and player strength match 5,000 native `0x42a780` cases, including
32-bit fine-clock wrap. MRL1 SHA-256:
`5668281def10dc69144ad17bd34daf2b80b076020ca33f633ff44197e5dc0118`.
The rules fixture and a joystick record/replay scenario pass ASan/UBSan.

Record 8 schedules a system failure; record 12 assigns allegiance to a scenery
target selected three ticks later. Constructors, queue changes, handlers and
reference counts match 6,000 native cases. MTS1 SHA-256:
`f0bd4ca11f75fb6b858836cc17d213521596daeb3f8993606bac38b4b0cab74f`.
The native long-failure-delay rescheduling and neutral-target side rules are
preserved. SURVLNCE matches 1,600 native ticks through several failures;
RUNWAY/TIMED1 matches all 5,676 ticks with its two target tasks enabled.

`flanker_mission_save_check` compares 5,000 native writers: current aircraft,
pending launches, failures, complete active/retired/destroyed actor selection,
and queued-task selection. Both emitted records and all supplied state bytes
match. MSV1 SHA-256:
`9158b18773386349f9fbb4f3eeed6383f0aefad41614ecf6dca0edec406c7d66`.
The task and writer fixtures also pass ASan/UBSan.

Saves are original FM15 tactical situations, not suspended processes. The
pending-failure writer subtracts the absolute clock from its remaining-duration
field rather than its deadline; its unsigned wrap is retained. Projectile and
transient-effect actors are omitted by the original writer. Save/load checks
run each valid non-recorded installed mission for 1,600 ticks, save and decode
its output, reload it, then continue for 256 ticks. This establishes bounded
continuation, not equality with the unsaved flight. A virtual-display test
checks the pause-menu action, exclusive user file creation, mission-browser
category and continued flight after reload.

## Aircraft recovery and shared-route lifetime

`flanker_recovery_check` compares 3,000 native `0x407dd0` calls with replacement
task construction and scheduling. Actor/trail retirement, retained route,
minimum altitude/speed, fresh descriptor, allocation order and country registration
match. RCV1 SHA-256:
`c84960632a9055957d6b1db17ce95e6e011abd9261850021aea61fa2951d8555`.
It passes ASan/UBSan. `flanker_recovery_flight_check` ejects, recovers, continues,
saves and reloads the replacement, also under sanitizers. Mission permissions
and playback restrictions gate the menu action. Native recovery is not encoded
in the input stream; recording export is disabled afterwards rather than writing
a flight that cannot replay. Tactical saves remain available.

FURBALL exposed an original shared-route lifetime bug. An attack-count write to
waypoint zero (`0x439fd7`) replaces the route-owner count. The original AI
destructor (`0x433225`–`0x433237`) then decrements that field and frees the route
while surviving aircraft still reference it. Native execution confirms the
write at elapsed tick 734 and the free at tick 1523, with three surviving
aircraft still referring to that route. The continuous 1,600-tick native trace
now matches after supplying the original placement cache at the first crater
write; its earlier tick-852 mismatch was in the comparison harness.

The reconstruction preserves the original field arithmetic but retains route
storage while another aircraft or queued launch uses it. This deliberately
avoids the undefined original access. FURBALL now saves and reloads successfully.


## Editor preparation and complete offline startup

The Windows front end reads mission objects with `SU27.EXE` `0x406310` and
writes the live FM15 stream through `0x406397`. The reconstruction now performs
the corresponding version and weather preparation before a live launch. All
201 valid, non-recorded installed missions produce byte-identical streams to
that original object-list read/write path. Of those, 28 have weather adjustments:
cloud base is clamped to 2,000–4,000 m, and 27 also have an unsupported cloud
selector cleared. Atmosphere words are regenerated by the editor's weather
writer. Playback consumes recorded input directly and skips this conversion.

`flanker_mission_preparation_check` reads the local MPM1 fixture, SHA-256
`7496390a976597a878c26268e4c143ff3f726d46fcb8c9ae506b82b7f85b288e`. It passes Release and ASan/UBSan.
The native harness executes airport construction, object factories, route
validation and record writers; streams, allocation, CRT helpers and a window
invalidation call are supplied. The C++ preparation covers retained valid
missions. Newly authored and invalid routes have the additional editor checks below.

`flanker_mission_initialise_trace` captures the baseline, ordered allocations
and resulting simulation state. The comparison executes the complete original
`FSIM.LBB` offline loader (`0x42ac20`) and initial scheduled work (`0x4567b0`).
All 201 prepared missions match every selected global byte and simulation heap
block, including actor lists, routes, sensor state, country registries and queues.
Stream/heap, terrain-cache and presentation interfaces are supplied; these are
not whole-process or rendered-frame comparisons. Cloud drawing uses a separate
RNG and is outside the selected simulation state.

The loader dispatches records in file order. Aircraft may launch immediately,
so collecting all surface units or weather ahead of aircraft changes startup.
The flight loader copies all 52 weather bytes directly; deriving them a second
time there would change recorded older missions. `0x42a910` is a network loader,
not an earlier pass of ordinary offline loading. Interactive live launches take
a fresh millisecond-clock seed, as the original does; headless tools retain the
supplied seed for repeatable comparisons.

Five additional startup comparisons cover record 30, the eleven-byte terminated
player callsign: empty and ten-character names, plus repeated replacement around
aircraft records. Malformed, unterminated input is rejected safely.


## Expired engine-smoke pointer

The SWEEP96 input/replay regression exposed an original dangling smoke pointer.
A detached engine trail expires at elapsed tick 336, but its raw engine slot is
not cleared. At tick 437, engine burnout (`0x402370`) calls `0x419e50` through
that slot; native instruction `0x419e5f` reads the already-freed trail's parent.
The original runtime trace confirms both the retirement and the later read.

The reconstruction releases the parent reference only while the trail still
exists. All selected live state matches 438 continuously executed native ticks
through that event. This does not establish how a particular original allocator
would reuse the freed storage. The scripted flight now passes 1,600-tick
record/replay and save/reload checks in Release and ASan/UBSan. All 201 valid
non-recorded installed missions pass the same bounded checks.

## Launch clock and camera integration

F11 launch-clock entry/exit and F10 map entry/exit/repeat match 3,000 native
transitions. The original network restriction, map visibility bits and fast-mode
flag are retained. Leaving the map does not itself clear fast mode in the
original. SCV1 SHA-256:
`3a6609d4b9163e9f14dc1ea8c203aa6165b0b57d9f86f2a24c7b1dfd61fd6bcb`.

The clock uses the embedded artwork and digit masks. Forty complete 640×480
frames match original BMP blitting and clock composition, covering day/time
boundaries, centring and the map's translated origin. The translated cases
exercise the clock composition, not a complete original map frame. Days above
99 wrap the tens digit safely instead of indexing beyond the original digit
array. MCK1 SHA-256:
`a0d4a859c15bc53dc0fa07faffe6b6f6769c38ea9fd3c64d6b028130a6f21dcd`.
Both fixtures pass Release and ASan/UBSan.

`flanker_view_flow_check` covers delayed launch, F11 acceleration, automatic
return to the cockpit, Ctrl+F10 toggling, map-selected external subjects, F9 and
scenery-backed tower selection at all six airports. It passes sanitizers, as
does the ejection/recovery/continued-flight check. All 16,000 native camera
component comparisons still pass. An isolated virtual-display check accelerates
a delayed live launch, saves it and confirms that mission time advanced.

Fast-forward executes every simulation step in short host-time batches so the
window remains responsive. This replaces the original adaptive Win32 timer
budget; host pacing is not claimed to match. Pausing still suspends simulation.


## Mission authoring

The portable editor reads the aircraft types, speed/altitude limits and payload
presets from the installed SCE `SU27.EXE`; it never executes it. New documents
use the original noon/Russia header and 20°C, 1013-mb weather defaults. A starter
player flight is a convenience of the portable UI. Existing missions retain
records that the UI does not edit.

`flanker_editor_route_check ASSETS FIXTURE` matches **8,000** complete native
`SU27.EXE` `0x416fd0` route corrections. Cases cover all 40 aircraft choices,
0–32 waypoints, invalid selections, action correction, airport snapping,
cruise defaults, altitude/speed/Mach limits, modified flags and map invalidation
counts. The native six-airport constructor and approximate-distance arithmetic
execute; the window invalidation and numeric CRT interfaces are supplied. EDR1:
`0f9a145d46c62ab787219c4ce804ff5abbe036e86dd960595336724a6e9503c9`.

`flanker_editor_permissions_check FIXTURE` matches **4,000** object restriction
cases and **4,000** password encodings from `0x402fba` and `0x403209`. EPR1:
`f0f0cceddf8ed6a9fc0b0b6fc5dff2ce27edf1042a9c8e9c6b769b4131dfbb8e`.
The five command masks are read from `0x458530`. Dialog handlers establish the
separate own-side route, fuel and payload permissions. Skills, survivability and
hard landings remain editable; external-view, recovery and map-visibility switches
are disabled above Training classification (`0x428c5d`). These static handler
checks do not constitute exhaustive native UI event comparisons.

`flanker_editor_defaults_check ASSETS FIXTURE` compares the complete header and
weather from constructors `0x425f60` and `0x411db0`, including derived atmosphere
words. The unused weather word uses zero-initialised storage. EDF1:
`7d3c92100b01862260765bb47522a81c8acf8db5e54d733c8dbfe97d578b905f`.
All three comparator suites pass Release and ASan/UBSan.

An isolated virtual-display scenario creates a mission, edits its title, weather
and route, adds a ground unit and timed failures, classifies it with a password,
checks a rejected edit and incorrect password, declassifies, saves, flies and
saves the resulting flight situation. The authored FM15 object stream is checked
through the original editor read/write routines. These checks use temporary user
directories; installation files are untouched. Generated missions and comparison
fixtures are not committed.


## Alternate flat-terrain loader

`flanker_terrain_partition_check FIXTURE` compares all **13,473** distinct flat
polygons from the installed MAP and MAP0 archives. The original group reader
`0x43d130` and convex partitioner `0x45b3d0` produce **17,690** ordered pieces;
825 source polygons split and 12,648 remain whole. Both the partition indices
and the complete decoded group records match, including material, radius and
cutoff fields. Release and ASan/UBSan pass. TPC1 SHA-256:
`5f9b62e2e058c224622ad117a36401612ed2cb3804cf18000be9ae3b760d5263`.

The native capture supplies stream, allocation and group-size interfaces. Its
allocator provides sixteen zero bytes beyond each logical allocation because
`0x45ae25` reads past the reflex-vertex list. The corpus executes 15,135 such
reads across 722 inputs. A controlled 60-vertex case produces a different piece
order with tightly adjacent allocations; the actual retail heap contents are
not established. C++ uses bounded membership checks, matching the zero-padded
capture without reproducing undefined memory access.

The loader also special-cases a 202-vertex polygon: it removes eleven coordinate
pairs before partitioning but retains the original identity indices when
emitting geometry. This defined index mismatch is preserved, including its
84 emitted pieces. Neither behaviour affects the standard indexed loader.
The alternate loader is available through `decode_terrain`; complete alternate
scene rendering remains a separate integration task.


## Per-frame actor presentation

`flanker_presentation_check ASSETS FIXTURE` compares **1,600** complete original
pre-draw passes: the main-list loop at `0x438b2f`, 4,262 virtual calls and the
animation globals at `0x438b6d`. Player, AI and generic moving objects copy their
simulation transforms into the separate display transforms. The player's
flight-path transform is copied as well. Pausing suppresses positional
extrapolation but still refreshes these copies. The test includes signed
milliseconds, multiplication wrapping, clock boundaries, flag filtering and
unchanged secondary lists. Release and ASan/UBSan pass. PRP1 SHA-256:
`a88e819ff1d9f2d1d94547b0d06cc7dc2dd4cec070aa4b63654f6c0347e5fecf`.

The frame coordinator now runs this pass before preparing cameras and scene
actors. It also updates shared shape parameters 1–4 and 7 from the mission clock;
lighting supplies 0, 5 and 6. Simulation telemetry remains separate from the
copies used by cameras and reflected views. This fixes stale actor display poses
in the reconstruction without changing simulation movement.

## Assembled cockpit frames

`flanker_cockpit_frame_trace` exports a local mission-state snapshot and a
640×480 indexed frame for comparison with the original `0x425534` coordinator.
**114** complete frames match every pixel across six instrument modes, two
missions, 42 head positions and three panel brightness levels. The C++ capture
also passes ASan/UBSan. The original widget constructors, visibility tests,
artwork, instruments and rasterisation execute inside the comparison harness.
Resource/heap/CRT interfaces are supplied. These 114 cases use a plain outside
background and disable mirrors; world comparisons are recorded separately.

The checks corrected excessive clipping of the turn indicator and a missing
helmet-sight origin. The original attitude routine's previously documented
uninitialised scratch read is supplied with the smoothing branch value. Captures
contain original data and remain local; only the capture/comparison tool source
is committed.

A further **60** assembled frames include the outside world, visible mirrors,
seeker TV and locked-target TV in two missions. All indexed pixels match the
original coordinator and world renderer. The cases cover five head poses/times
and six combinations of those views. The targeting states are deliberately
arranged; they do not test weapon acquisition. Terrain resource loading is
supplied, while original traversal, queue sorting, model drawing, clipping and
rasterisation execute. These captures omit sun and clouds, which have separate
component and world-frame comparisons.

This integration check fixed mirror-specific horizon projection, the TV viewport
and material selection, target-centred terrain traversal, and scene insertion
order. Equal-depth surfaces depend on the original unstable queue sort, so even
moving the sky's insertion point changes some distant scenery pixels.

The 60 C++ captures also match their native hashes under ASan/UBSan. Two sustained
1,600-tick rendered flights pass sanitizers, with cockpit/mirror and external
views; the combat case reaches 31 actors, 51 effects and 54 changed scenery cells.
These endurance runs check execution safety, not every frame against native output.


## Persistent visual state and TV materials

The renderer now retains the original visual random generator across frames and
shares it between the outside view, mirrors and TV. The generator at `0x462d04`
is separate from simulation randomness. CPF3 captures include mutable scenery
cell pointers and the final generator state. **36** additional assembled frames
match every original pixel and final RNG state: two missions at 32, 400 and
1,600 ticks, each with three consecutive redraws and mirror/seeker-TV variants.
All 36 captures and final RNG states also match under ASan/UBSan.
The combat mission reaches 54 changed scenery cells. The repeated 400-tick
combat frames visibly vary while the simulation is held still.

`flanker_material_check ASSETS FIXTURE` matches **12,000** original flat and
normal-lit colour results with default, monochrome and TV palettes. Both TV
material paths apply the intensity table before shade selection. Original
five-bit family indices can spill beyond the sixteen-byte intensity table into
active palette pointers and default-level words. The C++ lookup preserves those
known bytes in a bounded 32-byte window, including authored extended families.
Release and ASan/UBSan pass. MCL1 SHA-256:
`e17e57115c24b7d4deebfc6d77ea6ffb8b54032ccc9c49b670f192a9a0aa0d4c`.


## Whole-flight audio delivery

The host audio callback and `flanker_mission_trace --audio` now share the same
mission-event delivery, 4,096-byte block buffering and mixer inputs. MRT4 traces
retain ordered sound requests, emitted PCM, queue contents, loop cursors, mutable
engine samples and flags. Original-data traces remain local.

Three continuous cases match original simulation and sound code for **17,109
ticks**, **103 sound requests**, **2,880 mix blocks** and **11,789,169 PCM bytes**:

| Mission | Ticks | PCM bytes | Requests |
| --- | ---: | ---: | ---: |
| S_LEAD_5, unattended combat | 1,600 | 1,102,500 | 1 |
| T_S300, complete antiradar recording | 9,833 | 6,775,551 | 24 |
| TIMED1, complete runway recording | 5,676 | 3,911,118 | 78 |

The recordings exercise 612 and 251 distinct engine-setting pairs, overlapping
warning states, weapon release, countermeasures, impacts and the player-loss
sound stop. All samples, state and selected simulation globals/heap blocks match.
The antiradar recording completes 24 queued voices; the runway recording completes
30 before the player-loss stop. Release and ASan/UBSan produce identical complete
recording traces; the combat trace also passes sanitizers and native comparison.

The native harness executes original queue, engine and mixer routines using
sound events from original simulation. Allocation, resource handles and device
buffer availability are supplied. Its device consumes 11,025 samples per second
at sixteen simulation ticks per second. This establishes equality for that
specified schedule; it does not measure WinMM latency or host scheduling.
Initial mission state uses the separately verified loader. Original cockpit
head-selector callbacks are included when recorded camera switches change look
angles; camera allocation and drawing remain outside this sound comparison.


## Network datagrams and reliability

`flanker_datagram_check FIXTURE` matches **5,000 encodings and 8,000 receive
decisions** from the original UDP/IPX transport. Header fields, the 512-byte
limit, payload CRC, corrupt input, truncation and the original header-only CRC
exception are covered. DGT1 SHA-256:
`7575beb5305a88e21a5fb977915b9ed779cb1c2dc371b77c82aebc235dd5678d`.

`flanker_reliability_check FIXTURE` matches **10,000** original decisions and
complete resulting states: 4,000 duplicate-window receives, 3,000 acknowledgements
and 3,000 retry traversals. These include 4,319 retransmissions and 2,159 retry
exhaustions, clock wraparound, exact timeout boundaries and queue ordering.
NRL1 SHA-256:
`9a62fa21784236b61eb73d93b13f03ae829c0f6cf4f7f51b64075c7da4262b68`.
Both suites pass Release and ASan/UBSan.

Two original faults were reproduced separately. At `0x4482d3`, acknowledgement
processing compares older entries with zero rather than their stored sequence.
Only an acknowledgement matching the head removes the intended packet; a zero
acknowledgement removes the second node. This behaviour is retained. The original
constructor clears only half the duplicate bitmap; the reconstruction clears all
128 bytes and rejects out-of-range sequence indices. Native comparisons supply
the complete bitmap explicitly.

The original send/receive code executes with allocation, clock, socket and
peer-removal interfaces supplied. No network traffic occurs in these checks.
Session discovery, peer management, actor serialisation and gameplay transport
are not yet connected; these results do not establish working multiplayer.


## Network actor messages

`flanker_network_actor_check ASSETS FIXTURE ALLOCATION_BASE` matches **10,240**
original encoding/decoding calls across base and moving actors, aircraft, remote
aircraft, surface units, guided missiles, bombs, ballistic shots, shape effects
and ejecting pilots. Every change-mask byte is exercised twice per layout.
Comparisons include encoded bytes, consumed lengths, return values, all supplied
actor/global records, reference counts, retained string pointers, string
allocations, effect-trail requests and ground-target lookup arguments.

Aircraft updates include full and partial position, attitude, animation and
loadout states. Missile cases include actor targets, scenery targets, missing
references and incoming-missile selection. Receivers preserve original field
widths and operation order, with bounded packet reads. A separate safety check
rejects every truncation of a complete base-actor update.

Release and ASan/UBSan pass. NAC3 SHA-256:
`a7e4091c489dfbabc58e96c0068720176f878939d3ed28e3f7e128c62fcb95f1`.
The native harness supplies allocation/free, effect-trail creation/registration
and scenery-target lookup. Other serialisation routines, reference lookup,
reference counting, angle conversion and actuator updates execute unmodified.
The cases use synthetic actor fields and supplied resource pointers; they do
not yet exercise complete network missions.


## Remote aircraft motion

`flanker_remote_aircraft_check ASSETS FIXTURE` matches **10,000** original
transitions across construction, tick, coarse movement, fine movement and
destruction-event handling. Entire supplied actor and global records match,
including untouched bytes. Cases exercise random valid attitudes, velocity
corrections, signed-word wrapping, atmosphere updates and the 160-tick packet-age
limit. A remote aircraft runs its own extrapolation and smoothing, not the local
player or AI flight model.

Release and ASan/UBSan pass. RNA1 SHA-256:
`d5065d512017684af443990cc85ca1be6f588dc88a17b088eb6b9622dc0cc482`.
The original mathematical and atmosphere routines execute. The harness supplies
the numeric CRT conversion and unused event-sender lookup. These isolated
transitions do not establish complete host/client interoperability.


## Session messages and clocks

`flanker_session_protocol_check ASSETS FIXTURE` matches **21,000** original
operations: 12,000 initialisation/timestamp/clock transitions, 5,000 marker scans
and 4,000 consecutive mixed-reliability buffer operations. Comparisons include
all supplied state, byte-exact packets, recipients, delivery mode, flush order,
pending bytes, idle transport-service calls and clock correction requests.
Cases cover signed and unsigned wraparound and exact timing boundaries.

The original code scans for marker bytes before using their counted length; it
does not require that length to equal four. The reconstruction retains this
within packet bounds and rejects an overrun. It also flushes before a large
message would overflow a packet even when the original 100-byte threshold would
allow the write. Separate safety tests cover both cases.

Release and ASan/UBSan pass. SSP1 SHA-256:
`8daf0960684e68e57abac0aa752741281a2726374476c461565b0246fa557772`.
The native harness supplies allocation and transport, and observes clock-set
requests. Its platform clock advances one millisecond per read. Session command
handlers and actor registration remain outside this comparison.


## Peer protocol

`flanker_transport_check FIXTURE` matches **4,000** original IPv4 transport
transitions: peer addition/removal, sends, retry passes, receive dispatch, peer
failure, peer-list broadcasts and leave announcements. Comparisons cover
complete defined peer state, duplicate windows, pending queue order, packet
bytes and shared reference counts, emitted addresses and delivered payloads.
Nested failures retain the original operation order, including a retry pass
already in progress when a nested send stops the connection.

Release and ASan/UBSan pass. NTP1 SHA-256:
`7755cd7e8c232b6c5396cabe5962deab1581e50ae511b7e4589eeced10dd9008`.
Socket, allocator, clock, local-address matching and the fatal connection-loss
UI are supplied. No real network traffic occurs. A separate in-memory two-peer
exchange checks acknowledgement, duplicate suppression and queue release.
Truncated peer lists, invalid leave indices and oversized sequence numbers are
rejected safely.

The original host writes a receive timestamp through peer index −1 before
adding an unknown joining peer (`4481c6`–`4481d2`), 86 bytes before the transport
object. The reconstruction skips that write. Native comparisons exclude this
out-of-object write and seed the full duplicate window to avoid dependence on
the original partial-clear fault. These checks do not yet cover initial client
discovery, IPX packet padding or complete mission synchronisation.


## Actor replication and creation

`flanker_actor_replication_check ASSETS FIXTURE` matches **8,048** original
operations: all 256 factory class bytes repeated eight times, 3,000 explicit-ID
registrations and 3,000 receive dispatches. Checks compare every supplied and
live allocated byte, allocation order, input consumption, callback order and
requests for missing actors. Cases cover ownership forwarding, partial updates,
new actors, missing missile targets, ignored classes and signed lag catch-up.

The native actor decoder and registry execute. Tick/movement, delayed scheduling,
trail construction and destruction are observed interfaces. This establishes
receive dispatch, not a complete networked mission. Release and ASan/UBSan pass.
NAR1 SHA-256:
`210592c126f2f1c02cd6a36b61d064035d35b1d686fafe3691fbe135dd071f5d`.
The existing 12,144 registry/event-loop comparisons still pass.

The mission runtime now recognises remote-aircraft ticks, movement, events and
destruction, plus the surface proxy's empty callbacks. Model pose comparisons
now include 2,000 remote-aircraft cases, bringing the complete scene animation
bridge suite to **9,000**. SAP1 SHA-256:
`26ab436d8911a710a288ab79eab4ec054aeafed6868d773821b0da93af8e72ec`.
These pass sanitizers. The startup weapon-ID initialiser at `0x450230` is also
reproduced; weapon definitions contain zero IDs in the file before it runs.


## Session command dispatch

`flanker_session_commands_check ASSETS FIXTURE` matches **6,400** original
transitions: 25 command selectors across all 256 combinations of session flags.
All supplied and live allocated bytes, input consumption, allocation order,
callback order and full actor-update replies are compared. Native field parsing,
class decisions, actor encoding, scenery construction and registration execute;
UI, clocks, world loading, damage and contact-log sinks are observed interfaces.
Release and ASan/UBSan pass. NSC1 SHA-256:
`fb4a93ae5113bf80b8466b473aa6b9493d7db5be897a330e075cc1726b3df145`.

Command 22 is an original receiver defect. The sender at `0x42a5ee` writes three
32-bit position coordinates and a side byte. The receiver at `0x427f4e` reads
none of them: it selects scenery using uninitialised stack coordinates and side.
Only the command byte is consumed. C++ reads the 13 transmitted bytes, then
selects the matching scenery object. This defined replacement has a separate
sender-layout test and rejects every truncated input length; it is excluded from
the native-equivalence count.

The remaining commands cover peer departure, join requests, mission headers,
weather, player descriptors/routes, clocks, start, full-update requests, direct
and area damage, actor retirement, faction state, static scenery and contact
reports. Original no-op and unknown selectors consume only their command byte.
Session command parsing alone does not establish host/client interoperability.


## Host synchronisation and world updates

`flanker_session_flow_check ASSETS FIXTURE` matches **4,000** native transitions:
1,000 each for host join stages, main world updates, contact broadcasts and
received packet dispatch. Every supplied state byte, sent packet, pending buffer,
peer query, timer request and clock adjustment is compared. Native actor encoders
and command handlers run; transport delivery, peer status, timer enqueue and
clock adjustment remain supplied interfaces. Release and ASan/UBSan pass, as do
the affected 21,000 session-buffer and 8,048 actor-dispatch comparisons.

A joining peer receives the mission header and weather, a load command, the
scenery/blast/actor snapshot, then time and start commands. The host waits for
reliable packets to be acknowledged between these stages. Contact lists follow
on two scheduled broadcasts. Updates preserve the original reliable/unreliable
buffer ordering and dirty-state clearing.

The snapshot refill helper at `0x428490` writes the **tick count** to a new
packet, although the first snapshot packet and ordinary packets carry
milliseconds. This original unit mismatch is preserved in the wire format;
lag compensation in the receiver consequently sees a large apparent delay and
usually clamps it away. These isolated checks do not establish a working
multiplayer mission or native-client interoperability.

NSF1 SHA-256:
`8033ea14a2bbcc5d08050ca23147f8eb18320b9e54092f358692d135646f4a9e`.


## Network actor lifecycle, contacts and recordings

`flanker_world_network_check ASSETS FIXTURE` matches **9,000** original
transitions: actor creation/removal, ownership-event forwarding, shared-contact
insertion/update, local/remote expiry and the host blast list. All supplied and allocated bytes,
logs, outgoing packets and pending buffers match. The native registry, encoders,
references and contact arithmetic execute; allocation, transport, placement
updates and log output are supplied interfaces.

Creation sends the actor's dirty state immediately. Ballistics and shape effects
use the unreliable channel. Events for a different owner's actor are forwarded;
codes 1–4 and 8 are emitted on both channels, unreliable first. Removing a
replicated actor emits a zero-state update; a non-head actor in the main list
gets that update twice, matching the original. Remote contact tables refresh
positions from replicated actors and remove entries whose contact bit has gone.
Local expiry broadcasts the changed contact mask.

Release and ASan/UBSan pass, including the affected 12,144 offline world checks,
8,048 actor receive checks and 6,400 session commands. NSW1 SHA-256:
`e8ae96d173cbbd9598989cff6f50a571adaf49cdf82ee9fd1dd4fd25cf43f0ad`.

The recording checker now also accepts captured network operations. **24 native
streams**, each 400 ticks, contain **3,909 packets** and **22,333 key calls**.
Recording bytes match after every received packet and tick; native playback
matches controls and the ordered key/packet callbacks for all 9,600 ticks.
The existing 28,000 recorder ticks, 50,129 key calls, 42 streams, 43,511 playback
ticks and 256 camera-filter checks still pass. Both suites pass sanitizers.
The recorder flushes pending keys and control changes with the received packet,
then permits further packets at the same tick. Playback exposes a packet callback
and fails explicitly if a network recording has no receiver connected.

Network REC1 SHA-256:
`efa23a24f4f26af8bf9cd7c37d659d06bf8344dc5a58f578832f68df00c9f0d3`.
The native recorder and playback parser execute; streams, key delivery and
packet application are supplied. These checks do not yet cover network mission
file prefixes, live sockets or end-to-end mission replay.


## Outgoing damage and scenery targets

EXP2 captures add **6,000 native explosion comparisons** with network state.
Effects, sound/crater/history requests, local damage callbacks and buffered
multiplayer messages match. Remote explosions retain visual effects without
applying damage again. Locally owned explosions retire the remote projectile
before reporting damage; area notifications precede local scenery damage,
while direct damage precedes its notification. The host retains changed scenery
blasts separately for peers joining later.

EXP2 SHA-256: `288bff8d10764feeff61a9ccc747ac9f6445b4217c2bfcf792d0e4005158327a`.
The existing 6,000 offline explosion comparisons also pass.

MTS2 adds **6,000 native mission-task comparisons**, including 2,000 target
assignments across network flags. The emitted position and side come from the
selected object after assignment. No selected object means no notification.
State bytes, references, callbacks, packets and pending buffers match.
MTS2 SHA-256: `e32d84d6c281c9361d79544a25af15d3671550ea895c6cd6d60041ab9bf6744a`.

Release and ASan/UBSan pass. Selection, effect construction, damage application,
allocation and transport are supplied interfaces. Native dispatch, enumeration,
allegiance changes and message encoding execute. Live-session integration is
checked separately as it is connected.


## Connected multiplayer missions

The shared runtime now connects mission startup, remote actors, contacts,
explosions, scenery changes, peer departure and the F=12 recording wrapper.
The portable IPv4 adapter uses the original datagram/reliability protocol; its
non-blocking socket is separate from simulation and rendering. Live missions
advance toward the synchronised clock. Catch-up runs physics in order and is
bounded per frame so input and packet reception remain responsive.

Native discovery adds **2,000 comparisons** of initial peer-list acceptance and
join requests, including malformed packets. Peer states, assigned slots,
returned status and complete sent bytes match in Release and ASan/UBSan.
NTP1 discovery SHA-256:
`698c894471f5d09c8133b32bdabba01bbf66ae3e64ff5ae07120272d2513128a`.
The original discovery states run with socket/address/clock boundaries supplied.

Client mission loading matches **204 valid installed inputs**, including their
persistent allocations and selected globals. Three inputs contain recordings;
only their starting mission is used by this live-loader check. The original
client loader reads aircraft locally and receives the rest of the world from
its host. A separate complete host-loader example also matches, including
reserved multiplayer slots and the startup task ordering.

`flanker_network_mission_check ASSETS MISSION [TICKS]` joins two runtimes,
advances them, constructs scenes, records both participants and checks playback.
All **201 non-recorded missions** pass **512 ticks per peer**: **205,824 peer
ticks**. Comparison covers player flight/controls/progress/health/RNG and every
actor's ID, transform, model and health. This is C++ integration evidence,
separate from native function equivalence. Representative weather/ejection
scenarios also pass ASan/UBSan.

The original network recording has two reproducible omissions:

- The client writer at `0x42a910` copies aircraft records, but omits the host
  weather received before recording starts. Playback therefore uses default
  weather, which can change the flight immediately.
- Playback startup at `0x4311f0` clears the active-network flag. Actor creation
  at `0x428160` then skips the live delay compensation gated by flags `0x44`.
  A newly received ejection or projectile can consequently move differently.

The checker first tries unmodified playback. **21 of the 402 recordings** differ
because of these omissions. For those it restores the captured weather and
live lag flag in the checker only, then requires every compared byte to match.
No state differences are masked. Game playback retains the original behaviour;
these 21 cases are not claimed as lossless original-format round trips.

`flanker_network_socket_check` binds three peers only to 127.0.0.1 and checks
64 reliable exchanges, broadcasts and departures. Release and ASan/UBSan pass.
`flanker_network_socket_mission_check ASSETS MISSION` joins complete missions
over loopback UDP, then checks 32 seconds of synchronised flight, reliable
snapshot progression, bounded clock catch-up and host departure. Free flight,
air-to-air and close-air-support missions pass the Release check; close air support
also passes ASan/UBSan. Separate host and client windows on an isolated X server
connect, display the running mission, open Ctrl+Q controls and exit cleanly.
The multiplayer setup screen opens and cancels from mission selection. These
tests do not establish interoperability with an original Windows process, behaviour over
a lossy real network, or IPX support.


## Alternate renderer command checks

`flanker_alternate_render_check` compares the model and sky commands against
original x86 captures. These cover **1,456 model draws / 71,250 commands**,
another **1,456 draws / 75,723 commands** with projected shadows, and
**3,000 sky views / 43,002 commands**. The checks include every defined vertex
colour. The 36 unwritten model shade slots in each shape corpus use the final
authored colour in C++.

For **8,740 terrain views / 12,499 commands**, the same ARC1 fixtures check the
original projected outlines, face colours and draw order through the indexed
path. Redux clips smooth hillsides as triangles and derives their vertex colours
from each whole mesh. The OpenGL scene check replays the September DOS demo to
verify sky coverage at 32.7 seconds and hillside colours across consecutive
frames at 33.2 and 39.1 seconds.

`flanker_opengl_submission_check` adds **6,000 original OpenGL submissions**,
covering coarse rejection, redundant initial vertices, origin offsets, colour
selection, blending and expanded stipple masks. These are captured GL calls,
not comparisons with a historical GPU driver's rasterisation. Both command
suites pass Release and ASan/UBSan. GLP1 SHA-256:
`f8f30a060b1f1b6f3b0637dc86c449df5234a5c0eeba9c9f374fb6f6e8ca5fa8`.

The original flat submission only applies an origin translation when X changes;
a Y-only offset is ignored. Its blend alpha is the population count of the first
pattern word times 17, narrowed to one byte, including wraparound for 16 set
bits. The reconstruction preserves both quirks. Backend presentation and full
alternate frames remain a separate integration stage.


## Connected smooth rendering

The window now offers flat software and smooth OpenGL scenes. The smooth path
uses the alternate terrain decomposition, per-vertex model/mesh/sky colours and
recovered polygon submission described above. It retains the 640×480 projection
and painter ordering. Settings apply on the next flight, including a replay or
network launch; `--renderer flat|smooth` provides a launch override.

`flanker_opengl_marks_check` adds **4,500 original submissions** from the scene
outline, point and bitmap-scatter routines (`43ec1d`, `43f421`, `43eea3`). These
cover 1,278 visible outlines, 1,500 point groups, 1,500 bitmap substitutes and 222
rejections. The GL path ignores the software polyline closing flag, substitutes
two-pixel points for bitmap scatter, and preserves the same X-only translation
guard as polygons. Release and ASan/UBSan match all cases. GLM1 SHA-256:
`b6c738ace8826b1c8c03541743d0d9766fbba2ef95b5a4288884bf41480e159e`.

The renderer composites its true-colour scenes with the original indexed cockpit
and text. Masked mirror spans and the seeker/target TV retain their colours when
copied between surfaces. Indexed instruments clear the covered scene pixels;
the tactical map and menus replace the scene. Glare and G tint also apply to the
interpolated colours. Flat rendering does not allocate the extra colour layers.

`flanker_opengl_scene_check [INSTALL]` checks image transfer, colour interpolation,
painter order, indexed overlays, subview copies and restoration of the window's
GL state at three target sizes. With the installation it exercises **18 assembled
views**, including **8 mirror/TV scene calls**. Those checks and separate window
runs through cockpit, external view, tactical map and options pass ASan/UBSan,
with leak detection enabled, on a private Xvfb/Mesa display. These are integration
and safety checks, not pixel comparisons against a historical GL driver.

All **60** native flat world/cockpit/mirror/TV comparisons were rerun after the
compositing change: every indexed pixel and final visual random state still
matches. Resource/core checks pass too. The smooth renderer uses a modern RGBA8
target rather than forcing the desktop to 16-bit colour. Cockpit bitmap drawing
continues through the independently checked indexed routines; the old graphics
wrapper and diagnostic wireframe are not recreated.

The radial fade flag is used by procedural fire/smoke discs, not just a diagnostic
path. It is connected: an opaque centre at the outline's bounding-box midpoint
fades to transparent perimeter vertices in a closed triangle fan. This path
always translates both origin axes. **3,000** additional original calls match
(2,898 fans and 102 culled outlines), including colours and per-vertex alpha.
GLP2 SHA-256:
`57e3633b548d5c3a729c08b7bb0c44683f98ba2f3940bf30aa218927711a51a0`.

The final radial implementation, the 6,000 polygon and 4,500 marker cases, and
the integrated context checks also pass ASan/UBSan. An isolated window run saves
both renderer choices, restarts into each and returns to the options menu without
errors. The tested process and virtual display are closed afterwards.

## Portable build checks

The release setup was checked locally with GCC 16 and Clang 21 on Linux. Both
pass the format, resource and UDP loopback suites. A 320-tick mission trace,
including every captured actor/global block and mixed audio byte, is identical
between the two compilers. The GCC build also passes a 1,600-tick record/replay
check and a 32-second joined loopback mission. The updated core and socket tests
pass ASan/UBSan with leak detection enabled.

A cross-compiled Windows x86-64 build passes the core and three-peer network
checks under an isolated Wine prefix, and opens a flight in both flat and smooth
modes. Its imported DLLs are Windows system libraries. This is separate from
testing the program on native Windows hardware.

Linux and Windows runtime archives were inspected against their eight-file
manifest. Packaging rejects unexpected files, including hidden entries, and
linked staging roots. Only the application, README, validation/build notes and
licences are installed. CI repeats the resource-independent tests on Linux,
Windows and macOS; original game data remains outside CI and the packages.

The first [complete hosted build](https://github.com/Lost-Engines/su-27-flanker-cpp/actions/runs/41937111248)
passed all six GCC configurations on 5 November 2026: Debug and Release on Linux
x86-64, Windows x86-64 and macOS ARM64. Linux includes the offscreen OpenGL test.
The published Linux executable also opens the local SCE 1.5 flight and mirrors
in both rendering modes. macOS imports only system frameworks/libraries; Windows
imports only system DLLs.

All three published archives match both the release checksum file and GitHub's
asset digests. Each contains the eight intended runtime/documentation/licence
files. The release is based on `40a5f69`; subsequent documentation updates do not
change the tested executable. Physical joystick and original-peer interoperability
remain separate empirical checks.

## Prepared landing flights and ECM audit

The final SCE 1.5 pass compares six complete prepared approaches: light, medium
and heavy fuel loads, a 5 m/s crosswind profile with an initial lateral offset,
an east–west runway, and a wheels-up failure control. The original navigation,
attitude controller, flight dynamics, terrain contact and airport eligibility
run together. **11,134 actor ticks and 89,072 movement substeps match**, including
all captured actor/heap blocks and selected simulation globals at every tick.

Four flights land on a recognised runway and brake to a stop. The heavy case
reaches contact at −5 m/s against its strict −4 m/s limit; both engines reject
it. Both also reject the wheels-up case. The original approach autopilot has no
autothrottle: the harness supplies a simple recorded pilot speed-control policy,
gear/flaps, wheel brakes and drag chute. It does not change the game controller.
Startup is independently compared; these flight checks begin from the same
captured initial world. They do not prove every possible approach will succeed.

Build the local capture tool with
`cmake --build build --target flanker_landing_trace`. For example, from this
repository:

```sh
./build/flanker_landing_trace /path/to/SCE-1.5 4 4700 0 0 3600 /tmp/landing.mrt 1
```

Arguments after the installation are airport index, fuel kilograms, wind in
half-metres/second, initial lateral offset in metres, maximum ticks, output path
and whether to lower the gear. The output and its CSV contain original state;
keep them outside Git. The analysis workspace's `verify_landing_flights.py`
creates all six cases and runs the original x86 comparisons.

The separate ECM/event audit maps both local jammer contributions and the upper
replication markers. It checks all 256 byte values and compares **768 encoded or
received C++ actor messages and their final states** with the original. It also
follows surface-channel clearing into the missile handler for all 33 definitions
at ages 0, 31 and 32, and checks the distinct AI radar lock-loss notification.
The analysis report records 4,257 checks with no mismatches. Original unit
teardown and dead-radar battery iteration are included; AI line of sight remains
a supplied input in those focused cases. No simulation correction was required
by either pass. Large native traces remain local and are excluded from CI.


## Desktop arrows and Ctrl+J control display

The desktop adapter had exchanged Left and Right even though the internal
scancode handler matched the original. Native Windows translation at `0x4041d0`
and `0x4042a0` confirms extended Left `0x14b` maps to `0x6b`/`0xeb`, while
Right `0x14d` maps to `0x6d`/`0xed`. The adapter now uses those mappings.

Ctrl+J already toggled bit 8 at `0x47baac`, but the frame renderer omitted its
control-position overlay. The recovered queue gate (`0x401930`) and drawing
routine (`0x4019ed`) are now connected in cockpit and external flight views.
The display uses final mixed pitch, roll and rudder at `0x481b70..0x481b74`,
including trim and automatic control, rather than raw joystick readings. It
retains the original green lines, circular stick marker and special-view
suppression flag.

The analysis workspace's `verify_cpp_control_display.py` executes the original
routines and matches 1,024 cases and 2,560 drawing commands, including visibility,
colour offsets, signed division and extreme input values. The original Windows
left/right press and release translations are executed in the same comparison.

CTest's `flight_input_integration` passes desktop key codes through the real
mission handler and simulation. It checks aircraft bank direction, agreement
with joystick direction, release-to-trim, both Ctrl+J toggles, live mixed-control
markers and output pixels in cockpit, outside and chase views. These checks
cover the integration gap left by the earlier isolated key-handler fixtures.

An isolated X11 window check also sends actual desktop key events to `flanker`:
Left and Right produce opposite, correct banks, and Ctrl+J reveals and hides
the live control display. Captures verify the overlay pixels change on toggle
and return to their previous values when hidden. All seven CTest checks pass.

## Flight projection and screen-edge regression

The earlier arranged world/cockpit comparisons shared an incorrect primary-view
setup. They did not verify the live startup projection. Low-altitude playtesting
exposed the resulting sky/terrain mismatch. Live captures from the original SCE
1.5 executable now establish the cockpit, outside and chase projection and its
square pixel aspect. The application uses that setup for both sky and geometry;
instruments, mirrors and TV also use square pixels.

The faithful C++ repository retains the DOS frame comparisons for this work.
Redux does not require pixel parity with DOS: its tests cover projection,
clipping, resizing and visible scene content while allowing graphics changes.

The separate analysis suite reran 174 assembled cockpit frames and 27 outdoor
frames with corrected setup; all indexed pixels match. These are controlled
comparisons, not a claim of complete interactive visual parity.


## Redux resolution and FOV

Redux renders its primary world view into a framebuffer matching the window's
physical pixels, or the explicit `--resolution`. `--fov` sets horizontal FOV;
without it the original vertical FOV stays constant as the aspect ratio changes.
Redux no longer runs the DOS horizon or widget screenshot-hash checks.

The cockpit is a transparent bitmap layer scaled by the scene's focal length.
Its panoramic artwork, instrument bitmaps and TV retain native bitmap detail.
Mirror reflections render at display resolution.
The HUD projects its strokes, boxes, triangles and circular arcs onto that
same focal plane in solid palette colours at display resolution. The video
test measures the bank marks, heading pointer, contact boxes, helmet ring
and all thirteen range arcs.
Palette index zero remains opaque when drawn; transparency is tracked separately.
Menus and the tactical map use a centred, proportional 640×480 layout. Redux
settings and user files use `flanker-redux`, separate from the faithful build.

`redux_video` checks strict option parsing, projection aspect and FOV at ordinary,
odd, portrait, 4K and very wide dimensions, transparent/opaque-black compositing,
and ten complete cockpit/external frames. It also renders steeply pitched views
with a 150-degree FOV to exercise sky heights beyond the original 16-bit range.
The display-dependent test checks framebuffer resizing, fixed-size presentation
and pointer coordinates after resizing.

All 12 CTest checks pass in the GCC build. The high-resolution rendering test
also passes with AddressSanitizer and UndefinedBehaviourSanitizer. Isolated X11
application checks resize the live window to 1379×811, switch cockpit/external
views, open and dismiss the exit menu, and return to the mission editor. Captures
confirm that automatic rendering follows the resized window while a fixed
1920×1080 surface stays at that resolution. Separate captures cover 4K, portrait,
wide fields of view and the Smooth renderer.

## Redux detail distance

The default distance multiplier is 12.0, configurable with `--detail-distance`
and Preferences → Graphics. It scales actor visibility, bitmap/point transitions,
model detail keys, terrain traversal and terrain mesh detail. Geometry and camera
positions do not change. Distance sort keys for models, terrain, smoke and plumes
use the same scale; fixed backdrop priorities remain unchanged.

Smoke ribbons use the camera-space extent of the strip's origin. Blast plumes
have a radius-dependent cutoff and a second limit on the depth of the far
edge. Both effects apply the multiplier to their visibility and sorting depth
while projecting the original geometry. Clouds repeat their original seven
positions per 32.768 km tile across the extended field.

Actor and scenery distances are scaled before their 16-bit sort keys are clamped.
The terrain search walks the populated coarse cells in the map bank. At high
altitude it can reach beyond the former sixteen-cell limit without visiting
empty rows. Focused views retain the full distance to the ground point.

`redux_video` checks corresponding actor decisions at 0.25×, 1×, 2.5×, 6× and 16×,
including cutoffs beyond 32 km, fractional values and rejection of malformed
options. It also draws the same flight state at 1× and 6×. `editor_workflow`
checks the default, selection, Cancel, saving and arbitrary command-line values
in the graphics selector. These are behavior checks, not DOS screenshot parity.
### Preview, external instruments and crash inspection

The Preview dialog now follows the original SU27.EXE preview orbit and palette,
starts stopped, and sorts the catalogue as the native list box does. DOSBox
captures confirmed the initial A-50 view and the original SU27.PCX loading screen.
The loading image is converted to indexed IMG when building the asset bundle.

External views now draw the FSIM 0x44b744 information strip, including the camera
subject's speed, heading, altitude, climb and affiliation. Crash feedback also
switches the keyboard controller, as 0x44be17 does, before retiring the player.
F1 subsequently selects Outside. Escape returns to the editor after a crash.
The Windows edition's absence of an automatic DOS return prompt is retained.

`flight_view_flow` now drives an actual ground collision, checks the initial
crash subject, then exercises numpad orbit through and beyond the native camera
hold period. This exposed a missing startup call to 0x41c8c0: every airport's
approach record must be initialized before runway explosion damage can use it.
All six records are now prepared during runtime initialization.

Validation: all twelve CTest checks pass under GCC, including the new crash
sequence. The curated bundle reproduces all 1,994 files from SCE 1.5. A private
Xvfb game run also checks external flight, a ground impact, orbit and Escape.


### Redux crash inspection and ground shadows

Redux holds the initial crash framing for three seconds and pulls back over the
next three. It keeps the wreck as the camera subject rather than automatically
cycling away. Numpad rotation remains available, and manual zoom takes precedence
over the pullback. After six seconds a single return-to-editor prompt appears;
No resumes inspection without a later automatic return. Escape returns directly.
The external information strip scales to remain readable at larger resolutions.

Ground shadows now respect visible solid surfaces in both Flat and Smooth.
Terrain, the horizon's ground bands and model surfaces on the ground plane accept
shadows; visible buildings, aircraft and vehicles mask them. A per-draw receiver
mask in software and a stencil attachment in OpenGL preserve the existing painter
order and leave ordinary shadows visible on runways and surrounding ground.

The regression includes synthetic overlapping ground/solid/shadow primitives in
both backends and an actual airfield capture (airport 0x463488, orbit yaw 2048,
pitch 1000, distance factor 512). Before/after inspection confirms that the fuel
tanks remain visible where the ground shadow formerly covered them. Captures are
local work products in the analysis repository's `work/flight-ui/`, not bundled.
The live Xvfb check also declines the crash prompt, continues orbiting and returns
with Escape. `flight_view_flow` checks inspection beyond the original death timer
and persistence of manual zoom.


### Extended-distance sea horizon

The original sky routine (FSIM 0x42d9a0) lowers its background horizon by
`sqrt(camera altitude in metres) / 1500`, while terrain geometry remains on a
flat plane. Redux's extended terrain visibility exposes distant coastline above
that lowered boundary, leaving a strip of sky underneath hills. It also becomes
visible at tower height; crashing merely changes the camera angle that exposes it.

Redux now places the sky/sea boundary at the geometric horizon shared by the
terrain. The original altitude-dependent sea colour bands remain. The faithful
C++ version retains the original background calculation.

`redux_video` checks independent camera rays at 20 m and 2,500 m, with level and
banked cameras, two fields of view and three framebuffer sizes. The check fails
with the former background calculation. `opengl_scene` also checks smooth
rendering at tower and flight heights, including banked 4K views. Local tower and
chase comparison captures are kept in the analysis work directory under
`work/horizon-gap/`.


### Ground-detail range

The two innermost terrain traversal levels only generate the small ground-detail
marks. Redux now keeps their original distance limits instead of multiplying them
by the scenery/detail-distance setting. Terrain geometry and model visibility
still use the configured multiplier, and the existing Ground Detail toggle still
controls whether the marks are drawn.

`redux_video` compares the complete emitted mark sets at 1×, 6×, 12× and 16× for
low-altitude and banked airborne views, and separately verifies that distant
scenery still expands. Before the fix, the 12× low-altitude fixture submitted
5,525 marks instead of 28; the 1,000 m fixture submitted 4,528 instead of one.
The corrected views retain the same marks as 1×. Both drawing backends consume
these commands. Local before/after captures are under `work/ground-detail/` in
the analysis repository.

### Close-scenery projection

A close view of `otbojnik` reproduced `original fast projection overflow` at
640x480. The fast path's distance check can admit vertices behind the near plane
or with screen coordinates outside its signed 16-bit range. Projection now
restarts the complete vertex batch in homogeneous coordinates in either case,
and the caller clips its polygons before drawing. Safe fast projections retain
their original arithmetic.

`near_projection` exercises 6,720 blast-deflector, fence and Su-25 poses at
640x480 and 3840x2160 with 90-, 60- and 30-degree fields of view, including
30 near-plane raster draws. Core regressions cover zero/negative depth, screen
coordinate overflow, a late invalid vertex after valid vertices, and retention
of the visible polygon. All thirteen CTest checks pass in C++, including the
unchanged 27 native horizon frame hashes and the crash-camera sequence.

The fix is merged into Redux. Its thirteen CTest checks also pass, including
`near_projection`, the arbitrary-resolution video checks, OpenGL rendering and
the crash-camera sequence. Both local game executables were rebuilt with GCC.

### Redux mirror rendering cost

Each visible mirror renders its own reflected scene. The original glass masks
measure 338×73, 131×297 and 130×296 pixels. Redux maps those masks onto the
cockpit artwork and renders the reflections at one sample per display pixel.
In the 1920×1440 runway captures at the default field of view, the three
projection rectangles measured 1012×219, 392×889 and 389×886 pixels.
Partly visible glass keeps the full mirror's field of view. At scaled
resolutions the render buffer covers only the on-screen part of its rectangle.
A mirror with no visible glass skips the scene draw.

Mirrors use one quarter of the main detail distance, with the original 1×
range as a floor unless the main view itself is set below 1×. The 12× gameplay
default gives mirrors 3× detail distance.

Callgrind identified substantial allocation overhead alongside traversal, model
projection and rasterization. Queued terrain/effect drawing commands now move
into the final command list instead of copying their vertex arrays. Known-size
polygon and model-coordinate arrays reserve their storage once. Before changing
mirror detail, both 4K benchmark captures remained byte-for-byte identical after
these allocation changes.

The original detail-distance benchmark used native-sized mirrors in a GCC
Release software build at 12× detail. It used fixed mission states and the
median of six warm draws per mirror.

| Scene | Three mirrors before | Three mirrors after | Commands before → after |
| --- | ---: | ---: | ---: |
| `t_ftoff.mis` | 14.60 ms | 3.89 ms | 18,355 → 3,971 |
| `t_freef.mis` | 10.72 ms | 2.09 ms | 9,585 → 1,794 |

These are mirror CPU costs, not GPU timings or total frame rates. The takeoff
profile fell from 307 million to 82 million instructions for three iterations
of all three mirrors. Timings, profiler output, benchmark source and 4K captures
are local intermediates under `work/mirror-performance/` in the analysis repo.

All thirteen CTest checks pass. `redux_video` adds the range boundary cases and
150 comparisons between mirror visibility and the pixels actually copied by its
mask, including rounded corners and one-pixel intersections. Existing panoramic
cockpit and OpenGL mirror/TV checks also pass. Both 4K cockpit comparisons were
inspected after the range reduction.

The display-resolution tests compare a one-pixel checkerboard against the
original glass masks at 3×, 1.375× and 0.625× cockpit scale. Flat and Smooth
also compare a clipped reflection with the same area of the full render,
including its dither pattern and reflected geometry. At native size all 1,200
reference cases match the original camera, reflected pose and masked image.

On the left, right and centre runway views in `t_ftoff.mis` at 1920×1440
and 12× detail, Flat took an additional 0.7–0.9 ms per frame. Smooth took
6–15 ms less per frame on the same machine using Mesa software OpenGL.
These are whole-frame timings from two runs per build in alternating order,
with seven warm draws per view per run.

### Supplied demo recordings

The curated bundle now includes the 118 `.trk` files distributed with SCE 1.5:
22 main demonstration/training flights and 96 bonus recordings. Mission and
recording extensions are both listed in the Open dialog, with the existing demo
filter selecting files containing recorded inputs. Run/Start selects playback
for a recording. Opening a track preserves its initial format, weather, seed and
input stream; the earlier unconditional live-mission preparation discarded that
stream. New user recordings use `.trk`; older `.mis` recordings remain readable.

The existing `--replay FILE` option accepts a bundled filename such as
`aeros_s.trk`, a path relative to the bundled mission folder, or an external file.
A private Xvfb run launched `--replay AEROS_S.TRK` from outside the game directory
and captured the flight cockpit. The converter reproduces all 2,112 selected
resource files, with no changes to previously bundled resource bytes.

All 115 intact `.trk` recordings play through to their exact end ticks in C++.
The three remaining source files, `ME73S27.TRK`, `SPD_REC.TRK` and `WES'S.TRK`,
are truncated. Their bytes are preserved, and the editor validates the input
stream before entering playback so it can display a normal file-format error.

The full replay sweep exposed two additional lifetime/input cases: the smoke
switch could retain a handle after its trail expired, and a target-view key
could arrive before a delayed launch had any followed aircraft. Destruction
now clears the smoke handles; target selection waits for a valid subject.

All sixteen CTest checks pass. Browser tests check both extensions, the demo
filter and briefing, byte-identical track state through constructor/Open/Run,
Play dispatch and rejection of all three truncated files. CTest includes full
solo-aerobatic and smoke-toggle replays plus a bounded campaign replay through
the pre-launch target-view input. The complete two-hour campaign tracks are
checked separately from CI. Sweep results and window captures are local under
`work/supplied-recordings/` in the analysis repository.

The merge into Redux passes all sixteen CTest checks as well. Private window
runs also launch the main landing demo in Smooth at 1280×720, and a bonus track
using a bundled relative path containing a space in Flat. Both produce flight
views and exit normally. The same converter verifies Redux's 2,112-file bundle.

### OpenGL CI test workload

The Linux job for `8eb67cc` timed out `opengl_scene` at 30.02 seconds. The test
had repeated its complete seven-position/three-background ground-detail matrix
at 4K, converting and comparing both full framebuffers for each tiny batch of
marks. It also rendered all 64 intermediate orbit frames from an interactive
crash reproduction. These checks run in Debug with Mesa software rendering in CI.

The complete matrix remains at native and mirror sizes, with one additional 4K
case for the large-stride/off-screen-sample path: 43 full-image comparisons.
The interpolation test counts colours inside the triangle instead of inserting
the entire background into a set. Vsync is disabled for this test. Orbit coverage
renders the offending pose (eleven left steps) and a following right step, with
an assertion that the first pose includes an off-screen ground sample. The test
flushes its existing progress output so a failure retains useful context.

The 30-second test timeout is unchanged. Locally, with GCC Debug, two CPUs and
Mesa software rendering (`LP_NUM_THREADS=2`), the revised C++ test passes in
5.18 seconds; Release passes in 0.77 seconds. Debug builds, profiler timings and
CI log excerpts are local intermediates under `work/opengl-ci/` in the analysis
repository. Native image transfer, interpolation, painter ordering, clipped
marks, subview copies, cockpit/TV modes and presentation checks are retained.

Redux retains the four native-size altitude/bank horizon combinations and one
banked 4K horizon case, instead of repeating all combinations at 4K. Its shadow,
mirror/TV, odd-window-size and pointer-mapping checks remain in the test. In the
same two-CPU GCC Debug/Mesa setup, the profiled workload falls from 31.4 to
7.7 seconds; the actual CTest executable passes in 7.86 seconds. Release passes
in 1.21 seconds. The ground-detail section falls from 19.2 to 1.8 seconds and
the orbit section from 4.5 to 0.2 seconds. The test keeps its 30-second timeout.

## 4K Flat rendering and screen-size model detail

The flat-renderer timing runs below used `--renderer flat`. New installations
start with Smooth shading, 12× detail distance and rear-view mirrors enabled.
Saved graphics preferences take precedence.

The software rasteriser retains its inclusive edges, stable edge ordering and
four/eight-pixel stipple phase, including odd framebuffer strides. Active edges
use stable insertion sorting; opaque stipples and masked bitmap runs use bulk
writes. Upscaled indexed cockpit layers merge repeated source pixels into spans.
Unbounded instruments draw directly into the cockpit layer instead of copying
the whole layer into and out of a temporary surface for each group. Clipped
instruments retain the cropped path. Display conversion uses a separate indexed
lookup loop and reuses its output allocation between frames.

Model LOD uses the existing authored levels with a pixel-density budget of
`max(1, 2*focal_pixels/native_focal_pixels)`, capped by the requested detail range.
The native reference is the original 640×480, 60° projection. Camera depth
compensates for larger apparent sizes at wide-FOV edges. Resolution and zoom
therefore retain more detail, while extending visibility alone need not keep
subpixel surfaces. Original distance keys still govern visibility, light sizes,
shadows and painter ordering. An otherwise visible model keeps its coarsest
level when the pixel budget is exceeded; screen-size LOD does not discard it.

Measurements below use GCC 15 Release on a Xeon E5-2699A v4, at 3840×2160 and
12× detail, with mirrors enabled. Each supplied mission advances eight simulation
steps and is then held still for seventeen rendered frames; the first is a
warm-up. CPU times combine the median view-construction and colour-conversion
measurements. They exclude simulation stepping, texture upload, window
presentation and vsync, so these are not gameplay FPS figures.

| View | Before (ms) | After (ms) | Speedup |
| --- | ---: | ---: | ---: |
| Take-off cockpit, 90° | 80.8 | 23.0 | 3.5× |
| Take-off cockpit, 120° | 101.6 | 25.1 | 4.0× |
| Take-off external, 90° | 51.9 | 19.0 | 2.7× |
| Take-off external, 120° | 51.8 | 17.1 | 3.0× |
| Free flight cockpit, 90° | 87.1 | 29.1 | 3.0× |
| Free flight cockpit, 120° | 108.8 | 34.0 | 3.2× |
| Free flight external, 90° | 55.1 | 23.5 | 2.3× |
| Free flight external, 120° | 57.9 | 24.9 | 2.3× |

A separate busy-city Flat fixture at 120° emits 27,990 commands instead of
39,066, with the same 19,653 queued items. Across six 4K airfield/coast/city
captures at 90°/120° and eight complete cockpit/external captures, model LOD
changes fewer than 0.159% of pixels. The raster/submission changes
before enabling pixel LOD matched all twelve Flat/Smooth scenery captures
byte-for-byte. Eight complete Flat captures also matched byte-for-byte after
the overlay, instrument-copy and display-conversion changes were isolated from
the LOD adjustment.

Private differential checks compare 48 patterned polygon cases and 63 fractional
scaling/transparency cases with the previous rasteriser. Permanent core checks
retain eight patterned-image hashes and twelve scaling/bitmap/colour-layer
hashes from that reference, plus presentation-buffer resizing and reuse.
Video checks cover near-model detail, zoom/resolution changes, wide-FOV edges,
actor visibility keys and retention of a simpler aircraft model.
All sixteen Release and Debug CTest checks pass; the final Debug suite takes
5.78 seconds locally. Raster and core-regression sources also pass targeted
ASan/UBSan checks. The CI timeout and workload limits are unchanged.

The earlier Smooth optimisation batches its indexed sample pass and avoids
redundant OpenGL state changes; its full-colour scenery comparisons are also
pixel-identical before the LOD change. Smooth still performs CPU indexed drawing
and a full image readback for compositing. Its Mesa software-OpenGL timings are
not a hardware-GPU comparison. Benchmark sources, profiles, logs and captures
remain local under `work/busy-rendering/` in the analysis repository.

## Legacy demo camera timing and taking control

Sweep 2 exposed a presentation integration error: the R-77 drawing position
updated at 16 Hz while its chase controller advanced on the 128 Hz clock.
Within one coarse tick the displayed follow distance cycled between roughly
2 and 67 metres. This exceeds fixed-point rounding by several orders of
magnitude. The original compatibility timer (0x42adf2, 0x416b9a–0x416c16) uses
a coarse camera clock with the same capped, 20 ms render-time extrapolation
for the camera and subject. That timing is now connected to legacy recordings.

The original chase target (0x42d050) obtains a simulation pose through virtual
slot +0x48: ordinary actors return +0x13 (0x4017e0), and the player returns
+0x21c (0x4080a0). The C++ controller had used the extrapolated drawing pose
at +0x31. Its final fractional-frame velocity also needs the aircraft getter
(+0x9b), rather than every actor's base velocity (+0x95). Both are corrected.
The earlier synthetic camera comparisons supplied identical simulated/drawing
poses and a common velocity getter, leaving those distinctions untested.

Twenty-four consecutive R-77 camera transitions captured from Sweep 2 now
match the original x86 controller byte-for-byte, including nonzero
extrapolation. All 16,000 retained camera/tower/clock comparisons still pass.
The existing view-flow test adds 148 actual R-77 chase samples and requires an
identical relative camera/subject position within each coarse tick.

Escape during playback follows 0x43827e: the original asks “Do you want to take
control?” (0x424380, text at 0x464170). Yes closes playback through 0x437de0;
No resumes the demo. The portable frontend now presents that question instead
of the ordinary interrupt dialog. Ctrl+Q retains the interrupt menu. Takeover
keeps the world, clock, camera, controls, terrain and recorded physics version.
Network recordings are excluded. A new FM15 input stream cannot describe the
already-played legacy segment, so recording export is disabled after takeover;
tactical situation saving remains available.

Regression checks exercise the prompt request, declining/resuming, takeover
continuity, preserved throttle/version, live steering and tactical saving.
A private Xvfb application test presses Escape/No, then Escape/Yes, checks the
recording/paused window-title transitions, and closes cleanly. All sixteen
CTest checks pass. Captures, exact state dumps and diagnostic programs are local
intermediates under `work/sweep-visuals/` in the analysis repository.

## Wide-FOV runway visibility

Sweep 1 loses the runway near 9.9 seconds at 120° FOV. The coarse tile's centre
moves behind the low camera; the original frustum-sphere test uses a fixed
1.5-radius side-plane extent, which is conservative at the original FOV but
too small at wide angles. It rejects the runway's entire parent tile before
projection. The same camera matrices retain the runway at 640×480/60° in both
the reconstructed renderer and the original x86 software renderer.

Redux precomputes each side-plane support as `max(1.5, hypot(1, scale_z/scale_axis))`
and rounds the radius product upwards. The original 1.5-radius calculation is
retained where it is sufficient. This changes neither polygon projection nor
painter ordering. Four captured Sweep 1 poses, crossing the cell boundary at
runway height, retain grey runway coverage at three sample points each at
3840×2160 and 60°, 120° and 150° FOV. These cases are in the existing video test.

All sixteen Release checks pass. The affected Redux Debug video and view-flow
checks pass in 7.06 and 3.54 seconds, respectively. The twelve-view runway
fixture fails with the previous culling code at 120°/150° and passes with the
corrected bounds. An isolated X11 application check confirms both takeover
choices at a fixed high resolution. No generated frames or diagnostic tools
are included in the repository.
