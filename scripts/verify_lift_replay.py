"""Compare consecutive SDL port builds, field by field, on an identical tape."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def capture(exe, args, output):
    env = {**os.environ, 'SDL_VIDEODRIVER': 'dummy', 'SDL_AUDIODRIVER': 'dummy'}
    env.pop('XTR_TEST_TRANSLATED_BLOCKS', None)  # Dispatch counts are expected to change across a lift.
    if args.audio_from is not None:
        env['XTR_TEST_AUDIO_FROM'] = str(args.audio_from)
    else:
        env.pop('XTR_TEST_AUDIO_FROM', None)
    if args.require_course_index:
        env['XTR_TEST_TRACK_INDEX'] = '1'
    if args.require_course_tiles:
        env['XTR_TEST_TRACK_TILES'] = '1'
    if args.require_sound_bank:
        env['XTR_TEST_COURSE_SOUND'] = '1'
    if args.require_projection:
        env['XTR_TEST_RACE_PROJECTION'] = '1'
    if args.require_race_setup:
        env['XTR_TEST_RACE_SETUP'] = '1'
    if args.require_race_fields:
        env['XTR_TEST_RACE_FIELDS'] = '1'
    env.pop('XTR_TEST_SAVE_DIR', None)
    data = args.data.resolve()
    cmd = [exe.resolve(), data / 'FrontEnd.xtrp', data / 'assets', data / 'art',
           '--replay', args.tape.resolve(), str(args.start), output,
           *map(str, range(args.first, args.last + 1))]
    run = subprocess.run(cmd, env=env, text=True, capture_output=True, timeout=90)
    (output / 'replay.log').write_text(run.stdout + run.stderr, encoding='utf8')
    return run.returncode, run.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ('baseline', 'candidate', 'data', 'tape', 'output'):
        parser.add_argument('--' + option, required=True, type=Path)
    for option in ('start', 'first', 'last'):
        parser.add_argument('--' + option, required=True, type=int)
    parser.add_argument('--audio-from', type=int)
    parser.add_argument('--require-race', action='store_true', help='Expect published race indices in the window')
    parser.add_argument('--require-course-index', action='store_true', help='Compare the wall and object indices')
    parser.add_argument('--require-course-tiles', action='store_true', help='Compare the relocated chunky tile banks')
    parser.add_argument('--require-sound-bank', action='store_true', help='Compare the relocated samples and records')
    parser.add_argument('--require-projection', action='store_true', help='Compare road projection tables and dirty rows')
    parser.add_argument('--require-race-setup', action='store_true', help='Compare Race startup rules and car state')
    parser.add_argument('--require-race-fields', action='store_true', help='Compare live Race state for every sampled field')
    parser.add_argument('--require-palette-motion', action='store_true', help='Require visible palette animation in the window')
    parser.add_argument('--require-object-motion', action='store_true', help='Require trackside object animation in the window')
    parser.add_argument('--require-transient-effects', action='store_true', help='Require an active transient sprite in the window')
    parser.add_argument('--require-dust', action='store_true', help='Require live wheel or surface particles in the window')
    parser.add_argument('--require-projectile-kind', type=int, action='append', choices=range(1, 27),
                        help='Require the specified live projectile or timed car effect in the window')
    parser.add_argument('--race-starts', type=int, help='Require this many matched Race starts')
    parser.add_argument('--race-exits', type=int, help='Require this many exits with an empty Race heap')
    parser.add_argument('--viewports', type=int, help='Require this many viewport witnesses at start or resume')
    parser.add_argument('--engine-class', type=int, choices=(0, 1, 2), help='Require this engine in all race samples')
    args = parser.parse_args()
    if (args.require_palette_motion or args.require_object_motion or args.require_transient_effects
            or args.require_dust or args.require_projectile_kind):
        args.require_race_fields = True
    counts = (args.race_starts, args.race_exits, args.viewports)
    if any(count is not None for count in counts):
        if any(count is not None and count < 1 for count in counts):
            parser.error('Use positive counts for required Race witnesses')
        args.require_race_setup = True
    if not 0 <= args.start < args.first <= args.last <= 50000 or args.last - args.first >= 725:
        parser.error('Use an ordered replay window of at most 725 fields')
    if args.audio_from is not None and not max(args.start + 1, args.last - 649) <= args.audio_from <= args.last:
        parser.error('Use an audio window of at most 650 fields')
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    report = {
        'baseline_sha256': digest(args.baseline), 'candidate_sha256': digest(args.candidate),
        'input_sha256': digest(args.tape), 'range': [args.first, args.last],
    }
    with tempfile.TemporaryDirectory(dir=output, prefix='frames-') as scratch:
        scratch = Path(scratch)
        folders = (scratch / 'baseline', scratch / 'candidate')
        for label, exe, folder in zip(('baseline', 'candidate'), (args.baseline, args.candidate), folders):
            folder.mkdir()
            code, stdout = capture(exe, args, folder)
            shutil.copyfile(folder / 'replay.log', output / f'{label}.log')
            if code:
                raise RuntimeError(f'{label} replay exited {code}. See {output / (label + ".log")}')
            report[f'{label}_runtime'] = stdout.strip().splitlines()[-1]

        hashes = []
        for folder in folders:
            hashes.append({p.name: digest(p) for p in folder.iterdir() if p.name != 'replay.log'})
        pictures = sum(name.endswith('.ppm') for name in hashes[0])
        if pictures != args.last - args.first + 1:
            raise RuntimeError('Reference replay did not capture the requested field window')
        if args.require_race and not any(name.endswith('.idx') for name in hashes[0]):
            raise RuntimeError('Reference replay did not publish a race frame')
        if args.require_race_fields:
            fields = {name.removeprefix('road-').removesuffix('.idx') for name in hashes[0] if name.endswith('.idx')}
            witnesses = {p.stem.removeprefix('field-') for p in folders[0].glob('field-*.bin')}
            palettes = {p.stem.removeprefix('palette-') for p in folders[0].glob('palette-*.rgb')}
            if not fields or fields != witnesses or fields != palettes:
                raise RuntimeError('Reference replay did not witness every sampled race field')
            palette_versions = len({hashes[0][f'palette-{field}.rgb'] for field in fields})
            if args.require_palette_motion and palette_versions < 2:
                raise RuntimeError('No palette animation in the sampled race window')
            report['race_field_witnesses'] = len(witnesses)
            report['palette_versions'] = palette_versions
            object_versions = []
            for prefix in ('prototypes', 'shapes'):
                names = {p.stem.rsplit('-', 1)[-1] for p in folders[0].glob(f'{prefix}-*.bin')}
                if fields != names:
                    raise RuntimeError(f'Reference replay did not witness {prefix} for every sampled field')
                versions = len({hashes[0][f'{prefix}-{field}.bin'] for field in fields})
                object_versions.append(versions)
                report[f'{prefix}_versions'] = versions
            if args.require_object_motion and max(object_versions) < 2:
                raise RuntimeError('No course object animation in the sampled race window')
            effects = {p.stem.rsplit('-', 1)[-1]: p for p in folders[0].glob('effects-*.bin')}
            if fields != effects.keys():
                raise RuntimeError('Reference replay did not witness effects for every sampled field')
            kinds = set()
            dust_kinds = set()
            projectile_kinds = set()
            for path in effects.values():
                data = path.read_bytes()
                if not data[0] & 0x80:
                    for pos in range(2, 2 + 48 * 18, 18):
                        if any(data[pos + 2:pos + 6]):
                            kinds.add(int.from_bytes(data[pos:pos + 2], 'big', signed=True))
                projectile_pool = 2 + 48 * 18 + 2 + 150 * 16
                left = int.from_bytes(data[projectile_pool:projectile_pool + 2], 'big', signed=True) + 1
                for pos in range(projectile_pool + 2, projectile_pool + 2 + 41 * 36, 36):
                    if left <= 0:
                        break
                    kind = int.from_bytes(data[pos:pos + 2], 'big', signed=True)
                    if kind:
                        left -= 1
                        projectile_kinds.add(kind)
                dust = memoryview(data)[-8 * 0x1e8:]
                for bank in range(0, len(dust), 0x1e8):
                    left = int.from_bytes(dust[bank:bank + 2], 'big', signed=True) + 1
                    for pos in range(bank + 2, bank + 2 + 30 * 16, 16):
                        if left <= 0:
                            break
                        x = int.from_bytes(dust[pos + 2:pos + 4], 'big', signed=True)
                        if x:
                            left -= 1
                        if x > 0:
                            dust_kinds.add(int.from_bytes(dust[pos:pos + 2], 'big', signed=True))
            if args.require_transient_effects and not kinds:
                raise RuntimeError('No active transient sprite in the sampled race window')
            report['transient_effect_kinds'] = sorted(kinds)
            if args.require_dust and not dust_kinds:
                raise RuntimeError('No wheel or surface particles in the sampled race window')
            report['dust_effect_kinds'] = sorted(dust_kinds)
            if missing := set(args.require_projectile_kind or ()) - projectile_kinds:
                raise RuntimeError(f'Projectile or timed effect kinds not observed: {sorted(missing)}')
            report['projectile_kinds'] = sorted(projectile_kinds)
        if args.require_course_index and not any(name.startswith('track-') for name in hashes[0]):
            raise RuntimeError('Reference replay did not observe a course preview')
        if args.require_course_tiles and 'race-tiles.bin' not in hashes[0]:
            raise RuntimeError('Reference replay did not observe the live tile banks')
        if args.require_sound_bank and 'race-sound-bank.bin' not in hashes[0]:
            raise RuntimeError('Reference replay did not observe the live sound bank')
        if args.require_projection and not any(name.startswith('projection-') for name in hashes[0]):
            raise RuntimeError('Reference replay did not observe the live projection table')
        if args.require_race_setup:
            starts = sorted(int(Path(name).stem.split('-')[-1]) for name in hashes[0] if name.startswith('race-setup-'))
            if not starts or (args.race_starts is not None and len(starts) != args.race_starts):
                raise RuntimeError(f'Unexpected Race starts in the reference replay: {starts}')
            report['race_setup_fields'] = starts
        if args.race_exits is not None:
            exits = []
            for folder in folders:
                fields = []
                for path in folder.glob('race-heap-exit-*.bin'):
                    data = path.read_bytes()
                    if len(data) != 806 or any(data[:804]):
                        raise RuntimeError(f'{folder.name} Race heap is not empty at {path.name}')
                    fields.append(int(path.stem.rsplit('-', 1)[1]))
                exits.append(sorted(fields))
            if len(exits[0]) != args.race_exits or exits[0] != exits[1]:
                raise RuntimeError(f'Unexpected Race exits (reference, candidate): {exits}')
            report['race_heap_exit_fields'] = exits[0]
        if args.viewports is not None:
            viewports = sorted(int(path.stem.rsplit('-', 1)[1]) for path in folders[0].glob('viewport-*.bin'))
            if len(viewports) != args.viewports:
                raise RuntimeError(f'Unexpected viewport witnesses in the reference replay: {viewports}')
            report['viewport_fields'] = viewports
        if args.engine_class is not None:
            telemetry = tuple(folders[0].glob('race-*.json'))
            if not telemetry or any(json.loads(p.read_bytes())['engine_class'] != args.engine_class
                                    for p in telemetry):
                raise RuntimeError('Reference replay did not drive the requested engine class')
        if args.audio_from is not None and 'race-s16le.pcm' not in hashes[0]:
            raise RuntimeError('Reference replay did not capture the requested audio')
        different = sorted(name for name in hashes[0].keys() | hashes[1].keys()
                           if hashes[0].get(name) != hashes[1].get(name))
        report['artifacts'] = len(hashes[0])
        report['differences'] = different
        for name in different[:3]:
            for folder in folders:
                if (folder / name).is_file():
                    shutil.copyfile(folder / name, output / f'{folder.name}-{name}')
        (output / 'report.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf8')
        if different:
            raise RuntimeError(f'{len(different)} comparisons differ. First result is {different[0]}')
    print(f'{pictures} consecutive fields and {report["artifacts"]} replay artifacts match')


if __name__ == '__main__':
    main()
