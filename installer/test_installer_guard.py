# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Valentin Radu
"""The installer's safety net (user 2026-12-07): python installer/test_installer_guard.py

A stand-in head unit (no SSH) runs the real install, uninstall and "Save diagnostic logs" with the payload in
installer/payload: every command they send must pass the check, the slot cleanup must not see '.' and '..' (the head
unit's ls lists them for root), and the dry run must send only commands that read. Then the commands the check must
refuse: the two of the 2026-12-07 slot cleanup and others outside our folders."""
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import nbt_aa_installer as m  # noqa: E402

FAILED = []


def check(ok, what):
    print(('ok    ' if ok else 'FAIL  ') + what)
    if not ok:
        FAILED.append(what)


class StandIn(m.Nbt):
    """The head unit as the installer sees it: files written with cat, read back, renamed; ls lists '.' and '..'."""

    def __init__(self, dry_run=False):   # no SSH
        self.log = lambda text: None
        self.root = ''
        self.dry_run = dry_run
        self.files = {m.RT_DIR + '/slot-a/old_program': b'x'}
        self.sent = []
        self.no_links = False

    def execute(self, command, stdin, timeout, check):
        self.sent.append(command)
        words = command.split()
        if command.startswith('cat > '):
            self.files[command[7:-1]] = bytes(stdin)
            return 0, b'', b''
        if command.startswith("cat '"):
            path = command[5:-1]
            return (0, self.files[path], b'') if path in self.files else (1, b'', b'')
        if 'mv ' in command and command.startswith('chmod'):
            tmp, target = command.split("'")[3], command.split("'")[5]
            self.files[target] = self.files.pop(tmp)
            return 0, b'', b''
        if words and words[0] == 'ls' and len(words) == 2:
            folder = command[4:-1]
            names = sorted({p[len(folder) + 1:].split('/')[0] for p in self.files if p.startswith(folder + '/')})
            return 0, ('\n'.join(['.', '..'] + names) + '\n').encode(), b''
        if command.startswith('uname -s'):
            return 0, b'QNX\nx86pc\n6.5.0\n', b''
        if command.startswith("test -f '") and ('/usblink.key' in command or '/usblink-on' in command):
            return (0 if words[-1].strip("'") in self.files else 1), b'', b''
        if words and words[0] == 'ln':
            source, target = (word.strip("'") for word in words[1:])
            if target in self.files or self.no_links:
                return 1, b'', b''
            self.files[target] = self.files[source]
            return 0, b'', b''
        if words and words[0] == 'mv' and len(words) == 3:
            source, target = (word.strip("'") for word in words[1:])
            self.files[target] = self.files.pop(source)
            return 0, b'', b''
        if words and words[0] == 'rm' and words[1] == '-f' and len(words) == 3:
            self.files.pop(words[2].strip("'"), None)
            return 0, b'', b''
        if command.startswith('test -d /opt/hmi/ID5') or command.startswith('test -e'):   # no NbtAad; removed
            return 1, b'', b''
        return 0, b'', b''

    def close(self):
        pass


# --- install, uninstall, logs through the check
unit = StandIn()
try:
    m.install(unit, lambda text: None)
    check(True, 'install: every command passed the check (%d sent)' % len(unit.sent))
except m.InstallError as exc:
    check(False, 'install: %s' % exc)
cleanup = [c for c in unit.sent if c.startswith("rm -rf '%s/slot-a/" % m.RT_DIR)]
check(cleanup == ["rm -rf '%s/slot-a/old_program'" % m.RT_DIR], "slot cleanup: only old_program, never '.' / '..': %s"
      % cleanup)
check(m.RT_DIR + '/slot-a/version' in unit.files, 'install: the slot version written')
for name, call in (('uninstall', lambda u: m.uninstall(u, lambda t: None)),
                   ('logs', lambda u: m.save_logs(u, lambda t: None, os.path.join(tempfile.mkdtemp(), 'l.zip')))):
    unit = StandIn()
    try:
        call(unit)
        check(True, '%s: every command passed the check (%d sent)' % (name, len(unit.sent)))
    except m.InstallError as exc:
        check(False, '%s: %s' % (name, exc))

# A real generated key is private to this installation. Reinstalling and
# disabling the marker preserve it. No payload or physical head unit is used.
key_path, marker = m.RT_DIR + '/usblink.key', m.RT_DIR + '/usblink-on'
first, second = StandIn(), StandIn()
m.install_usblink(first, lambda text: None, m.RT_DIR)
m.install_usblink(second, lambda text: None, m.RT_DIR)
key = first.files[key_path]
check(key.startswith(b'USBLINK-KEY 1\n') and key != second.files[key_path], 'USB link creates a unique key')
check(marker in first.files and any(c.startswith('chmod 600 ') for c in first.sent), 'USB link is enabled with a private key')
del first.files[marker]
first.sent.clear()
m.install_usblink(first, lambda text: None, m.RT_DIR)
check(first.files[key_path] == key and marker not in first.files and len(first.sent) == 1,
      'USB link preserves the existing key and removed marker')
