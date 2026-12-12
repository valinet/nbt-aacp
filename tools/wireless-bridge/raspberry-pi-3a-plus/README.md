# Raspberry Pi 3 A+ as the wireless CarPlay bridge

The same relay as on the Radxa board ([../common/nbt-bridge.py](../common/nbt-bridge.py)); the NBT sees the same USB
device (1d6b:0104, one CDC NCM function) and the same addresses. What differs on the Pi:

- the USB-A port works as a USB device (DWC2 controller `3f980000.usb` in peripheral mode); an A-to-A cable to the
  NBT's USB port carries both data and the Pi's power;
- Bluetooth is the Pi's own Broadcom controller, which Raspberry Pi OS already brings up (`nbt-bt-up.sh` only waits
  for it and powers it on);
- `nbt-pi-mode` switches `wlan0` between the home Wi-Fi and the car's access point by the USB state, so the Pi stays
  reachable at home.

| File | What it does |
|---|---|
| `install.sh` | one-time setup, safe to run again |
| `nbt-gadget.sh` | the USB network device on `3f980000.usb` (started by `../common/nbt-gadget.service`) |
| `nbt-bt-up.sh` | waits for the Bluetooth controller and powers it on |
| `nbt-pi-mode.sh`, `nbt-pi-mode.service` | home Wi-Fi or car mode |
| `nbt-ap-profile.py` | writes the access point's NetworkManager profile from `/etc/nbt-bridge.conf` |
| `check-car-mode.sh` | bench check of the car mode |

## What the Pi needs

- Raspberry Pi 3 Model A+ with Raspberry Pi OS (32-bit, Debian 13) and NetworkManager, joined to the home Wi-Fi.
- `dtoverlay=dwc2,dr_mode=peripheral` in `/boot/firmware/config.txt`. In `cmdline.txt`, `modules-load=dwc2` or
  `modules-load=dwc2,g_serial`; the installer drops `g_serial`.
- The tools `install.sh` checks for: `nmcli`, `rfkill`, `bluetoothctl`, `sdptool`, `avahi-daemon`, `avahi-publish`,
  `avahi-browse`, `dnsmasq`, and `python3` with `dbus` and Bluetooth sockets; it also uses `openssl`.

## Setting up

1. Copy `common/` and `raspberry-pi-3a-plus/` to the Pi side by side, for example into `~/nbt`, with LF line ends.
2. On the Pi's own power supply, with the USB cable out and the home Wi-Fi connected:
   `sudo bash ~/nbt/raspberry-pi-3a-plus/install.sh`
3. `sudo reboot`, still on the power supply.

What the installer does:

- keeps the home Wi-Fi connection's ID in `/var/lib/nbt-pi/home.uuid`;
- once, copies `cmdline.txt`, `config.txt` and `/etc/bluetooth/main.conf` to `/var/backups/nbt-pi-before-bridge`;
- installs the scripts into `/usr/local/sbin` and the three services;
- runs bluetoothd with `--compat` and without A2DP / AVRCP, turns off WirePlumber's Bluetooth, and makes the Pi a car
  (class 0x200420, always discoverable and pairable, name `BMW NBT`);
- starts the USB gadget and adds the bridge `br0` (`10.42.0.1/24`, with `usb0`);
- writes `/etc/nbt-bridge.conf` the first time: access point `NBT-CarPlay` on 5 GHz channel 36 with a random
  passphrase;
- starts `nbt-pi-mode`.

## Home and car mode

`nbt-pi-mode.service` reads `/sys/class/udc/3f980000.usb/state` every 2 seconds:

- `configured` (the NBT has set up the USB device): car mode. `br0`, `usb0` and the access point come up and
  `nbt-bridge` starts.
- `not attached` for 10 seconds: home mode. `nbt-bridge` stops, Bluetooth stops being discoverable and pairable, and
  `wlan0` goes back to the home Wi-Fi.
- Anything else (suspended, still enumerating, unreadable) changes nothing.

To force a mode: `sudo systemctl stop nbt-pi-mode`, then `sudo nbt-pi-mode.sh car` or `sudo nbt-pi-mode.sh home`.
Start the service again for the automatic choice.

SSH: at home `ssh <user>@raspberrypi.local`; in the car join the `NBT-CarPlay` Wi-Fi (passphrase in
`/etc/nbt-bridge.conf`) and `ssh <user>@10.42.0.1`.

## In the car

Plug the A-to-A cable into the NBT's USB port with the ignition on; it is the Pi's only power. After about a minute
the CarPlay page shows the bridge board's progress (`Wireless: ...`). Pair the iPhone with **BMW NBT** in its
Bluetooth settings and allow CarPlay; the iPhone then joins the access point by itself. The rest is as with the
Radxa board ([docs/WIRELESS-BRIDGE.md](../../docs/WIRELESS-BRIDGE.md)).

## Checking and logs

- Bench check: `sudo bash check-car-mode.sh` with the USB cable out. Its output is in `/run/nbt-pi-probe.log`.
- The relay and the mode: `journalctl -b -u nbt-bridge -u nbt-pi-mode`.
- USB: `cat /sys/class/udc/3f980000.usb/state` gives `configured` once the NBT has set up the device.
- Power: `vcgencmd get_throttled` (0x0 is fine) and `journalctl -b -1 -k | grep -i -E 'voltage|dwc2'` after a run.
