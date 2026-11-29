#!/usr/bin/env python3
"""Extract SCE 1.5 resources and both 1995 showcases from their original installations.

This is a development tool. The generated assets are checked in and included in
normal builds, so neither Python nor an original installation is needed to play.
"""
from __future__ import annotations
import argparse
from editor_resources import convert as editor_resources
from demo_assets import collect as demo_assets
import binascii
import hashlib
import json
import shutil
import struct
import tempfile
from pathlib import Path

SOURCE_HASHES = {'SU27.PCX': '0d129f33a795d983319e09a080eef6081a5eb38324287ac2f0a05b3951b85ba7',
 'FSIM.LBB': 'bb4725ce7e5a9a170a430bb5e9d46b3f7764bd412ec414fe1053957c6446d01a',
 'TECH.DAT': '4ca68590d0b42512f2c727844d63a18a8c8d5332c5dc0b076804e7df77e8d14a',
 'SU27.EXE': '2a2b35a5c9c543aeb818926e4c4d9dff4deb92efa82d36f2cf31e7509747341f',
 'SHPLIB.LBB': 'e516bcc40a2e53ff02dcad2ba1cb91f10f3813b29e7cde9636cc047e68aafc93',
 'MAP.LBB': '8cf70517145d3b7aaa6a4c24763dc6ee6840740db7ec01d27b6d368e94c589ca',
 'MAP0.LBB': 'b35f0d766d18ff56b5bb47f60924a7ae8fff866278ccb0bd68f826d7f1219518',
 'FS.LBB': '06cb04e99398dd71e3826f6952baf49e0d61adda79c008a85b429fb2c48ff171',
 'SW00.IMG': 'b8ecc91d2c1c53f17d89d6ff0425e804e4c6996d3a54987b04e83a50635d8f02',
 'SW01.IMG': '43715cc656ee9796f548e3656f261b321ece65637341aac0c3cdd5338e2caece',
 'SW02.IMG': 'b02a1b0ccb64ecceb3cc3cd63f96f172f56fbb8a1f390ea08933f78dcf9f2da5',
 'SW03.IMG': '6ba84c42eb9c7f7fdccca0747bd41a5179b27ef09878e663c7cb896453ed1857',
 'SW04.IMG': 'b9a9fde6e6f5212f6941eb8f92b7dd4c457f911739689c66b68a50462eecbcd0'}
REPAIR_NEWLINES = {
    '18235b9ed1833d9256c9a8bcdbbcec205a88759a45e3c95f6e66106308286e76',
    '13c60065b25e988d48765a04b8da00a27e16f21361b710836e60d1035c88c1c2',
    'eeade49b959ea33a9cd18e84b6e7b3bb1bafab4b70da6152743cc8c08434190f',
    '639a9437e66e9f186dddae8df955d5a4d69c9ba34f0dd4dd1d4823d531072359',
}
# Word offsets within the unpacked 1.5 models. DOS 1.1 and Windows 1.2
# use a shared animation angle at these mounts. The first propeller runs
# backwards relative to the second; the Tu-95C has the same propeller node.
def propeller_clocks(offset):
    return [(offset, 0x000a, 0xff01, 0x810a), (offset + 17, 0x000a, 0xff02, 0x010a)]

MODEL_CLOCKS = {
    'rls.ssh': [(0x0278, 0x001a, 0xff04, 0x011a)],
    'tu95.ssh': propeller_clocks(0x17eb),
    'tu95c.ssh': propeller_clocks(0x17eb),
    'tu142.ssh': propeller_clocks(0x16ee),
}

def restore_model_clocks(content, commands):
    result = bytearray(content)
    for offset, original, argument, restored in commands:
        if struct.unpack_from('<HH', result, offset) != (original, argument):
            raise ValueError(f'unexpected model rotation command at {offset:#x}')
        struct.pack_into('<H', result, offset, restored)
    return bytes(result)

