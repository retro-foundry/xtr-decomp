"""Verify the Tortoise Cup preview lift without treating addresses as game state."""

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


def compare(before, after):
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

    sound_delta = {}
    for field in starts:
        a, b = load(f'race-open-{field}.bin')
        if be32(b, 35) - be32(a, 35) != COURSE_DELTA:
            raise ValueError(f'Unexpected preview course allocation at field {field}')
        a, b = load(f'race-setup-{field}.bin')
        sound_delta[field] = be32(b, 6) - be32(a, 6)

    changed = Counter()
    for name in sorted(files):
        a, b = load(name)
        if a == b:
            continue
        if len(a) != len(b):
            raise ValueError(f'{name}: changed size')
        kind, _, number = Path(name).stem.rpartition('-')
        if kind not in ('race-open', 'race-setup', 'field', 'effects', 'prototypes') or not number.isdigit():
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
        compare_pointers(a, b, course_refs, COURSE_DELTA, name)
        compare_pointers(a, b, sound_refs, sound_delta[start], name)
        if a != b:
            first = next(i for i, (x, y) in enumerate(zip(a, b)) if x != y)
            raise ValueError(f'{name}: non-pointer difference at +{first:#x}')
        changed[kind] += 1

    return {'total': len(files), 'exact': len(files) - sum(changed.values()),
            'address_only': dict(changed), 'course_delta': COURSE_DELTA, 'sound_delta': sound_delta,
            'pcm_sha256': digest(before / 'race-s16le.pcm')}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ('baseline', 'candidate', 'data', 'tape', 'output'):
        parser.add_argument('--' + option, type=Path, required=True)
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
        report = compare(*dirs)
    report.update({name + '_sha256': digest(getattr(args, name)) for name in ('baseline', 'candidate', 'tape')})
    (out / 'report.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
    print(f"{report['exact']} exact artifacts and {sum(report['address_only'].values())} address-only changes")


if __name__ == '__main__':
    main()
