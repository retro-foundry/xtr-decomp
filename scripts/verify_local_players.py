"""Check a cold split-screen launch and independent controls for all local drivers."""

import argparse
import json
import os
import struct
import subprocess
from pathlib import Path


# Sample early enough that the accelerating rear car has not hit a parked
# driver in the same lane. The test isolates routing, not collision response.
START, GREEN, DRIVEN = 476, 3540, 3585
DRIVER_MENU_FIELD, PICKER_FIELD = 2730, 2825
CAR_FIELD, CAR_STRIDE = 0x9c, 0xe2


def car_state(path, port):
    data = path.read_bytes()
    car = CAR_FIELD + CAR_STRIDE * port
    return [struct.unpack_from('>h', data, car + 0x64)[0],
            *struct.unpack_from('>ii', data, car + 0x6c)]


def route_for_players(prefix, count):
    rows = prefix.splitlines()[1:]
    for player in range(2, count):
        choose = 2130 + 16 * (player - 2)
        fire = 2780 + 30 * (player - 2)
        key = (308, 309)[player - 2]  # Original left Alt and right Amiga bindings.
        rows += [f'F {choose} J 0 5 1', f'F {choose + 7} J 0 5 0',
                 f'F {fire} K {key} 0 0 1', f'F {fire + 8} K {key} 0 0 0']
    return 'E9K_INPUT_V1\n' + '\n'.join(sorted(rows, key=lambda row: int(row.split()[1]))) + '\n'


def replay(exe, data, output, prefix, count, port, columns, height):
    output.mkdir()
    tape = output / 'controls.input'
    accelerator = f'J {port} 4' if port < 2 else f'K {(113, 303)[port - 2]} 0 0'
    tape.write_text(prefix + f'F 3550 {accelerator} 1\nF 3700 {accelerator} 0\n', encoding='ascii')
    env = {**os.environ, 'SDL_VIDEODRIVER': 'dummy', 'SDL_AUDIODRIVER': 'dummy',
           'XTR_TEST_RACE_SETUP': '1', 'XTR_TEST_RACE_FIELDS': '1',
           'XTR_TEST_RACE_COLUMNS': str(columns), 'XTR_TEST_RACE_ROWS': str(height)}
    env.pop('XTR_TEST_SAVE_DIR', None)
    cmd = [exe, data / 'FrontEnd.xtrp', data / 'assets', data / 'art', '--replay',
           tape, str(START), output, *map(str, (DRIVER_MENU_FIELD, PICKER_FIELD, GREEN, DRIVEN)), '--present']
    result = subprocess.run(cmd, env=env, text=True, capture_output=True, timeout=45)
    (output / 'replay.log').write_text(result.stdout + result.stderr, encoding='utf8')
    result.check_returncode()
    starts = list(output.glob('race-setup-*.bin'))
    if len(starts) != 1:
        raise RuntimeError('Race did not start exactly once')
    setup = starts[0].read_bytes()
    if struct.unpack_from('>H', setup, 0x18)[0] != count:
        raise RuntimeError(f'Race did not start with {count} local drivers')
    for field, state in ((DRIVER_MENU_FIELD, 4), (PICKER_FIELD, 5)):
        if f'Field {field}, state {state},' not in result.stdout:
            raise RuntimeError('Local driver confirmations did not reach the picker')
    if json.loads((output / f'race-{GREEN}.json').read_text())['countdown'] != -3:
        raise RuntimeError('Local race did not reach green')
    indices = (output / f'road-{DRIVEN}.idx').read_bytes()
    rows = struct.unpack_from('>H', setup, 0x26)[0]
    if columns == 320 and not height:
        scale = 1 if struct.unpack_from('>H', setup, 0x2e)[0] else 2
        panel_height = min(rows * scale, 256 // count)
        top = (256 - count * panel_height) // 2
        panel_bytes = 320 * panel_height
        total = 320 * 256
        start = 320 * top
    else:
        source_width = struct.unpack_from('>H', setup, 0x24)[0]
        if height:
            scale = 1 if struct.unpack_from('>H', setup, 0x2e)[0] else 2
            panel_bytes = columns * (min(rows * scale, 256 // count) * height // 256)
        else:
            panel_bytes = (columns // 2 if source_width <= 160 else columns) * rows
        total = count * panel_bytes
        start = 0
    panels = [indices[start + p * panel_bytes:start + (p + 1) * panel_bytes] for p in range(count)]
    if len(indices) != total or len(set(panels)) != count or min(map(lambda p: len(set(p)), panels)) < 32:
        raise RuntimeError('Each split-screen viewport must publish a distinct race image')
    with (output / f'frame-{DRIVEN}.ppm').open('rb') as frame:
        if frame.readline() != b'P6\n' or frame.readline().strip() != f'{columns} {height or 256}'.encode():
            raise RuntimeError('The split-screen frame dimensions did not match the requested canvas')
    before = [car_state(output / f'field-{GREEN}.bin', p) for p in range(count)]
    after = [car_state(output / f'field-{DRIVEN}.bin', p) for p in range(count)]
    if (after[port][0] <= 50 or before[port][1:] == after[port][1:]
            or any(before[p] != after[p] for p in range(count) if p != port)):
        raise RuntimeError(f'Throttle on port {port} did not move only its own car')
    return {'start': int(starts[0].stem.rsplit('-', 1)[-1]), 'before': before, 'after': after}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ('exe', 'data', 'output'):
        parser.add_argument('--' + argument, required=True, type=Path)
    parser.add_argument('--players', type=int, choices=(2, 3, 4), default=2)
    parser.add_argument('--columns', type=int, default=320)
    parser.add_argument('--rows', type=int, default=0, help='physical height for a natively sampled race')
    args = parser.parse_args()
    if (not 320 <= args.columns <= 16384 or
            (not args.rows and args.columns % 4) or
            (args.rows and not 256 <= args.rows <= 4320) or args.columns * args.rows > 7680 * 4320):
        parser.error('invalid race canvas dimensions')
    exe, data, output = args.exe.resolve(), args.data.resolve(), args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    prefix = (Path(__file__).resolve().parents[1] / 'tests/local_two_player.input').read_text(encoding='ascii')
    count = args.players
    route = route_for_players(prefix, count)
    report = {f'player_{port + 1}': replay(exe, data, output / f'p{port + 1}', route, count, port, args.columns, args.rows)
              for port in range(count)}
    (output / 'report.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
    print(f'{count} local drivers confirmed. Each viewport published and each input drove only its own car.')


if __name__ == '__main__':
    main()
