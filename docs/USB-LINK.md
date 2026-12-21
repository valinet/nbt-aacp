# USB link

USB link carries an SSH connection from Termux on an Android phone to the head unit's existing SSH server while wired Android Auto runs. The cable carries both connections.

## Setup

1. Install a package that includes USB link with the Python or desktop installer. The installer makes a private key unique to the head unit and stores it with mode `600` in `/var/opt/hmi/data/rw/NbtAndroidAutoRT/usblink.key`. It also creates `usblink-on` on first setup. Reinstalling preserves an existing key and your switch settings.
2. Turn on USB debugging on the phone, plug in, start Android Auto and approve the phone's **Allow USB debugging?** prompt for this head unit. Save the approval if you want it to survive unplugging.
3. Copy `tools/usblink_phone.py` to Termux. With Python 3 and OpenSSH installed there, run the listener in one Termux session and SSH in another:

   ```sh
   python3 usblink_phone.py --listen 47623
   ssh -o ProxyCommand="python3 usblink_phone.py --proxy" root@nbt
   ```

   You can also connect directly to `127.0.0.1:47623`, using `-o HostKeyAlias=nbt` to keep the head unit's identity in known_hosts. Verify its SSH host key on first use and use the same SSH login as usual.

Remove `usblink-on` to turn it off during a session. Add `usblink-off` to stop the current link and keep it from starting on boot. Remove the kill switch and restart after re-enabling. For manual installers, `python3 tools/usblink_keygen.py usblink.key` uses the installer's Python dependencies and prints the Android public-key line. Transfer only the generated key file to the package directory, set mode `600` and create `usblink-on`.

## What it connects

The helper opens only the phone's separate Android Debug Bridge (ADB) bulk interface. It skips interface 0, sends no USB control requests or resets, and detaches when the Android Auto service leaves the running state. On the head unit it connects only to `127.0.0.1:22`. The phone listener and forwarded port are both bound to loopback.

The phone separately authorizes the debugging key. SSH still checks the head unit's SSH host key and performs its own user authentication. Keep the private file out of backups shared with others. Revoke the old debugging approval on the phone if the head unit's private file is lost.

The helper keeps up to two standby streams to the phone's local port 47622. Each starts with `USBLINK1 <version>\n`. The phone sends `SSH\n` to claim it. Once the head unit reaches its SSH server it sends `OK\n`, then the stream carries raw SSH bytes.

## Troubleshooting

Check `/fs/ram3/nbt-usblink.state` and `/fs/ram3/nbt-usblink.log`. If it waits for Android Auto, confirm a wired session is active. If it waits for approval, unlock the phone and check the debugging prompt. If it is online but has no streams, start the Termux listener. If a stream closes when claimed, check the head unit's SSH server. The boot script includes a short log tail in the package logs.

On Linux, run `python3 src/usblink/test_usblink.py` with the installer's Python dependencies and a host C compiler. It builds the real helper against a loopback stand-in for the phone. The installer guard test also checks creation and preservation of the key.
