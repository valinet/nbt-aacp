# Base cluster (BKOMBI) lists Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On a car with the base cluster (BKOMBI), `nbt_knob` shows the focused row of each of its lists as one line on the cluster (FBlock `E0/02` fkt `C04` at the ZGW `3002`). Lists still go to `0101` as FBlock CA on every other car.

**Architecture:** A new header-only encoder, `kombi_basic.hpp` (namespace `kbasic`), builds the `C04` payloads and holds the pure detection rule. `nbt_knob`'s `kl` namespace sends two FktIDs Gets when the MOST link comes up and picks the mode from the answers. In BKOMBI mode `show()` / `position()` / `close()` send the `C04` line in place of the CA list.

**Tech Stack:** C++ (C++11 for the host tests, QNX 6.5 gcc for the target). The `nbt::most` client and router from `ref/most`. The host tests build with WSL g++.

**Spec:** [docs/superpowers/specs/2026-12-23-bkombi-cluster-list-design.md](../specs/2026-12-23-bkombi-cluster-list-design.md)

## Global Constraints

- A 6WA or 6WB car must never switch to this mode. Any answer from `0101` means CA lists, even when it comes after the BKOMBI decision.
- No extra MOST client process. No message traffic while no list is open, except the two detection Gets once per link up.
- `C04` is a **Set** (op `0x0`) to `3002`, FBlock `0xE0`, instance `0x02`, fkt `0xC04`, list id `0x02`. Payload: `[id][flags][01][00][ff][ff]` + `00` + UTF-16BE text + `00 00`.
- The text is at most **30** characters, after the same symbol filter as `kombi::putText`.
- Flags: `0x10` if the row is selectable, plus `2` first row, `1` last row, `3` a middle row. Only lists of more than one row get the row bits.
- Clear line: `00 00 00 00 ff ff` + an empty text (`00 00 00`).
- Arrow rows: sym 1 (`symbolRow(1,2)`, the top row, "next") reads **"Next track ›"**. Sym 2 (`symbolRow(2,1)`, "prev") reads **"‹ Previous track"**.
- Log line on detection, verbatim: `[Cluster] base cluster (KOMBI low): lists as one line to 3002 E0/02`
- Resend: one more send of the line `kAgainMs` (250 ms) after a roller step, a push or PHONE, through `g_cur.againAt`.
- No setting. `nbt_cluster` and the web page's list file `/fs/ram3/nbt-cluster-list` stay as they are.
- Car data from HmiMain3D stays out of the repo. Write only the protocol facts above into docs.

## Review Focus

- **A 6WA whose `0101` answers after the decision:** it must go back to CA lists at once and log it. Pinned by `decide(true, true, 9000) == kSixWa` (Task 1) and the flip in `kl::step` (Task 2).
- **A list with no rows, focus 0, or focus past the end:** this must never index out of range. Empty rows send the clear line. Focus 0 shows row 1, and a focus past the end shows the last row. Pinned by the `listLine` tests (Task 1).
- **A title over 30 characters, with accents or emoji:** cut at 30, accents kept, emoji dropped as in CA lists. Pinned by the `line` tests (Task 1).
- **The MOST link drops and comes back (a ring restart):** the detection runs again and the mode resets to CA until it decides. Done in `kl::step` (Task 2); a review item, with no host test.
- **A route table with no room (16 max; with every option on, this route is the 16th, final review 2026-12-23):** `addRoute` fails. Log `[Knob] no room for the cluster detection route` and stay on CA lists. Done in Task 2.

---

### Task 1: The `C04` encoder and the detection rule

**Files:**
- Create: `src/android_auto/knob/kombi_basic.hpp`
- Create: `src/android_auto/knob/test_kombi_basic_host.cpp`
- Modify: `src/android_auto/knob/kombi_list.hpp:56` (`putText`)

