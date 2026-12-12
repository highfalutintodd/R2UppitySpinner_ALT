# Bench card: `:PP0` never rises (branch `claude/pp0-never-rises`)

For Todd. Also in Droid Bench as the job **Bench the :PP0 fix, step by step**
(`2026-12-12-uppity-pp0-bench`), with buttons for every command.

## What changed

Commit `b66a272`, on top of 4.0.0-beta.2-test1 (`ff723ff`). Found by Travis Cook reading the code.

After a power-up with the mast partway (neither switch closed), the board's count starts at 0.
Old firmware: `:PP0` ("go to the bottom") looked like "already there, not a descent", so the
safety rules let it through, and the move then picked its direction from the count and drove the
mast **up** to the top switch. The mirror case could send `:PP100` **down**.

New firmware: a run to a switch always goes toward that switch (`:PP0` only ever down, `:PP100`
only ever up), and the safety rules judge that same direction. So `:PP0` after a power-up partway
is now refused like any other move down from an unknown height. `:PH` is the way down from there:
it rises to the top switch first, then homes the head and lowers.

Tested: 244 host tests pass (four new, each failing on the old code); ESP32 build clean,
1,230,507 bytes (62 %). **Bench-passed on Todd's droid 2026-12-12** (results at the end).

## Safety staging (CLAUDE.md rule 12)

- **The head never turns in this card**, except inside `:PH`, which turns it only at the top.
  No step depends on the safe-spin height or any other clearance.
- Every descent starts with the head parked at home by `:PH`.
- The one refusal test (step 9) is staged so a failed refusal is harmless: the head is parked at
  home, so if the old bug came back the mast would rise to the top with the head straight, which
  is the move `:PH` makes anyway. If it went down instead, it would be a normal descent with the
  head home.
- Every move is a fixed target. Nothing is held.

Dome on or off: either is fine.

## Steps

Monitor at 115200 on `/dev/cu.wchusbserial110`. Send one line at a time, each after the last has
stopped.

1. **Save the current settings to the log.** `#PCONFIG`. (A copy in case anything is needed later.
   Flashing over USB keeps settings.)
2. **Get the code** into a fresh folder outside iCloud (the iCloud checkout's git data is offloaded
   and git there is very slow):
   ```
   git clone --branch claude/pp0-never-rises https://github.com/highfalutintodd/R2UppitySpinner_ALT.git ~/uppity-pp0-test
   ```
   Check: `git -C ~/uppity-pp0-test log --oneline -1` shows `b66a272 :PP0 never rises, ...`.
3. **Build:**
   ```
   arduino-cli compile --profile uppity --build-path ~/uppity-pp0-test-build ~/uppity-pp0-test/UppityFirmware
   ```
   Success: `Sketch uses 1230507 bytes (62%)`.
4. **Flash over USB:**
   ```
   arduino-cli upload --profile uppity -p /dev/cu.wchusbserial110 --input-dir ~/uppity-pp0-test-build ~/uppity-pp0-test/UppityFirmware
   ```
   Success: `Hard resetting via RTS pin...`, then the boot lines with
   `Uppity Spinner ALT v4.0.0-beta.2-test1  build ...` and your usual `CALIBRATION`/`CONFIG` numbers.
5. **Home:** `:PH`. Mast goes up to the top, the head settles at home, the mast goes down to the
   bottom. Log: `HOME PARKED ...`, `LIMIT BOTTOM made at ...`.
6. **`:PP0` while already at the bottom:** `:PP0`. Nothing moves (at most a tiny settle down).
   **The mast must not rise.**
7. **Halfway up:** `:PP50`. Mast rises to about half; the head does not turn.
   Log: `SEEK came to rest at ...`.
8. **Restart with the mast partway:** `#PRESTART`. Log after the boot lines:
   `BOOT lifter=UNKNOWN rotary=SWITCH_LIVE limits=[top=0 bot=0 home=1]`.
   If it does not say `home=1`, stop here and send the log to Claude.
9. **The fix:** `:PP0`. **Nothing moves.** Log: `SEEK REFUSED LIFTER_UNKNOWN`.
   (Old firmware drove the mast up to the top switch here.) If the mast moves at all, send `:PX`.
10. **The way down:** `:PH`. Up to the top switch first (`LIMIT TOP made`), head settles at home,
    then down to the bottom (`LIMIT BOTTOM made`).
11. **An ordinary `:PP0` still works:** `:PP50`, wait, then `:PP0`. Up to half, then all the way
    down to the bottom switch (`LIMIT BOTTOM made`).
12. **A full run each way:** `:PP100`, wait, then `:PP0`. Up to the top switch (`LIMIT TOP made`),
    then down to the bottom switch (`LIMIT BOTTOM made`).

Not covered on the droid (host tests only, it cannot be staged by hand): a count that has drifted
to 0 or below with the bottom switch open, and the mirror `:PP100` with the count past the top and
the top switch open.

## Results

**Passed on Todd's droid, 2026-12-12, 16:22-16:28** (build `e63a93df`, `v4.0.0-beta.2-test1` with
commit `b66a272`, flashed over USB; settings kept: travel 1138 calibrated, safe-spin 886, rest 37).
Droid Bench job `2026-12-12-uppity-pp0-bench`, all 12 steps "worked". Logs in `Droid Bench/logs/`:
`2026-12-12_162152_…`, `2026-12-12_162432_monitor.txt`, `2026-12-12_162700_…`.

| Step | What the log shows |
|---|---|
| 5 `:PH` | Up from a count of 0 after the flash, `LIMIT TOP made at 1031`, down to `LIMIT BOTTOM made at 2`. Two more `:PH` while parked: `ALREADY_THERE`, nothing moved. |
| 6 `:PP0` at the bottom | `SEEK DONE ALREADY_THERE`. Nothing moved. |
| 7 `:PP50` | `SEEK came to rest at 562, -7 from its target 569`. Head did not turn. |
| 8 `#PRESTART` partway | `BOOT lifter=UNKNOWN rotary=SWITCH_LIVE limits=[top=0 bot=0 home=1]`. |
| 9 **the fix** `:PP0` | `SEEK REFUSED LIFTER_UNKNOWN`. Nothing moved. (Old firmware drove up to the top switch here.) |
| 10 `:PH` | Rose from 0 to `LIMIT TOP made at 575`, which puts the mast at 1138 - 575 = 563 before the move: the 562 it rested at in step 7, so the count after a restart and the real height agree. Down to `LIMIT BOTTOM made at 3`. |
| 11 `:PP50`, `:PP0` | Rest at 562 (-7), then down to `LIMIT BOTTOM made at 0`. |
| 12 `:PP100`, `:PP0` | `LIMIT TOP made at 1135` (of 1138), then `LIMIT BOTTOM made at 5`. |

So: `:PP0` after a power-up partway is refused instead of rising, `:PH` is the way down from there,
and ordinary `:PP0`/`:PP50`/`:PP100` behave as before. The two drift cases (count at or below 0
with the bottom switch open, and the `:PP100` mirror) remain host-test only, as planned.

One line in the boot log, not new and harmless: `E (211) gpio: gpio_pullup_en(78): GPIO number
error (input-only pad has no internal PU)`, twice. It comes from the ESP-IDF pulse-counter driver
asking for internal pull-ups on the lifter encoder pins 34 and 35, which have none (the board has
its own; the encoder counted correctly throughout). Not in earlier bench notes because those logs
started after the boot lines. Could be silenced later; no effect on behaviour.

**Next:** this fix goes into 4.0.0-beta.2 (Droid Bench job `05-uppity-beta2-release`, after the
tester's answer in `03-uppity-ask-tester`).
