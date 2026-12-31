# M View: the M readout and the directions

For cars of BMW M's (M2, M3, M4 ...) with a 6WA-extended cluster and a head-up display. Settings > Navigation > **M View**.
Everything is off by default: without a choice there, the cluster gets the same messages as before.

[The idea](#the-idea) · [What the driver sees](#what-the-driver-sees) · [Settings](#settings) · [Which cars](#which-cars) ·
[How it works](#how-it-works) · [Tests](#tests) · [Limits](#limits)

## The idea

An M car can show its M view (revs, gear, speed) on the HUD. The HUD has no room for directions then, so the car moves them into
the cluster. There they cover the Engine / EDC / Steering readout, for the whole route, also when the next turn is miles away.
By default M1 leaves the M view off and M2 turns it on, so a driver goes back and forth between them, for example to overtake. The
readout is wanted right then. Each button can be set either way in the car's M settings: M view on in both, in one or in neither.

So the directions take the place only when they are needed: near a turn. Far from it the car's own readout is back.

## What the driver sees

| | On the HUD | In the cluster |
|---|---|---|
| M view off (M1 by default) | Directions, as always | The car's own |
| M view on (M2 by default), turn far away | M view | Engine / EDC / Steering |
| M view on, turn near | M view | Directions |
| M view just switched on, with the delay | M view | Engine / EDC / Steering for some seconds, then as above |

The buttons themselves don't count, only where the cluster says that the directions are. So it works with any setup of M1 and M2:
with the M view on in both, both act as the second and third row, and with it on in neither, nothing here ever acts.

- **By speed.** The same distance is gone much sooner on a highway, so there can be a second one from a chosen speed on.
- **A turn that was shown stays shown.** Braking for an exit brings the speed below the limit, and the shorter distance would
  hide the directions right before it. They stay until that turn is behind.
- **They come by themselves.** The distance is looked at ten times a second and the speed once, so nothing needs to be pressed when
  the turn gets near. Slowing down before they came means that the shorter distance counts.
- **The delay never hides a close turn.** Within 300 m the directions come at once.

## Settings

Settings > Navigation > M View. A choice counts within 2 seconds, no restart. Each row writes one file in
`/var/opt/hmi/data/rw/NbtAndroidAutoRT/`; the default has no file.

| Row | Choices | Default | File | In the file |
|---|---|---|---|---|
| Show directions | Always, 2 / 1.5 / 1.2 / 1 / 0.7 / 0.5 / 0.2 mi or 3 / 2.5 / 2 / 1.5 / 1 km, 500 / 300 m, Never | Always | `cluster-near-only` | metres, 0 for Never |
| At higher speed | Same, and the choices above | Same | `cluster-near-fast` | metres, 0, or `always` |
| Higher speed from | 30, 40, 50, 55, 60, 65, 70, 75 mph or 50, 60, 80, 90, 100, 110, 120, 130 km/h | 60 mph (97 km/h) | `cluster-near-speed` | km/h |
| Delay after switch | Off, 3, 5, 8, 10 seconds | Off | `cluster-m-delay` | seconds |
| Units | Automatic, Miles, Kilometres | Automatic | `cluster-near-units` | `mi` or `km` |

- **Units.** The page shows one unit at a time, with round numbers in it. Automatic takes the one set in iDrive (CDS `vehicle.units`)
  and kilometres when the car doesn't say. The files are always metric, so changing the unit changes nothing else.
- A number written by hand works too (at most 5000 m and 30 s). The menu shows the nearest choice, also for one picked in the other
  unit.
- **Never** means that the directions only show on the HUD, while the M view is off.
- An example, from the F82 it was made in: 0.7 miles, 1.5 miles from 60 mph on, and 5 seconds.
- The web page on port 8000 has the same rows.

## Which cars

The page is only there in a car of BMW M's, and `nbt_cluster` reads the files only there. The plug-in takes it from the VIN:
`WBS` is BMW M's maker code, while a BMW with an M Sport package has `WBA`. It keeps the answer in `/fs/ram3/nbt-aa-m-car`
and logs only yes or no, never the VIN.

In the one car looked at so far (F82) iDrive does not give the plug-in a whole VIN, only its end, so the page is there because of the file
`m-car` (logs 2026-12-29). Where that is so, no car gets it by itself.

By hand, with an empty file in the folder above: `m-car` (it is one of BMW M's) or `m-car-off` (it is none, for a head unit out of
an M car). `m-car` wins over `m-car-off`, and both over the VIN.

### Setting up the file `m-car`

Only in an M car with a 6WA-extended and a HUD, with a build that has this change, and only if Settings > Navigation has no **M View** row.

1. Parked: Settings > System > Developer Options > **Enable web interface on port 8000**.
2. Laptop on the ENET cable: open `http://169.254.199.99:8000/`, log in (`admin` / `admin` unless you changed it), open **Terminal** and type:

   ```
   touch /var/opt/hmi/data/rw/NbtAndroidAutoRT/m-car
   ls -l /var/opt/hmi/data/rw/NbtAndroidAutoRT/m-car
   ```

   The second line has to show the file, with size 0. Its name has no ending, and nothing goes into it.
3. Open Settings > Navigation again: **M View** is there. If not, restart the head unit once. Nothing changes until you pick a distance or a delay in it.
4. To go back to how it was: `rm /var/opt/hmi/data/rw/NbtAndroidAutoRT/m-car`

The file stays over restarts and updates of the plug-in. It does nothing in a build without this change.

Useful to report: the car, its year, whether the row was there without the file, and whether the readout comes back far from a turn.

## How it works

All of it is in `nbt_cluster`, once per pass of its main loop (100 ms), and only on a 6WA without the colour layout.

1. **Where the directions are.** The cluster's state word, `82/00 C01`: `5C78` on the HUD, `5C7C` in the cluster with the HUD on.
   Only with `5C7C` anything is held back. The size in `52/00 CFF` counts as well, whichever came last (discussion 268).
   `5C7C` counts at once (the next pass, at most 0.1 s), so the directions don't stand in the cluster first. Back on the HUD counts
   once it has stood still for 0.3 s, so pressing M1, M2, M1 within a second ends in one picture.
2. **How fast.** `driving.speedActual`, once a second, from `/fs/ram3/nbt-aa-trip`, which the plug-in writes for the trip box.
   The higher speed ends 8 km/h (5 mph) below where it starts. While the speed is unknown, the last answer stays.
   This file and the settings (every 2 s) are only read while a route runs.
3. **How near.** `nearturn::Near`: near from the chosen distance on, and 50 m more to leave. The limit may grow for a turn that
   is shown, but not shrink. When the distance jumps up by more than 150 m, that is the next turn and it is judged anew.
4. **Holding back.** Area 0x01, the guidance's, is switched off first, then the fields are emptied. It is switched off again during
   the first 0.3 s and once more after 0.7 s, as the cluster may open it itself when the directions move there. Hiding only the street, the distance or the unit does not bring the readout back.
5. **"Route guidance active" (`52/00 276`) stays on meanwhile.** Off, it would also close iDrive's own guidance, and the cluster
   would have no reason to say where the directions are. The end of the route ends it as before.

| Part | Where |
|---|---|
| Distance, speed and delay, without anything of the car in it | `src/android_auto/knob/near_turn.hpp` |
| Files, state word, area on and off | `src/android_auto/knob/nbt_cluster.cpp` ("near-only") |
| Is it a car of BMW M's | `src/idrive/m_car.h`, `onVin` in `aa_entry_plugin.cpp` |
| The rows and their files | `src/idrive/settings.hpp` (`kNearChoice`, `kFastChoice`, `kCutChoice`, the delay, `kUnitsChoice`; `choiceNow` has the unit), pages 93, 79, 90, 91, 92, 95 in `NbtAndroidAuto.xml`, texts 306 to 310 and 312 |
| The car's own unit | `onUnits` in `aa_entry_plugin.cpp`, kept as `/fs/ram3/nbt-aa-miles` |
| The same rows on the web page | `src/remote/menu.hpp` (`hidden`) |

The log says each change, with the distance: `[cluster] near-only: guidance shown (2380 m)`, `the cluster left to the car`,
`the cluster left to the car, just moved there`, and `from 97 km/h` / `below 89 km/h`.

## Tests

| Part | Car (Deadlesszombie's F82 M4, 2015) | PC |
|---|---|---|
| Distance | Yes, parked and driving | Yes |
| Delay | Yes, parked and driving | Yes |
| Higher speed | Yes, driving, with the log (2026-12-31): shown at 1456 m after 97 km/h, kept when slower | Yes |
| Menu, web page | Yes, with an earlier version of the texts | Yes |
| Miles or kilometres | Yes, by itself in miles | Yes |
| Other M cars, cars that are none | No | The cluster gets the same messages as without the files |

PC: `test_cluster_detect_host.cpp` (the logic), `test_cluster_stream_host.cpp` (every message to the cluster, with 41 quick
changes between M1 and M2), `test_remote_host.cpp` (the menu).

To try it parked: web page > Cluster > What the cluster shows > Manual, a turn, and switch the M view on (M2 by default). Type
distances with the unit (`1500 m`, then `200 m`).

## Limits

- Only for the 6WA-extended with a HUD. A 6WB and a 6WA-full are left alone.
- Seen in one car only. Whether an F80 or F87 shows the same state word is not known yet.