**Interfaces:**
- Consumes: `kombi::Row`, `kombi::put16`, `kombi::putText` from `kombi_list.hpp`.
- Produces:
  - `void kombi::putText(std::vector<uint8_t>& v, const std::string& s, size_t maxChars = kMaxChars)`
  - namespace `kbasic`:
    - `enum { kMaxChars = 30, kListId = 0x02, kDecideMs = 3000 };`
    - `enum Fkt { kLine = 0xC04 };`
    - `enum Kind { kWait, kSixWa, kBasic, kNone };`
    - `const unsigned kArrowNext = 0x203A, kArrowPrev = 0x2039;`
    - `uint8_t flags(unsigned rows, unsigned focus, bool selectable)` (focus is 1-based, as `g_cur.focus`)
    - `std::vector<uint8_t> line(uint8_t id, uint8_t flags, const std::string& text)`
    - `std::vector<uint8_t> rowLine(uint8_t id, uint8_t flags, const kombi::Row& r)`
    - `std::vector<uint8_t> clear()`
    - `std::vector<uint8_t> listLine(const std::vector<kombi::Row>& rows, unsigned focus, const std::vector<std::string>& act)`
    - `Kind decide(bool kombiAnswered, bool basicAnswered, long long waitedMs)`

- [ ] **Step 1: Write the failing test** `test_kombi_basic_host.cpp`.

Copy `hex()` / `check()` and the header comment style (with the build line) from `test_kombi_list_host.cpp`. Add `checkKind(what, got, want)`, which counts and prints the same way. Check flags as `check(what, std::vector<uint8_t>(1, flags(...)), "12")`. The assertions:

```cpp
using namespace kbasic;
// car 2026-12-23: shown on the cluster
check("NBT TEST", line(0x02, 0x13, "NBT TEST"), "02130100ffff00004e00420054002000540045005300540000");
check("clear", clear(), "00000000ffff000000");
check("empty text", line(0x02, 0x10, ""), "02100100ffff000000");
// 30 characters, after the filter
std::vector<uint8_t> l = line(0x02, 0x13, std::string(35, 'a'));
check("cut at 30: size", std::vector<uint8_t>(1, (uint8_t)l.size()), "45");            // 6 + 1 + 60 + 2 = 69
check("cut at 30: last", std::vector<uint8_t>(l.end() - 4, l.end()), "00610000");
check("accent kept, emoji out", line(0x02, 0x10, "Caf\xc3\xa9 \xe2\x9d\xa4"), "02100100ffff00004300610066" "00e90000");
// arrow rows: words plus the arrow, the arrow not filtered
check("next", rowLine(0x02, 0x12, kombi::symbolRow(1, 2)),
      "02120100ffff00" "004e00650078007400200074007200610063006b0020203a" "0000");
check("prev", rowLine(0x02, 0x11, kombi::symbolRow(2, 1)),
      "02110100ffff00" "2039" "0020" "0050" "0072" "0065" "0076" "0069" "006f" "0075" "0073" "0020" "0074" "0072"
      "0061" "0063" "006b" "0000");
check("text row = line", rowLine(0x02, 0x13, kombi::textRow("Song", true)), hex(line(0x02, 0x13, "Song")).c_str());
// flags
check("first", std::vector<uint8_t>(1, flags(3, 1, true)), "12");
check("middle", std::vector<uint8_t>(1, flags(3, 2, true)), "13");
check("last", std::vector<uint8_t>(1, flags(3, 3, true)), "11");
check("not selectable", std::vector<uint8_t>(1, flags(3, 2, false)), "03");
check("one row", std::vector<uint8_t>(1, flags(1, 1, true)), "10");
// listLine: the focused row; empty rows clear; focus 0 is row 1; past the end is the last
std::vector<kombi::Row> rows; rows.push_back(kombi::symbolRow(1, 2)); rows.push_back(kombi::textRow("Song", true));
rows.push_back(kombi::symbolRow(2, 1));
std::vector<std::string> act; act.push_back("next"); act.push_back("playpause"); act.push_back("prev");
check("focus 2", listLine(rows, 2, act), hex(line(0x02, 0x13, "Song")).c_str());
check("focus 0", listLine(rows, 0, act), hex(rowLine(0x02, 0x12, rows[0])).c_str());
check("focus 9", listLine(rows, 9, act), hex(rowLine(0x02, 0x11, rows[2])).c_str());
check("no rows", listLine(std::vector<kombi::Row>(), 1, std::vector<std::string>()), "00000000ffff000000");
act[1] = "";
check("no action", listLine(rows, 2, act), hex(line(0x02, 0x03, "Song")).c_str());
// detection: any 0101 answer wins, even late; 3002 only after kDecideMs
checkKind("6WA", decide(true, true, 0), kSixWa);
checkKind("6WA late", decide(true, true, 9000), kSixWa);
checkKind("6WA alone", decide(true, false, 5000), kSixWa);
checkKind("basic early", decide(false, true, 1000), kWait);
checkKind("basic", decide(false, true, 3000), kBasic);
checkKind("none yet", decide(false, false, 2999), kWait);
checkKind("none", decide(false, false, 3000), kNone);
```

