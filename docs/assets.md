# Bundled resources

The application ships with Su-27 Flanker Squadron Commander's Edition 1.5
resources and a small separate bundle for the September 1995 DOS showcase.
It reads `assets` beside its executable. There is no installation
picker, remembered installation path, environment override or `--data-dir`
option. Launching from another directory or through a shortcut uses the same
bundle. User missions, saves, recordings and settings remain in the user's
normal application directories.

## What is included

- Unpacked models, terrain and cockpit resources, including fonts and sound.
- The five cockpit panels used by the flight renderer.
- The flight and editor data tables, with their original integer values and
  zero-initialised state preserved.
- The tactical-map palette as RGB bytes, extracted from instruction operands
  during conversion.
- The original editor dialogs, menus, accelerators, strings, toolbar/button
  artwork and object-encyclopedia text.
- All 208 supplied missions and 118 `.trk` demo recordings, including the bonus
  collection and recordings embedded in mission files.

The `terrain_legacy` resources come from SCE's own MAP0 library. They support
older recordings already understood by that edition; they are not data selected
from another installation.

Models, maps, indexed images, bitmap fonts, samples and missions retain their
individual member formats. Converting indexed artwork to RGB or floating-point
geometry would change palette and fixed-point behaviour unnecessarily. The
original BSGLIB containers and Windows executable readers have been removed
from the runtime. Only the network protocol's CRC routine remains.

`tables/*.tbl` contains the `.rdata` and `.data` sections, without executable
code, imports, relocations or Windows UI resources. The eight-byte magic is
`SCE15T01`, followed by a little-endian uint32 section count. Each section has
three uint32 fields (original address, in-memory extent, stored byte count),
then its stored bytes. Bytes beyond the stored count are zero. The old addresses
are lookup keys used by the recovered simulation, never native pointers.

The `rls` dish and the counter-rotating propellers on `tu95`, `tu142` and
`tu95c` use the animation commands from DOS 1.1. SCE 1.5 kept the angle
indices but changed seven rotation commands to fixed angles. The converter
restores those seven command words in the 1.5 models. The Tu-95C shares
its propeller assembly with the Tu-95.

The Tarantul-2 (`katersm4.ssh`) has the same railing and mast geometry in DOS
1.1 and SCE 1.5. SCE painted those panels solid. Redux restores the DOS outlines,
colours and transparent fill patterns on 14 railing panels and 23 mast panels.

The SCE F-15 lists only the near-side fuselage stores in its four views
from above. Redux adds the opposite pair to each of those draw lists,
before the far half of the fuselage so the airframe can occlude them.

Four supplied HMASP bonus missions had accidental LF-to-CRLF conversion applied
to their binary data. Conversion reverses that damage for the four known source
hashes, checks the exact inverse, and records both hashes. The original media is
never modified.

Three bonus tracks (`ME73S27.TRK`, `SPD_REC.TRK` and `WES'S.TRK`) have truncated
input streams on the source disc. Their original bytes are retained. The editor
reports a recording-format error if Play is selected for one of them. The other
115 tracks have complete input streams; all 22 main teaching/demo tracks are
intact.

## Reproducing the bundle

`assets/manifest.json` records the source, operation, size and SHA-256 for each
resource. `assets/files.sha256` is the build and packaging inventory. Binary
Git attributes preserve the mission and resource bytes on every platform.

The DOS demo supplies `DAY.PAL` in `FS.LBB`. It holds 256 RGB entries after
an 18-byte header. The executable also holds the 53 × 36 monochrome sun
bitmap at `0x55bfc`. The Windows demo supplies a separate set of 16
time-of-day colour records in its own `FS.LBB`. DOS 1.1 and Windows SCE
1.5 share the same 16 retail records.

The standalone converter needs Python 3, with no extra packages:

```sh
python3 scripts/build_assets.py /path/to/clean-sce-1.5 /tmp/flanker-assets --dos-demo-installation /path/to/dos-demo --windows-demo-installation /path/to/windows-demo
python3 scripts/build_assets.py /path/to/clean-sce-1.5 assets --dos-demo-installation /path/to/dos-demo --windows-demo-installation /path/to/windows-demo --check
```

It checks the source library and executable hashes, validates member CRCs, and
writes only the listed resources into a fresh directory. An existing output is
accepted only when every file is identical; it is never silently overwritten.
Python and the source installation are development inputs, not player or CI
requirements.

CMake copies the inventoried files beside the built executable. Installation
uses the same list. Packaging checks the inventory against the source revision,
verifies every resource hash and rejects any additional staged file. It does
not copy an installation tree or the repository wholesale.

```sh
./build/flanker --check-data
./build/flanker_data_check assets
ctest --test-dir build --output-on-failure
```

The comparison tools now take the bundled `assets` directory where older
commands used an installation path. Original-code fixture capture remains in
the separate analysis project. The reconstruction itself has one resource
loader; the demo additions are selected only by the demo options.

Before switching loaders, we captured a cockpit view, an external view and a
320-tick flight trace from the installation-backed build. Both image pairs
(including their indexed pixels) and the flight results match the bundled GCC
build exactly. A relocated Linux release also opens the mission browser and
flies in both renderers from an unrelated working directory. Packaging rejects
extra files and altered resource bytes.

## Editor interface resources

`editor/ui.bin` contains converted SCE dialog templates, menu trees, strings,
bitmap artwork and accelerator records (`SCEGUI01`). The converter is
`scripts/editor_resources.py`; no Windows resource APIs are needed at runtime.
`editor/tech.dat` is the original encyclopedia text, indexed by model number.

The Windows dialog templates name MS Sans Serif, but the DOS editor draws
with `FONT6X8.FNT`, also present in the definitive SCE cockpit archive. Our
frontend uses that original font. `scripts/build_dialog_font.py` embeds
`assets/cockpit/font6x8.fnt` in the checked-in glyph table; regeneration uses
only Python's standard library. Normal builds need neither Python nor system
fonts. The former Liberation Sans substitute and its associated files have
been removed.

## September 1995 DOS showcase

`demo_dos/` contains `DEMO.MIS`, its raw input stream, the 170 unpacked members
of its map library, and converted numerical tables. The converter checks the
exact source hashes before extraction. It adds about 250 KiB; no DOS executable
or installation media is included.

`flight.bin` starts with `D95FLM01`, followed by 8 × 5 thrust coefficients,
13 × 7 aerodynamic coefficients, and 12 control-surface force coefficients,
all little-endian signed 32-bit integers. `world.bin` starts with `D95WRL01`,
a uint32 entry count, then address/length/data entries translating the demo's
missile tables into the runtime layout. These addresses are data keys.

The dedicated launcher supplies the demo executable's built-in `l3 t2` options,
player selection, skill levels, clock and random seed. `--flight-model dos-demo`
selects only player dynamics; the demo's world and weapon changes belong to
`--demo-dos`.

## October 1995 Windows showcase

`demo_win/palette.rgb` holds the 236 RGB entries installed in Windows palette
slots 10 through 245. The October game uploads this table from `SU27.EXE` at
0x460bc8. The clock still drives the scene lighting and palette effects.

`demo_win/world.bin` contains the original Windows demo’s game object and
motion data, including the surface search intervals, mount reload times and
the R-77 used in the eight-minute sequence. It uses the same entry format
as the September table, with the signature `W95WRL01`.
The converter matches object and model names across the two installations
and checks the October executable and `SHPLIB.LBB` hashes before extraction.
`--demo-win` loads these tables alongside the October input recording.
