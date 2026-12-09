"""Rebuild the translation inputs from the game data in this checkout."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import tomllib


ROOT = Path(__file__).resolve().parents[1]


def digest(data):
    return hashlib.sha256(data).hexdigest()


def hunks(path):
    data = path.read_bytes()
    magic, version, entry, count = struct.unpack_from('>4sIII', data)
    if magic != b'XTRP' or version != 1 or not 1 <= count <= 32:
        raise ValueError(f'Invalid XTR program header in {path.name}')
    start, entries = 16, []
    for _ in range(count):
        base, size, allocation, next_link = struct.unpack_from('>IIII', data, start)
        end = start + 8 + size
        if size < 12 or size != allocation or end > len(data) or (base | size) & 3:
            raise ValueError(f'Invalid XTR program Hunk in {path.name}')
        entries.append((base + 8, next_link, data[start + 16:end]))
        start = end
    if start != len(data) or entries[0][0] != entry:
        raise ValueError(f'Unexpected XTR program layout in {path.name}')
    for i, (_, link, _) in enumerate(entries):
        expected = (entries[i + 1][0] - 4) // 4 if i + 1 < count else 0
        if link != expected:
            raise ValueError(f'Invalid XTR SegList link in {path.name}')
    return [(base, payload) for base, _, payload in entries]


def lift_boundaries():
    spec = tomllib.loads((ROOT / 'recomp/lifts.toml').read_text(encoding='utf8'))
    spans, entries = [], set()
    for lift in spec['lift']:
        if not (ROOT / lift['source']).is_file():
            raise ValueError(f'Missing C source for {lift["name"]}')
        owned = [(span['start'], span['end']) for span in lift['spans']]
        points = lift.get('entries', [start for start, _ in owned])
        # A lift used only by another native routine has no guest entry.
        if not owned or any(pc & 1 or not in_lifts(pc, owned) for pc in points):
            raise ValueError(f'Invalid native entry point for {lift["name"]}')
        spans.extend(owned)
        entries.update(points)
    spans.sort()
    for index, (start, end) in enumerate(spans):
        if start >= end or (start | end) & 1 or (index and start < spans[index - 1][1]):
            raise ValueError(f'Invalid or overlapping lift span at {start:#x}')
    return spans, entries


def in_lifts(pc, spans):
    return any(start <= pc < end for start, end in spans)


def exclude_lifts(recipe, code, spans):
    original_entries = code['entry_points']
    ranges = [(region['start'], region['end']) for region in code['range']]
    for lo, hi in spans:
        if lo not in original_entries or not any(lo < end and hi > start for start, end in ranges):
            raise ValueError(f'Lift {lo:#x}:{hi:#x} does not start on a translation entry')
    remaining = []
    for start, end in ranges:
        for lo, hi in spans:
            if lo >= end:
                break
            if hi <= start:
                continue
            if start < lo:
                remaining.append((start, lo))
            start = hi
        if start < end:
            remaining.append((start, end))
    entries = [pc for pc in original_entries if not in_lifts(pc, spans)]
    return select_code(recipe, entries, remaining)


def select_code(recipe, entries, ranges):
    head, _ = recipe.split('\n[[code.range]]\n', 1)
    addresses = ', '.join(map(hex, entries))
    head, substitutions = re.subn(r'^entry_points\s*=.*$', f'entry_points = [{addresses}]', head, flags=re.M)
    if substitutions != 1:
        raise ValueError('Unexpected translation entry-list layout')
    return head + '\n' + ''.join(
        f'\n[[code.range]]\nstart = {start:#x}\nend = {end:#x}\n' for start, end in ranges
    )


def write_code_banks(out, banks):
    baseline = json.loads((ROOT / 'recomp/baseline.json').read_text(encoding='utf8'))
    front = hunks(ROOT / 'data/FrontEnd.xtrp')
    race = hunks(ROOT / 'data/Race.xtrp')
    out.mkdir(parents=True, exist_ok=True)
    for bank in banks:
        name = bank['path']
        index = int(name.removeprefix('frontend-code-').removesuffix('.bin'))
        if index == 255:
            # The fixed WHDLoad track-service code is not part of either Hunk image.
            address, payload = 0x9fba46, (ROOT / 'data/recomp/track-loader.bin').read_bytes()
        else:
            images, index = (race, index - 256) if index >= 256 else (front, index)
            address, payload = images[index]
        if (address != bank['address'] or len(payload) != bank['size']
                or digest(payload) != baseline['code_banks'][name]):
            raise ValueError(f'XTR translation bank no longer matches its receipt: {name}')
        (out / name).write_bytes(payload)


def prepare(out):
    recipe = (ROOT / 'recomp/frontend.toml').read_text(encoding='utf8')
    configuration = tomllib.loads(recipe)
    write_code_banks(out, configuration['snapshot']['bank'])
    manifest = out / 'frontend.toml'
    spans, _ = lift_boundaries()
    manifest.write_text(exclude_lifts(recipe, configuration['code'], spans),
                        encoding='utf8', newline='\n')
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    print(prepare(args.output.resolve()))


if __name__ == '__main__':
    main()
