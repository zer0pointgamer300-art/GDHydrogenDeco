"""Check the exact submitted package, including its architecture and resources."""
import json
import struct
import sys
import zipfile
from pathlib import Path


def check(folder, suffix):
    mod_id = 'com.hydrogendeco.editor'
    root = Path(__file__).resolve().parents[1]
    archive = Path(folder) / (mod_id + '.geode')
    with zipfile.ZipFile(archive) as package:
        assert package.testzip() is None, "Corrupt zip entry"
        assert len(package.namelist()) == len(set(package.namelist()))
        manifest = json.loads(package.read('mod.json'))
        assert manifest == json.loads((root / 'mod.json').read_text())
        assert manifest['id'] == mod_id and manifest['geode'] == '6.1.0'
        assert manifest['gd'] == {'android': '2.2091', 'win': '2.2091'}
        assert b'HydrogenDeco' in package.read('about.md')
        for filename in ('gd22_object_catalog.json', 'NOTICE.txt'):
            data = package.read(f'resources/{mod_id}/{filename}')
            assert data == (root / 'resources' / filename).read_bytes()
        code = package.read(f'{mod_id}.{suffix}')
        assert b'geodeImplicitEntry' in code
        if suffix == 'android64.so':
            assert code[:6] == b'\x7fELF\x02\x01'
            assert struct.unpack_from('<HH', code, 16) == (3, 183), 'Expected AArch64 shared object'
            assert b'Geode.android64.so' in code
        elif suffix == 'dll':
            assert code[:2] == b'MZ'
            offset, = struct.unpack_from('<I', code, 60)
            assert code[offset:offset + 6] == b'PE\0\0\x64\x86', 'Expected x64 PE'
            assert struct.unpack_from('<H', code, offset + 22)[0] & 0x2000
        else:
            raise ValueError(suffix)
    print(f'Checked {archive.name} ({suffix}, {len(code)} bytes)')


if __name__ == '__main__':
    check(*sys.argv[1:])