def restore_tarantul_railings(content):
    # In DOS 1.1 these same vertices form two-sided, outlined screens. The
    # SCE face records have room for the DOS material without moving a pointer.
    result = bytearray(content)

    def pointer(offset):
        return struct.unpack_from('<H', content, offset)[0] - 4

    def paint(node, faces, original, ink, pattern):
        table = pointer(node + 19)
        for index in faces:
            face = pointer(table + 2 + 2 * index)
            if content[face] != 2 or struct.unpack_from('<HH', content, face + 5) != (original, 0xffff):
                raise ValueError(f'unexpected Tarantul material on node {node:#x}, face {index}')
            result[face] = 3
            struct.pack_into('<4H', result, face + 5, ink, 0xffff, ink, pattern)

    paint(0, range(58, 61), 0x490f, 8, 3)          # Hull railings
    paint(0x1053, range(135, 146), 0x490f, 8, 3)   # Superstructure railings
    for faces in (range(2, 4), range(6, 10), range(14, 22), range(25, 31)):
        paint(0x553a, faces, 0x4d0f, 7, 3)         # Mast lattice
    paint(0x553a, range(22, 25), 0x4000, 0, 7)    # Mast crossbars
    return bytes(result)

def complete_f15_store_orders(content):
    # The upper octants list the two near fuselage stores and skip their twins.
    # SSH surface indices 37/38 are the forward pair, 39/40 the aft pair.
    result = bytearray(content)
    word = struct.Struct('<H')
    table = word.unpack_from(content, 21)[0] - 4
    for i in range(word.unpack_from(content, table)[0]):
        entry = table + 2 + 8 * i
        _, above, side, pointer = struct.unpack_from('<3hH', content, entry)
        if above <= 0:
            continue
        far_half, twins = (16, {38: 37, 40: 39}) if side > 0 else (15, {37: 38, 39: 40})
        offset = pointer - 4
        count, = word.unpack_from(content, offset)
        order = list(struct.unpack_from(f'<{count}H', content, offset + 2))
        far_stores = [twins[index] for index in order if index in twins]
        if sorted(far_stores) != sorted(twins.values()) or any(index in order for index in far_stores):
            raise ValueError('unexpected F-15 fuselage store order')
        # Mirror the near pair's fore/aft order, then let the far body cover it.
        insert = order.index(far_half)
        order[insert:insert] = far_stores
        # Append the longer list so every other SSH pointer keeps its address.
        word.pack_into(result, entry + 6, len(result) + 4)
        result.extend(struct.pack(f'<{len(order) + 1}H', len(order), *order))
    return bytes(result)

# RGB immediates in FSIM.LBB's map-palette constructor at 0x434e50.
MAP_COLOUR_OFFSETS = (
    0xcf6,0xcfb,0xd00,0xcf6,0xcfb,0xd00,0xcf6,0xcfb,0xd00,0xcf6,0xcfb,0xd00,
    0xcf6,0xcfb,0xd00,0xcf6,0xcfb,0xd00,0xcf6,0xcfb,0xd00,0xd9e,0xda6,0xdae,
    0xdb6,0xdbe,0xdc6,0xdce,0xdd6,0xdde,0xde6,0xdee,0xe00,0xdf6,0xdfe,0xe00,
    0xe20,0xe28,0xe30,0x0,0xe38,0xe40,0xe48,0xe50,0xe58,0xe60,0xe68,0xe70,
    0xe78,0xea2,0xe80,0xe88,0xe90,0xe98,0xea0,0xeb4,0xf4e,0xebc,0xec4,0xecc,
    0xed4,0xedc,0xee4,0xeec,0xef4,0xefc,0xf04,0xf0c,0xf14,0xf1c,0xf24,0xf2c,
    0xf34,0xf3c,0xf44,0xf4c,0xf6e,0xf76,0xf7e,0xf4e,0xea2,0xf86,0xf8e,0xf96,
    0xf9e,0xfb4,0xfd8,0xfee,0xf4e,0xea2,0xff6,0xf4e,0xea2,0x0,0x0,0x0,
    0xffe,0xf4e,0xea2,0x1006,0x100e,0x1016,0x1038,0x1040,0x1048,0x1018,0x1018,0x1018,
    0x1050,0x1058,0x1060,0x1071,0x1068,0x1071,0x10cc,0x108a,0x10cc,0x10e6,0x1092,0x10e6,
    0x109a,0x10a2,0x10aa,0x10b2,0x10ba,0x10c2,0x10ca,0xea2,0x1106,0x110e,0xea2,0x1116,
    0x111e,0x1126,0x112e,0x1136,0x113e,0x1146,0x114e,0x1156,0x115e,0x1166,0x116e,0x1176,
    0x117e,0x1186,0x118e,0x1196,0x119e,0x11a6,0x11ae,0x11b6,0x11be,0x11c6,0x11ce,0xcf6,
    0x11d6,0x11de,0x11e6,0x11ee,0x11f6,0x11fe,0x1206,0x120e,0x1216,0x121e,0x1226,0x122e,
    0x1236,0x123e,0x1246,0x124e,0x125d,0x1265,0x126d,0x1275,0x127d,0x1285,0x128d,0x12a1,
    0x12b7,0x0,0x12bf,0x128f,0x12c7,0x128f,0x12cf,0x12d7,0x12df,0x12e7,0x12ef,0x12f7,
    0x12ff,0x1307,0x130f,0x0,0x1317,0x131f,0x1327,0x132f,0x1337,0x134d,0x1355,0x135d,
    0x0,0x1365,0x136d,0x1375,0x137d,0x1385,0x0,0x138d,0x1395,0x139d,0x13a5,0x13ad,
    0x13b5,0x13bd,0x13c5,0x13cd,0x13d5,0x13dd,0x13e5,0x13ed,0x13f5,0x13fd,0x1413,0x141b,
)
KEY = b''.join(struct.pack('<H', binascii.crc_hqx(bytes([i]), 0)) for i in range(256))


def sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def xor(data: bytes) -> bytes:
    return bytes(v ^ KEY[i % len(KEY)] for i, v in enumerate(data))


def members(data: bytes):
    header = xor(data[:12])
    if len(header) != 12 or header[:10] != b'BSGLIB2.00':
        raise ValueError('expected the SCE 1.5 BSGLIB 2.00 archive')
    count = struct.unpack_from('<H', header, 10)[0]
    end = 12 + count * 24
    if end > len(data):
        raise ValueError('truncated archive directory')
    directory = xor(data[12:end])
    seen, spans = set(), []
    for name, size, stored, crc, offset in struct.iter_unpack('<14sHHHI', directory):
        name = name.split(b'\0', 1)[0].decode('ascii').lower()
        if not name or name in ('.', '..') or any(c in name for c in '/\\:'):
            raise ValueError('unsafe archive member')
        if name in seen or size != stored or offset < end or offset + size > len(data):
            raise ValueError('invalid archive entry')
        seen.add(name)
        content = data[offset:offset + size]
        if binascii.crc_hqx(content, 0) != crc:
            raise ValueError(f'archive checksum mismatch: {name}')
        spans.append((offset, offset + size))
        yield name, content
    spans.sort()
    if any(b[0] < a[1] for a, b in zip(spans, spans[1:])):
        raise ValueError('overlapping archive members')


def sections(data: bytes):
    if data[:2] != b'MZ':
        raise ValueError('expected PE32 source')
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    if data[pe:pe + 4] != b'PE\0\0':
        raise ValueError('expected PE32 signature')
    count = struct.unpack_from('<H', data, pe + 6)[0]
    optional = struct.unpack_from('<H', data, pe + 20)[0]
    base = struct.unpack_from('<I', data, pe + 52)[0]
    result = []
    for i in range(count):
        at = pe + 24 + optional + 40 * i
        name = data[at:at + 8].rstrip(b'\0').decode('ascii')
        virtual, address, stored, offset = struct.unpack_from('<4I', data, at + 8)
        flags = struct.unpack_from('<I', data, at + 36)[0]
        if offset + stored > len(data):
            raise ValueError('truncated PE section')
        result.append((name, base + address, max(virtual, stored), data[offset:offset + stored], flags))
    return result


