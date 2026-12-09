"""Stage the bundled original Help/Blue-button maps as flat 160x160 indices."""

import argparse
from hashlib import sha256
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WIDTH, HEIGHT = 160, 160
ROW_BYTES = WIDTH // 8
PLANES = 8
# Expand one packed byte to eight whole index bytes, with bit 7 at the left.
UNPACK = [sum(((b >> (7 - i)) & 1) << ((7 - i) * 8) for i in range(8)) for b in range(256)]


def unpack(data):
    result = bytearray()
    for row in range(0, len(data), ROW_BYTES * PLANES):
        for col in range(ROW_BYTES):
            pixels = 0
            for plane in range(PLANES):
                pixels |= UNPACK[data[row + col + ROW_BYTES * plane]] << plane
            result.extend(pixels.to_bytes(8, 'big'))
    return bytes(result)


def stage(source, output, check, bundle):
    files, excluded = {}, {}
    bundle_data = json.loads(bundle.read_bytes()) if bundle else None
    if not check:
        output.mkdir(parents=True, exist_ok=True)

    def publish(name, data):
        file = output / name
        if check:
            if not file.is_file() or file.read_bytes() != data:
                raise ValueError(f'Staged layout differs from its source: {file}')
        else:
            file.write_bytes(data)

    for member in sorted(source.iterdir()):
        if not member.is_file():
            continue
        data = member.read_bytes()
        entry = {'source_sha256': sha256(data).hexdigest(), 'source_bytes': len(data)}
        if bundle_data and bundle_data['files'].get('data/assets/Layouts/' + member.name) != entry['source_sha256']:
            raise ValueError(f'Layout source differs from the bundled asset receipt: {member.name}')
        if member.suffix.lower() != '.raw' or len(data) != WIDTH * HEIGHT:
            excluded[member.name] = entry
            continue
        pixels = unpack(data)
        name = member.name + '.idx'
        files[name] = {**entry, 'sha256': sha256(pixels).hexdigest()}
        publish(name, pixels)
    if not files:
        raise ValueError(f'No 160x160 layout maps in {source}')
    extras = {p.name for p in output.glob('*.idx')} - files.keys()
    if extras:
        raise ValueError(f'Stale staged layout maps: {sorted(extras)}')
    receipt = {'schema': 1, 'source': 'data/assets/Layouts', 'width': WIDTH, 'height': HEIGHT,
               'layouts': files, 'other_formats': excluded}
    receipt_bytes = (json.dumps(receipt, indent=2, sort_keys=True) + '\n').encode('utf8')
    publish('layouts.json', receipt_bytes)
    if bundle_data:
        prefix = 'data/art/layouts/'
        added = {prefix + name: entry['sha256'] for name, entry in files.items()}
        added[prefix + 'layouts.json'] = sha256(receipt_bytes).hexdigest()
        packed = bundle_data['files']
        if check:
            if added != {name: value for name, value in packed.items() if name.startswith(prefix)}:
                raise ValueError('Layout artifacts differ from the bundled asset receipt')
        else:
            bundle_data['files'] = {**{name: value for name, value in packed.items()
                                      if not name.startswith(prefix)}, **added}
            bundle.write_bytes((json.dumps(bundle_data, indent=2, sort_keys=True) + '\n').encode('utf8'))
    print(f'{len(files)} indexed layout maps, {len(excluded)} alternate formats excluded')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT / 'data/assets/Layouts')
    parser.add_argument('--output', type=Path, default=ROOT / 'data/art/layouts')
    parser.add_argument('--check', action='store_true', help='Compare the indexed maps and SHA-256 receipt')
    args = parser.parse_args()
    canonical = (args.source.resolve() == ROOT / 'data/assets/Layouts' and
                 args.output.resolve() == ROOT / 'data/art/layouts')
    stage(args.source, args.output, args.check, ROOT / 'recomp/assets.json' if canonical else None)


if __name__ == '__main__':
    main()
