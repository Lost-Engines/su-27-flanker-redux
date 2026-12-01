"""Extract the September DOS and October Windows showcase resources."""
import hashlib
import struct
from pathlib import Path

SOURCE_HASHES = {
    'DEMO.MIS': '4bbc585d25a6cd072dd0cdf4e7f2774ab14be32cf030bbd44b67ef86a71abbb5',
    'DEMO.TRK': '98185e737f853860960ad8a8b925c856db690e71d941c59f2d6b23c2ae307d94',
    'FS.LBB': '3e8e362bba53d1cda5951352fe47116a2104c2a3d612480b3806cb8f596ff66b',
    'SHPLIB.LBB': 'f9cc3528fec7b34e0f780ed3553c8c8206bcadd014fb477c6ed9b547737ee3a3',
    'MAP.LBB': '160c5597bf2b245783420294842de66c4903d2770ec778ff8e2aae5097ab869a',
    'SU27.EXE': '91f8f3686cd1fe5f757042b350f756dc06dbc21f4a2be8567b234ea1b8eb4a13',
}


def collect(source: Path, windows_demo: Path, add, members, retail_models, retail, read_address):
    files = {}
    for name, expected in SOURCE_HASHES.items():
        raw = (source / name).read_bytes()
        if hashlib.sha256(raw).hexdigest() != expected:
            raise ValueError(f'{name}: not the September 1995 DOS demo resource')
        files[name] = raw
    for original, output in [('DEMO.MIS', 'mission.mis'), ('DEMO.TRK', 'inputs.bin')]:
        add('demo_dos/' + output, files[original], 'demo_dos/' + original, 'copy',
            source_sha256=SOURCE_HASHES[original])
    for name, content in members(files['FS.LBB']):
        if name == 'day.pal':
            add('demo_dos/cockpit/' + name, content, 'demo_dos/FS.LBB',
                'extract member', member=name, source_sha256=SOURCE_HASHES['FS.LBB'])
    for name in ('DEMO.MIS', 'MAP.LBB'):
        if (windows_demo / name).read_bytes() != files[name]:
            raise ValueError(f'the two showcases must share {name}')
    windows_inputs = (windows_demo / 'DEMO.TRK').read_bytes()
    inputs_hash = 'cbaf12816f17252f1c821595c2470ad0c816ffbb79980c4f12b1b1bb9d187ef4'
    if hashlib.sha256(windows_inputs).hexdigest() != inputs_hash:
        raise ValueError('expected the October 1995 Windows DEMO.TRK')
    add('demo_win/inputs.bin', windows_inputs, 'demo_win/DEMO.TRK', 'copy', source_sha256=inputs_hash)
    windows_hash = '2b98f9269f06d708e2381aa92b0af4d5d8167eb3d3f8188bb549de6b1ca71089'
    library = (windows_demo / 'FS.LBB').read_bytes()
    if hashlib.sha256(library).hexdigest() != windows_hash:
        raise ValueError('expected the Windows demo FS.LBB')
    for name, content in members(library):
        if name == 'font8x8.fnt':
            add('demo_win/' + name, content, 'demo_win/FS.LBB',
                'extract member', member=name, source_sha256=windows_hash)
        if len(name) == 9 and name[0] == 'c' and name[1:5].isdigit() and name.endswith('.bin'):
            add('demo_win/colours/' + name, content, 'demo_win/FS.LBB',
                'extract member', member=name, source_sha256=windows_hash)
    # LE object 2 begins at file 0x48c00, preferred virtual address 0x50000.
    # These ranges contain integers only; no executable code is retained.
    image = files['SU27.EXE']
    # 0x20b14 queues a one-colour bitmap in ink 14. Keep the original hotspot,
    # dimensions and packed rows for the normal bitmap blitter.
    offset = 0x48c00 + 0x55bfc - 0x50000
    width, height, x, y, stride = struct.unpack_from('<5H', image, offset)
    if (width, height, x, y, stride) != (53, 36, 27, 19, 7):
        raise ValueError('unexpected DOS sun bitmap')
    add('demo_dos/cockpit/sun.bin', image[offset:offset + 10 + height * stride],
        'demo_dos/SU27.EXE', 'extract monochrome sun bitmap', source_sha256=SOURCE_HASHES['SU27.EXE'])
    table = bytearray(b'D95FLM01')
    for address, size in [(0x52014, 160), (0x51ea8, 364), (0x51df4, 48)]:
        offset = 0x48c00 + address - 0x50000
        table += image[offset:offset + size]
    if len(table) != 580:
        raise ValueError('truncated demo flight tables')
    add('demo_dos/flight.bin', bytes(table), 'demo_dos/SU27.EXE',
        'extract thrust, aerodynamic and control-surface force tables',
        source_sha256=SOURCE_HASHES['SU27.EXE'])
    demo_models = dict(members(files['SHPLIB.LBB']))['shplib.bin']
    add('demo_dos/world.bin', world_tables(image, retail, demo_models, retail_models),
        'demo_dos/SU27.EXE + demo_dos/SHPLIB.LBB', 'convert dynamics tables, model dimensions, flags, hit points and display names',
        source_hashes={name: SOURCE_HASHES[name] for name in ('SU27.EXE', 'SHPLIB.LBB')})
    windows_sources = {
        'SU27.EXE': 'a102b290a21b1eb596eb0ba1282db52b97ce6f093ce7d4d2f5efe84f3a83b810',
        'SHPLIB.LBB': 'e36515c066b88c31a14a275b8417fbc82c03139d95f170d0727a87462475c65f',
    }
    windows_files = {name: (windows_demo / name).read_bytes() for name in windows_sources}
    if any(hashlib.sha256(raw).hexdigest() != windows_sources[name] for name, raw in windows_files.items()):
        raise ValueError('expected the October 1995 Windows demo executable and model library')
    def windows(address, size):
        return read_address(windows_files['SU27.EXE'], address, size)
    add('demo_win/palette.rgb', windows(0x460bc8, 236 * 3), 'demo_win/SU27.EXE',
        'extract 236 display palette RGB triplets', source_sha256=windows_sources['SU27.EXE'])
    models = dict(members(windows_files['SHPLIB.LBB']))['shplib.bin']
    add('demo_win/world.bin', windows_world_tables(windows, retail, models, retail_models),
        'demo_win/SU27.EXE + demo_win/SHPLIB.LBB', 'convert game object records and model dimensions',
        source_hashes=windows_sources)
    for name, content in members(files['MAP.LBB']):
        add('demo_dos/terrain/' + name, content, 'demo_dos/MAP.LBB',
            'extract member', member=name, source_sha256=SOURCE_HASHES['MAP.LBB'])