The literals are fixed by the spec and the car test. If one fails, fix the code, not the literal.

End with `printf("%d/%d passed\n", g_n - g_fail, g_n); return g_fail ? 1 : 0;`, as the list test does.

- [ ] **Step 2: Run the test to see it fail**

Run: `wsl -e sh -c "cd /mnt/c/Dev/nbt-aacp/src/android_auto/knob && g++ -std=c++11 -Wall -I. test_kombi_basic_host.cpp -o /tmp/tb && /tmp/tb"`
Expected: a compile error, because `kombi_basic.hpp` does not exist yet.

- [ ] **Step 3: Implement**

- `kombi_list.hpp`: give `putText` the `maxChars` parameter, with a default of `kMaxChars`, and use it in the cut. Existing callers stay as they are.
- `kombi_basic.hpp`: SPDX header and a comment block. The comment says the encoder was found in HmiMain3D's `CPxyKIListBasic` and car-tested on 2026-12-23, and lists the format.
  - `line`: the 6 header bytes, then `00`, then `kombi::putText(v, text, kMaxChars)`, then `put16(v, 0)`.
  - `rowLine`: a row with empty text and sym 1 or 2 is written as `putText` of "Next track" plus `0x0020` and `kArrowNext` raw, or as `kArrowPrev` and `0x0020` raw plus `putText` of "Previous track". This is the only place outside the filter. Any other row goes to `line(id, flags, r.text)`.
  - `listLine`: picks the focused row as the tests say. A row is selectable when its `act` entry is not empty.
  - `decide`: `kombiAnswered` → `kSixWa`; else `waitedMs < kDecideMs` → `kWait`; else `basicAnswered` → `kBasic`, otherwise `kNone`.

- [ ] **Step 4: Run both host tests and see them pass**

Run: `wsl -e sh -c "cd /mnt/c/Dev/nbt-aacp/src/android_auto/knob && g++ -std=c++11 -Wall -I. test_kombi_basic_host.cpp -o /tmp/tb && /tmp/tb && g++ -std=c++11 -Wall -I. test_kombi_list_host.cpp -o /tmp/tk && /tmp/tk"`
Expected: both print `N/N passed`, with no warnings. The list test still passes because the `putText` default did not change its output.

- [ ] **Step 5: Commit**

```bash
git add src/android_auto/knob/kombi_basic.hpp src/android_auto/knob/test_kombi_basic_host.cpp src/android_auto/knob/kombi_list.hpp
git commit -m "knob: base cluster (KOMBI low) list line encoder, E0/02 C04"
```

### Task 2: BKOMBI detection and sending in `nbt_knob`, plus the docs

**Files:**
- Modify: `src/android_auto/knob/nbt_knob.cpp` (namespace `kl`, 3684-4238. `send()` is at 3768, `show/position/close` at 3814-3845, `onTurn` at ~4078, `onPush`, `step` at 4165; route setup at ~4370)
- Modify: `docs/CLUSTER-LISTS.md` (a new section, "Base cluster (KOMBI low)")
- Modify: `CHANGELOG.md` (a bullet under "Unreleased")

**Interfaces:**
- Consumes: everything Task 1 produces.
- Produces (inside `kl`, file-local):
  - `bool g_basic` (main thread only)
  - `bool g_kombiAnswered, g_basicAnswered` (set by the route callback, read under `g_mx`)
  - `long long g_probeMs` (0 = not sent on this link)
  - `int g_kind` (the last `kbasic::Kind`, for logging changes only)
  - `void onFktIds(const nbt::most::View& m, void*)`
  - `void sendLine(nbt::most::Client& most, const std::vector<uint8_t>& d)`
  - `void probe(nbt::most::Client& most)`

- [ ] **Step 1: The detection route**

Next to the `kl::onKombi` route, add `!trace && !most.addRoute(0xE0, nbt::most::kAny, 0x000, nbt::most::kAny, &kl::onFktIds, NULL)`. On failure, print `[Knob] no room for the cluster detection route\n`. `onFktIds` takes the lock and sets `g_kombiAnswered` when `m.src == 0x0101` (any op: an error answer still proves a cluster is there). It sets `g_basicAnswered` when `m.src == 0x3002 && m.inst == 0x02 && m.op == 0xC`.

