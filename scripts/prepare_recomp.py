"""Rebuild the translation inputs from the game data in this checkout."""

import argparse
import hashlib
import json
from pathlib import Path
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


def prepare(out):
    baseline = json.loads((ROOT / 'recomp/baseline.json').read_text(encoding='utf8'))
    recipe = (ROOT / 'recomp/frontend.toml').read_bytes()
    banks = tomllib.loads(recipe.decode('utf8'))['snapshot']['bank']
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
    manifest = out / 'frontend.toml'
    manifest.write_bytes(recipe)
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    print(prepare(args.output.resolve()))


if __name__ == '__main__':
    main()
