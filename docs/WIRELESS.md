# Wireless CarPlay and Android Auto

<!-- SPDX-License-Identifier: GPL-3.0-only -->

CarPlay and Android Auto without a cable, over Wi-Fi made in the car. This page is the guide: what to buy, how to set it
up, what to do when it doesn't connect. How it works inside is in [WIRELESS-LOCAL-WIFI.md](WIRELESS-LOCAL-WIFI.md).

## Which way

| Way | CarPlay | Android Auto | You need |
|---|---|---|---|
| **USB Wi-Fi stick** in the car's USB port (recommended) | ✅ | ✅ | one of the four sticks below |
| **The head unit's own Wi-Fi module** | ✅ | 🟡 stuttered on the one car tried, which had no antenna | the car's Wi-Fi antenna |
| Bridge board: Radxa ZERO 3W or Raspberry Pi 3 A+ | ✅ | – | the board and some Linux ([WIRELESS-BRIDGE.md](WIRELESS-BRIDGE.md)) |
| Wired-to-wireless adapter (E-Boda and similar) | ❌ | ✅ | an Android Auto adapter ([below](#wired-to-wireless-adapters)) |

## What to buy

Only these four sticks work. The plug-in brings its own driver for them and knows them by their USB ID.

| Stick | USB ID | Chip | Wi-Fi speed here | Used in a car with |
|---|---|---|---|---|
| **TP-Link Archer T3U** (AC1300) | `2357:012d` | RTL8812BU | up to 300 Mbit/s | wireless CarPlay, F10 (2026-12-18 and 2026-12-22) |
| **TP-Link Archer T3U Nano** (AC1300) | `2357:012e` | RTL8812BU | up to 300 Mbit/s | wireless CarPlay, X5 F15 |
| **Mercusys MA30N** (AC1300 Nano) | `2c4e:010a` | RTL8812BU | up to 300 Mbit/s | wireless Android Auto, F11 |
| **TP-Link Archer T2U Nano** (AC600) | `2357:011e` | RTL8821AU | up to 72 Mbit/s | wireless CarPlay, F30 |

- Buying new: take one with the RTL8812BU. The picture and sound need about 5 Mbit/s, so the T2U Nano is enough too, with
  less in reserve.
- **The name has to match exactly.** A "Plus" model or another stick with a similar name has another USB ID and is not
  recognised, even with the same chip. Makers also change the chip inside a model without changing its name.
- To check a stick, plug it into a Windows PC: Device Manager → the stick → Properties → Details → **Hardware Ids**. It has
  to show one of the IDs above, written like `USB\VID_2357&PID_012D`.
- You have another stick with an RTL8812BU? Post its USB ID in [Discussions](https://github.com/valinet/nbt-aacp/discussions):
  it may only need its ID added.

## Setting it up

You need the plug-in installed ([README](../README.md#install)). The head unit needs no coding for this
(`BTAS_IAP` is no longer needed).

1. Plug the stick into the car's USB port, the one you'd use for the phone. Without a stick the head unit's own Wi-Fi
   module is used by itself.
2. Pair the phone with the car's Bluetooth in iDrive, as for calls. Leave Bluetooth and Wi-Fi on in the phone.
3. Open CarPlay / Android Auto (hold <kbd>BACK</kbd>), press <kbd>OPTION</kbd>, then **Settings** → **Connections** →
   **Wireless (uses Bluetooth and Wi-Fi)**, and tick the phone. A phone that isn't ticked is left alone.
4. Wait. The phone gets the network's name and password over Bluetooth and joins by itself; you don't choose the
   network by hand. If it asks whether to use CarPlay or Android Auto with the car, say yes. On an F10 with the T3U it
   took about 25 seconds from the tick to the picture.

From then on it connects by itself when you start the car. Several phones can be ticked, iPhones and Android phones
together: the one that comes first is used.

Good to know:
- The stick stays in the USB port. A phone on a cable always goes first: with a USB hub you can plug one in and it
  takes over.
- The network is called `BMW` (or `MINI` on MINI NBT) and five characters, like the car's Bluetooth name. It has no internet: the phone keeps
  using its mobile data.
- To stop using wireless, untick the phone in the same place.

## If it doesn't connect

Hold <kbd>BACK</kbd> without a session running: the page says what it's waiting for.

| It says | Do this |
|---|---|
| Wireless: waiting for the Wi-Fi stick | The stick isn't recognised, or is still starting (a few seconds). Check its USB ID ([What to buy](#what-to-buy)), then unplug it and plug it in again. |
| Wireless: waiting for a phone over Bluetooth | The Wi-Fi is up. Check that the phone is connected to the car's Bluetooth and ticked in Connections → Wireless. |
| Nothing about wireless | No phone is ticked in Connections → Wireless, or a phone is on the cable. |

- **Your phone isn't in the Wireless list:** pair it with the car in iDrive first, then open the list again.
- **It connects but stutters, and there is no stick:** the car probably has no Wi-Fi antenna. Use a stick.
- **It drops when you walk away:** that's normal. The session ends about 14 seconds after the phone is out of range and
  starts again when you're back.
- Still stuck: click **Save diagnostic logs** in the installer before you switch the car off, and attach the zip to a
  [bug report](https://github.com/valinet/nbt-aacp/discussions/new?category=bug-reports). `wifi.log` in it names the stick
  (`RTL8812BU found, started in ... s`), `btlink.log` has the Bluetooth part.

## Wired-to-wireless adapters

Tried on 2026-11-24 in the developer's car (F30).

These adapters (E-Boda, Carlinkit "wired to wireless", Ottocast and similar) plug into the car's USB port and pretend
to be the phone; towards the phone they are a wireless head unit (Bluetooth, own 5 GHz Wi-Fi access point). They do
not pass the session through unchanged: each side has its own encryption.

### Android Auto: works

Tested with the **E-Boda AA30** (2-in-1, about 18 euro). On USB it appears as `18d1:4ee1` "CarPlayBox"; our switch to
accessory mode works and it comes back as `18d1:2d00`, like a phone. Points found on the way:

- **Expired certificate.** The adapter uses two Android Auto certificates, both signed by Google Automotive Link:
  `O=CarService, OU=53`, expired 2022-08-24, for its own screen, and `O=CarService`, valid until 2027-02-17, for the
  phone behind it. Our TLS check refused the expired one ("Certificate verification failed", flags 0x1), the session
  ended and the adapter dropped back. Now the car accepts any phone certificate: the certificate is still logged
  (`[TLS] depth ...` in `capture-N.log`), a failed check only adds "not verified (flags ...), accepted"
  (`src/android_auto/aa_cryptor_mbedtls.cpp`).
- **Its own screen.** Without a phone connected the adapter runs an Android Auto session of its own: a pink screen
  with instructions on how to connect. When the phone connects (or the wireless link to it drops), the adapter leaves
  USB and comes back, then shows the phone (or its own screen again).
- **No USB resets for it.** After a failed session the service resets the phone's USB port (three times, then
  "Reconnect the phone"). That only got in the adapter's way while it connected the phone. Now the reset is skipped
  when the session's device left by itself: gone, back in normal mode or at another address
  (`[native] the device reconnected by itself after session N: no USB reset` in `native.log`). A phone that still
  sits in accessory mode after a failed session is reset as before.
- **Link drops.** Sometimes all data from the adapter stops after a few seconds, the phone's ping messages included
  ("No data from phone for 15 s"): the wireless link between phone and adapter dropped, the adapter shows its own
  screen and reconnects. That is on the phone / adapter side; usual remedies: no battery optimisation for Android
  Auto on the phone, the phone not hopping to another Wi-Fi, the adapter on 5 GHz and up to date.
- From replugging to the picture it is almost as fast as with a cable when the phone connects at once.

The adapter was only borrowed for these tests: it is not used daily and no longer in the developer's possession, so
no further testing with it is possible here. Patches that make its operation smoother are welcome.

### CarPlay: does not work

The same adapter presents itself to the car as an iPhone (`05ac:12a8`, the four USB configurations of a real iPhone).
It accepts our CarPlay request (vendor request 0x52) and reconnects, but with the same four configurations: no
multiplexor + NCM configuration, so `nbt_carplay` stops at "no CarPlay configuration after the request".

Such adapters are built for factory head units, which use the USB role switch: the car asks the iPhone (or the
adapter) to become the USB host and turns its own port into a USB device. The NBT cannot do that (as far as could be
found out):

- `io-usb` runs only the EHCI and OHCI host controllers of the ST ConneXt companion chip (STA2X11, `104a:cc00` and
  `104a:cc01`); the front USB port is root port 1 of the EHCI controller, next to the internal telematics box.
- The chip also has a USB OTG controller (`104a:cc02`, `pci -v` bus 3 function 3), but nothing uses it (its interrupts
  are off), its port most likely has pins of its own, and there is no public documentation and no QNX driver for it.

So a role switch would mean board rework plus a device-mode driver written blind. Our wired CarPlay instead uses the
route where the iPhone stays the USB device ([CARPLAY.md](CARPLAY.md)); these adapters do not offer it.

The adapters contain an Apple authentication chip of their own: towards the iPhone they are the accessory that is
checked. Towards the car they are the "iPhone", which checks nothing.

## CarPlay receiver dongles for Android head units

Dongles such as the Carlinkit / Autokit **CPC200-CCPA** are complete CarPlay and Android Auto receivers (own Apple
chip, Bluetooth, 5 GHz Wi-Fi, wired and wireless) for head units whose USB port is host only, as the NBT's. To the
head unit they are a USB device with their own simple protocol for the picture (H.264), the sound and the input; LIVI
used them in its earlier versions, its code implements the protocol. On the NBT a program for that protocol would feed
`nbt_decoder` and the existing sound, microphone and controller paths. Not started, and hardly needed now that a Wi-Fi
stick does it.

## Logs

- `/fs/ram3/nbt-aa-native/native.log`: the service (sessions, USB resets, "reconnected by itself"), since 2026-11-24;
  also in the installer's diagnostic zip.
- `/fs/ram3/nbt-aa-native/wifi.log`: the stick or the own Wi-Fi module; `btlink.log`: the phones over Bluetooth.
- `/fs/ram3/nbt-aa-native/capture-N.log`: each Android Auto session, with the phone's certificate (`[TLS] depth 0`).
- `/fs/ram3/nbt-aa-native/switch.log`: the last switch to accessory mode (`AOA_PROTOCOL_OK identity=...`).
- `/fs/ram3/nbt-aa-native/carplay-N.log`: each CarPlay attempt, with the USB configurations seen.
