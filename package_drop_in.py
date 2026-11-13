"""Build the standalone game-root package without checksum generation."""
from pathlib import Path
import json
import zipfile

ROOT = Path(__file__).resolve().parent
VERSION = '1.0.7'
BIN = 'Paralogue/Binaries/Win64/'
MOD = BIN + 'ue4ss/Mods/fd_experiment_anywhere/'
RUNTIME_FILES = ['dwmapi.dll', 'ue4ss/LICENSE', 'ue4ss/UE4SS.dll',
    'ue4ss/UE4SS-settings.ini', 'ue4ss/UE4SS_Signatures/FName_Constructor.lua',
    'ue4ss/Mods/shared/Types.lua', 'ue4ss/Mods/shared/UEHelpers/UEHelpers.lua']
MOD_FILES = ['Scripts/main.lua', 'Scripts/fd_experiment_anywhere_v04.dll',
    'LICENSE-UE4SS.txt', 'LICENSE-MINHOOK.txt']
entries = {BIN + n: (ROOT / 'ue4ss-runtime' / n).read_bytes() for n in RUNTIME_FILES}
entries.update({MOD + n: (ROOT / 'fd_experiment_anywhere' / n).read_bytes() for n in MOD_FILES})
entries[MOD + 'enabled.txt'] = b''
entries['README.md'] = (ROOT / 'README.md').read_bytes()
entries[BIN + 'ue4ss/ExperimentAnywhere-THIRD-PARTY-NOTICES.txt'] = (ROOT / 'THIRD_PARTY_NOTICES.md').read_bytes()
assert 'v1.0.7' in entries[MOD + 'Scripts/main.lua'].decode('utf-8')
assert not any(n.endswith(('mods.txt', '.ps1', '.log', '.pdb', '.dmp', '.cache')) for n in entries)
assert all(n == 'README.md' or n.startswith(BIN) for n in entries)
dist = ROOT / 'dist'
dist.mkdir(exist_ok=True)
archive = dist / f'FDExperimentAnywhere-Playtest-v{VERSION}-with-UE4SS-drop-in.zip'
with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for name, data in entries.items():
        z.writestr(name, data)
with zipfile.ZipFile(archive) as z:
    assert len(z.namelist()) == len(entries) and set(z.namelist()) == set(entries)
    for name, data in entries.items():
        assert z.read(name) == data, name
report = {'version': VERSION, 'game_version': '0.9.1', 'filename': archive.name,
    'bytes': archive.stat().st_size, 'ue4ss_included': True,
    'payload': {n: len(data) for n, data in entries.items()}}
(ROOT / 'release-manifest.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
print(json.dumps({k: v for k, v in report.items() if k != 'payload'}, ensure_ascii=False))
