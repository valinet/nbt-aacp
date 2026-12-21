"""Use PR 186's Linux helper, test ADB daemon and echo sshd with our listener and repair key."""
import sys
import subprocess
from pathlib import Path

out, src, java, cp = sys.argv[1:]
src = Path(src).resolve() / 'src/usblink'
sys.path.insert(0, str(src))
from test_usblink import Rig

tmp = Path(out) / 'integration'
tmp.mkdir()
binary = tmp / 'helper'
subprocess.run(['gcc', '-std=gnu99', '-O2', '-o', binary, src/'nbt_usblink.c',
                src/'ul_adb.c', src/'ul_rsa.c', '-lpthread'], check=True)
key = tmp / 'key'
with subprocess.Popen([java, '-ea', '-cp', cp, 'org.nbtaacp.companion.Integration', 'usb', key],
                      stdout=subprocess.PIPE, text=True) as phone:
    rig = Rig(tmp, binary, phone_port=int(phone.stdout.readline()))
    try:
        key.rename(rig.pkg / 'usblink.key')
        (rig.pkg / 'usblink-on').touch()
        assert phone.wait(30) == 0
    finally:
        assert not rig.stop()
print('Java listener and repair key passed with nbt_usblink, adbd_double and echo sshd')
