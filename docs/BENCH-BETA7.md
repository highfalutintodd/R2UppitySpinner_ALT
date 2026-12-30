# Bench card: a show timed in seconds (4.0.0-beta.7-test1)

Written 2026-12-30, asked for by Greg. Host tests pass (273) and it compiles (1,272,931 bytes, 64 %).
**All steps passed on the droid 2026-12-30** (results below). The same steps are in Droid Bench as `2026-12-30-uppity-show-seconds`.

## What changed

- `:PMG,90S` (also `:PMM`, `:PMA`): a time limit in seconds, 1 to 86400. Without the `S` it is minutes, as before.
  A mistyped limit (`90X`, `0S`, `0.5`) is refused and nothing starts.
- The page's Show card: "Time", with 30 s and 1 min added; the buttons wrap on a phone.
- No motion code changed. The time is when the show starts to wrap up: the action under way finishes, then the
  periscope is stowed. On the simulator (25 shows per level), a 20 s show was stowed after 21 to 60 s,
  27 to 31 s being typical.

## Steps (dome on, periscope stowed to start)

1. Install `uppity-spinner-alt-4.0.0-beta.7-test1-update.bin` (Desktop folder of the same name) from the page:
   Setup, Firmware. `#PSTATUS` reads `VERSION=4.0.0-beta.7-test1`.
2. `:PMG,90X`: `INVALID`, nothing moves.
3. `:PMG,20S`: `RANDOM=on level=0 (gentle) for 20 s`, then `RANDOM=off (time is up)`, homed and stowed.
4. On the page: 30 s, Random gentle. The countdown shows, then it stows.
5. `:PMG,1`: still one minute (`for 1 min`).

## Results

2026-12-30: installed over USB by Claude (build `a495b2d7`), periscope stowed and at rest (`enabled=0`, `faults=0x0`, `bot:1 home:1`). `#PCONFIG` identical before and after apart from the version line; calibration loaded (`travel=1138`); mesh `wcbs=3/3 online`.

**2026-12-30, Todd: all five steps passed** (Droid Bench `2026-12-30-uppity-show-seconds`, log `Droid Bench/logs/2026-12-30_114357_2026-12-30-uppity-show-seconds.txt`):

1. `VERSION=4.0.0-beta.7-test1 build a495b2d7`.
2. `INVALID=:PMG,90X`, nothing moved.
3. `:PMG,20S`: `for 20 s`, then `RANDOM=off (time is up)` and `SAFE_LOWER DONE_LIMIT`, stowed about 26 s after the start.
4. 30 s from the page on the phone: stowed about 38 s after the start.
5. `:PMG,1`: `for 1 min`, stowed about 63 s after the start.

All 7 homes parked with the switch closed at rest. No fault, no stall, no E-STOP.

**4.0.0-beta.7 prepared 2026-12-30:** the same code with the version string changed (commit `0fa253f`, build `c32eb428`, 1,272,915 bytes, 273 host tests, compiled clean). Release files made by `tools/release.sh`, checksums verified. This exact build has not run on hardware yet; Todd installs it from the page's update check once it is published (Droid Bench `2026-12-30-uppity-beta7-release`, step 2).
