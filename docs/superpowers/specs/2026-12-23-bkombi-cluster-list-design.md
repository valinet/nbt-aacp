# Base cluster (BKOMBI) lists in nbt_knob: design

Date: 2026-12-23. Branch `bkombi-cluster-list` (off `next`). Size: a small change.

## Why

F-series cars with the base instrument cluster (BKOMBI, "KOMBI low": K-CAN only, no 6WA/6WB) show "Not available" when the steering-wheel roller is turned under Android Auto or CarPlay. Our own cluster lists (docs/CLUSTER-LISTS.md) go to the cluster at MOST `0101` as FBlock CA. That device does not exist on these cars, so every list comes back "not delivered". Found on an F30 316d 2014 (original NBT).

## How the stock HMI does it (found 2026-12-23, car-tested)

- HmiMain3D has a second list path for a KOMBI low car, `CPxyKIListBasic`. It is a proxy registered as **FBlock `E0` (KombiInterface), instance `02`**, with functions `C04` (the line) and `C05` (a one-byte state).
- The ZGW (`3002`) hosts `E0/02` and passes it on to the cluster over K-CAN.
  - FktIDs Get `E0/02` -> `00 1c 04 c0 60`.
  - Get `C05` -> `00`.
  - Get `C04` -> error `04 01`: `C04` is write only.
- The cluster shows **one line**, the focused row. The HMI sends it as a **Set** (op 0) of `C04`: `[id][flags][01][00][ff][ff][text]`.
  - The text is at most 30 characters, as `00` + UTF-16BE + `00 00`.
  - Flags: `0x10` selectable, plus `1` last row, `2` first row, `3` a middle row (more than one row).
  - Clear: `00 00 00 00 ff ff` + an empty text.
- Car test: a Set of `02 13 01 00 ff ff` + "NBT TEST" from our own MOST device to `3002` showed on the cluster. List ids `01` and `03` did nothing.
- The HMI writes its own line (under Android Auto: "Not available") at every roller turn, and the last writer wins. A line sent after the turn stayed until the next turn.

## Goals

- On a BKOMBI car, every list `nbt_knob` already sends (track, phone list, call screens, overlay menu) shows as the focused row on the cluster.
  - It behaves as on a 6WA: turns move the focus, a push acts on it.
  - The same timeouts close it.
- The track list's arrow rows read **"Next track ›"** and **"‹ Previous track"** (decided 2026-12-23).
  - A turn with no list open shows the arrow row, as today, without skipping. A push on it skips.
  - The title row shows the title ("|| " in front while paused).
- Detection is automatic: no setting.

## Non-goals

- Navigation, the HUD and the on-board computer on a BKOMBI (`nbt_cluster`, `E0/00` trip). `nbt_cluster` is not changed.
  A BKOMBI cannot be drawn on: there is no image channel, only the `C04` text line. Text navigation (e.g. "300 m right: Via Roma") is a **separate follow-up spike** (agreed 2026-12-23). It comes after three car tests:
  - Does a `C04` line show without a roller turn, and how long does it stay?
  - How does it share the line with the lists and with the HMI's writes?
  - Which arrow characters does the font have?

  Try bytes 5/6 (`ff ff` from the HMI) for icons in the same session.
- Anything for 6WA / 6WB cars.

## Anti-goals

- A 6WA or 6WB car must never switch to this mode.
- No extra MOST client process. No message traffic while no list is open. (The car test, with one `nbt_knob` started per send, stuttered the audio a little.)

## Approaches

1. **Chosen: everything in `nbt_knob`.** It detects the BKOMBI itself, and `show()` / `position()` / `close()` switch to a new encoder. One program owns the lists from detection to sending.
2. Detection in `nbt_cluster` (which already probes `0101`), passed to `nbt_knob` through the cluster-kind file. This puts the cluster type in one place, but it makes the two programs depend on their start order, and it touches the detection code that open PR #250 also changes.
3. Dropped: a converter process from the list file to `C04` lines. It is an extra MOST client and adds lag.

## Design

- **Detection, in `nbt_knob` at start:**
  - When the cluster at `0101` stays silent (as `nbt_knob`'s own `E0/00` poll and the CA `txstatus` show), send one FktIDs Get to `3002 E0/02`.
  - An answer means BKOMBI mode. Log it: `[Cluster] base cluster (KOMBI low): lists as one line to 3002 E0/02`.
  - Rule: **nothing at `0101` AND `3002` answers `E0/02`**.
- **Encoder: new `src/android_auto/knob/kombi_basic.hpp`, with `test_kombi_basic_host.cpp`:**
  - `line(id, flags, text)` builds the `C04` payload, and `clear()` builds the clear line.
  - `flags(rows, focus, selectable)` gives the arrow flags.
  - The text goes through the same symbol filter as `kombi::putText`, then is cut at 30 characters.
  - The host test checks the car-tested "NBT TEST" bytes byte for byte.
- **Sending:** in BKOMBI mode, `show()` and `position()` send the focused row as a `C04` Set to `3002` (list id `02`), and `close()` sends the clear line. Symbol rows with no text get their words ("Next track ›" / "‹ Previous track").
- **Beating the HMI:** after each roller step, push or PHONE that leads to a `show()` / `position()`, send the line again once, `kAgainMs` (250 ms) later, through the existing `againAt` timer.
- **Closing:** the HMI's FBlock CA close is never heard on a BKOMBI, so the existing timeouts close the list (5 s, the track list 10 s).
- **Web page:** `/fs/ram3/nbt-cluster-list` (the Live view) is written as today.
- **Docs:** add a BKOMBI section to `docs/CLUSTER-LISTS.md` (protocol table and limits) and a CHANGELOG entry.

## Left to the builder

- Where exactly in `nbt_knob`'s start-up the detection goes, and how long to wait for `0101` before asking `3002`.
- The resend delay starts at 250 ms. If the HMI still wins in the car, add a second resend rather than a stream.

## Car checks

- Android Auto track line with the roller: the title, both arrow rows, a push skipping, and the close after 10 s.
- The arrow flags as drawn, a title over 30 characters, and a non-ASCII title.
- No audio stutter.
- A 6WA car's knob.log does not show the base-cluster line.
