"""Strict complete release asset: eight Mod files plus ten UE4SS files."""
from pathlib import Path
import hashlib
import json
import zipfile

ROOT = Path(__file__).resolve().parent
DIST = ROOT / 'dist'
MOD = 'fd_experiment_anywhere'
BASE_DOCS = ('README.md', 'Install-ExperimentAnywhere.ps1', 'Uninstall-ExperimentAnywhere.ps1', 'package-manifest.json')
MOD_FILES = ('Scripts/main.lua', 'Scripts/fd_experiment_anywhere_v04.dll', 'LICENSE-UE4SS.txt', 'LICENSE-MINHOOK.txt')
EXTRA = ('Install-UE4SS.ps1', 'ue4ss-runtime-manifest.json', 'THIRD_PARTY_NOTICES.md')
RUNTIME_FILES = ('dwmapi.dll', 'ue4ss/LICENSE', 'ue4ss/Mods/shared/Types.lua',
                 'ue4ss/Mods/shared/UEHelpers/UEHelpers.lua', 'ue4ss/UE4SS-settings.ini',
                 'ue4ss/UE4SS.dll', 'ue4ss/UE4SS_Signatures/FName_Constructor.lua')
UE4SS_HASH = 'fe439e413adeb048b38243a0e3ea878459b7f879237e20b56845ea121f5316e5'

def sha(data):
    return hashlib.sha256(data).hexdigest()

def main():
    manifest = json.loads((ROOT / 'package-manifest.json').read_text(encoding='utf-8'))
    base = DIST / ('FDExperimentAnywhere-Playtest-v' + manifest['version'] + '.zip')
    output = DIST / ('FDExperimentAnywhere-Playtest-v' + manifest['version'] + '-with-UE4SS.zip')
    runtime = json.loads((ROOT / 'ue4ss-runtime-manifest.json').read_text(encoding='utf-8'))
    assert manifest['mod_name'] == MOD and manifest['version'] == '1.0.4'
    assert manifest['ue4ss_sha256'] == runtime['patched_dll_sha256'] == UE4SS_HASH
    assert set(key.replace('\\', '/') for key in manifest['payload']) == set(MOD_FILES)
    assert set(key.replace('\\', '/') for key in runtime['payload']) == set(RUNTIME_FILES)
    expected_base = set(BASE_DOCS) | {MOD + '/' + name for name in MOD_FILES}
    members = {}
    with zipfile.ZipFile(base) as archive:
        assert len(archive.namelist()) == 8 and set(archive.namelist()) == expected_base
        assert archive.testzip() is None
        for name in archive.namelist():
            data = archive.read(name)
            assert data == (ROOT / name).read_bytes(), 'Base ZIP differs from current source: ' + name
            members[name] = data
    for name, expected in manifest['payload'].items():
        name = MOD + '/' + name.replace('\\', '/')
        assert sha(members[name]) == expected, name
    for name in EXTRA:
        members[name] = (ROOT / name).read_bytes()
    for name, expected in runtime['payload'].items():
        name = name.replace('\\', '/')
        data = (ROOT / 'ue4ss-runtime' / name).read_bytes()
        assert sha(data) == expected, name
        members['ue4ss-runtime/' + name] = data
    expected_all = expected_base | set(EXTRA) | {'ue4ss-runtime/' + name for name in RUNTIME_FILES}
    assert len(members) == 18 and set(members) == expected_all
    with zipfile.ZipFile(output, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for name, data in members.items():
            archive.writestr(name, data)
    with zipfile.ZipFile(output) as archive:
        assert len(archive.namelist()) == 18 and set(archive.namelist()) == expected_all
        assert archive.testzip() is None
        for name, data in members.items():
            assert archive.read(name) == data, name
        assert len([name for name in archive.namelist() if name.lower().endswith('.dll')]) == 3
        assert not any(name.lower().endswith(('.pak', '.cache', '.log', '.pdb', '.dmp')) or
                       any(part in name.lower() for part in ('selection', 'scene-bind', 'status', 'fd_clothing_guard', 'fd_tcode', 'nr/', 'outfits.json'))
                       for name in archive.namelist())
    checksums = [sha(path.read_bytes()) + '  ' + path.name for path in (base, output)]
    (DIST / 'SHA256SUMS.txt').write_text('\n'.join(checksums) + '\n', encoding='utf-8')
    result = {'passed': True, 'archive': str(output), 'bytes': output.stat().st_size,
              'sha256': sha(output.read_bytes()), 'base_sha256': sha(base.read_bytes()), 'entries': 18,
              'mod_entries': 8, 'runtime_entries': 7, 'other_mods_and_live_data_excluded': True,
              'game_controlled': False, 'fresh_game_launch_verified': False}
    (ROOT / 'complete-package-verification.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(result, indent=2))

if __name__ == '__main__':
    main()
