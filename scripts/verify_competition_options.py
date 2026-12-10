"""Replay Single Race setup and back navigation from cold launch."""

import argparse
import os
from pathlib import Path
import struct
import subprocess


def replay(exe, data, output, prefix, actions, fields):
    output.mkdir()
    tape = output / 'controls.input'
    with tape.open('w', encoding='ascii', newline='\n') as controls:
        controls.write(prefix)
        for field, action in actions:
            controls.write(f'F {field} J 0 {action} 1\nF {field + 8} J 0 {action} 0\n')
    env = {**os.environ, 'SDL_AUDIODRIVER': 'dummy', 'SDL_VIDEODRIVER': 'dummy', 'XTR_TEST_RACE_SETUP': '1'}
    env.pop('XTR_TEST_SAVE_DIR', None)
    cmd = [exe, data / 'FrontEnd.xtrp', data / 'assets', data / 'art',
           '--replay', tape, '476', output, *map(str, fields)]
    result = subprocess.run(cmd, env=env, capture_output=True, text=True, timeout=30)
    (output / 'replay.log').write_text(result.stdout + result.stderr, encoding='utf8')
    result.check_returncode()
    return result.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('exe', 'data', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    exe, data, output = args.exe.resolve(), args.data.resolve(), args.output.resolve()
    output.mkdir(parents=True)
    prefix = (Path(__file__).resolve().parents[1] / 'tests/single_race_options.input').read_text(encoding='ascii')
    adjusted = output / 'adjusted'
    replay(exe, data, adjusted, prefix, (
        (2430, 5), (2470, 6), (2510, 6), (2570, 4), (2640, 0),
        (3160, 0), (3400, 0), (3650, 0), (3920, 0),
    ), (2448, 2530, 3550, 3800, 4050, 4600))
    starts = list(adjusted.glob('race-setup-*.bin'))
    if len(starts) != 1:
        raise RuntimeError('Changing the opponent count did not start exactly one race')
    local, _, opponents, total = struct.unpack_from('>4H', starts[0].read_bytes(), 0x18)
    if (local, opponents, total) != (1, 5, 6) or not (adjusted / 'road-4600.idx').is_file():
        raise RuntimeError(f'Expected a live six-car grid, got {local} local, {opponents} opponents, {total} total')

    backed_out = output / 'back'
    log = replay(exe, data, backed_out, prefix, ((2430, 5), (2470, 5), (2510, 0)), (2448, 2490, 2590))
    last_field = next(line for line in log.splitlines() if line.startswith('Field 2590,'))
    if 'menu $00876c34' not in last_field or list(backed_out.glob('race-setup-*.bin')):
        raise RuntimeError('Exit from Single Race options did not return to the race-mode menu')
    print('Single Race launched with five computer opponents. Exit returned to the mode menu.')

    # Check the menu around each Exit, not just whether the process survives.
    setup = (Path(__file__).resolve().parents[1] / 'tests/setup_menu_exits.input').read_text(encoding='ascii')
    screens = {
        2140: 0x876ac8, 2190: 0x876a80,  # Players -> Main
        2370: 0x876c34, 2430: 0x876ccc,  # Game Type -> Cup
        2550: 0x876d4c, 2610: 0x876ccc,  # Engine -> Cup
        2910: 0x876d8c, 2970: 0x876d4c,  # Single Race -> Engine
        3030: 0x876d8c, 3270: 0x876c34,  # Engine -> Single Race -> Game Type
        3330: 0x876ac8, 3470: 0x876a80,  # Game Type -> Players -> Main
    }
    exits = output / 'setup-exits'
    log = replay(exe, data, exits, setup, (), tuple(screens))
    for field, address in screens.items():
        line = next((line for line in log.splitlines() if line.startswith(f'Field {field},')), '')
        if f'menu ${address:08x}' not in line:
            raise RuntimeError(f'Expected menu ${address:08x} at field {field}, got {line}')
    if list(exits.glob('race-setup-*.bin')):
        raise RuntimeError('Backing out unexpectedly began a race')
    print('Player count, game type, and both engine exits returned to their previous menus.')


if __name__ == '__main__':
    main()