def world_tables(image, retail, demo_models, retail_models):
    """Translate DOS game data into the retail runtime's table layout."""
    patches = {}
    def demo(address, size):
        offset = 0x48c00 + address - 0x50000
        return image[offset:offset + size]
    def u32(raw, offset=0):
        return struct.unpack_from('<I', raw, offset)[0]
    def patch(address, raw):
        if retail(address, len(raw)) != raw:
            if address in patches and patches[address] != raw:
                raise ValueError('conflicting demo table conversion')
            patches[address] = raw
    # The LE's stored pointers are object-relative. These records contain no
    # code references; their source has already passed the exact hash check.
    def pointer(address):
        return 0x50000 + u32(demo(address, 4))
    # Aircraft and surface actors return these DOS-encoded labels to the camera.
    for index in range(14):
        patch(0x4663e0 + index * 99 + 8, demo(0x52d78 + index * 99 + 8, 9))
    for index in range(29):
        patch(0x468b90 + index * 36 + 2, demo(0x54b7c + index * 36 + 2, 16))
    originals = list(range(0x53418, 0x53a64, 52))
    profiles = sorted({pointer(a + 45) for a in originals}) + [0x53418]
    for index in range(1, 69):
        address = u32(retail(0x467d30 + index * 4, 4))
        record = retail(address, 71)
        if index <= 44:
            original = pointer(0x53ed8 + index * 4)
        else:
            matches = [a for a in originals if demo(a + 2, 10) == record[5:15]]
            if not matches:
                continue
            if len(matches) != 1:
                raise ValueError('ambiguous demo weapon name')
            original = matches[0]
        if original not in originals:
            continue
        patch(address + 5, demo(original + 2, 10))
        # The three impact fields select the effect and drive the hit-point update.
        patch(address + 39, demo(original + 22, 6))
        # Range, seeker limits, maximum speed, arming delay and lifetime.
        patch(address + 45, demo(original + 28, 13))
        patch(address + 58, struct.pack('<I', struct.unpack('<H', demo(original + 41, 2))[0]))
        patch(address + 62, demo(original + 43, 2))
        patch(address + 68, demo(original + 49, 3))
        profile = pointer(original + 45)
        end = profiles[profiles.index(profile) + 1]
        motor = b''.join(struct.pack('<ih', age, thrust)
                         for age, thrust in struct.iter_unpack('<hh', demo(profile, end - profile)))
        patch(u32(record, 64), motor)
    return pack_world_tables(patches, demo_models, retail_models, b'D95WRL01')


