"""Build and stage XTR from a submodule or standalone checkout."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tomllib

from prepare_recomp import ROOT, in_lifts, lift_boundaries, prepare, select_code


def run(*command, cwd=ROOT):
    subprocess.run([str(p) for p in command], cwd=cwd, check=True)


def git_output(cwd, *args):
    return subprocess.check_output(['git', *args], cwd=cwd, text=True).strip()


def verify_lifts(generated):
    spans, entries = lift_boundaries()
    table = (generated / 'block_table.cpp').read_text(encoding='utf8')
    blocks = re.findall(r'\{0x([0-9a-f]+)u,\s*&block_', table)
    if not blocks or any(in_lifts(int(pc, 16), spans) for pc in blocks):
        raise RuntimeError('Generated block table does not respect the C lift boundaries')

    # A cut can have more than one caller-facing entry. Check static
    # successors in the core's emitted C++ before linking. Indirect
    # dispatch still depends on the captured runtime tests.
    targets = re.compile(
        r'\breturn (0x[0-9a-f]+)u;'
        r'|\btarget = (0x[0-9a-f]+)u & rt\.address_mask\('
        r'|\bnext = taken \? (0x[0-9a-f]+)u : (0x[0-9a-f]+)u;'
    )
    source_list = (generated / 'sources.cmake').read_text(encoding='utf8')
    sources = sorted(set(re.findall(r'\bblocks_\d+\.cpp\b', source_list)))
    if not sources:
        raise RuntimeError('Generated source list has no blocks to check for C lift entries')
    for stem in sources:
        for values in targets.findall((generated / stem).read_text(encoding='utf8')):
            for value in filter(None, values):
                pc = int(value, 16)
                if pc not in entries and in_lifts(pc, spans):
                    raise RuntimeError(f'{stem} jumps to {pc:#x}, inside a C lift without an entry')


def build_race_rules_oracle(arecomp, build, contract):
    # Compile the original rules selected by the oracles from the checked banks.
    ranges = ((0x86d0c4, 0x86d15e), (0x86d278, 0x86d2a4), (0x86d926, 0x86dafc), (0x86dafc, 0x86db24),
              (0x86dcfc, 0x86dde2), (0x86df3a, 0x86dfa4), (0x86e1b8, 0x86e2de), (0x86e31e, 0x86e3b4), (0x86e486, 0x86e5e2),
              (0x86e68e, 0x86e73e), (0x86e756, 0x86e798), (0x86f5b2, 0x86f674), (0x87bfaa, 0x87bfd0),
              (0x86f022, 0x86f118), (0x8739de, 0x873a2a), (0x873f7c, 0x873f92),
              (0x873fa2, 0x873fb8), (0x8740c2, 0x8740d6),
              (0x86eaca, 0x86ebc2), (0x86ebf6, 0x86ed88), (0x86ed88, 0x86edcc), (0x86ee4c, 0x86f022),
              (0x86f2ea, 0x86f3f2),
              (0x86f686, 0x86f7c2), (0x86fbd6, 0x86fe16), (0x86fe40, 0x8701bc),
              (0x8701ca, 0x870708), (0x87074c, 0x870798), (0x870976, 0x870994),
              (0x870b0a, 0x870b9e), (0x870d16, 0x870d36), (0x870ee6, 0x870f5e),
              (0x870ff2, 0x871058), (0x871216, 0x8712e8), (0x8736ee, 0x873728), (0x8742e4, 0x87436c),
              (0x86dbce, 0x86dc16), (0x87157e, 0x871844), (0x8719c4, 0x871b90), (0x872f08, 0x873042),
              (0x872b2e, 0x872f08), (0x8730f8, 0x873190), (0x873284, 0x87335a),
              (0x8734e0, 0x8737c2), (0x8737c2, 0x8738b8), (0x8738b8, 0x87392a), (0x873984, 0x8739de),
              (0x873a50, 0x873a98), (0x873b4c, 0x873d1c), (0x873fd6, 0x873ff2),
              (0x873ffe, 0x874030), (0x87405c, 0x8740d6),
              (0x873d1c, 0x873f54), (0x87b546, 0x87b5b6), (0x87b7c8, 0x87b802),
              (0x884428, 0x8844de), (0x8845f8, 0x8856c8), (0x88593a, 0x885940), (0x8859e4, 0x885f62),
              (0x8862fa, 0x886402), (0x886468, 0x886d08),
              (0x8dd8b6, 0x8dd8d6), (0x8dda60, 0x8ddc18), (0x8ddd3c, 0x8ddd7e),
              (0x911a8a, 0x911e86), (0x911f52, 0x911fca),
              (0x912816, 0x912952), (0x9134a0, 0x913548), (0x913e20, 0x913e94), (0x913f36, 0x913fac),
              (0x9141ae, 0x9149aa), (0x914a1e, 0x91520c),
              (0x915210, 0x9152a4),
              (0x915646, 0x9161e2), (0x916246, 0x9162d8), (0x9168ea, 0x916b24), (0x916c24, 0x916cd4),
              (0x91633e, 0x9166e8), (0x9166f4, 0x916704), (0x916eb6, 0x916ecc),
              (0x916ef6, 0x91705a), (0x9170f6, 0x917294),
              (0x917a04, 0x917b24), (0x917b48, 0x917d82), (0x917d8e, 0x918122),
              (0x9184b6, 0x9186b8), (0x9187d0, 0x918918), (0x918ac8, 0x918ba0), (0x919a3e, 0x919ace),
              (0x919d54, 0x919e76), (0x919e76, 0x919e9e), (0x91a91a, 0x91ab64), (0x91ad0a, 0x91ae02), (0x91af10, 0x91b082),
              (0x91b30c, 0x91b6a0), (0x91c762, 0x91c7b6),
              (0x91c8ae, 0x91c8f8), (0x91c926, 0x91ca64), (0x91cb38, 0x91cb78),
              (0x91cd50, 0x91cd88), (0x91d494, 0x91d522), (0x91d5a0, 0x91d5c4),
              (0x91ddf2, 0x91e83e), (0x91fd88, 0x91fdb6))
    source = (ROOT / 'recomp/frontend.toml').read_text(encoding='utf8')
    code = tomllib.loads(source)['code']
    setup_actions = {0x86eaca, 0x86eaf6, 0x86eb04, 0x86eb3a, 0x86eb7c, 0x86eb8a, 0x86eb98, 0x86eba6, 0x86ebb4}
    post_race = {0x872b2e, 0x872b44, 0x872b50, 0x872b5c, 0x872b70, 0x872b88, 0x872b94, 0x872bac,
                 0x872be0, 0x872be4, 0x872bf6, 0x872c6c, 0x8732d6, 0x8732f6}
    player_menu = {0x86e6a4, 0x86e6b6, 0x86e6b8, 0x86e6ca, 0x86e6cc}
    arena_menu = {0x86f022, 0x86f04a, 0x86f09e, 0x873a04, 0x873fa2, 0x873fb0, 0x919e0a}
    competition_menu = {0x86eee0, 0x86ef70, 0x86efb0, 0x86eff0, 0x86f31a, 0x86f394, 0x86f3c6}
    entries = sorted({pc for pc in code['entry_points'] if in_lifts(pc, ranges)} | player_menu | arena_menu
                     | setup_actions | post_race | competition_menu | {0x86dd66, 0x86dd88, 0x870d16, 0x873c68, 0x912816})
    manifest = contract / 'race-rules-oracle.toml'
    manifest.write_text(select_code(source, entries, ranges), encoding='utf8', newline='\n')
    fragment = build / 'race-rules-oracle'
    run(arecomp, 'fragment', manifest, '--output', fragment)
    return fragment


def framework_source(build, provided):
    if provided:
        path = provided.resolve()
    elif (ROOT.parent.parent.parent / 'tools/arecomp/src/main.cpp').is_file():
        path = ROOT.parent.parent.parent  # Use the live framework when this is its submodule.
    else:
        # A standalone checkout fetches only the pinned build components
        # from this repository. It never needs the full framework checkout.
        pin = json.loads((ROOT / 'recomp/baseline.json').read_text(encoding='utf8'))
        path = build / 'toolchain-source'
        if not (path / '.git').exists():
            path.mkdir(parents=True, exist_ok=True)
            run('git', 'init', cwd=path)
        ready = subprocess.run(['git', 'cat-file', '-e', pin['toolchain_commit'] + '^{commit}'], cwd=path,
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0
        if not ready:
            remote = git_output(ROOT, 'remote', 'get-url', 'origin')
            run('git', 'fetch', '--depth=1', remote, pin['toolchain_ref'], cwd=path)
        head = subprocess.run(['git', 'rev-parse', '--verify', 'HEAD'], cwd=path, text=True, capture_output=True)
        if head.returncode:
            run('git', 'checkout', '--detach', pin['toolchain_commit'], cwd=path)
        if git_output(path, 'rev-parse', 'HEAD') != pin['toolchain_commit']:
            raise RuntimeError('Baseline toolchain commit changed. Use a fresh --build-dir or --framework-dir.')
    if not (path / 'tools/arecomp/src/main.cpp').is_file():
        raise ValueError(f'No Amiga recompiler source in {path}')
    return path


def build_native(args):
    build = args.build_dir.resolve()
    framework = framework_source(build, args.framework_dir)
    suffix = '.exe' if os.name == 'nt' else ''
    jobs = str(args.jobs)
    compilers = [f'-DCMAKE_{lang}_COMPILER={shutil.which(name) or name}'
                 for lang, name in (('C', args.cc), ('CXX', args.cxx)) if name]
    if args.arecomp is None:
        compiler = build / 'compiler'
        run('cmake', '-S', framework, '-B', compiler, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release',
            '-DARECOMP_BUILD_TESTS=OFF', '-DARECOMP_WITH_CHIPSET=ON', *compilers)
        run('cmake', '--build', compiler, '--target', 'arecomp', '--parallel', jobs)
        arecomp = compiler / 'bin' / ('arecomp' + suffix)
    else:
        arecomp = args.arecomp.resolve()
    manifest = prepare(build / 'contract')
    fragment = build / 'fragment'
    run(arecomp, 'fragment', manifest, '--output', fragment)
    verify_lifts(fragment / 'generated')
    native = build / 'native'
    options = [f'-DXTR_FRAMEWORK_DIR={framework}', f'-DXTR_FRONTEND_ROUTE_FRAGMENT_DIR={fragment}',
               f'-DXTR_FRONTEND_ROUTE_CONTRACT_DIR={ROOT / "recomp"}',
               f'-DXTR_BUILD_TESTS={"ON" if args.test else "OFF"}']
    if args.test:
        oracle = build_race_rules_oracle(arecomp, build, manifest.parent)
        options.append(f'-DXTR_RACE_RULES_ORACLE_DIR={oracle}')
    if args.sdl3_dir:
        options.append(f'-DSDL3_DIR={args.sdl3_dir.resolve()}')
    run('cmake', '-S', ROOT, '-B', native, '-G', 'Ninja', '-DCMAKE_BUILD_TYPE=Release', *compilers, *options)
    tests = ['xtr_launch_input_test', 'xtr_race_clock_test', 'xtr_lap_record_test',
             'xtr_track_picker_test', 'xtr_cup_grid_test', 'xtr_cup_flow_test', 'xtr_menu_art_test', 'xtr_driver_art_test',
             'xtr_single_opponents_test', 'xtr_menu_race_test', 'xtr_track_chunks_test',
             'xtr_race_sfx_test', 'xtr_race_sound_transport_test', 'xtr_tracker_test', 'xtr_race_steering_test',
             'xtr_control_editor_test', 'xtr_sdl_controls_test',
             'xtr_race_throttle_test', 'xtr_race_surface_test', 'xtr_race_motion_test',
             'xtr_race_ground_test', 'xtr_race_wall_test', 'xtr_race_car_contact_test',
             'xtr_race_car_impulse_test', 'xtr_race_random_test',
             'xtr_race_ai_test', 'xtr_race_ai_route_test', 'xtr_race_driver_input_test',
             'xtr_race_view_pose_test', 'xtr_race_backdrop_test',
             'xtr_race_projection_test', 'xtr_race_raster_test',
             'xtr_race_scene_test', 'xtr_race_sprite_test', 'xtr_race_sprite_view_test',
             'xtr_race_sprite_art_test', 'xtr_race_standings_test',
             'xtr_race_checkpoints_test', 'xtr_race_results_test', 'xtr_race_export_test',
             'xtr_race_setup_test', 'xtr_race_heap_test', 'xtr_race_lifecycle_test',
             'xtr_race_field_test', 'xtr_race_palette_test', 'xtr_race_object_motion_test',
             'xtr_race_effects_test', 'xtr_projectile_oracle_test', 'xtr_item_oracle_test',
             'xtr_arena_oracle_test', 'xtr_track_contact_oracle_test', 'xtr_car_motion_oracle_test',
             'xtr_control_scan_oracle_test', 'xtr_start_signal_oracle_test', 'xtr_hud_oracle_test',
             'xtr_pause_oracle_test', 'xtr_display_scratch_oracle_test', 'xtr_menu_frontend_oracle_test',
             'xtr_menu_text_oracle_test', 'xtr_menu_driver_oracle_test',
             'xtr_menu_preview_oracle_test', 'xtr_season_flow_oracle_test', 'xtr_finish_screen_oracle_test',
             'xtr_startup_catalog_oracle_test', 'xtr_frontend_startup_oracle_test'] if args.test else []
    targets = ['xtr_frontend', *tests]
    run('cmake', '--build', native, '--target', *targets, '--parallel', jobs)
    if args.test:
        run('ctest', '--test-dir', native, '--output-on-failure')
    shutil.copytree(ROOT / 'data', native / 'data', dirs_exist_ok=True)
    executable = native / ('xtr_frontend' + suffix)
    if not executable.is_file():
        raise RuntimeError(f'Build completed without {executable}')
    return executable


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir', type=Path, default=ROOT / 'build')
    parser.add_argument('--framework-dir', type=Path)
    parser.add_argument('--arecomp', type=Path, help='Use a compatible prebuilt recompiler')
    parser.add_argument('--sdl3-dir', type=Path, help='Directory containing SDL3Config.cmake')
    parser.add_argument('--cc', help='C compiler passed to CMake')
    parser.add_argument('--cxx', help='C++ compiler passed to CMake')
    parser.add_argument('--test', action='store_true', help='Also run the lifted C unit tests')
    parser.add_argument('--jobs', type=int, default=min(os.cpu_count() or 1, 12))
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    print(f'Run {build_native(args)}', flush=True)


if __name__ == '__main__':
    main()
