"""Seven grouped release integration checks, entirely in private fixtures."""
from pathlib import Path
import hashlib
import json
import os
import shutil
import subprocess
import uuid
import zipfile

ROOT = Path(__file__).resolve().parent
LIVE = Path(r'D:\SteamLibrary\steamapps\common\Operation Lovecraft Fallen Doll Playtest')
EXE = Path('Paralogue/Binaries/Win64/Paralogue-Win64-Shipping.exe')
PAK = Path('Paralogue/Content/Paks/Pak02.pak')
BIN = Path('Paralogue/Binaries/Win64')
RT = BIN / 'ue4ss/UE4SS.dll'
MODS = BIN / 'ue4ss/Mods'
OWN = MODS / 'fd_experiment_anywhere'

def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()

def quote(value):
    return "'" + str(value).replace("'", "''") + "'"

def main():
    build = ROOT / '_build/release-installer-fixtures' / uuid.uuid4().hex
    assert build.resolve().is_relative_to((ROOT / '_build').resolve())
    build.mkdir(parents=True)
    package = build / 'package'
    package.mkdir()
    version=json.loads((ROOT / 'package-manifest.json').read_text(encoding='utf-8'))['version']
    with zipfile.ZipFile(ROOT / 'dist' / f'FDExperimentAnywhere-Playtest-v{version}-with-UE4SS.zip') as archive:
        assert len(archive.namelist()) == 18
        for name in archive.namelist():
            target = package / name
            assert target.resolve().is_relative_to(package.resolve())
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(archive.read(name))
    mod = json.loads((package / 'package-manifest.json').read_text(encoding='utf-8'))
    runtime = json.loads((package / 'ue4ss-runtime-manifest.json').read_text(encoding='utf-8'))
    protected = {str(path): digest(LIVE / path) for path in (EXE, PAK, RT)}
    environment = os.environ.copy()
    environment['PSModulePath'] = str(Path(os.environ['WINDIR']) / 'System32/WindowsPowerShell/v1.0/Modules')
    shell = Path(os.environ['WINDIR']) / 'System32/WindowsPowerShell/v1.0/powershell.exe'
    checks = []

    def game(label, wrong=None, compatible=False):
        path = build / ('Playtest-' + label)
        for relative in (EXE, PAK):
            target = path / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            if relative == wrong:
                target.write_bytes(b'unsupported fixture build')
            else:
                # These links are only hashed/read. They are never replaced or mutated.
                os.link(LIVE / relative, target)
        if compatible:
            (path / RT).parent.mkdir(parents=True, exist_ok=True)
            os.link(LIVE / RT, path / RT)
            (path / MODS).mkdir()
        return path

    def run(path, script, args=(), expect=True, running=False, source=package):
        command = '& ' + quote(source / script) + ' -GameRoot ' + quote(path)
        if args:
            command += ' ' + ' '.join(args)
        if running:
            command = ('function Get-CimInstance { param($ClassName,$Filter) [pscustomobject]@{ExecutablePath=' +
                       quote(path / EXE) + '} }\n' + command)
        runner = build / ('run-' + uuid.uuid4().hex + '.ps1')
        runner.write_text("$ErrorActionPreference='Stop'\n" + command + '\n', encoding='utf-8-sig')
        result = subprocess.run([str(shell), '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                                 '-File', str(runner)], env=environment, capture_output=True, text=True, timeout=90)
        assert (result.returncode == 0) == expect, (script, result.returncode, result.stdout, result.stderr)
        return result

    def verify_mod(path):
        for name, expected in mod['payload'].items():
            assert digest(path / OWN / name.replace('\\', '/')) == expected, name
        assert (path / OWN / 'enabled.txt').is_file()

    # 1. Fresh preflight writes nothing and verifies runtime sources/build hashes.
    fresh = game('fresh')
    run(fresh, 'Install-UE4SS.ps1', args=('-DryRun',))
    assert not (fresh / BIN / 'ue4ss').exists()
    assert not (fresh / 'FDExperimentAnywhere-backups').exists()
    checks.append('fresh_runtime_dry_run_no_writes')

    # 2. Real two-step installation from the complete release layout.
    run(fresh, 'Install-UE4SS.ps1')
    run(fresh, 'Install-ExperimentAnywhere.ps1')
    for name, expected in runtime['payload'].items():
        assert digest(fresh / BIN / name.replace('\\', '/')) == expected, name
    verify_mod(fresh)
    checks.append('fresh_seven_runtime_plus_four_mod_files_enabled')

    # 3. Preserve local settings/shared libraries/other Mod/current loader on update.
    existing = game('existing', compatible=True)
    local_files = {
        'ue4ss/UE4SS-settings.ini': b'[Overrides]\n; personal fixture\n',
        'ue4ss/Mods/shared/Types.lua': b'-- personal Types\n',
        'ue4ss/Mods/shared/UEHelpers/UEHelpers.lua': b'-- personal helpers\n',
        'ue4ss/Mods/mods.txt': b'fd_clothing_guard : 1\n; personal load order\n',
        'ue4ss/Mods/fd_clothing_guard/Scripts/main.lua': b'-- coexistence fixture\n',
        'ue4ss/Mods/unrelated/Scripts/main.lua': b'-- unrelated fixture\n',
    }
    for name, data in local_files.items():
        target = existing / BIN / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    run(existing, 'Install-UE4SS.ps1')
    run(existing, 'Install-ExperimentAnywhere.ps1')
    (existing / OWN / 'scene-native.log').write_bytes(b'local log preserved')
    run(existing, 'Install-ExperimentAnywhere.ps1')
    assert all((existing / BIN / name).read_bytes() == data for name, data in local_files.items())
    assert (existing / OWN / 'scene-native.log').read_bytes() == b'local log preserved'
    assert digest(existing / RT) == protected[str(RT)]
    checks.append('existing_config_shared_lua_other_mods_local_log_preserved')

    # 4. Build/runtime/payload gates reject before any Mod writes.
    for label, wrong in (('wrong-exe', EXE), ('wrong-pak', PAK)):
        invalid = game(label, wrong=wrong)
        run(invalid, 'Install-UE4SS.ps1', expect=False)
        assert not (invalid / BIN / 'ue4ss').exists()
    invalid = game('wrong-runtime')
    (invalid / RT).parent.mkdir(parents=True)
    (invalid / RT).write_bytes(b'wrong runtime, ordinary fixture file')
    (invalid / MODS).mkdir()
    run(invalid, 'Install-ExperimentAnywhere.ps1', expect=False)
    assert not (invalid / OWN).exists()
    damaged = build / 'damaged-package'
    shutil.copytree(package, damaged)
    signature = damaged / 'ue4ss-runtime/ue4ss/UE4SS_Signatures/FName_Constructor.lua'
    original_signature = signature.read_bytes()
    signature.write_bytes(original_signature + b'\n-- corrupted private fixture\n')
    invalid = game('tampered-runtime-input')
    run(invalid, 'Install-UE4SS.ps1', source=damaged, expect=False)
    assert not (invalid / BIN / 'ue4ss').exists()
    signature.write_bytes(original_signature)
    lua = damaged / 'fd_experiment_anywhere/Scripts/main.lua'
    lua.write_bytes(lua.read_bytes() + b'\n-- corrupted private fixture\n')
    invalid = game('tampered-mod-input', compatible=True)
    run(invalid, 'Install-ExperimentAnywhere.ps1', source=damaged, expect=False)
    assert not (invalid / OWN).exists()
    checks.append('wrong_exe_pak_runtime_and_tampered_inputs_rejected')

    # 5. Simulate process metadata only; no game process is started.
    pending = game('running-update')
    (pending / RT).parent.mkdir(parents=True)
    (pending / RT).write_bytes(b'previous ordinary fixture runtime')
    run(pending, 'Install-UE4SS.ps1', expect=False, running=True)
    assert (pending / RT).read_bytes() == b'previous ordinary fixture runtime'
    assert not (pending / 'FDExperimentAnywhere-backups').exists()
    before = (existing / OWN / 'Scripts/fd_experiment_anywhere_v04.dll').stat().st_mtime_ns
    run(existing, 'Install-UE4SS.ps1', running=True)
    run(existing, 'Install-ExperimentAnywhere.ps1', args=('-StageForNextLaunch',), running=True)
    assert (existing / OWN / 'Scripts/fd_experiment_anywhere_v04.dll').stat().st_mtime_ns == before
    verify_mod(existing)
    checks.append('running_runtime_changes_refused_compatible_mod_only_staging_allowed')

    # 6. Reject unrelated loader and retain a recognized already-installed loader.
    conflict = game('loader-conflict')
    loader = conflict / BIN / 'dwmapi.dll'
    loader.write_bytes(b'unrelated private fixture loader')
    run(conflict, 'Install-UE4SS.ps1', expect=False)
    assert loader.read_bytes() == b'unrelated private fixture loader'
    assert not (conflict / BIN / 'ue4ss').exists()
    known = game('known-loader')
    live_loader = LIVE / BIN / 'dwmapi.dll'
    known_hash = digest(live_loader)
    assert known_hash in (runtime['payload']['dwmapi.dll'], '7189af471cf97ffcaa6498aa87fb517b94dd2938f90b86aaa9e67acfbdc5f76e')
    os.link(live_loader, known / BIN / 'dwmapi.dll')
    run(known, 'Install-UE4SS.ps1')
    assert digest(known / BIN / 'dwmapi.dll') == known_hash == digest(live_loader)
    checks.append('unrelated_loader_rejected_known_loader_preserved')

    # 7. Owned directory and reparse-point guards prevent redirected writes.
    unknown = game('unknown-owner', compatible=True)
    (unknown / OWN).mkdir()
    (unknown / OWN / 'unknown.txt').write_bytes(b'keep unknown directory')
    run(unknown, 'Install-ExperimentAnywhere.ps1', expect=False)
    assert (unknown / OWN / 'unknown.txt').read_bytes() == b'keep unknown directory'
    redirected = game('reparse')
    outside = build / 'private-redirect-destination'
    outside.mkdir()
    junction = redirected / BIN / 'ue4ss'
    runner = build / 'create-private-junction.ps1'
    runner.write_text("$ErrorActionPreference='Stop'\nNew-Item -ItemType Junction -Path " + quote(junction) +
                      ' -Target ' + quote(outside) + ' | Out-Null\n', encoding='utf-8-sig')
    result = subprocess.run([str(shell), '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                             '-File', str(runner)], env=environment, capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stderr
    run(redirected, 'Install-UE4SS.ps1', expect=False)
    assert not any(outside.iterdir())
    assert not (redirected / 'FDExperimentAnywhere-backups').exists()
    checks.append('unknown_owned_mod_and_runtime_reparse_paths_rejected')

    assert {str(path): digest(LIVE / path) for path in (EXE, PAK, RT)} == protected
    result = {'passed': True, 'checks': checks, 'count': len(checks), 'fixture': str(build),
              'real_game_files_unchanged': True, 'game_controlled': False, 'actual_game_directory_written': False,
              'running_process_metadata_simulated': True, 'fresh_game_launch_verified': False}
    assert len(checks) == 7
    (ROOT / 'release-installer-verification.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    (build / 'verification.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(result, indent=2))

if __name__ == '__main__':
    main()