def windows_world_tables(windows, retail, demo_models, retail_models):
    """October uses 72-byte store records and the same 6-byte motion keys as retail."""
    records = range(0x4635c8, 0x463e80, 72)
    originals = {windows(a + 4, 10): a for a in records}
    profiles = sorted({struct.unpack('<I', windows(a + 63, 4))[0] for a in records}) + [records.start]
    profile_ends = dict(zip(profiles, profiles[1:]))
    patches = {}
    for index in range(1, 69):
        address, = struct.unpack('<I', retail(0x467d30 + index * 4, 4))
        record = retail(address, 71)
        original = originals.get(record[5:15])
        if not original or record[2] != 4:
            continue
        # Retail prepends a wire ID to this record. Retain its model mapping
        # and translate the game's motion-table pointer to the bundled layout.
        for start, length in ((39, 25), (68, 3)):
            values = windows(original + start - 1, length)
            if record[start:start + length] != values:
                patches[address + start] = values
        source, = struct.unpack('<I', windows(original + 63, 4))
        dest, = struct.unpack_from('<I', record, 64)
        # An intermediate key can have zero acceleration. Stop at the next
        # profile, ignoring any alignment padding after the final timestamp.
        for key in range(0, profile_ends[source] - source - 5, 6):
            values = windows(source + key, 6)
            if key and struct.unpack_from('<I', values)[0] == 0:
                break
            if retail(dest + key, 6) != values:
                patches[dest + key] = values

    # The 14 surface search/tracker descriptors have identical layouts in
    # October and retail. Each occupies 58 data bytes in a 64-byte slot.
    for index in range(14):
        dest = 0x467e48 + index * 64
        values = windows(0x464690 + index * 64, 58)
        if values != retail(dest, 58):
            patches[dest] = values
    # The 19 mount records retain their retail object pointers at offset 4.
    # Copy the original timing and magazine fields around those pointers.
    for index in range(19):
        source = 0x464a10 + index * 40
        dest = 0x4681c8 + index * 40
        for start, length in ((0, 4), (8, 28)):
            values = windows(source + start, length)
            if values != retail(dest + start, length):
                patches[dest + start] = values
    return pack_world_tables(patches, demo_models, retail_models, b'W95WRL01')


def pack_world_tables(patches, demo_models, retail_models, signature):
    # Both SHPLIB registries use 29-byte records. Several model IDs were
    # reassigned, so match names before translating the physical fields.
    def models(data):
        for name, fields in struct.iter_unpack('<9s20s', data):
            yield name.partition(b'\0')[0].lower(), fields
    by_name = dict(models(demo_models))
    for model, (name, fields) in enumerate(models(retail_models), 1):
        old = by_name.get(name)
        if old is None:
            continue
        for offset, address in ((0, 0x480330 + model * 2), (2, 0x4808e0 + model * 2),
                                (4, 0x480608 + model * 2), (6, 0x47e9ac + model * 18),
                                (12, 0x47e9b2 + model * 18), (14, 0x47e9b4 + model * 18)):
            if old[offset:offset + 2] != fields[offset:offset + 2]:
                patches[address] = old[offset:offset + 2]
    output = bytearray(signature + struct.pack('<I', len(patches)))
    for address, raw in sorted(patches.items()):
        output += struct.pack('<II', address, len(raw)) + raw
    return bytes(output)