- [ ] **Step 2: `probe()` and the decision in `kl::step`**

- `probe()` sends two Gets (op `0x1`, txType 0, varTag 1, varVal 0, hdrTag `0xFFFF`, fkt `0x000`), built like the Gets in `tripIfNeeded`: one to `0x0101` `E0/00` and one to `0x3002` `E0/02`.
- At `step`'s early return on link not up, also reset `g_probeMs = 0`, both answered flags, `g_basic = false` and `g_kind = kbasic::kWait`.
- After the lock block, when `g_probeMs == 0`, call `probe(most)` and set `g_probeMs = now`.
- Then take `k = kbasic::decide(kombi, basic, now - g_probeMs)`. Read both flags in the existing lock block. On a change of `k`:
  - `kBasic`: set `g_basic = true` and print the Global Constraints log line.
  - `kSixWa` while `g_basic` was set: set `g_basic = false` and print `[Cluster] the cluster at 0101 answered: lists to it again`.
  - `kNone`: print `[Cluster] no cluster answered the function list request: lists to 0101 as before`.
- A list open when `g_basic` changes is closed with `close(most, "cluster mode")` **before** `g_basic` changes, so the close goes the way the list went.

- [ ] **Step 3: Sending in BKOMBI mode**

- `sendLine`: as `send()`, but `dst 0x3002`, `fblock 0xE0`, `inst 0x02`, `fkt kbasic::kLine`, `opType 0x0`, `txType 0`.
- `show()`: when `g_basic`, send one `sendLine(most, kbasic::listLine(c.rows, c.focus, c.act))` in place of the three CA sends. Keep `c.id = newId()`, `listFile`, `sentMs` and the log line as they are.
- `position()`: when `g_basic`, the same `sendLine` in place of the CA position.
- `close()`: when `g_basic`, `sendLine(most, kbasic::clear())` in place of the three CA sends.
- Resend: in `onTurn`'s track-list branch, make the condition `!g_hmiHeard || g_basic`. In `onPush`, after a push that calls `show()` or `position()`, set `g_cur.againAt = nowMs() + kAgainMs` when `g_basic`. PHONE already sets it.

- [ ] **Step 4: Docs**

- `docs/CLUSTER-LISTS.md`, a section "Base cluster (KOMBI low)":
  - why (no `0101`, so "Not available")
  - the detection rule and its log line
  - a table of the `C04` bytes, the flags and the clear line from the Global Constraints
  - the limits: one line, 30 characters, the resend after 250 ms, closing only by the timeouts
  - what is not done: navigation, HUD and trip
  - which parts are not car-tested yet: the arrow flags, "›"/"‹", 30 characters
- `CHANGELOG.md`, one bullet under "Unreleased", in the style of the existing ones: on cars with the base instrument cluster (KOMBI low, no 6WA/6WB), the roller's lists show as one line on the cluster in place of "Not available"; the cluster is detected by itself.

- [ ] **Step 5: Verify**

- Run both host tests from Task 1, Step 4. Expected: both print `N/N passed`.
- Run `git diff --check`. Expected: no output.
- The QNX build: there is no local toolchain (`local/QNX650` is missing). The target build is checked by CI (`scripts/build_all.py`) after a push. **Ask the user before pushing.** Until then, read every changed line in `nbt_knob.cpp` for C++ that the QNX 6.5 gcc (C++03/gnu++0x, as the rest of the file) would refuse. Use no `auto`, no range-for and no `nullptr`, unless the file already uses them.

- [ ] **Step 6: Commit**

```bash
git add src/android_auto/knob/nbt_knob.cpp docs/CLUSTER-LISTS.md CHANGELOG.md
git commit -m "knob: lists on the base cluster (KOMBI low) as one line to 3002 E0/02"
```

## Car checks (after the build, with the user; from the spec)

- knob.log shows the base-cluster line once after boot.
- Android Auto with the roller: the title row, "Next track ›" and "‹ Previous track", a push skipping, and the close after 10 s. If the arrows show as "?", change `kArrowNext`/`kArrowPrev` to `'>'`/`'<'`.
- The flags as drawn (arrows up and down), a title over 30 characters, and a title with accents.
- The HMI's "Not available" never wins after the 250 ms resend. If it does, add a second resend (spec), not a stream.
- No audio stutter while turning.
- On a 6WA car (a tester's knob.log), the base-cluster line never appears.