trial = StandIn(dry_run=True)
m.install_usblink(trial, lambda text: None, m.RT_DIR)
check(key_path not in trial.files and marker not in trial.files, 'USB link dry run creates no files')

# A filesystem without hard links still gets the key (rename fallback), and no temporary file is left.
nolink = StandIn()
nolink.no_links = True
m.install_usblink(nolink, lambda text: None, m.RT_DIR)
check(nolink.files.get(key_path, b'').startswith(b'USBLINK-KEY 1\n') and marker in nolink.files
      and not any('.usblink.key.' in p or '/usblink.key.' in p for p in nolink.files), 'USB link falls back to rename without hard links')

# The USB link is optional: a failure to create the key is logged and never fails the installation.
broken, notes = StandIn(), []
real_put_once = m.put_once
def failing_put_once(*args):
    raise OSError('write failed')
m.put_once = failing_put_once
try:
    m.install_usblink(broken, notes.append, m.RT_DIR)
    check(any('USB link not set up' in n for n in notes) and key_path not in broken.files, 'USB link failure does not stop the install')
except Exception as exc:   # noqa: BLE001
    check(False, 'USB link failure does not stop the install: %s' % exc)
finally:
    m.put_once = real_put_once

# --- the dry run sends only what reads
unit = StandIn(dry_run=True)
m.install(unit, lambda text: None)
changing = [c for c in unit.sent if not m.reads_only(c)]
check(not changing and unit.sent, 'dry run: %d commands sent, all reading; nothing changing: %s'
      % (len(unit.sent), changing))
check(m.RT_DIR + '/slot-a/version' not in unit.files, 'dry run: nothing written')

# --- refused
S = m.RT_DIR + '/slot-a'
for command in ["rm -rf '%s/.'" % S, "rm -rf '%s/..'" % S, "rm -rf '%s/../..'" % S, 'rm -rf /var/opt/hmi/data/rw',
                "rm -f '/opt/sys/bin/HmiMain3D'", 'cd /tmp && rm -f x', "rm -f '%s/'*.log" % S, 'rm -rf $R',
                'slay natp', 'slay -f -Q -s TERM io-nme', "echo x > '/etc/passwd'",
                "mv '%s/a' '/opt/sys/a'" % m.RT_DIR, "cd '%s' && rm -f '../Plugins'" % m.RT_DIR, 'rm -rf .',
                "touch '/var/opt/hmi/data/rw/NbtAndroidAutoRTx'", "chmod 777 /", "mkdir -p '%s/../x'" % m.RT_DIR]:
    problem = m.refused(command)
    check(problem is not None, 'refused %-60s %s' % (command, problem))
# got through before 2026-12-11: programs not looked at, a name from ls with a quote in it (the slot cleanup), operators
# shlex returns as one run or that were quoted, command substitution, slay of a second name, a cd that did not hold
for command in ['reboot', 'dd if=/dev/zero of=/dev/hd0', "rm -rf '%s/x';reboot;'y'" % S,
                "(cd '%s');rm -rf /opt" % m.RT_DIR, 'true&&(rm -rf /opt)', 'echo x >| /etc/passwd',
                'echo x &> /etc/passwd', 'echo x >&/etc/passwd', 'cat "$(rm -rf /opt)"', 'test -e "`reboot`"',
                "rm -rf '%s/x' '&&' cat /opt" % S, 'slay natp native_service', 'slay -f -Q -s TERM natp native_service',
                "cd '%s' || rm -f 'x'" % m.RT_DIR, "(cd '%s') && rm -f 'x'" % m.RT_DIR, "cd '%s'; rm -f 'x'" % m.RT_DIR]:
    problem = m.refused(command)
    check(problem is not None, 'refused %-60s %s' % (command, problem))
for command in ["rm -rf '%s/old'" % S, "rm -f '%s/unproven'" % m.SLOT_LINK, "rm -r '%s'" % m.PLUGIN_DIR,
                'slay -f -Q -s TERM native_service', "cd '%s' && rm -f 'boot.sh' 'VERSION'" % m.RT_DIR,
                "test -f '%s/vid.dpi' || echo 100 > '%s/vid.dpi'" % (m.RT_DIR, m.RT_DIR),
                "cksum '%s/boot.sh' 2>/dev/null" % S, "cd '%s' && rm -f 'a' && rm -f 'b'" % m.RT_DIR,
                'uname -a; pidin 2>&1 | grep -e native_service', "cat '%s/logs/a$(b)`c`'" % m.RT_DIR]:
    check(m.refused(command) is None, 'allowed %s' % command)

print('FAILED: %d' % len(FAILED) if FAILED else 'all passed')
sys.exit(1 if FAILED else 0)
