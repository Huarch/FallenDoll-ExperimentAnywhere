"""Package the independent distribution allowlist; never include runtime data."""
from pathlib import Path
import argparse
import hashlib
import json
import zipfile

ROOT = Path(__file__).resolve().parent
MOD = 'fd_experiment_anywhere'
PAYLOAD = (
    'Scripts/main.lua',
    'Scripts/fd_experiment_anywhere_v04.dll',
    'LICENSE-UE4SS.txt',
    'LICENSE-MINHOOK.txt',
)
DOCS = ('README.md', 'Install-ExperimentAnywhere.ps1', 'Uninstall-ExperimentAnywhere.ps1', 'package-manifest.json')

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--manifest-only', action='store_true')
    options = parser.parse_args()
    lua = (ROOT / MOD / PAYLOAD[0]).read_bytes()
    expected_helper = PAYLOAD[1].rsplit('/', 1)[-1].encode('ascii')
    if expected_helper not in lua:
        raise ValueError('main.lua does not reference the helper shipped in this package')
    manifest = {
        'mod_name': MOD,
        'version': '1.0.4',
        'exe_sha256': '290760a7b8c57d4a841fb3484f3159aec8f3164cb9a797e185c60f851b51f57d',
        'pak02_sha256': '1bd834d1bd5992e8c65436b21687527a53c3ad2e58aa7651e877a876738978ea',
        'ue4ss_sha256': 'fe439e413adeb048b38243a0e3ea878459b7f879237e20b56845ea121f5316e5',
        'payload': {relative.replace('/', '\\'): digest(ROOT / MOD / relative) for relative in PAYLOAD},
    }
    (ROOT / 'package-manifest.json').write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    if options.manifest_only:
        print('Package manifest generated; distribution ZIP not changed.')
        return
    members = [(name, ROOT / name) for name in DOCS]
    members.extend((f'{MOD}/{relative}', ROOT / MOD / relative) for relative in PAYLOAD)
    (ROOT / 'dist').mkdir(exist_ok=True)
    output = ROOT / 'dist' / ('FDExperimentAnywhere-Playtest-v' + manifest['version'] + '.zip')
    with zipfile.ZipFile(output, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for name, path in members:
            archive.write(path, name)
    with zipfile.ZipFile(output) as archive:
        assert set(archive.namelist()) == {name for name, _ in members}
        assert archive.testzip() is None
        for name, source in members:
            assert hashlib.sha256(archive.read(name)).hexdigest() == digest(source), name
    print(json.dumps({'archive': str(output), 'bytes': output.stat().st_size, 'sha256': digest(output), 'files': len(members)}, ensure_ascii=False))

if __name__ == '__main__':
    main()
