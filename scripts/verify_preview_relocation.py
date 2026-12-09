"""Compare Tortoise Cup replays across the removal of unused FrontEnd allocations."""

import argparse
from collections import Counter
import json
from pathlib import Path
import shutil
import tempfile

from verify_lift_replay import capture, digest

STARTS = (4180, 11026, 18370, 25104)
COURSE_DELTA = -0x5fd8


def be32(data, offset):
    return int.from_bytes(data[offset:offset + 4], 'big')


def compare_pointers(reference, actual, positions, delta, name):
    for offset in positions:
        if not 0 <= offset <= len(reference) - 4:
            raise ValueError(f'{name}: missing pointer at +{offset:#x}')
        old, new = be32(reference, offset), be32(actual, offset)
        if old == new:
            continue
        if not (0x880000 <= old < 0x9f0000 and 0x880000 <= new < 0x9f0000 and new - old == delta):
            raise ValueError(f'{name}: unexpected relocation at +{offset:#x}: {old:#x} to {new:#x}')
        actual[offset:offset + 4] = reference[offset:offset + 4]


def setup_course_pointers(data):
    # save_race_setup_witness concatenates a fixed header, 16-byte course
    # objects (prototype pointer at +8), then the heap and raster banks.
    object_start = 11516
    wide = int.from_bytes(data[0x48:0x4a], 'big') != 0
    raster = (0x14000 * 6 + 0xa000 * 3 + 0x5000) if wide else (0x5000 * 6 + 0x2800)
    objects, rest = divmod(len(data) - object_start - raster - 800 - 4 - 0x2c, 16)
    if objects < 0 or rest:
        raise ValueError('Invalid setup witness size')
    return [*range(3018, 3058, 4), 3068, 5458, 5462, 5466,
            *(object_start + 16 * i + 8 for i in range(objects))]


def setup_registry_offset(data):
    wide = int.from_bytes(data[0x48:0x4a], 'big') != 0
    raster = (0x14000 * 6 + 0xa000 * 3 + 0x5000) if wide else (0x5000 * 6 + 0x2800)
    return len(data) - raster - 800 - 4 - 0x2c


def race_heap(reference, actual, field):
    """Pair live allocations by registry slot, require size, bounds and exact sums."""
    heap = setup_registry_offset(reference)
    if heap < 11516 or heap != setup_registry_offset(actual):
        raise ValueError(f'Field {field}: Race heap layout changed')
    entries = []
    for offset in range(heap, heap + 800, 8):
        old, new = be32(reference, offset), be32(actual, offset)
        size = be32(reference, offset + 4)
        if size != be32(actual, offset + 4):
            raise ValueError(f'Field {field}: different allocation size at +{offset - heap:#x}')
        if not size:
            if old or new:
                raise ValueError(f'Field {field}: non-empty pointer for empty allocation')
            continue
        for base in (old, new):
            if not any(lo <= base < base + size <= hi
                       for lo, hi in ((0xf158, 0x1f0000), (0x886d10, 0x9f1000))):
                raise ValueError(f'Field {field}: Race heap entry lies outside its arena')
        entries.append((old, new, size))
    for side, data in enumerate((reference, actual)):
        spans = sorted((row[side], row[side] + row[2]) for row in entries)
        if any(right > next_left for (_, right), (next_left, _) in zip(spans, spans[1:])):
            raise ValueError(f'Field {field}: overlapping Race allocations')
        if be32(data, heap + 800) != (sum(left for left, _ in spans) & 0xffffffff):
            raise ValueError(f'Field {field}: invalid wrapping allocation sum')
    return entries


def require_same_allocation(old, new, heap, name, offset):
    if old != new and not any(0 <= old - a < size and new - b == old - a for a, b, size in heap):
        raise ValueError(f'{name}: pointer at +{offset:#x} did not follow its allocation ({old:#x} to {new:#x})')


def match_raster_aliases(reference, actual, kind, heap, name):
    slots = ()
    if kind in ('race-open', 'race-close'):
        slots = range(0x29, 0x55, 4)  # Lifecycle draw-bank bases and scratch aliases.
    elif kind == 'race-setup':
        start = setup_registry_offset(reference)
        slots = (0x10c, 0xb80, *range(start + 804, start + 848, 4))
        # The pair is already validated by slot, size, range, and wrapping sum.
        actual[start:start + 804] = reference[start:start + 804]
    elif kind == 'field':
        slots = (0x6c, 0x892)  # Active raster cursor and ring draw pointer.
    elif kind == 'viewport':
        base = len(reference) - 0x1f40
        slots = (base - 4,)
        # This replay's wide profile stores eight bitplane aliases as split
        # operands in retained display scratch. Require the exact register pairs.
        for i in range(8):
            off = base + 0x284 + i * 8
            reg = 0xe0 + i * 4
            for buf in (reference, actual):
                if buf[off:off + 2] != reg.to_bytes(2, 'big') or buf[off + 4:off + 6] != (reg + 2).to_bytes(2, 'big'):
                    raise ValueError(f'{name}: unexpected raster scratch format at +{off:#x}')
            old = int.from_bytes(reference[off + 2:off + 4] + reference[off + 6:off + 8], 'big')
            new = int.from_bytes(actual[off + 2:off + 4] + actual[off + 6:off + 8], 'big')
            require_same_allocation(old, new, heap, name, off)
            actual[off + 2:off + 4] = reference[off + 2:off + 4]
            actual[off + 6:off + 8] = reference[off + 6:off + 8]
    for off in slots:
        if off + 4 > len(actual):
            raise ValueError(f'{name}: missing raster alias at +{off:#x}')
        require_same_allocation(be32(reference, off), be32(actual, off), heap, name, off)
        actual[off:off + 4] = reference[off:off + 4]