def tables(data: bytes) -> bytes:
    selected = [s for s in sections(data) if s[0] in ('.rdata', '.data')]
    if len(selected) != 2 or any(s[4] & 0x20000000 for s in selected):
        raise ValueError('expected two non-executable table sections')
    out = bytearray(b'SCE15T01' + struct.pack('<I', len(selected)))
    for _, address, extent, payload, _ in selected:
        out += struct.pack('<III', address, extent, len(payload)) + payload
    return bytes(out)


def read_address(data: bytes, address: int, length: int) -> bytes:
    for _, base, _, payload, _ in sections(data):
        offset = address - base
        if 0 <= offset <= len(payload) and length <= len(payload) - offset:
            return payload[offset:offset + length]
    raise ValueError(f'unmapped source address: {address:x}')


def loading_image(data: bytes) -> bytes:
    """Convert the original indexed PCX title screen to the game's raw IMG format."""
    if len(data) < 897 or data[:4] != bytes([10, 5, 1, 8]) or data[65] != 1 or data[-769] != 12:
        raise ValueError('expected the original 8-bit PCX loading screen')
    left, top, right, bottom = struct.unpack_from('<4H', data, 4)
    width, height = right-left+1, bottom-top+1
    stride = struct.unpack_from('<H', data, 66)[0]
    if (width, height) != (640, 480) or stride < width:
        raise ValueError('unexpected loading-screen dimensions')
    pixels, at = bytearray(), 128
    for _ in range(height):
        row = bytearray()
        while len(row) < stride:
            if at >= len(data)-769:
                raise ValueError('truncated PCX pixels')
            value = data[at]; at += 1
            count = 1
            if value & 192 == 192:
                count = value & 63
                if not count or at >= len(data)-769:
                    raise ValueError('invalid PCX run')
                value = data[at]; at += 1
            row.extend(bytes([value])*count)
        if len(row) != stride:
            raise ValueError('PCX run crosses a row')
        pixels.extend(row[:width])
    palette = data[-768:]
    return (struct.pack('<6H', 0x149, width, height, 0, 0, 256)
            + b''.join(bytes([i])+palette[i*3:i*3+3] for i in range(256)) + pixels)


