"""Build and validate stellaris-engine-fixes against local game executables."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
PROJECT = ROOT
BUILD = PROJECT / 'build'
STEAM_452_SHA256 = '400df27c82ddc845aa9dce79bd468d81f18f060d299cd263e3afa93aef4f7a83'
WINDOWS_IMAGE = re.compile(r'stellaris_(\d+)_(steam|gog)\.exe', re.IGNORECASE)
LINUX_IMAGE = re.compile(r'stellaris_?(\d+)_linux', re.IGNORECASE)

UNIT_TESTS = (
    'ini_test',
    'logging_test',
    'proxy_test',
    'versioncheck_test',
    'updatedialog_test',
    'game_imports_test',
    'natsort_test',
    'patchregistry_test',
    'hooks_test',
    'shipmodifier_test',
    'numericspeed_test',
    'shipreuse_test',
    'modifiermerge_test',
    'modifierclone_test',
    'designvalues_test',
    'rebuildcauses_test',
    'triggerdispatch_test',
    'combatwork_test',
    'factionapproval_test',
    'armynames_test',
    'modifiercurve_test',
    'stockpiledecay_test',
    'joblimits_test',
    'totalwar_test',
    'specieslist_test',
    'empirequotas_test',
    'empirequotas_editor_test',
    'headless_test',
    'hyperlanechoice_test',
    'hyperlanedistances_test',
    'pathcache_test',
    'saveformat_test',
    'startup_index_test',
    'gui_caches_test',
    'modifiercascade_test',
    'income_test',
    'incomeaccumulator_test',
    'pdxstore_test',
    'alloctest/alloc_host',
    'mpstore-runtime-test/mpstore_runtime_test',
    'starbasetemplates_test',
    'starbasetemplates_panel_test',
    'starbasetemplates_editor_test',
    'starbasetemplates_share_test',
    'starbasetemplates_reserve_test',
    'starbaseautoupgrade_test',
    'shipyardreinforce_test',
    'shipdesignlibrary_test',
    'outlinerwars_test',
    'espionagerepeat_test',
    'fleetautomation_test',
    'starbasetemplates_commands_test',
    'starbasetemplates_reader_test',
)
IMAGE_TESTS = (
    'proxy_test',
    'versioncheck_test',
    'updatedialog_test',
    'locate_test',
    'uishortcuts_test',
    'mpchecksum_test',
    'mpstore_test',
    'incomescaling_test',
    'incomeatomic_test',
    'incomeproducers_test',
    'incomelifetime_test',
    'resourceoverflow_test',
    'fixedpointoverflow_test',
    'numeric_test',
    'resourceledger_test',
    'resourcebatch_test',
    'numericdisplay_test',
    'diplomacy_test',
    'diploscores_test',
    'diploloans_test',
    'diplovotes_test',
    'diplodisplay_test',
    'federationsums_test',
    'shipformula_test',
    'shipstats_test',
    'componentmath_test',
    'shipdamage_test',
    'designcache_test',
    'fleetstats_test',
    'countrytotals_test',
    'forecast_test',
    'scriptmath_test',
    'districtguard_test',
    'shipregen_test',
    'modifierlookup_test',
    'numeric-install-test/numeric_install_test',
    'starbasetemplates_native_test',
    'shipdesignlibrary_native_test',
    'outlinerwars_native_test',
    'espionagerepeat_native_test',
    'fleetautomation_native_test',
    'spawnsystem_native_test',
    'starbase-install-test/starbasetemplates_install_test',
)
ORACLES = ('test_numeric_math', 'test_numeric_big', 'test_combat_math')
BASELINE_TESTS = {'locate_test', 'mpchecksum_test', 'mpstore_test'}
# Where the start-up test borrows the DLLs each store's exe imports (steam_api64 or Galaxy64,
# PDXSDK, nakama-sdk). Override with --steam-game / --gog-game.
STORE_FOLDERS = {
    'steam': Path(r'C:\Program Files (x86)\Steam\steamapps\common\Stellaris'),
    'gog': Path(r'C:\Program Files (x86)\GOG Galaxy\Games\Stellaris'),
}
# Exit codes for "the exe's imports didn't load": the borrowed DLLs don't fit this exe.
IMPORT_FAILURES = {
    0xC0000135: 'a DLL the exe imports is missing',
    0xC0000139: 'the borrowed DLLs lack an export this exe imports',
    0xC000007B: 'a borrowed DLL has the wrong format',
}


def discover(version):
    windows, linux = [], []
    for path in sorted((ROOT / 'executables').iterdir()):
        if not path.is_file():
            continue
        for pattern, images in ((WINDOWS_IMAGE, windows), (LINUX_IMAGE, linux)):
            match = pattern.fullmatch(path.name)
            if match and (version is None or match[1] == version):
                images.append(path)
    return windows, linux


def sha256(path):
    digest = hashlib.sha256()
    with path.open('rb') as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b''):
            digest.update(chunk)
    return digest.hexdigest()


def is_linux_x64(path):
    with path.open('rb') as source:
        header = source.read(64)
    return (
        len(header) == 64
        and header.startswith(b'\x7fELF\x02\x01\x01')
        and struct.unpack_from('<HHI', header, 16) in ((2, 62, 1), (3, 62, 1))
    )


def run(report_dir, group, name, command, timeout=120):
    log = report_dir / group / f'{name}.log'
    log.parent.mkdir(parents=True, exist_ok=True)
    scratch = str(report_dir / 'tmp')
    with log.open('wb') as output:
        try:
            result = subprocess.run(
                command,
                cwd=PROJECT,
                stdout=output,
                stderr=subprocess.STDOUT,
                timeout=timeout,
                env=os.environ | {'TEMP': scratch, 'TMP': scratch},
            )
            exit_code, error = result.returncode, None
        except subprocess.TimeoutExpired:
            exit_code, error = None, f'timed out after {timeout} seconds'
        except OSError as exc:
            exit_code, error = None, str(exc)
        if error:
            output.write(f'\n{error}\n'.encode('utf-8', errors='replace'))
    status = 'PASS' if exit_code == 0 else 'FAIL'
    if status == 'FAIL':
        print(f'  FAIL {group}/{name} ({error or f"exit {exit_code}"}). See {log}', flush=True)
    return {
        'name': name,
        'status': status,
        'exit_code': exit_code,
        'error': error,
        'log': log.relative_to(report_dir).as_posix(),
    }


def startup(report_dir, group, exe, store_folder):
    """Runs the exe with the built mod until every hook is in (SEF_AUDIT_EXIT) and reads its log.

    Catches what the pattern tests can't: code that runs in DllMain, and locators that fail
    because a feature installed earlier changed what they look for. Any ERROR line fails.
    """
    log = report_dir / group / 'startup.log'
    log.parent.mkdir(parents=True, exist_ok=True)
    result = {'name': 'startup', 'status': 'FAIL', 'exit_code': None, 'error': None,
              'log': log.relative_to(report_dir).as_posix()}
    if store_folder is None or not store_folder.is_dir():
        result['status'], result['error'] = 'SKIP', f'no game folder to borrow DLLs from ({store_folder})'
        log.write_text(result['error'] + '\n', encoding='utf-8')
        return result
    work = Path(tempfile.mkdtemp(prefix='startup-', dir=report_dir / group))
    try:
        try:
            os.link(exe, work / 'stellaris.exe')
        except OSError:
            shutil.copyfile(exe, work / 'stellaris.exe')
        for dll in store_folder.glob('*.dll'):
            if dll.name.lower() != 'winmm.dll':
                shutil.copyfile(dll, work / dll.name)
        shutil.copyfile(BUILD / 'winmm/winmm.dll', work / 'winmm.dll')
        shutil.copyfile(BUILD / 'winmm/stellaris-engine-fixes.ini', work / 'stellaris-engine-fixes.ini')
        env = {k: v for k, v in os.environ.items() if k != 'SEF_AUDIT_WRITES'} | {'SEF_AUDIT_EXIT': '1'}
        try:
            code = subprocess.run([work / 'stellaris.exe'], cwd=work, env=env, timeout=180,
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode & 0xFFFFFFFF
        except subprocess.TimeoutExpired:
            code = None
        result['exit_code'] = code
        mod_log = work / 'stellaris-engine-fixes.log'
        text = mod_log.read_text(encoding='utf-8', errors='replace') if mod_log.is_file() else ''
        errors = [line for line in text.splitlines() if ' ERROR ' in line]
        if code in IMPORT_FAILURES:
            result['status'] = 'SKIP'
            result['error'] = f'exit 0x{code:08X}: {IMPORT_FAILURES[code]} (from {store_folder})'
        elif code is None:
            result['error'] = 'timed out after 180 seconds'
        elif code != 0:
            result['error'] = f'exit 0x{code:08X}, after: {text.splitlines()[-1] if text else "(no log)"}'
        elif 'setup_ms=' not in text:
            result['error'] = 'exited before every hook was in (no setup_ms line)'
        elif errors:
            result['error'] = f'{len(errors)} ERROR line(s): ' + ' | '.join(e.split(' ', 1)[-1] for e in errors)
        else:
            result['status'] = 'PASS'
        log.write_text((result['error'] or 'ok') + '\n\n' + text, encoding='utf-8')
    finally:
        shutil.rmtree(work, ignore_errors=True)
    if result['status'] == 'FAIL':
        print(f'  FAIL {group}/startup ({result["error"]}). See {log}', flush=True)
    elif result['status'] == 'SKIP':
        print(f'  SKIP {group}/startup ({result["error"]})', flush=True)
    return result


def summarize(group, results):
    passed = sum(result['status'] == 'PASS' for result in results)
    skipped = sum(result['status'] == 'SKIP' for result in results)
    print(f'{group} | {passed}/{len(results) - skipped} passed' + (f', {skipped} skipped' if skipped else ''),
          flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    images = parser.add_mutually_exclusive_group()
    images.add_argument('--version', help='select a version in executables/ (e.g. 4.5.4 or 454)')
    images.add_argument('--exe', action='append', type=Path, help='select a Windows image; repeat for more')
    parser.add_argument('--skip-build', action='store_true', help='use the existing build outputs')
    parser.add_argument('--steam-game', type=Path, default=STORE_FOLDERS['steam'],
                        help='Steam game folder; the start-up test borrows its DLLs')
    parser.add_argument('--gog-game', type=Path, default=STORE_FOLDERS['gog'],
                        help='GOG game folder; the start-up test borrows its DLLs')
    parser.add_argument('--skip-startup', action='store_true', help="don't run the exes with the mod")
    args = parser.parse_args()
    if os.name != 'nt':
        parser.error('the DLL and native test suite require Windows')
    if args.version is not None and not re.fullmatch(r'[0-9]+(?:\.[0-9]+)*', args.version):
        parser.error('--version must use digits, with optional dots')
    version = args.version.replace('.', '') if args.version else None
    if args.exe:
        windows, linux = list(dict.fromkeys(path.resolve() for path in args.exe)), []
    else:
        try:
            windows, linux = discover(version)
        except OSError as exc:
            parser.error(str(exc))
    if not windows:
        parser.error('no Windows game executables selected')
    for path in windows:
        if not path.is_file():
            parser.error(f'executable not found: {path}')

    # Keep new native tests from silently falling out of the matrix. These two
    # sources are a support DLL and a manual loader probe, respectively.
    registered = {Path(name).name for name in UNIT_TESTS + IMAGE_TESTS}
    sources = {path.stem for path in (PROJECT / 'test').glob('*.cpp')}
    missing = sources - registered - {'alloc_testdll', 'static_import_test'}
    if missing:
        parser.error('register native tests in the validation suite: ' + ', '.join(sorted(missing)))

    BUILD.mkdir(exist_ok=True)
    report_dir = Path(tempfile.mkdtemp(prefix='validation-', dir=BUILD))
    (report_dir / 'tmp').mkdir()
    print(f'Logs and report | {report_dir}', flush=True)
    report = {'build': None, 'proxy_sha256': None, 'unit_tests': [], 'images': []}
    if not args.skip_build:
        print('Building engine fixes and native tests', flush=True)
        report['build'] = run(
            report_dir, 'build', 'build', [os.environ.get('COMSPEC', 'cmd.exe'), '/d', '/c', 'build.bat'], timeout=None
        )
    built = args.skip_build or report['build']['status'] == 'PASS'
    failed = not built
    if built:
        proxy = BUILD / 'winmm/winmm.dll'
        if proxy.is_file():
            report['proxy_sha256'] = sha256(proxy)
        results = report['unit_tests']
        for name in UNIT_TESTS:
            results.append(run(report_dir, 'unit', Path(name).name, [BUILD / f'{name}.exe']))
        results.append(run(report_dir, 'unit', 'sef-updater', [BUILD / 'winmm/sef-updater.exe', '--self-test']))
        for name in ORACLES:
            results.append(run(report_dir, 'unit', name, [sys.executable, ROOT / 'tools' / f'{name}.py']))
        summarize('Unit tests and arithmetic oracles', results)
        failed |= any(result['status'] != 'PASS' for result in results)

        for index, path in enumerate(windows, 1):
            digest = sha256(path)
            baseline = digest == STEAM_452_SHA256
            results = []
            report['images'].append(
                {
                    'path': str(path),
                    'platform': 'windows',
                    'sha256': digest,
                    'baseline_rva_checks': baseline,
                    'tests': results,
                }
            )
            group = f'{index:02d}-{path.stem}'
            for name in IMAGE_TESTS:
                command = [BUILD / f'{name}.exe', path]
                if baseline and name in BASELINE_TESTS:
                    command.append('--expect-known')
                results.append(run(report_dir, group, Path(name).name, command))
            if not args.skip_startup:
                match = WINDOWS_IMAGE.fullmatch(path.name)
                store = match[2].lower() if match else 'steam'
                results.append(startup(report_dir, group, path, args.gog_game if store == 'gog' else args.steam_game))
            summarize(path.name, results)
            failed |= any(result['status'] == 'FAIL' for result in results)

        for path in linux:
            valid = is_linux_x64(path)
            status = 'inventory_only' if valid else 'invalid_elf'
            report['images'].append({'path': str(path), 'platform': 'linux', 'sha256': sha256(path), 'status': status})
            print(f'{path.name} | {"ELF x86-64, inventory only" if valid else "FAIL: expected ELF x86-64"}', flush=True)
            failed |= not valid

    report['status'] = 'FAIL' if failed else 'PASS'
    report_path = report_dir / 'report.json'
    report_path.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(f'{report["status"]} | {report_path}')
    return int(failed)


if __name__ == '__main__':
    sys.exit(main())