def match_tile_banks(reference, actual):
    banks = []
    for offset in range(4, 32, 4):
        old, new = be32(reference, offset), be32(actual, offset)
        if bool(old) != bool(new):
            raise ValueError('Changed tile bank coverage')
        if old:
            if not all(0x886d10 <= base <= 0x9f1000 - 0x14000 for base in (old, new)):
                raise ValueError('Tile bank is outside the Fast RAM arena')
            banks.append((old, new, 0x14000))
            actual[offset:offset + 4] = reference[offset:offset + 4]
    for side in range(2):
        starts = sorted(b[side] for b in banks)
        if any(b - a < 0x14000 for a, b in zip(starts, starts[1:])):
            raise ValueError('Overlapping tile banks')
    words = len(reference) - len(banks) * 0x14000
    if not banks or words < 32 + 0x400 + 128 * 96 * 4 or words % 4:
        raise ValueError('Invalid tile lookup and map witness length')
    delta = be32(actual, 0) - be32(reference, 0)
    for offset in (0, *range(32, words, 4)):
        require_same_allocation(be32(reference, offset), be32(actual, offset),
                                banks, 'race-tiles', offset)
        actual[offset:offset + 4] = reference[offset:offset + 4]
    return delta


def match_samples(reference, actual, delta):
    table_bytes = 30 * 12
    bytes_without_silence = len(reference) - table_bytes - 2
    if bytes_without_silence < 1 or reference[-2:] != bytes(2) or actual[-2:] != bytes(2):
        raise ValueError('Invalid sound body or missing final silence word')
    base = be32(reference, 0) - bytes_without_silence
    new_base = be32(actual, 0) - bytes_without_silence
    if new_base - base != delta or not all(
            0xf158 <= a < a + bytes_without_silence + 2 <= 0x1f0000 for a in (base, new_base)):
        raise ValueError('Sound body did not follow its low arena relocation')
    for offset in range(0, table_bytes, 12):
        pointer = be32(reference, offset)
        size = 2 * int.from_bytes(reference[offset + 4:offset + 6], 'big')
        if not base <= pointer < pointer + size <= base + bytes_without_silence + 2:
            raise ValueError('Sound entry points outside the sound body')
        if be32(actual, offset) - pointer != delta:
            raise ValueError('Sound entry did not follow its sample')
        actual[offset:offset + 4] = reference[offset:offset + 4]


