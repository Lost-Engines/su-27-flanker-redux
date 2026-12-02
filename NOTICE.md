# Credits and licences

The reconstruction uses [GLFW](https://www.glfw.org/) for windows, input and
OpenGL contexts, [miniaudio](https://miniaud.io/) for audio output and
Boost.Program_options for command-line parsing.
`cmake/dependencies.cmake` records the pinned source commits and archive hashes.
Their original notices accompany the runtime packages under `licenses/`.

GLFW is distributed under its zlib/libpng licence. Miniaudio offers a choice of
public-domain dedication and MIT No Attribution; its complete notice is retained.
Boost.Program_options is distributed under the Boost Software License 1.0.

The terrain code uses VoxelStorm and Armchair Software's vector mathematics library, [VectorStorm](vectorstorm/).

Su-27 Flanker was developed by Eagle Dynamics. The bundled game content comes
from Squadron Commander's Edition 1.5, including its supplied community bonus
missions. Original mission briefings and author credits are retained. The resource manifest records the
source and conversion of each bundled file; see [resource preparation](docs/assets.md).

The optional MiG-29 conversion recreates Vladimir Kazakov's community patch
for Flanker 1.5. His readme also credits Roman Ponomarenko (Romanoid), Alex
Soldatenkov and Sergey Burladyan.

The portable dialog font is derived from Liberation Sans. The font's SIL Open
Font License and attribution are in `third_party/dialog_font/NOTICE.txt` and
are included in runtime packages as `assets/editor/font-notice.txt`. This notice
applies to the font only.