def collect(source: Path, dos_demo: Path, windows_demo: Path) -> dict[str, bytes]:
    files, records = {}, []

    def add(path, content, original, operation, **details):
        if path in files or Path(path).is_absolute() or '..' in Path(path).parts:
            raise ValueError(f'duplicate or unsafe output path: {path}')
        files[path] = content
        records.append(dict(path=path, bytes=len(content), sha256=sha(content),
                            source=original, operation=operation, **details))

    sources = {}
    for name, expected in SOURCE_HASHES.items():
        content = (source / name).read_bytes()
        if sha(content) != expected:
            raise ValueError(f'{name}: not the definitive SCE 1.5 resource')
        sources[name] = content

    for name, directory in [('SHPLIB.LBB', 'models'), ('MAP.LBB', 'terrain'),
                            ('MAP0.LBB', 'terrain_legacy'), ('FS.LBB', 'cockpit')]:
        for member, content in members(sources[name]):
            if directory == 'models' and member in MODEL_CLOCKS:
                add(f'{directory}/{member}', restore_model_clocks(content, MODEL_CLOCKS[member]), name,
                    'restore DOS dish or propeller animation commands', member=member, source_sha256=sha(content))
            elif directory == 'models' and member == 'f15.ssh':
                add(f'{directory}/{member}', complete_f15_store_orders(content), name,
                    'include far-side fuselage stores in the upper view orders', member=member, source_sha256=sha(content))
            elif directory == 'models' and member == 'katersm4.ssh':
                add(f'{directory}/{member}', restore_tarantul_railings(content), name,
                    'restore DOS Tarantul-2 railing and mast materials', member=member, source_sha256=sha(content))
            else:
                add(f'{directory}/{member}', content, name, 'extract member', member=member)
    add('cockpit/loading.img', loading_image(sources['SU27.PCX']), 'SU27.PCX', 'decode PCX into indexed IMG')
    for i in range(5):
        name = f'SW{i:02}.IMG'
        add(f'cockpit/{name.lower()}', sources[name], name, 'copy')
    for name, output in [('FSIM.LBB', 'flight'), ('SU27.EXE', 'editor')]:
        add(f'tables/{output}.tbl', tables(sources[name]), name, 'extract .rdata and .data; preserve zero-filled extent')
    add('editor/tech.dat', sources['TECH.DAT'], 'TECH.DAT', 'encyclopedia text')
    add('editor/ui.bin', editor_resources(sources['SU27.EXE'], sources['FSIM.LBB']), 'SU27.EXE', 'convert dialogs, menus, accelerators, strings and bitmaps')
    code = read_address(sources['FSIM.LBB'], 0x434e50, 0x15ee)
    colours = bytes(code[offset] if offset else 0 for offset in MAP_COLOUR_OFFSETS)
    if len(colours) != 76 * 3:
        raise ValueError('unexpected map palette size')
    add('tables/map_palette.rgb', colours, 'FSIM.LBB', 'extract RGB immediates; entries 160 through 235')

    missions = tracks = 0
    for group, prefix in [('MISSION', 'mission'), ('New missions', 'mission/bonus')]:
        for path in sorted((source / group).rglob('*')):
            if not path.is_file() or path.suffix.lower() not in ('.mis', '.trk'):
                continue
            original = path.read_bytes()
            content = original
            operation = 'copy'
            if sha(original) in REPAIR_NEWLINES:
                content = original.replace(b'\r\n', b'\n')
                if content.replace(b'\n', b'\r\n') != original:
                    raise ValueError(f'cannot reverse newline damage: {path}')
                operation = 'reverse accidental LF-to-CRLF conversion'
            add(prefix + '/' + path.relative_to(source / group).as_posix().lower(), content,
                path.relative_to(source).as_posix(), operation, source_sha256=sha(original))
            missions += path.suffix.lower() == '.mis'
            tracks += path.suffix.lower() == '.trk'
    if missions != 208:
        raise ValueError(f'expected 208 distributed missions, found {missions}')
    if tracks != 118:
        raise ValueError(f'expected 118 distributed recordings, found {tracks}')
    demo_assets(dos_demo, windows_demo, add, members, files['models/shplib.bin'],
                lambda address, size: read_address(sources['FSIM.LBB'], address, size), read_address)
    manifest = dict(format=1, edition="Su-27 Flanker Squadron Commander's Edition 1.5",
                    sources=SOURCE_HASHES, files=sorted(records, key=lambda r: r['path']))
    files['manifest.json'] = (json.dumps(manifest, indent=2) + '\n').encode()
    files['files.sha256'] = ''.join(f'{sha(content)}  {name}\n' for name, content in sorted(files.items())).encode()
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('installation', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--dos-demo-installation', type=Path, required=True)
    parser.add_argument('--windows-demo-installation', type=Path, help='defaults to demo_win beside the DOS demo')
    parser.add_argument('--check', action='store_true', help='compare against an existing bundle without writing')
    args = parser.parse_args()
    files = collect(args.installation, args.dos_demo_installation,
                    args.windows_demo_installation or args.dos_demo_installation.with_name('demo_win'))
    if args.output.exists():
        actual = {p.relative_to(args.output).as_posix() for p in args.output.rglob('*') if p.is_file()}
        if actual != set(files) or any(p.is_symlink() for p in args.output.rglob('*')) or args.output.is_symlink():
            raise ValueError('output does not match the curated asset list; use a fresh directory')
        for name, content in files.items():
            if (args.output / name).read_bytes() != content:
                raise ValueError(f'output differs: {name}; use a fresh directory')
        print(f'Verified {len(files)} bundled files against SCE 1.5 and the DOS and Windows demos.')
        return
    if args.check:
        raise ValueError('bundle does not exist')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    stage = Path(tempfile.mkdtemp(prefix='.flanker-assets-', dir=args.output.parent))
    try:
        for name, content in files.items():
            target = stage / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(content)
        stage.rename(args.output)
    finally:
        if stage.exists():
            shutil.rmtree(stage)
    print(f'Wrote {len(files)} files, {sum(map(len, files.values())):,} bytes; 208 missions, 118 recordings.')


if __name__ == '__main__':
    main()