def compare(before, after, course_delta=COURSE_DELTA, first_course_delta=None, low_art_delta=None):
    files = {p.name for p in before.iterdir() if p.name != 'replay.log'}
    if files != {p.name for p in after.iterdir() if p.name != 'replay.log'}:
        raise ValueError('The replay emitted a different set of witnesses')
    if sum(name.endswith('.ppm') for name in files) != 650:
        raise ValueError('Missing an SDL field')
    for name in ('race-s16le.pcm', *(f'race-heap-exit-{n}.bin' for n in (10541, 17885, 24619, 32075))):
        if name not in files:
            raise ValueError(f'Missing {name}')
    starts = sorted(int(Path(n).stem.rsplit('-', 1)[1]) for n in files if n.startswith('race-open-'))
    if tuple(starts) != STARTS:
        raise ValueError(f'Unexpected race starts: {starts}')

    def load(name):
        return (before / name).read_bytes(), bytearray((after / name).read_bytes())

    startup_art = low_art_delta is not None
    course_deltas, sound_delta = {}, {}
    heaps = {}
    for field in starts:
        a, b = load(f'race-open-{field}.bin')
        expected = first_course_delta if field == starts[0] and first_course_delta is not None else course_delta
        if be32(b, 35) - be32(a, 35) != expected:
            raise ValueError(f'Unexpected course allocation at field {field}')
        course_deltas[field] = expected
        a, b = load(f'race-setup-{field}.bin')
        sound_delta[field] = be32(b, 6) - be32(a, 6)
        if startup_art:
            heaps[field] = race_heap(a, b, field)

    changed = Counter()
    if startup_art:
        a, b = load('race-tiles.bin')
        if len(a) != len(b):
            raise ValueError('Tile witness length differs')
        tile_delta = match_tile_banks(a, b)
        if a != b:
            raise ValueError('Non-pointer change in the raw tile bank')
        changed['race-tiles'] = int((before / 'race-tiles.bin').read_bytes() != (after / 'race-tiles.bin').read_bytes())
        a, b = load('race-sound-bank.bin')
        if len(a) != len(b):
            raise ValueError('Sound witness length differs')
        match_samples(a, b, low_art_delta)
        if a != b:
            raise ValueError('Non-pointer change in the raw sound bank')
        changed['race-sound-bank'] = int((before / 'race-sound-bank.bin').read_bytes() !=
                                        (after / 'race-sound-bank.bin').read_bytes())
    for name in sorted(files):
        if startup_art and name in ('race-tiles.bin', 'race-sound-bank.bin'):
            continue
        a, b = load(name)
        if a == b:
            continue
        if len(a) != len(b):
            raise ValueError(f'{name}: changed size')
        kind, _, number = Path(name).stem.rpartition('-')
        permitted = ('race-open', 'race-setup', 'field', 'effects', 'prototypes')
        if startup_art:
            permitted += ('race-close', 'viewport')
        if kind not in permitted or not number.isdigit():
            raise ValueError(f'{name}: expected a byte-for-byte match')
        start = max(t for t in starts if t <= int(number))
        course_refs, sound_refs = (), ()
        if kind == 'race-open':
            course_refs = (35,)  # Active course descriptor.
        elif kind == 'race-setup':
            course_refs, sound_refs = setup_course_pointers(a), (6,)
        elif kind == 'field':
            course_refs, sound_refs = (128, 136), (2246, 2254, 2310)  # Course aliases and voice pointers.
        elif kind == 'effects':
            course_refs = (2 + 48 * 18 + 2 + i * 16 + 8 for i in range(150))  # Temporary objects.
        elif kind == 'prototypes':
            if len(a) % 36:
                raise ValueError(f'{name}: partial prototype')
            course_refs = (base + offset for base in range(0, len(a), 36) for offset in (26, 30))
        compare_pointers(a, b, course_refs, course_deltas[start], name)
        compare_pointers(a, b, sound_refs, sound_delta[start], name)
        if startup_art:
            if kind == 'race-setup':
                compare_pointers(a, b, (0xbf2,), tile_delta, name)
                # Preferences +$14 binds the optional race module in the low arena.
                old, new = be32(a, 0xc7e), be32(b, 0xc7e)
                if old != new and not (0xf158 <= old < 0x1f0000 and 0xf158 <= new < 0x1f0000
                                       and new - old == low_art_delta):
                    raise ValueError(f'{name}: unexpected race module address')
                b[0xc7e:0xc82] = a[0xc7e:0xc82]
            match_raster_aliases(a, b, kind, heaps[start], name)
        if a != b:
            first = next(i for i, (x, y) in enumerate(zip(a, b)) if x != y)
            raise ValueError(f'{name}: non-pointer difference at +{first:#x}')
        changed[kind] += 1

    return {'total': len(files), 'exact': len(files) - sum(changed.values()),
            'address_only': dict(changed), 'course_delta': course_deltas if startup_art else course_delta,
            'sound_delta': sound_delta,
            'pcm_sha256': digest(before / 'race-s16le.pcm')}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ('baseline', 'candidate', 'data', 'tape', 'output'):
        parser.add_argument('--' + option, type=Path, required=True)
    parser.add_argument('--startup-art', action='store_true',
                        help='Compare after removing cold/title art and their arena allocations')
    args = parser.parse_args()
    args.start, args.first, args.last, args.audio_from = 476, 32005, 32654, 32005
    args.require_course_index = args.require_course_tiles = args.require_sound_bank = True
    args.require_race_setup = args.require_race_fields = True
    args.require_projection = False
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    with tempfile.TemporaryDirectory(dir=out, prefix='frames-') as temp:
        dirs = [Path(temp) / side for side in ('baseline', 'candidate')]
        for exe, folder in zip((args.baseline, args.candidate), dirs):
            folder.mkdir()
            code, stdout = capture(exe, args, folder)
            shutil.copyfile(folder / 'replay.log', out / f'{folder.name}.log')
            if code or '13222 Race frames.' not in stdout:
                raise RuntimeError(f'{folder.name} did not finish the four-race Cup route')
        course_delta = COURSE_DELTA
        low_art_delta = first_course_delta = None
        if args.startup_art:
            def allocation_size(name):
                return ((args.data / name).stat().st_size + 7) & ~7

            course_delta = -allocation_size('packed/Gfx/Backdrop.raw')
            first_course_delta = course_delta - allocation_size('packed/Gfx/Logo.raw')
            low_art_delta = -sum(allocation_size('assets/Gfx/' + name) for name in
                                 ('Font.raw', 'Silltunna.raw', 'SelectBox.raw', 'Icons.raw', 'SmallIcons.raw', 'Controls.raw'))
        report = compare(*dirs, course_delta, first_course_delta, low_art_delta)
    report.update({name + '_sha256': digest(getattr(args, name)) for name in ('baseline', 'candidate', 'tape')})
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
    print(f"{report['exact']} exact artifacts and {sum(report['address_only'].values())} address-only changes")


if __name__ == '__main__':
    main()
