"""Throwaway release and an SSH command interpreter backed by a temporary directory."""
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import zipfile

BASE = Path(__file__).resolve().parents[3]
RT = '/var/opt/hmi/data/rw/NbtAndroidAutoRT'
PLUGIN = '/var/opt/hmi/data/rw/Plugins/NbtAndroidAuto'


def load(name):
    spec = importlib.util.spec_from_file_location(name, BASE / 'installer' / (name + '.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def files(root):
    payload = root / 'payload'
    generator = load('make_payload')
    rows = [(source, target, mode) for _, source, target, mode in generator.FILES]
    rows.extend([('slot/nbt_reset', '{slot}/nbt_reset', '700'),
                 ('slot/nbt_usblink', '{slot}/nbt_usblink', '700'),
                 ('rt/wifi-firmware/rtl8821aufw.bin', RT + '/wifi-firmware/rtl8821aufw.bin', '644')])
    manifest = dict(version='2030.01.02.3-01234567+CLEAN', layout='slots', files=[])
    for source, target, mode in rows:
        data = ('fixture: ' + source + '\n').encode()
        path = payload / source
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        manifest['files'].append(dict(source=source, target=target, mode=mode, size=len(data),
                                      sha256=hashlib.sha256(data).hexdigest()))
    (payload / 'manifest.json').write_text(json.dumps(manifest), encoding='utf-8')
    return payload, manifest


def archive(root, name, payload, manifest, extra=None, omit=None, mutated=None):
    dest = root / name
    prefix = 'release/payload/'
    with zipfile.ZipFile(dest, 'w', zipfile.ZIP_DEFLATED) as zip:
        zip.writestr(prefix + 'manifest.json', json.dumps(manifest))
        for path in sorted(payload.rglob('*')):
            leaf = path.relative_to(payload).as_posix()
            if path.is_file() and leaf not in ('manifest.json', omit):
                zip.writestr(prefix + leaf, b'x' * path.stat().st_size if leaf == mutated else path.read_bytes())
        if extra is not None:
            zip.writestr(*extra)
    return hashlib.sha256(dest.read_bytes()).hexdigest() + '  ' + dest.name + '\n'


def releases(root):
    payload, manifest = files(root)
    import copy
    invalid = copy.deepcopy(manifest)
    invalid['files'][0]['target'] = RT + '/slot'
    old = dict(manifest, layout='legacy')
    link = zipfile.ZipInfo('release/payload/slot/link')
    link.create_system = 3
    link.external_attr = 0o120777 << 16
    sums = [
        archive(root, 'release.zip', payload, manifest),
        archive(root, 'pre-slots.zip', payload, old),
        archive(root, 'bad-target.zip', payload, invalid),
        archive(root, 'missing.zip', payload, manifest, omit='slot/boot.sh'),
        archive(root, 'damaged.zip', payload, manifest, mutated='slot/boot.sh'),
        archive(root, 'link.zip', payload, manifest, extra=(link, b'slot/boot.sh')),
        archive(root, 'traversal.zip', payload, manifest, extra=('release/../wrong', b'')),
        archive(root, 'absolute.zip', payload, manifest, extra=('/etc/wrong', b'')),
        archive(root, 'drive.zip', payload, manifest, extra=('C:\\wrong', b'')),
        archive(root, 'duplicate.zip', payload, manifest, extra=('RELEASE/PAYLOAD/MANIFEST.JSON', b'')),
        archive(root, 'size.zip', payload, manifest, extra=('release/large', bytes(32 * 1024**2 + 1))),
    ]
    (root / 'SHA256SUMS.txt').write_text(''.join(sums), encoding='ascii')


def make_unit(root):
    root.mkdir(parents=True)
    for directory in ['/bin', '/fs/ram3', '/opt/mm/bin', '/opt/mm/lib/cinemo', '/var/dump/save',
                      RT + '/slot-a', RT + '/slot-b', PLUGIN]:
        (root / directory.lstrip('/')).mkdir(parents=True, exist_ok=True)
    state = {
        '/fs/ram3/nbt-aa-slot-info': 'running=a\nselected=a\n',
        '/fs/ram3/nbt-aa-boot.log': 'version previous (slot-a)\n',
        RT + '/slot': 'a\n',
        RT + '/slot-a/version': 'previous\n',
        RT + '/slot-a/running-program': 'keep\n',
        RT + '/slot-b/obsolete': 'old\n',
        RT + '/slot-b/proven': '',
        PLUGIN + '/libNbtAndroidAuto.so': 'old loader\n',
        PLUGIN + '/NbtAndroidAuto.manifest': 'old manifest\n',
        '/opt/mm/bin/NmeCmdLine': '#!/bin/sh\n',
        '/opt/mm/lib/cinemo/cinemo_classes.xml': '<cinemo/>\n',
    }
    for path, data in state.items():
        (root / path.lstrip('/')).write_text(data, encoding='utf-8')
    (root / 'opt/mm/bin/NmeCmdLine').chmod(0o700)
    bins = {
        'uname': 'case "$1" in -m) echo x86pc;; -r) echo 6.5.0;; *) echo QNX;; esac',
        'ls': 'if [ "$#" -eq 1 ]; then exec /bin/ls -a -- "$1"; fi\nexec /bin/ls "$@"',
        'slay': 'exit 0',
        'pidin': 'echo native_service',
        'sloginfo': 'echo system-log',
    }
    for name, script in bins.items():
        dest = root / 'bin' / name
        dest.write_text('#!/bin/sh\n' + script + '\n', encoding='utf-8')
        dest.chmod(0o700)


def execute(root, command, stdin):
    # All test commands are generated by the two installers and run inside this fixture.
    # Redirect absolute fixture paths into the test directory; /dev/null remains the host sink.
    env = dict(os.environ, PATH=str(root / 'bin') + ':/usr/bin:/bin', LC_ALL='C')
    import re
    mapped = re.sub(r'(?<![\w/])/(?:var|fs|opt|dev/DisplayManager:0)(?=/|[\s\x27]|$)',
                    lambda match: str(root) + match[0], command)
    result = subprocess.run(['/bin/sh', '-c', mapped], cwd=root, input=stdin, capture_output=True, env=env)
    # Preserve the checkum filename and listing as the head unit would report them.
    prefix = os.fsencode(root)
    return result.returncode, result.stdout.replace(prefix, b''), result.stderr.replace(prefix, b'')


def golden(root):
    dest = root / 'golden'
    source = Path(os.environ.get('LOCAL_RELEASE_ZIP', root / 'release.zip'))
    data = source.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if 'LOCAL_RELEASE_ZIP' in os.environ and digest != '793f5c2e52e60ff9a136d98081cee19814d1942316956a8a9bbdb532feb4cdb0':
        raise ValueError('Expected official 2026.12.14.48 fixture')
    print('Golden input', source.name, digest)
    (root / 'golden.zip').write_bytes(data)
    with (root / 'SHA256SUMS.txt').open('a') as f:
        f.write(digest + '  golden.zip\n')
    with zipfile.ZipFile(source) as z:
        for name in z.namelist():
            if '/payload/' in name and not name.endswith('/'):
                target = dest / name.split('/payload/', 1)[1]
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(z.read(name))
    installer = load('nbt_aa_installer')
    installer.GERMAN = False
    installer.payload_dir = lambda: dest
    unit = root / 'python-unit'
    make_unit(unit)
    existing = unit / (RT + '/slot-b/' + 'native_service').lstrip('/')
    existing.write_bytes((dest / 'slot/native_service').read_bytes())
    trace = []

    def log(message):
        if message.startswith('  dry run, '):
            trace.append(message)

    class StandIn(installer.Nbt):
        def __init__(self):
            self.root = ''
            self.dry_run = True
            self.log = log

        def execute(self, command, stdin, timeout, check):
            trace.append('sent: ' + command)
            return execute(unit, command, stdin)

    installer.install(StandIn(), log)
    (root / 'python.trace').write_text('\n'.join(trace) + '\n', encoding='utf-8')


def compare_logs(root):
    installer = load('nbt_aa_installer')
    unit = root / 'logs'
    # Companion intentionally skips credentials even in the upstream dynamic directories.
    (unit / RT.lstrip('/') / 'logs/usblink.key').unlink()

    class StandIn:
        def run(self, command, stdin=b'', timeout=120, check=True):
            return execute(unit, command, stdin)

    upstream = root / 'upstream.zip'
    installer.save_logs(StandIn(), lambda message: None, str(upstream))
    with zipfile.ZipFile(upstream) as reference, zipfile.ZipFile(root / 'logs.zip') as actual:
        expected = sorted(reference.namelist() + ['companion.log'])
        assert sorted(actual.namelist()) == expected, (expected, actual.namelist())
        print('Diagnostic ZIP matches upstream save_logs plus companion.log (%d entries)' % len(expected))


if __name__ == '__main__':
    action = sys.argv[1]
    root = Path(sys.argv[2]).resolve()
    if action == 'releases':
        releases(root)
    elif action == 'unit':
        make_unit(root)
    elif action == 'golden':
        golden(root)
    elif action == 'logs':
        compare_logs(root)
    elif action == 'serve':
        # Reuse the interpreter for the hundreds of read-back and snapshot commands.
        import base64
        for line in sys.stdin:
            name, command, data = json.loads(line)
            if not name.replace('-', '_').isidentifier():
                raise ValueError('Invalid fixture name')
            code, out, err = execute(root / name, command, base64.b64decode(data))
            print(json.dumps([code, base64.b64encode(out).decode(), base64.b64encode(err).decode()]), flush=True)
    elif action == 'exec':
        code, out, err = execute(root, sys.argv[3], sys.stdin.buffer.read())
        sys.stdout.buffer.write(out)
        sys.stderr.buffer.write(err)
        sys.exit(code)
