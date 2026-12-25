<div align="center">

<h1><img src="docs/images/hero.jpg" width="100%" alt="NBT CarPlay / Android Auto: CarPlay and Android Auto on the original BMW NBT head unit, wireless or on the cable, with the instrument cluster and the head-up display"></h1>

[![Release](https://img.shields.io/github/v/release/valinet/nbt-aacp?label=release&color=0a84ff)](https://github.com/valinet/nbt-aacp/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/valinet/nbt-aacp/total?label=downloads&color=2ea44f)](https://github.com/valinet/nbt-aacp/releases)
[![Head unit](https://img.shields.io/badge/head%20unit-NBT%20(iDrive%204)-8e5cf7)](#compatibility)
[![Licence](https://img.shields.io/badge/licence-PolyForm%20NC%20%7C%20GPL--3.0-5b7083)](#credits-and-license)

[![Does it work in my car?](https://img.shields.io/badge/Does%20it%20work%20in%20my%20car%3F-0a84ff?style=for-the-badge)](#compatibility)
[![Install](https://img.shields.io/badge/Install-2ea44f?style=for-the-badge)](#install)
[![Wi-Fi adapters](https://img.shields.io/badge/Wi--Fi%20adapters-0b7f96?style=for-the-badge)](#wi-fi-adapters)
[![Troubleshooting](https://img.shields.io/badge/Troubleshooting-d07f00?style=for-the-badge)](#troubleshooting)
[![Report a problem](https://img.shields.io/badge/Report%20a%20problem-cf222e?style=for-the-badge)](../../discussions/new?category=bug-reports)
[![Wall of fame](https://img.shields.io/badge/Wall%20of%20fame-c98500?style=for-the-badge)](#wall-of-fame)

**CarPlay and Android Auto on the original BMW NBT head unit (iDrive 4).**<br>
Plug the phone in, or leave it in your pocket. Nothing is added to the dashboard, and iDrive stays as it was.

</div>

> [!IMPORTANT]
> An unofficial hobby project, free, with all of its code here. Installing it changes your head unit and can leave it
> unusable. You do so **at your own risk**: read the [disclaimer](#disclaimer-and-limitation-of-liability) first.

<a name="features"></a>
## <img src="docs/images/icons/phone.svg" width="28" align="top" alt=""> What you get

<table>
<tr>
<td width="50%" valign="top"><img src="docs/images/icons/phone.svg" width="30" align="middle" alt="">&nbsp;&nbsp;<b>iPhone and Android</b><br>CarPlay and Android Auto, full screen, split screen or for the round MINI display, up to 60 fps. Maps go dark with the headlights.</td>
<td width="50%" valign="top"><img src="docs/images/icons/wifi.svg" width="30" align="middle" alt="">&nbsp;&nbsp;<b>Wireless or cable</b><br>Wireless needs a small Wi-Fi stick in the car's USB port. <a href="#wi-fi-adapters">Which one to buy</a></td>
</tr>
<tr>
<td valign="top"><img src="docs/images/icons/controller.svg" width="30" align="middle" alt="">&nbsp;&nbsp;<b>Worked with iDrive</b><br>The controller moves around the phone's screen. On iDrive Touch you can also swipe on the pad. Hold the voice button for Siri or Google.</td>
<td valign="top"><img src="docs/images/icons/sound.svg" width="30" align="middle" alt="">&nbsp;&nbsp;<b>The car's own sound</b><br>Music, navigation voice and CarPlay calls through the car's speakers and microphone, with the steering wheel's buttons.</td>
</tr>
<tr>
<td valign="top"><img src="docs/images/icons/cluster.svg" width="30" align="middle" alt="">&nbsp;&nbsp;<b>Instrument cluster</b><br>Turn arrow, distance, street and lanes, on the 6WB and the 6WA.</td>
<td valign="top"><img src="docs/images/icons/hud.svg" width="30" align="middle" alt="">&nbsp;&nbsp;<b>Head-up display</b><br>The same in the HUD, on a 6WB by itself and on most 6WA cars. <a href="docs/CLUSTER-GUIDANCE.md">What each one shows</a></td>
</tr>
<tr>
<td valign="top"><img src="docs/images/icons/camera.svg" width="30" align="middle" alt="">&nbsp;&nbsp;<b>Makes room for reversing</b><br>Steps aside for the camera and the parking view, and comes back after.</td>
<td valign="top"><img src="docs/images/icons/slots.svg" width="30" align="middle" alt="">&nbsp;&nbsp;<b>A way back</b><br>An update goes next to the old version. If it doesn't start properly, the head unit goes back to the old one.</td>
</tr>
</table>

<table>
<tr>
<td width="50%"><img src="docs/images/cluster-night.jpg" width="100%" alt="Instrument cluster at night: turn arrow, distance and lanes in red"></td>
<td width="50%"><img src="docs/images/hud-night.jpg" width="100%" alt="Head-up display at night: a roundabout with its exit and the distance"></td>
</tr>
<tr>
<td align="center">Turn, distance and lanes behind the wheel</td>
<td align="center">A roundabout in the head-up display</td>
</tr>
</table>

Turn arrows come from **Apple Maps, Google Maps, Waze and Yandex** on CarPlay, and from **Google Maps and Waze** on Android Auto.

<a name="compatibility"></a>
## <img src="docs/images/icons/check.svg" width="28" align="top" alt=""> Does it work in my car?

<table>
<tr>
<td width="56%" valign="top">

**Look it up in one minute, in the car:**

1. Press <kbd>MENU</kbd> → **Navigation**.
2. Press <kbd>OPTION</kbd>, scroll down, open **Navigation system version**.
3. The map's name contains **NEXT** and the last line starts with **NBT\_**? Then you have the right head unit.
4. The two digits after the letter are the year. `NBT_O16255A` is from **2016**: look it up below.

</td>
<td width="44%"><img src="docs/images/nbt-version.jpg" width="100%" alt="The version page in iDrive: Road Map EUROPE EAST Next 2022-1, NBT_O16255A"></td>
</tr>
</table>

| Your NBT is from | Works? | Good to know | Versions seen |
|:---:|:---:|---|---|
| **2016** | ![works](https://img.shields.io/badge/works-2ea44f?style=flat-square) | | M16044A, N16094A, O16255A |
| **2015** | ![works](https://img.shields.io/badge/works-2ea44f?style=flat-square) | | K15072A, L15181A, L15184A, L15325B, M15392A |
| **2014** | ![works](https://img.shields.io/badge/works-2ea44f?style=flat-square) | One X5 F15 has no music so far | G14024I, H14163B, H14174A, H14202A, I14275A, I14375A, I14472A, L14275A, L14472A |
| **2013** | ![works](https://img.shields.io/badge/works-2ea44f?style=flat-square) | No music at first? [One setting](#troubleshooting) | B13185A, B13222A, B13322A |
| **2012** | ![partly](https://img.shields.io/badge/partly-d29922?style=flat-square) | Picture, calls, Siri and navigation voice work. **No music**, and the controller needs a [change by hand](#troubleshooting) | A12201I, C12341I, D12505I |
| Alpine units | ![works](https://img.shields.io/badge/works-2ea44f?style=flat-square) | Two owners so far | ALB095, ALB1166, N135675 |
| Another iDrive | ![no](https://img.shields.io/badge/no-cf222e?style=flat-square) | CIC (iDrive 3), NBT Evo (iDrive 5 and 6), EntryNav and everything newer | |

**Seen working in:** F01, F02, F06, F07, F10, F11, F13, F15, F16, F18, F20, F22, F25, F26, F30, F31, F32, F33, F34, F35, F36,
F45, F80, F82, F85, the i3 (I01) and the MINI F56. Yours isn't in the list? With the original NBT it most likely works too.

**Australian cars** show the picture only in Park for now ([discussion 15](../../discussions/15)).

[![All 133 owner reports](https://img.shields.io/badge/All%20133%20owner%20reports-0a84ff?style=for-the-badge)](docs/COMPATIBILITY.md)
[![Add yours](https://img.shields.io/badge/Add%20yours-2ea44f?style=for-the-badge)](../../discussions/new?category=compatibility-reports)

<a name="wi-fi-adapters"></a>
## <img src="docs/images/icons/wifi.svg" width="28" align="top" alt=""> Wi-Fi adapters

Only for wireless. With a cable, skip this.

### Buy one of these four

| Works? | Adapter | USB ID | |
|:---:|---|:---:|---|
| ![works](https://img.shields.io/badge/works-2ea44f?style=flat-square) | **TP-Link Archer T3U** | `2357:012d` | Fast |
| ![works](https://img.shields.io/badge/works-2ea44f?style=flat-square) | **TP-Link Archer T3U Nano** | `2357:012e` | Fast and tiny |
| ![works](https://img.shields.io/badge/works-2ea44f?style=flat-square) | **Mercusys MA30N** | `2c4e:010a` | Fast and tiny |
| ![works](https://img.shields.io/badge/works-2ea44f?style=flat-square) | **TP-Link Archer T2U Nano** | `2357:011e` | Slower but enough, tiny, the one most people here use |

All four do CarPlay and Android Auto. Plug it into the car's USB port and leave it there. No driver to install.

### Don't buy these

| Works? | Adapter | Why |
|:---:|---|---|
| ![no](https://img.shields.io/badge/no-cf222e?style=flat-square) | TP-Link Archer **T2U**, **T2U v3**, **T2U Plus**, **T3U Plus** | They only look alike: another USB ID, not recognised. The T2U v3 is [being worked on](../../pull/242) |
| ![no](https://img.shields.io/badge/no-cf222e?style=flat-square) | TP-Link **TX10UB Nano**, **T600UB Nano**, **TL-WN823N**, **TX1U** | Another chip, no driver. The TL-WN823N is [being tried](../../pull/237) |
| ![no](https://img.shields.io/badge/no-cf222e?style=flat-square) | Cheap 2.4 GHz "b/g/n" sticks | Another chip, no driver. If you have a **Mercusys MW150US v2** (`2c4e:0102`) already: [that one works](docs/WIRELESS.md#what-to-buy) |
| ![no](https://img.shields.io/badge/no-cf222e?style=flat-square) | Carlinkit, Ottocast, Keetec and other **"wireless CarPlay" boxes** | CarPlay can't work through them on an NBT. [Some work for Android Auto](docs/WIRELESS.md#wired-to-wireless-adapters) |

> [!TIP]
> **Not sure which one you have?** Makers change the chip without changing the name. Plug it into a Windows PC: Device Manager →
> the adapter → Properties → Details → **Hardware Ids**. It has to show one of the four IDs, for example `USB\VID_2357&PID_012D`.

**No adapter at all?** Then the NBT's own Wi-Fi is used. It needs the car's Wi-Fi antenna, which many cars don't have, and is
slower. Setting it up, and what to do when it doesn't connect: **[docs/WIRELESS.md](docs/WIRELESS.md)**.

<a name="install"></a>
## <img src="docs/images/icons/install.svg" width="28" align="top" alt=""> Install

> [!WARNING]
> Experimental software that modifies the vehicle's head unit. It may cause an inoperable head unit, unexpected
> restarts, or loss of camera, parking assistance and other functions. Read the
> [disclaimer](#disclaimer-and-limitation-of-liability) and the [known limitations](#known-limitations) first.

**Pick your way.** Both end up the same.

| | [USB stick](#with-a-usb-stick) | [Network cable (SSH)](#over-the-network-cable-ssh) |
|---|:---:|:---:|
| **Laptop in the car** | No | Yes, with an ENET cable |
| **Unlock the head unit first** | No | Yes, once |
| **Shows errors as it installs** | No | Yes |
| **How tried it is** | New in 2026.12.24, few cars so far | The usual way since the first release |

### Requirements (before you start)

- **The original NBT**: [check yours](#compatibility).
- **A Windows PC** for the installer. On a Mac or Linux use the
  [Python version](installer/README.md#without-the-app-windows-macos-linux).
- **REMOTE_HMI and TERMINAL_UI active in the HU_NBT coding**, with E-Sys or any other coding tool. Not coded? Tick **Install with
  SRM (without REMOTE_HMI coding)** in the installer instead ([new too](docs/SRM.md)).
- **A good, short USB data cable** for the phone, or [one of the four adapters](#wi-fi-adapters).
- **For the USB stick way:** a stick you can erase (FAT32).
- **For the network way:** an ENET cable to the OBD port, and **SSH root access** to the NBT. Unlock it once with
  FeatureInstaller and a feature code, with a USB file made by HU Tool, or through the
  [debug serial port](docs/SSH-ACCESS-SERIAL.md).

### With a USB stick

1. **Download the installer** from [Releases](../../releases/latest) (the `.exe`) and start it.
2. Set **Method** to **USB stick**, choose the stick, and leave **Slot** on *the one not running (default)*.
   **Format the drive as FAT32 first** erases everything on the stick.
3. Click **Write USB update**. The stick now holds `UPD12345.BIN`.
4. In the car, plug it in and open <kbd>MENU</kbd> → **Settings** → **Software update**. iDrive then reports an error: that's
   expected, the files are already on the head unit by then.
5. **Take the stick out** and restart the head unit: hold the power button for 30 to 60 seconds.
6. Go on with [After installing](#after-installing).

### Over the network cable (SSH)

1. **Download the installer** from [Releases](../../releases/latest) (the `.exe`).
2. **Connect the laptop** with the ENET cable and turn the ignition on. The car's battery should be well charged: if it's
   low, don't start.
3. **Start the installer** and fill in the window:

   | Field | What to enter |
   |---|---|
   | **NBT IP address** | `169.254.199.99` is already there. After a restart the NBT sometimes picks another `169.254.x.x` address |
   | **Port** | `22`, or `31` if you unlocked SSH with HU Tool |
   | **User** and **Password** | `root` and the NBT's root password |
   | **Slot** | Leave it on *the one not running (default)* |

4. **Click Install / Update** and wait a few minutes, until the last line says **Done. Now restart iDrive …** If it stops with an
   error, click it again: it carries on where it stopped ([all messages](docs/TROUBLESHOOTING.md#installer-messages)).
5. Click **Reboot head unit**.

### After installing

1. **Leave the ignition on for 2 minutes after the first start.** The new version checks itself, and a box at the bottom of
   the screen counts down: wait until it turns green. If it's cut short, that version isn't started again until you install it once more.
2. **Connect the phone**: on the cable, or paired with the car's Bluetooth for wireless.
3. **Tick it once.** Hold <kbd>BACK</kbd> to open the CarPlay / Android Auto screen, press <kbd>OPTION</kbd>, then
   **Settings** → **Connections** → **Wired** or **Wireless**, and tick your phone. A phone without the tick stays with
   iDrive, as before.
4. **Wait.** The first connection can take up to 3 minutes. On an iPhone tap **Trust** and enter your code. Later it takes 10
   to 30 seconds.

| | |
|---|---|
| **Updating** | The same way. Your settings stay. Coming from 2026.12.14.48 or older, tick your phone once (step 3) |
| **Removing** | **Uninstall** in the installer, or **Settings** → **System** → **Uninstall** in the car. Then restart the head unit |
| **iDrive doesn't start properly?** | Put an empty file named `disable_aacp.txt` on a FAT32 stick, plug it into the car and restart: nothing of this project is loaded while the stick is in ([more](installer/README.md#slots-and-the-usb-stick)) |

<a name="usage"></a>
## <img src="docs/images/icons/controller.svg" width="28" align="top" alt=""> Usage

**Hold <kbd>BACK</kbd>** on any iDrive screen, or open <kbd>MENU</kbd> → **Multimedia** → **CarPlay / Android Auto** (it takes
the place of BMW's Online Entertainment row). It also opens by itself the first time a phone connects after the car starts.

| While CarPlay / Android Auto is open | |
|---|---|
| <kbd>BACK</kbd>, hold | Goes back to the iDrive screen you came from |
| <kbd>BACK</kbd>, short press | Back inside the phone |
| <kbd>MENU</kbd> | iDrive's main menu. The phone keeps running |
| <kbd>MEDIA</kbd>, <kbd>TEL</kbd>, <kbd>NAV</kbd> | That iDrive screen, or the phone's app if you set it so |
| <kbd>OPTION</kbd> | The option panel with **Settings** |
| Controller: turn, tilt, push | Moves around the phone's screen |

On iDrive's own screens every button works as before. Without a phone, holding <kbd>BACK</kbd> shows the connection status.

### Settings

Hold <kbd>BACK</kbd> → press <kbd>OPTION</kbd> → **Settings**. The ones most people need:

| I want to … | Set this |
|---|---|
| choose which phones may connect | **Connections** → Wired or Wireless → tick them |
| stop an iPhone on the cable from dropping out | **Connections** → Wired → Limit supplied power for connected device |
| get music when there is none | **Sound** → Playback method → Legacy (F6), then restart |
| swipe on the iDrive Touch controller | **Interaction** → Use controller touchpad in CarPlay / Android Auto |
| open the phone's apps with <kbd>MEDIA</kbd>, <kbd>TEL</kbd>, <kbd>NAV</kbd> | **Interaction** → Forward controller buttons when a session is running |
| switch the arrows in the cluster and the HUD on or off | **Navigation** → Show directions in cluster / HUD |

[![Every setting explained](https://img.shields.io/badge/Every%20setting%20explained-5b7083?style=for-the-badge)](docs/SETTINGS.md)

<a name="troubleshooting"></a>
## <img src="docs/images/icons/help.svg" width="28" align="top" alt=""> Troubleshooting

| What happens | What to try |
|---|---|
| **The phone is plugged in or paired, but nothing starts** | Tick it in [Settings](#settings) → Connections. Wireless: [if it doesn't connect](docs/WIRELESS.md#if-it-doesnt-connect) |
| **CarPlay keeps dropping, or the Trust prompt disappears** | Nearly always the cable: a short, good one, straight into the car's USB port. Then tick **Limit supplied power** |
| **No music, but calls and navigation voice work** | Sound → **Playback method** → **Legacy (F6)**, then restart. Still silent? [Being worked on](../../discussions/238) |
| **The controller does nothing in CarPlay (NBT of 2012)** | One line in `boot.sh`: [how the owners did it](https://github.com/JayJay3071/nbt-android-auto/issues/203) |
| **Nothing in Multimedia, and holding <kbd>BACK</kbd> does nothing** | It isn't running: [coding, restart, install again](docs/TROUBLESHOOTING.md#it-isnt-there-at-all) |
| **No arrows in the cluster or the HUD** | Tick **Show directions in cluster / HUD** and start a route. Some 6WA cars [need one more file](docs/CLUSTER-GUIDANCE.md#options) |

<a name="installer-messages"></a>
[![All problems and installer messages](https://img.shields.io/badge/All%20problems%20and%20installer%20messages-d07f00?style=for-the-badge)](docs/TROUBLESHOOTING.md)

### Known limitations

- **NBT software of 2012:** no music from the phone, and the controller needs a change by hand.
- **Australian cars:** the picture shows only in Park.
- **"Wireless CarPlay" boxes don't work:** they need a USB role switch the NBT can't do.
- **Rear-seat entertainment:** leave Playback method on Automatic. On Legacy (F6) the rear gets no sound from the phone, and one F02
  had no music in front either.
- **Calls** go through CarPlay itself, not the car's Bluetooth. If they don't work for you, set Connections →
  **Keep phone connected** to Always and restart.

<a name="reporting-problems"></a>
## <img src="docs/images/icons/report.svg" width="28" align="top" alt=""> Reporting problems

1. Click **Save diagnostic logs** in the installer, best before you switch the car off. After the head unit restarted by itself
   this matters most: the zip then also has what it kept of the restart.
2. Attach the zip to a [bug report](../../discussions/new?category=bug-reports). The form asks for the car, the NBT version and
   the phone.

Installed with a USB stick, without SSH? Tick System → Developer Options → **Enable SSH and SFTP on port 8000** in the car, then
use port `8000`, user `admin` and password `admin` in the installer (not tried in a car yet).

<a name="documentation"></a>
## <img src="docs/images/icons/docs.svg" width="28" align="top" alt=""> Documentation

| Using it | |
|---|---|
| [Compatibility](docs/COMPATIBILITY.md) | Every owner's report, by car and NBT version |
| [Wireless](docs/WIRELESS.md) | Which adapter to buy, setting it up, when it doesn't connect |
| [Settings](docs/SETTINGS.md) | Every option in the car |
| [Troubleshooting](docs/TROUBLESHOOTING.md) | Problems and what fixes them, all messages of the installer |
| [Cluster and head-up display](docs/CLUSTER-GUIDANCE.md) | What each one shows, options |
| [Cluster lists](docs/CLUSTER-LISTS.md) | Calls, track and the overlay menu behind the wheel |
| [Installer](installer/README.md) | Both ways, the slots, the command line |
| [Installing without coding](docs/SRM.md) | SRM, and how the USB update works |
| [Port 8000](docs/REMOTE.md) | iDrive in a laptop's browser, SSH and SFTP |
| [Changelog](CHANGELOG.md) | What changed in each release |

<details>
<summary><b>How it works inside</b></summary>
<br>

| | |
|---|---|
| [docs/CARPLAY.md](docs/CARPLAY.md) | Wired CarPlay on the NBT: USB, the Apple chip, iAP2, AirPlay |
| [docs/WIRELESS-LOCAL-WIFI.md](docs/WIRELESS-LOCAL-WIFI.md) | The Wi-Fi adapters' drivers, the own Wi-Fi module, Bluetooth, `wifi.conf` |
| [docs/WIRELESS-ANDROID-AUTO.md](docs/WIRELESS-ANDROID-AUTO.md) | Wireless Android Auto |
| [docs/WIRELESS-BRIDGE.md](docs/WIRELESS-BRIDGE.md) | Wireless CarPlay through a Radxa ZERO 3W bridge board |
| [docs/DECODER.md](docs/DECODER.md) | Picture, settings files, hardware decoding, trip computer box |
| [docs/FORK-CHANGES.md](docs/FORK-CHANGES.md) | Controller, steering wheel, audio sources, microphone, iDrive page |
| [docs/ANDROID-AUTO.md](docs/ANDROID-AUTO.md) | Development log of the Android Auto USB and TLS bring-up |

</details>

<details>
<summary><b>Working on it</b></summary>
<br>

| | |
|---|---|
| [CONTRIBUTING.md](CONTRIBUTING.md) | How to contribute |
| [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) | QNX 6.5 toolchain, building, working on the car |
| [docs/WORKFLOW.md](docs/WORKFLOW.md) | Everyday build, install and debug commands |
| [src/README.md](src/README.md) | Which program on the head unit comes from which source files |
| [docs/CAR_INPUTS.md](docs/CAR_INPUTS.md) | Values the code still needs from the car, and how to collect them |

Everything builds with one command and the QNX SDP 6.5.0 toolchain: `python scripts/build_all.py` (add `--install` to
put it on the car and reboot the head unit).

</details>

<a name="wall-of-fame"></a>
## <img src="docs/images/icons/trophy.svg" width="28" align="top" alt=""> Wall of fame

BMW owners who should have been asleep built this. **Thank you, all of you.** Everyone gets two halves: the real work,
taken from the commit history and the discussions, and the achievements, which are to be taken less seriously.

### 🏁 The main crew

<table>
<tr><td colspan="2"><a href="https://github.com/valinet"><img align="left" hspace="12" src="https://avatars.githubusercontent.com/u/6503598?v=4&amp;s=144" width="72" alt="valinet"></a>
<b><a href="https://github.com/valinet">valinet</a></b>&nbsp;&nbsp;<img src="https://img.shields.io/badge/The%20final%20boss-0a84ff?style=for-the-badge" alt="The final boss"><br><br>Runs the project, and built most of it.</td></tr>
<tr>
<td width="56%" valign="top"><b>🔧 The real work</b>
<ul>
<li><b>CarPlay</b>: on the head unit itself, from the car's authentication chip to the picture. No extra box</li>
<li><b>Android Auto</b>: sound over the cable, 60 fps through the car's own video hardware, Google Assistant on the car's microphone</li>
<li><b>Calls and Siri</b>: with BMW's own echo cancelling, also with the car's Bluetooth off</li>
<li><b>Sound</b>: the music source in the Multimedia menu, a limiter, no crackling between songs, lost wireless packets asked for again</li>
<li><b>Wireless</b>: CarPlay over a USB stick or the car's own Wi-Fi module</li>
<li><b>GPS</b>: the car's position for CarPlay, and dead reckoning where there is no signal</li>
<li><b>Cluster</b>: calls, favourites and the track behind the wheel, the full 6WA layout, Waze's speed sign</li>
<li><b>iDrive</b>: the settings menus, the trip computer and volume overlays, the way back after the parking view</li>
<li><b>Browser</b>: iDrive on a laptop, with the cluster and a route simulation</li>
<li><b>Safety</b>: two slots, a stick that switches it all off, an installer that checks every command, an install without coding</li>
<li><b>Workshop</b>: the Windows build, the releases, the emulator</li>
</ul></td>
<td valign="top"><b>🏅 Achievements unlocked</b><br><br>
🏆 <b>Built the damn thing</b><br><i>no further questions</i><br><br>
✂️ <b>Cable cutter</b><br><i>your cable is a phone charger now</i><br><br>
📞 <b>Can you hear me now?</b><br><i>yes. Finally.</i><br><br>
🚇 <b>Tunnel vision</b><br><i>no signal, still knows where the car is</i><br><br>
🩹 <b>Belt and braces</b><br><i>two slots, because things happen</i><br><br>
📐 <b>One more pixel</b><br><i>the trip box goes 30 px to the left. Not 28.</i><br><br>
🌙 <b>Sleep is optional</b><br><i>over 600 commits in six weeks</i></td>
</tr>
<tr><td colspan="2"><a href="https://github.com/ghreyy59"><img align="left" hspace="12" src="https://avatars.githubusercontent.com/u/41547798?v=4&amp;s=144" width="72" alt="ghreyy59"></a>
<b><a href="https://github.com/ghreyy59">ghreyy59</a></b>&nbsp;&nbsp;<img src="https://img.shields.io/badge/The%20perfectionist-ff7a00?style=for-the-badge" alt="The perfectionist"><br><br>Makes it look like BMW did it, then makes it faster.</td></tr>
<tr>
<td width="56%" valign="top"><b>🔧 The real work</b>
<ul>
<li><b>Cluster and head-up display</b>: BMW's own arrows, lanes, roundabouts, close-up views and distance steps, sent the way BMW's navigation sends them</li>
<li><b>Waze</b>: turn, distance and street read off its picture, down to closed roundabouts and accented letters</li>
<li><b>Less load</b>: CarPlay's music at about half the processor time, an idle sound path that wakes 50 times a second instead of 1000, 10 file reads a second instead of 130 to 180</li>
<li><b>Less memory</b>: 192 KB back from iDrive, menu lists that no longer pile up, logs that cannot fill the RAM disk</li>
<li><b>Faster start</b>: the Wi-Fi stick and the iPhone's USB part come up while iDrive boots; waits of 5, 3 and 2 seconds gone</li>
<li><b>Wi-Fi</b>: the Archer T3U's driver, sessions that survive a few bad seconds, and a friend's iPhone no longer takes over</li>
<li><b>Sound and calls</b>: a resampler that keeps CarPlay's music bit-perfect at 0 dB, callers you can hear, WhatsApp and FaceTime calls, the radio's skip buttons</li>
<li><b>Smooth screens</b>: no empty pages, an even 59 pictures a second behind iDrive's popups, MEDIA, TEL and NAV straight to the phone, out of the way at once for every camera</li>
<li><b>Security and privacy</b>: two memory holes closed that a phone could reach before pairing, callers' names and numbers kept out of the logs</li>
<li><b>And</b>: the touchpad, routes longer than 64 turns, every alphabet, dozens of smaller fixes, some 20 pull requests merged, these docs</li>
</ul></td>
<td valign="top"><b>🏅 Achievements unlocked</b><br><br>
🏆 <b>Looks factory</b><br><i>BMW called, they want their arrows back</i><br><br>
👀 <b>Mind reader</b><br><i>knows Waze's next move before Waze says it</i><br><br>
🥗 <b>On a diet</b><br><i>took 192 KB away from iDrive. It never noticed.</i><br><br>
⏱️ <b>No patience</b><br><i>five seconds is five seconds too many</i><br><br>
🧈 <b>Like butter</b><br><i>blank pages are a personal insult</i><br><br>
🪲 <b>Pest control</b><br><i>dozens of bugs, no known survivors</i><br><br>
🔄 <b>Third exit</b><br><i>has very strong opinions about roundabouts</i><br><br>
📅 <b>What weekend?</b><br><i>over 200 commits in two weeks</i></td>
</tr>
<tr><td colspan="2"><a href="https://github.com/JayJay3071"><img align="left" hspace="12" src="https://avatars.githubusercontent.com/u/32216967?v=4&amp;s=144" width="72" alt="JayJay3071"></a>
<b><a href="https://github.com/JayJay3071">JayJay3071</a></b>&nbsp;&nbsp;<img src="https://img.shields.io/badge/The%20founder-2ea44f?style=for-the-badge" alt="The founder"><br><br>Started the project this one is built on.</td></tr>
<tr>
<td width="56%" valign="top"><b>🔧 The real work</b>
<ul>
<li>The first public release, on 9 November 2026: Android Auto on the NBT's own screen</li>
<li>Google Maps' directions in the cluster</li>
<li>The installer, and the build in one command</li>
<li>Fewer drop-outs, and a session that ends cleanly</li>
<li>For CarPlay: the USB link for iOS 27, pairing that lasts, route and lane guidance</li>
</ul></td>
<td valign="top"><b>🏅 Achievements unlocked</b><br><br>
🥇 <b>First!</b><br><i>and nobody can take that away</i><br><br>
📦 <b>Next, next, done</b><br><i>made root access look like a printer driver</i><br><br>
🕳️ <b>Look what you started</b><br><i>opened the rabbit hole, everybody fell in</i></td>
</tr>
<tr><td colspan="2"><a href="https://github.com/nanaisu"><img align="left" hspace="12" src="https://avatars.githubusercontent.com/u/159700800?v=4&amp;s=144" width="72" alt="nanaisu"></a>
<b><a href="https://github.com/nanaisu">nanaisu</a></b>&nbsp;&nbsp;<img src="https://img.shields.io/badge/The%20engine%20builder-8e5cf7?style=for-the-badge" alt="The engine builder"><br><br>The Android Auto protocol.</td></tr>
<tr>
<td width="56%" valign="top"><b>🔧 The real work</b>
<ul>
<li><a href="https://github.com/Sq00ky/Supra-iDrive6-Android-Auto">NBT-AAD</a>, the core that talks to the Android phone</li>
<li>Parts of the controller code</li>
</ul></td>
<td valign="top"><b>🏅 Achievements unlocked</b><br><br>
🧠 <b>Fluent in Android</b><br><i>no subtitles needed</i><br><br>
🧱 <b>Load-bearing wall</b><br><i>do not remove</i></td>
</tr>
<tr><td colspan="2"><a href="https://github.com/Kammelleon"><img align="left" hspace="12" src="https://avatars.githubusercontent.com/u/47313950?v=4&amp;s=144" width="72" alt="Kammelleon"></a>
<b><a href="https://github.com/Kammelleon">Kammelleon</a></b>&nbsp;&nbsp;<img src="https://img.shields.io/badge/The%20mechanic-cf222e?style=for-the-badge" alt="The mechanic"><br><br>Stability, sound, and explaining it all.</td></tr>
<tr>
<td width="56%" valign="top"><b>🔧 The real work</b>
<ul>
<li>The fix for the head unit restarting when you shift into reverse</li>
<li>CarPlay's sound mixed at the car's own 44.1 kHz, instead of converted twice</li>
<li>Controller tilts that move CarPlay's focus, and plain words on the page while it connects</li>
<li>Bounds checks in the video decoder, and real times in the log</li>
<li>The first proper guide, and the forms for bugs and compatibility</li>
</ul></td>
<td valign="top"><b>🏅 Achievements unlocked</b><br><br>
🛟 <b>R is not for reboot</b><br><i>parking with the radio on since December</i><br><br>
📖 <b>RTFM</b><br><i>wrote the manual, so now there is no excuse</i><br><br>
🎚️ <b>Golden ears</b><br><i>one conversion was already one too many</i></td>
</tr>
<tr><td colspan="2"><a href="https://github.com/Metsavend"><img align="left" hspace="12" src="https://avatars.githubusercontent.com/u/99185487?v=4&amp;s=144" width="72" alt="Metsavend"></a>
<b><a href="https://github.com/Metsavend">Metsavend</a></b>&nbsp;&nbsp;<img src="https://img.shields.io/badge/The%20explorer-0b7f96?style=for-the-badge" alt="The explorer"><br><br>6WA head-up displays, speed limits, Wi-Fi.</td></tr>
<tr>
<td width="56%" valign="top"><b>🔧 The real work</b>
<ul>
<li>The colour head-up display of the 6WA: how it works, its layouts and its top line (<a href="https://github.com/valinet/nbt-aacp/discussions/56">discussion 56</a>)</li>
<li>Lane arrows on the 6WA</li>
<li>The speed limit read off the phone's map, with its sign in the cluster and the HUD</li>
<li>The car's GPS for Android Auto, and wireless Android Auto</li>
<li>The repaired and faster Wi-Fi driver for the fast sticks, and street names before road numbers</li>
</ul></td>
<td valign="top"><b>🏅 Achievements unlocked</b><br><br>
🚦 <b>But officer</b><br><i>can never again say the sign was not there</i><br><br>
🌈 <b>In full colour</b><br><i>orange was getting old</i><br><br>
🚀 <b>Warp speed</b><br><i>twice the antennas, twice the fun</i></td>
</tr>
</table>

### 🛠️ The specialists

Their code is in the plug-in.

<table>
<tr>
<td width="33%" align="center" valign="top"><a href="https://github.com/BainHAMMER"><img src="https://avatars.githubusercontent.com/u/67861967?v=4&amp;s=128" width="64" alt="BainHAMMER"></a><br><b><a href="https://github.com/BainHAMMER">BainHAMMER</a></b><br><img src="https://img.shields.io/badge/The%20cord%20cutter-2ea44f?style=for-the-badge" alt="The cord cutter"><br><br>Wireless Android Auto connects by itself, worked out from the car's own Bluetooth software, and TEL opens its dialer.<br><sub><a href="https://github.com/valinet/nbt-aacp/pull/181">#181</a> · <a href="https://github.com/valinet/nbt-aacp/pull/254">#254</a></sub><br><br>🙌 <b>Look, no hands</b><br><i>phone stays in the pocket, where it belongs</i></td>
<td width="33%" align="center" valign="top"><a href="https://github.com/SFGtoha"><img src="https://avatars.githubusercontent.com/u/147664190?v=4&amp;s=128" width="64" alt="SFGtoha"></a><br><b><a href="https://github.com/SFGtoha">SFGtoha</a></b><br><img src="https://img.shields.io/badge/The%20all--rounder-8e5cf7?style=for-the-badge" alt="The all-rounder"><br><br>Yandex's street names and roundabout exits, the F15 HUD layout, the T3U Nano, and a Wi-Fi that keeps its phone.<br><sub><a href="https://github.com/valinet/nbt-aacp/pull/10">#10</a> · <a href="https://github.com/valinet/nbt-aacp/pull/133">#133</a> · <a href="https://github.com/valinet/nbt-aacp/pull/198">#198</a> · <a href="https://github.com/valinet/nbt-aacp/pull/199">#199</a></sub><br><br>🗺️ <b>Four for four</b><br><i>came for the HUD, stayed for everything else</i></td>
<td width="33%" align="center" valign="top"><a href="https://github.com/simex31"><img src="https://avatars.githubusercontent.com/u/5994160?v=4&amp;s=128" width="64" alt="simex31"></a><br><b><a href="https://github.com/simex31">simex31</a></b><br><img src="https://img.shields.io/badge/The%20cable%20guy-d07f00?style=for-the-badge" alt="The cable guy"><br><br>Wired CarPlay that starts reliably, and tries again when it does not. Also the idea of limiting the logs.<br><sub><a href="https://github.com/valinet/nbt-aacp/pull/144">#144</a> · <a href="https://github.com/valinet/nbt-aacp/pull/205">#205</a></sub><br><br>🔗 <b>Gets back up</b><br><i>have you tried turning it off and on again?</i></td>
</tr>
<tr>
<td width="33%" align="center" valign="top"><a href="https://github.com/EdoKrajcir"><img src="https://avatars.githubusercontent.com/u/32248768?v=4&amp;s=128" width="64" alt="EdoKrajcir"></a><br><b><a href="https://github.com/EdoKrajcir">EdoKrajcir</a></b><br><img src="https://img.shields.io/badge/The%20bouncer-cf222e?style=for-the-badge" alt="The bouncer"><br><br>Android Auto stays on the screen when a call comes in.<br><sub><a href="https://github.com/valinet/nbt-aacp/pull/257">#257</a></sub><br><br>🚪 <b>Not on the list</b><br><i>iDrive's call page waits outside</i></td>
<td width="33%" align="center" valign="top"><a href="https://github.com/fskop123-lab"><img src="https://avatars.githubusercontent.com/u/245091967?v=4&amp;s=128" width="64" alt="fskop123-lab"></a><br><b><a href="https://github.com/fskop123-lab">fskop123-lab</a></b><br><img src="https://img.shields.io/badge/The%20navigator-0b7f96?style=for-the-badge" alt="The navigator"><br><br>The distance and the street next to the arrow in the 6WA head-up display.<br><sub><a href="https://github.com/valinet/nbt-aacp/pull/53">#53</a></sub><br><br>📏 <b>Are we there yet?</b><br><i>in 300 m, stop asking</i></td>
<td width="33%" align="center" valign="top"><a href="https://github.com/superfun2k26"><img src="https://avatars.githubusercontent.com/u/356539296?v=4&amp;s=128" width="64" alt="superfun2k26"></a><br><b><a href="https://github.com/superfun2k26">superfun2k26</a></b><br><img src="https://img.shields.io/badge/The%20projectionist-ff7a00?style=for-the-badge" alt="The projectionist"><br><br>The phone's directions in the 6WB head-up display.<br><br>🎬 <b>Now showing</b><br><i>on a windscreen near you</i></td>
</tr>
<tr>
<td width="33%" align="center" valign="top"><a href="https://github.com/Snaggly"><img src="https://avatars.githubusercontent.com/u/1353354?v=4&amp;s=128" width="64" alt="Snaggly"></a><br><b><a href="https://github.com/Snaggly">Snaggly</a></b><br><img src="https://img.shields.io/badge/The%20sound%20engineer-0a84ff?style=for-the-badge" alt="The sound engineer"><br><br>The second playback method, for cars where the first one stays silent.<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/14">discussion 14</a></sub><br><br>🔊 <b>Plan B</b><br><i>silence was never an option</i></td>
<td width="33%" align="center" valign="top"><a href="https://github.com/zikson"><img src="https://avatars.githubusercontent.com/u/4619096?v=4&amp;s=128" width="64" alt="zikson"></a><br><b><a href="https://github.com/zikson">zikson</a></b><br><img src="https://img.shields.io/badge/The%20drummer-5b7083?style=for-the-badge" alt="The drummer"><br><br>Music that no longer cuts out on a burst of sound.<br><sub><a href="https://github.com/valinet/nbt-aacp/pull/152">#152</a></sub><br><br>🥁 <b>Never skips a beat</b><br><i>and now the car does not either</i></td>
<td width="33%" align="center" valign="top"><a href="https://github.com/RobertStaceyCodes"><img src="https://avatars.githubusercontent.com/u/181408043?v=4&amp;s=128" width="64" alt="RobertStaceyCodes"></a><br><b><a href="https://github.com/RobertStaceyCodes">RobertStaceyCodes</a></b><br><img src="https://img.shields.io/badge/The%20minimalist-2ea44f?style=for-the-badge" alt="The minimalist"><br><br>The small volume bar at the top of the picture.<br><sub><a href="https://github.com/valinet/nbt-aacp/pull/148">#148</a></sub><br><br>🤏 <b>Less is more</b><br><i>blink and you miss it</i></td>
</tr>
<tr>
<td colspan="3" align="center" valign="top"><a href="https://github.com/logisk"><img src="https://avatars.githubusercontent.com/u/85842185?v=4&amp;s=128" width="64" alt="logisk"></a><br><b><a href="https://github.com/logisk">logisk</a></b><br><img src="https://img.shields.io/badge/The%20neighbour-0b7f96?style=for-the-badge" alt="The neighbour"><br><br>Came to fix one start screen (B13185A), and ended up helping the whole street. Also the wireless guide.<br><sub><a href="https://github.com/valinet/nbt-aacp/commit/98a061e3">98a061e</a> · <a href="https://github.com/valinet/nbt-aacp/commit/c2579d94">c2579d9</a> · <a href="https://github.com/valinet/nbt-aacp/pull/113">#113</a> · <a href="https://github.com/valinet/nbt-aacp/discussions/164">discussion 164</a></sub><br><br>🔧 <b>Got a minute?</b><br><i>it's never a minute</i></td>
</tr>
</table>

### 🔬 The research lab

No commits of their own in here, but they found out how the car works, and the code is built on that.

<table>
<tr>
<td width="33%" align="center" valign="top"><a href="https://github.com/Nunovaz9117"><img src="https://avatars.githubusercontent.com/u/102053416?v=4&amp;s=128" width="64" alt="Nunovaz9117"></a><br><b><a href="https://github.com/Nunovaz9117">Nunovaz9117</a></b><br><img src="https://img.shields.io/badge/The%20locksmith-0b7f96?style=for-the-badge" alt="The locksmith"><br><br>The NBT's built-in Wi-Fi: got its access point running, measured it, and wrote down the commands the plug-in uses today.<br><sub><a href="https://github.com/valinet/nbt-aacp/pull/72">#72</a></sub><br><br>🗝️ <b>In there all along</b><br><i>saved everybody a USB port</i></td>
<td width="33%" align="center" valign="top"><a href="https://github.com/OrpheeGT"><img src="https://avatars.githubusercontent.com/u/8038551?v=4&amp;s=128" width="64" alt="OrpheeGT"></a><br><b><a href="https://github.com/OrpheeGT">OrpheeGT</a></b><br><img src="https://img.shields.io/badge/The%20detective-5b7083?style=for-the-badge" alt="The detective"><br><br>Found how the car's own music source plays. A fork full of CarPlay hardening, much of it carried over.<br><br>🔍 <b>The hidden channel</b><br><i>had a quiet word with every audio input in the car</i></td>
<td width="33%" align="center" valign="top"><a href="https://github.com/PCichowczyc"><img src="https://avatars.githubusercontent.com/u/34313125?v=4&amp;s=128" width="64" alt="PCichowczyc"></a><br><b><a href="https://github.com/PCichowczyc">PCichowczyc</a></b><br><img src="https://img.shields.io/badge/The%20ghostbuster-0a84ff?style=for-the-badge" alt="The ghostbuster"><br><br>The 6WB head-up display worked out: no lag, longer street names, no ghost arrow.<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/47">discussion 47</a></sub><br><br>👻 <b>Who you gonna call?</b><br><i>ain't afraid of no arrow</i></td>
</tr>
<tr>
<td width="33%" align="center" valign="top"><a href="https://github.com/Tobias-vdp-mlm"><img src="https://avatars.githubusercontent.com/u/259571001?v=4&amp;s=128" width="64" alt="Tobias-vdp-mlm"></a><br><b><a href="https://github.com/Tobias-vdp-mlm">Tobias-vdp-mlm</a></b><br><img src="https://img.shields.io/badge/The%20cartographer-2ea44f?style=for-the-badge" alt="The cartographer"><br><br>Mapped the 6WA head-up display, which is how the turn arrows got into it.<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/38">discussion 38</a></sub><br><br>🪟 <b>Arrow on the glass</b><br><i>eyes up, everyone</i></td>
<td width="33%" align="center" valign="top"><a href="https://github.com/aurimelisltu"><img src="https://avatars.githubusercontent.com/u/264590229?v=4&amp;s=128" width="64" alt="aurimelisltu"></a><br><b><a href="https://github.com/aurimelisltu">aurimelisltu</a></b><br><img src="https://img.shields.io/badge/The%20first%20finger-ff7a00?style=for-the-badge" alt="The first finger"><br><br>The touchpad of the iDrive Touch controller: how it talks, and a program that uses it.<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/16">discussion 16</a></sub><br><br>👆 <b>Touched it first</b><br><i>and it worked</i></td>
<td width="33%" align="center" valign="top"><a href="https://github.com/mmsa-tech"><img src="https://avatars.githubusercontent.com/u/191627648?v=4&amp;s=128" width="64" alt="mmsa-tech"></a><br><b><a href="https://github.com/mmsa-tech">mmsa-tech</a></b><br><img src="https://img.shields.io/badge/The%20correspondent-8e5cf7?style=for-the-badge" alt="The correspondent"><br><br>More on the touchpad, and the X3 log behind "Restore audio source".<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/207">discussion 207</a> · <a href="https://github.com/valinet/nbt-aacp/discussions/64">discussion 64</a></sub><br><br>📮 <b>Live from the X3</b><br><i>more at eleven</i></td>
</tr>
<tr>
<td width="33%" align="center" valign="top"><a href="https://github.com/bralex3399"><img src="https://avatars.githubusercontent.com/u/260231536?v=4&amp;s=128" width="64" alt="bralex3399"></a><br><b><a href="https://github.com/bralex3399">bralex3399</a></b><br><img src="https://img.shields.io/badge/The%20slow--motion%20camera-d07f00?style=for-the-badge" alt="The slow-motion camera"><br><br>Recorded why double taps got lost: the pad often reports a lifted finger only at the next touch.<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/207">discussion 207</a></sub><br><br>🐌 <b>Frame by frame</b><br><i>tap. Wait for it. Tap.</i></td>
<td width="33%" align="center" valign="top"><a href="https://github.com/BugTan"><img src="https://avatars.githubusercontent.com/u/12221410?v=4&amp;s=128" width="64" alt="BugTan"></a><br><b><a href="https://github.com/BugTan">BugTan</a></b><br><img src="https://img.shields.io/badge/The%20bug%20hunter-cf222e?style=for-the-badge" alt="The bug hunter"><br><br>Found the arrows ending after 64 turns, old arrows between two routes, and broken Chinese phone names.<br><br>🐛 <b>Turn 65</b><br><i>drove further than the code did</i></td>
<td width="33%" align="center" valign="top"><a href="https://github.com/Shadow-Ulli"><img src="https://avatars.githubusercontent.com/u/364906233?v=4&amp;s=128" width="64" alt="Shadow-Ulli"></a><br><b><a href="https://github.com/Shadow-Ulli">Shadow-Ulli</a></b><br><img src="https://img.shields.io/badge/The%20skipper-2ea44f?style=for-the-badge" alt="The skipper"><br><br>The logs that made the radio panel's skip buttons work.<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/48">discussion 48</a></sub><br><br>⏭️ <b>Next!</b><br><i>also: previous</i></td>
</tr>
<tr>
<td width="33%" align="center" valign="top"><a href="https://github.com/alexwafer"><img src="https://avatars.githubusercontent.com/u/108192843?v=4&amp;s=128" width="64" alt="alexwafer"></a><br><b><a href="https://github.com/alexwafer">alexwafer</a></b><br><img src="https://img.shields.io/badge/The%20time%20traveller-0a84ff?style=for-the-badge" alt="The time traveller"><br><br>Wireless CarPlay on a 2012 NBT: found the one Bluetooth message the early software refuses.<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/238">discussion 238</a></sub><br><br>🕰️ <b>Older than the feature</b><br><i>works anyway</i></td>
<td width="33%" align="center" valign="top"><a href="https://github.com/bartekbilin"><img src="https://avatars.githubusercontent.com/u/364149976?v=4&amp;s=128" width="64" alt="bartekbilin"></a><br><b><a href="https://github.com/bartekbilin">bartekbilin</a></b><br><img src="https://img.shields.io/badge/The%20field%20recorder-5b7083?style=for-the-badge" alt="The field recorder"><br><br>Recordings of BMW's own head-up display messages, the pattern for the colour layout.<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/40">discussion 40</a></sub><br><br>🎙️ <b>Caught on tape</b><br><i>BMW, in its own words</i></td>
</tr>
</table>

### 🎯 Side quests completed

| | Player | The real work | Achievement unlocked |
|---|---|---|---|
| <a href="https://github.com/peppearci"><img src="https://avatars.githubusercontent.com/u/32198710?v=4&amp;s=64" width="32" alt="peppearci"></a> | **[peppearci](https://github.com/peppearci)**<br><sub>The MINI driver</sub> | A picture that fits the MINI's round display<br><sub><a href="https://github.com/JayJay3071/nbt-android-auto/pull/149">JayJay #149</a></sub> | ⭕ **Round peg, square hole**<br><i>made it fit</i> |
| <a href="https://github.com/lasttry"><img src="https://avatars.githubusercontent.com/u/9249530?v=4&amp;s=64" width="32" alt="lasttry"></a> | **[lasttry](https://github.com/lasttry)**<br><sub>The penguin</sub> | The build on Linux<br><sub><a href="https://github.com/valinet/nbt-aacp/pull/171">#171</a></sub> | 🐧 **Works on my machine**<br><i>and now on yours</i> |
| <a href="https://github.com/lastcodeb"><img src="https://avatars.githubusercontent.com/u/38551649?v=4&amp;s=64" width="32" alt="lastcodeb"></a> | **[lastcodeb](https://github.com/lastcodeb)**<br><sub>The examiner</sub> | The test for wireless CarPlay, corrected<br><sub><a href="https://github.com/JayJay3071/nbt-android-auto/pull/119">JayJay #119</a></sub> | ✅ **Who tests the tests?**<br><i>this one does</i> |
| <a href="https://github.com/pawel20let-jpg"><img src="https://avatars.githubusercontent.com/u/369020619?v=4&amp;s=64" width="32" alt="pawel20let-jpg"></a> | **[pawel20let-jpg](https://github.com/pawel20let-jpg)**<br><sub>The parking attendant</sub> | The patch that brings the picture back after parking in an F06<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/151">discussion 151</a></sub> | 🅿️ **Valet service**<br><i>returns it where you left it</i> |
| <a href="https://github.com/lukkrudog"><img src="https://avatars.githubusercontent.com/u/368126288?v=4&amp;s=64" width="32" alt="lukkrudog"></a> | **[lukkrudog](https://github.com/lukkrudog)**<br><sub>The good listener</sub> | The logs that explained why callers on CarPlay could not be heard<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/45">discussion 45</a></sub> | 👂 **Hello? Hello?**<br><i>stayed on the line until it worked</i> |
| <a href="https://github.com/kaiserdj"><img src="https://avatars.githubusercontent.com/u/5487950?v=4&amp;s=64" width="32" alt="kaiserdj"></a> | **[kaiserdj](https://github.com/kaiserdj)**<br><sub>The stopwatch</sub> | The MINI log that showed iDrive's call page flashing for a moment<br><sub><a href="https://github.com/valinet/nbt-aacp/pull/257">#257</a></sub> | ⚡ **Blink**<br><i>and still caught it</i> |
| <a href="https://github.com/harryberlin"><img src="https://avatars.githubusercontent.com/u/13656586?v=4&amp;s=64" width="32" alt="harryberlin"></a> | **[harryberlin](https://github.com/harryberlin)**<br><sub>The night watch</sub> | Night vision and side view that did not give the picture back, and a HUD with another street than the cluster<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/230">discussion 230</a> · <a href="https://github.com/valinet/nbt-aacp/discussions/221">discussion 221</a></sub> | 🌃 **Spot the difference**<br><i>found it at speed</i> |
| <a href="https://github.com/K2xan"><img src="https://avatars.githubusercontent.com/u/362464969?v=4&amp;s=64" width="32" alt="K2xan"></a> | **[K2xan](https://github.com/K2xan)**<br><sub>The optician</sub> | Lane arrows too small to read, which is how BMW's own lane row got in<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/75">discussion 75</a></sub> | 👓 **Better like this, or like this?**<br><i>like this</i> |
| <a href="https://github.com/jacksonattwood"><img src="https://avatars.githubusercontent.com/u/37696573?v=4&amp;s=64" width="32" alt="jacksonattwood"></a> | **[jacksonattwood](https://github.com/jacksonattwood)**<br><sub>The patient one</sub> | Noticed the arrows leaving when the phone goes quiet<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/38">discussion 38</a></sub> | 🧘 **Awkward silence**<br><i>held it for 56 seconds</i> |
| <a href="https://github.com/tofandao-stack"><img src="https://avatars.githubusercontent.com/u/268567181?v=4&amp;s=64" width="32" alt="tofandao-stack"></a> | **[tofandao-stack](https://github.com/tofandao-stack)**<br><sub>The surveyor</sub> | Waze's distance losing its first digit, 490 m shown as 70<br><sub></sub> | 🔢 **Mind the gap**<br><i>420 m of it</i> |
| <a href="https://github.com/dontpannic88"><img src="https://avatars.githubusercontent.com/u/280288009?v=4&amp;s=64" width="32" alt="dontpannic88"></a> | **[dontpannic88](https://github.com/dontpannic88)**<br><sub>The tape measure</sub> | The sizes of an F11's colour display, so it is recognised by itself<br><sub></sub> | 📐 **Measure twice**<br><i>draw once</i> |
| <a href="https://github.com/vldbg"><img src="https://avatars.githubusercontent.com/u/354201305?v=4&amp;s=64" width="32" alt="vldbg"></a> | **[vldbg](https://github.com/vldbg)**<br><sub>The pen pal</sub> | What a 6WA cluster and its HUD answer, listened in on from an NBT Evo<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/30">discussion 30</a></sub> | ✉️ **Return to sender**<br><i>the cluster always writes back</i> |
| <a href="https://github.com/bola980"><img src="https://avatars.githubusercontent.com/u/82784605?v=4&amp;s=64" width="32" alt="bola980"></a> | **[bola980](https://github.com/bola980)**<br><sub>The stunt double</sub> | A simulator that runs the cluster code on a PC<br><sub><a href="https://github.com/valinet/nbt-aacp/discussions/98">discussion 98</a></sub> | 🕹️ **No car was harmed**<br><i>in the making of this arrow</i> |
| <a href="https://github.com/cFyt"><img src="https://avatars.githubusercontent.com/u/45104771?v=4&amp;s=64" width="32" alt="cFyt"></a> | **[cFyt](https://github.com/cFyt)**<br><sub>The power saver</sub> | Showed that an iPhone that keeps reconnecting can stay connected at 500 mA<br><sub><a href="https://github.com/JayJay3071/nbt-android-auto/issues/35">JayJay #35</a></sub> | 🔋 **Half the power**<br><i>all of the CarPlay</i> |
| <a href="https://github.com/wesleyredhat"><img src="https://avatars.githubusercontent.com/u/84930387?v=4&amp;s=64" width="32" alt="wesleyredhat"></a> | **[wesleyredhat](https://github.com/wesleyredhat)**<br><sub>The lab tech</sub> | Bench logs of iPhones that kept reconnecting<br><sub><a href="https://github.com/valinet/nbt-aacp/pull/5">#5</a></sub> | 🔬 **Do not try this in the car**<br><i>try it on the bench</i> |
| <a href="https://github.com/Madq92"><img src="https://avatars.githubusercontent.com/u/7304296?v=4&amp;s=64" width="32" alt="Madq92"></a> | **[Madq92](https://github.com/Madq92)**<br><sub>The button pusher</sub> | The idea for the installer's Reboot button<br><sub><a href="https://github.com/valinet/nbt-aacp/pull/7">#7</a></sub> | 🔘 **What does this button do?**<br><i>exactly what it says</i> |
| <a href="https://github.com/shilapi"><img src="https://avatars.githubusercontent.com/u/60840908?v=4&amp;s=64" width="32" alt="shilapi"></a> | **[shilapi](https://github.com/shilapi)**<br><sub>The pathfinder</sub> | The route CarPlay over USB follows<br><sub><a href="https://github.com/shilapi/xcertplay">xcertplay</a></sub> | 🥾 **Footprints**<br><i>we just walked in them</i> |

🌍 **Translators** of the web page (not in a release yet): [botho](https://github.com/botho) (French),
[Metsavend](https://github.com/Metsavend) (Estonian), [lasttry](https://github.com/lasttry) (Portuguese) and
[Madq92](https://github.com/Madq92) (Chinese).

🧪 **The test drivers**: everyone who drove around with a half-finished build and sent a log, a photo or a report. You are in
the [compatibility list](docs/COMPATIBILITY.md).

> [!TIP]
> **Want a card?** Fix something, find something, or send a good log. Forgot you, or got something wrong?
> [Tell us](../../discussions).

<a name="credits-and-license"></a>
## <img src="docs/images/icons/credits.svg" width="28" align="top" alt=""> Credits and license

Built on [NBT-AAD](https://github.com/Sq00ky/Supra-iDrive6-Android-Auto) by nanaisu (the Android Auto protocol core and
parts of the controller code) and on [JayJay3071/nbt-android-auto](https://github.com/JayJay3071/nbt-android-auto). CarPlay over
USB follows [xcertplay](https://github.com/shilapi/xcertplay).

Licensed under the [PolyForm Noncommercial License 1.0.0](LICENSE): free for private and other noncommercial use,
**no commercial use**. CarPlay (`nbt_carplay`), the decoder (`nbt_decoder`) and the other files listed in
[NOTICE.md](NOTICE.md#gplv3-parts) are licensed under the [GNU GPL version 3](LICENSE-GPL-3.0.txt). Third-party
notices (Mbed TLS, FFmpeg, lwIP, Monocypher, Dropbear, OpenSSH): [NOTICE.md](NOTICE.md).

Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)

<a name="disclaimer-and-limitation-of-liability"></a>
## <img src="docs/images/icons/legal.svg" width="28" align="top" alt=""> Disclaimer and limitation of liability

**Unofficial, experimental project.** This is an independent, non-commercial hobby project. It is not affiliated
with, authorised by, sponsored by or endorsed by BMW AG, Harman, Apple Inc. or Google LLC. BMW, iDrive, CarPlay and
Android Auto are trademarks of their respective owners. References to these names identify the systems with which the
project is intended to interact and do not imply official approval.

For the purposes of this notice, "Software" includes the project's source code, binaries, installers, scripts,
configuration files and accompanying documentation.

**No warranty.** To the maximum extent permitted by applicable law, the Software is provided "AS IS" and "AS AVAILABLE",
without warranties or conditions of any kind, whether express, implied or statutory, including merchantability, fitness
for a particular purpose and non-infringement. No assurance is given that the Software is error-free, secure, reliable
or compatible with any particular vehicle, head unit, firmware version, phone or other equipment, or that it will remain
compatible after updates.

**Installation and use at your own risk.** Obtaining root access and installing, updating, configuring or removing the
Software may modify the head unit beyond its original configuration. These modifications may cause instability, crashes,
loss of functionality, data loss, security vulnerabilities or permanent damage, including an inoperable ("bricked") head
unit. They may also interfere with other vehicle functions, including the reversing camera, park distance control,
displays and audible alerts.

Diagnosis, recovery, reprogramming, repair or replacement may require specialist assistance and involve substantial
costs. Modifications may also affect manufacturer warranty coverage or eligibility for manufacturer-supported service,
subject to applicable law and the relevant warranty terms.

You are responsible for deciding whether to install and use the Software and for taking appropriate precautions for your
particular setup, including backups where available. Installation and use are at your own risk to the extent permitted
by applicable law.

**Limitation of liability.** Subject to the mandatory legal protections below and to the maximum extent permitted by
applicable law, the authors, maintainers, contributors and copyright holders of this project and its upstream components
shall not be liable to you for any claim, damage, loss or expense arising out of or relating to the Software, its
installation, updating, configuration, removal, use or inability to be used, or reliance on its documentation.

This limitation includes direct, indirect, incidental, special and consequential losses; damage to a vehicle, head unit,
phone or other property; diagnosis, recovery, repair, replacement, reprogramming and towing costs; loss of use; and loss
or corruption of data. It applies regardless of the legal basis of the claim, including contract, tort (including
negligence) or otherwise, even if the possibility of such damage has been advised.

**Safety guidance.** Perform installation, updates, configuration and initial testing only while the vehicle is safely
parked. Camera images, displays and parking alerts may be unavailable, delayed or incorrect. Never rely solely on them:
check your surroundings directly and use appropriate precautions when manoeuvring. Do not operate your phone or
configure the Software while driving. If a modification affects safe vehicle operation, have the problem addressed
before driving.

**Legal compliance and third-party terms.** You are responsible for ensuring that your installation and use comply with
applicable laws and any third-party terms that apply to you. This notice does not grant permission to use third-party
proprietary software, services or trademarks beyond the rights otherwise available to you.

**No commitment to support.** Unless required by applicable law or expressly agreed in writing, no author, maintainer or
contributor undertakes to provide support, maintenance, security fixes, bug fixes, updates or continued compatibility.

**Mandatory legal protections.** Nothing in this notice excludes or limits liability for fraud or intentional
misconduct, or any other liability that cannot lawfully be excluded or limited. This includes liability for gross
negligence or death or personal injury where applicable law prohibits its exclusion or limitation. Nothing in this
notice waives any non-waivable statutory rights.

**Applicable licences.** The Software and its components remain subject to their respective licences and third-party
notices. This notice supplements those licences; it does not replace them or impose additional restrictions on the
rights they grant. If there is a conflict, the applicable licence governs the relevant component.
