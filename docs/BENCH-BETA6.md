# Bench card: the code review fixes (4.0.0-beta.6-test1)

Written 2026-12-29. Host tests pass (272) and it compiles (1,272,739 bytes of 1,966,080, 64 %).
**Not on hardware yet.** The same steps are in Droid Bench as `2026-12-29-uppity-review-fixes-check`.

## What changed

A review of everything since the October review (`docs/CODE-REVIEW-2026-10.md`), then a random-command
soak and fuzz of the motion code on the simulator (4,000 runs with stops, E-STOPs and setting changes on
1,185, 600 and 250 tick rotaries: no turn below the safe-spin height, no descent with the head off home
beyond the 10 degree tolerance). Four bugs fixed, each with a test that fails on the old code:

1. A head that stalls in the home's move to the `#PHOMEOFFSET` spot ended the home as done, and `:PH`
   lowered the mast. Now the home fails as stalled (`RotaryAxis.h`; `test_review2.cpp`).
2. `#PMEASURESPIN` / `#PSAFESPINHERE` took a height read against the profile's guessed travel. Refused
   now until the travel is calibrated or `#PTRAVEL` is set (`Commissioning.h`; `test_commission.cpp`).
3. The restart the mesh asks for after a failed live channel move fired after 5 s with a job running.
   It waits for the job now (`core/RestartGate.h`, `Console.cpp`; `test_review2.cpp`).
4. `#PSSID`, `#PPASS`, `#PAPPASS` longer than their field were cut short and saved. Refused now
   (`Settings.h`; `test_review2.cpp`).

Not changed on purpose: the 10 degree home tolerance for a plain `:PP0`, and a stored `#PS<n>:...:PX`
line latching the E-STOP as it arrives.

## Steps (dome on, periscope stowed to start)

1. Install `uppity-spinner-alt-4.0.0-beta.6-test1-update.bin` (Desktop folder of the same name) from the
   page: Setup, Firmware. `#PSTATUS` reads `VERSION=4.0.0-beta.6-test1`. Settings unchanged.
2. `:PP100:PA90:PA0`, wait, then `#PSTATE`: `LIMITS=top:1 bot:0 home:1`. Look at the head: centered.
3. Only then `:PH`: `SAFE_LOWER DONE_LIMIT`, centered.
4. `#PMEASURESPIN` (raises and turns, lowers nothing), `#PMEASURESPIN0` (886 back), `:PA0`, `#PSTATE`
   (home closed), look, `:PH`.
5. `#PAPPASS=0123456789012345678901234567890123456789`: `OUT_OF_RANGE=#PAPPASS (8 to 32 characters; nothing changed)`.

Fixes 1 and 3 are not staged on the droid: a jammed head and a failed channel move cannot be made safely.
They rest on their host tests.

## Results

2026-12-30: installed over USB by Claude (build `9b131203`), periscope down and at rest (`STATE=IDLE`, `enabled=0`, `faults=0x0`). `#PCONFIG` identical before and after apart from the version line. The mesh came back (`wcbs=3/3 online`). Nothing has moved yet; the steps above are still to run.

**2026-12-30, Todd, dome on: all five steps passed** (Droid Bench `2026-12-29-uppity-review-fixes-check`, log `Droid Bench/logs/2026-12-30_104627_2026-12-29-uppity-review-fixes-check.txt`):

1. `VERSION=4.0.0-beta.6-test1 build 9b131203`, mesh `wcbs=3/3 online`.
2. Rise to the top in 1.1 s, turn to 90°, soft home parked on the leading edge (edge -4/36, rest contact yes), `rotary=-7` (the `-7` offset), `LIMITS=top:1 bot:0 home:1`, head centered by eye.
3. `:PH`: `SAFE_LOWER DONE_LIMIT`, bottom made at 3.
4. `#PMEASURESPIN` started as before on a calibrated travel (fix 2 does not get in the way): rose, turned 90°, stopped with the override prompt, safe-spin 0 while measuring. `#PMEASURESPIN0` put 886 back. `:PA0` homed at the top (edge -18/22, rest contact yes), `home:1`, `:PH` to the bottom.
5. `OUT_OF_RANGE=#PAPPASS (8 to 32 characters; nothing changed)`.

No fault, no E-STOP. One late tick count (65, then 66) came with the settings saves of the measuring step, motors off: the known flash-write stall, as in earlier benches. Fixes 1 and 3 rest on their host tests, as planned.

**4.0.0-beta.6 prepared 2026-12-30:** the same code with the version string changed (commit `9775b0d`, build `0eb67583`, 1,272,723 bytes, 272 host tests, compiled clean). Release files made by `tools/release.sh`, checksums verified. This exact build has not run on hardware yet; Todd installs it from the page's update check once it is published (Droid Bench `2026-12-30-uppity-beta6-release`, step 2).

**Published 2026-12-30:** tag `v4.0.0-beta.6`, GitHub pre-release, `firmware` branch updated; the downloads match the built files. Todd's update from the page and settings check: done, see below.

**2026-12-30, 11:02, Todd: the update from the page passed** (Droid Bench `2026-12-30-uppity-beta6-release`, step 2; same monitor log as above). "Check for an update" offered beta.6 and installed it over beta.6-test1. Boot line `Uppity Spinner ALT v4.0.0-beta.6  build 0eb67583`, `#PSTATUS` the same. Settings came through: `SETTINGS=loaded schema 6`, calibration `travel=1138 rest=37`, `safespin=886 tpr=1185.0 offset=-7`, `#PSOFTHOME=1`, `#PHOMEOFFSET=-7`. Mesh back with `wcbs=3/3 online` and the controller online. The mast stayed stowed (`limits=[top=0 bot=1 home=1]`): this exact build was checked at rest only. Its motion code is the same as test1, which passed the five steps above that morning.
