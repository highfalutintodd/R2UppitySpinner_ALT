# Bench card: centre the lens in the pie-panel opening (`#PHOMEOFFSET` by eye)

Droid Bench job: `2026-12-12-uppity-homeoffset-by-eye` (run 1), re-test `2026-12-12-uppity-homeoffset-retest`.
Dome on, about 20 minutes. Needs 4.0.0-beta.3-test1 or later: on beta.1/beta.2 an offset of 3 or less
does not move the head (see Results).

**Why:** on 2026-10-24 (BENCH-BETA Part 3) the front lens brushed the pie-panel opening once on a
descent. Every descent followed a proper home. The head parks where the home switch closes and the
rotary gearbox has 2-3° of slop, which is enough in a very tight opening. `#PHOMEOFFSET<ticks>`
moves home; on this rotary (1,185 ticks/rev) 3 ticks ≈ 1°. Saved at once, used on the next home.

**Safety:** the head turns only at the top. Every descent starts with the head home, so the frame
clearance (safe-spin 886, measured dome-on 2026-10-24) is untouched; only the lens's position in
the opening moves, by about what the slop already does. The policy refuses a descent with an offset
past 10° (33 ticks) while on the switch; this card stays at 10 ticks or less.

| # | Where | Send | Look for |
|---|---|---|---|
| 1 | down | `:PH` | Which side of the lens is tighter, and roughly how much. Even gaps: stop, the offset won't help. |
| 2 | top | `:PP100`, `:PA0` | Head home at the top; note where it points. |
| 3 | top | `#PHOMEOFFSET20`, `:PA0` | Which way +20 (≈6°) turns the head: toward or away from the tight side. Do not lower with 20. |
| 4 | top | one of `#PHOMEOFFSET±3/±6/±10`, then `:PA0` | Sign that moves the head away from the tight side; 3 ≈ 1°. |
| 5 | down | `:PH50` (`:PX` ready) | Lens enters without touching; gaps about even. Too far: back to 2, smaller. Not enough: back to 2, bigger. |
| 6 | top → down, ×3 | `:PP100`, `:PA90`, `:PH50` | Three clean descents from a turned head, same gap each time. |
| 7 | any | `#PCONFIG` | `HOMEOFFSET=` holds the final value. |

## Results

### Run 1, 2026-12-12 (4.0.0-beta.2, build `3916af1b`): steps 1-5 passed, step 6 off

Droid Bench `2026-12-12-uppity-homeoffset-by-eye`, log `Droid Bench/logs/2026-12-12_174413_2026-12-12-uppity-homeoffset-by-eye.txt`
(20 homes). Todd: "homing exactly correctly, but seemingly every other time it's just ever so slightly
off, and always to the same direction."

What the log shows:

- **`#PHOMEOFFSET3` and `-3` never moved the head.** The offset move after the park had a one-degree
  arrival window (3 ticks on this rotary), so every home with ±3 ended `last move DONE_TARGET
  ALREADY_THERE` with the head still on the park spot. Step 5 passed on the plain park, and the value
  left at the end (`3`) behaves exactly like `0`. The card's "3 is enough for a hair" was wrong for
  this firmware.
- **`-6` moved 7 counts** (it carries on the way the park approaches, so the play was already taken up).
- **`+20` (step 3) moved 19 counts but against the park's approach**, so the first 2-3° only took up
  the gearbox play: the head turned less than the count said. Same for any positive value.
- **The plain park scatters by about 1°.** The count's coast past the switch closing ran 10 to 13 ticks
  over 11 homes. The count rides the motor, so it cannot see the gearbox play; the "every other time"
  Todd saw is this scatter plus the play, in a very tight opening.

Fix (branch `claude/homeoffset-approach` on beta.2 `a0c30f4`; **4.0.0-beta.3-test1, build `1343e5c4`,
1,231,323 B**; host tests 246 pass, two new, both fail on the old code; compiled; not on hardware):

- The offset move now backs off about 6° past the offset spot and comes at it from the same side as the
  park, the long part continuous and aimed short by the coast it just measured, the last few ticks walked
  one at a time. Any non-zero offset moves the head by its own ticks, small ones included, with the play
  on the same side every home.
- With an offset set, the spot is measured from where the switch closed during the park plus the average
  coast past it, not from wherever that park happened to stop, which takes the 10-to-13 scatter out.
  `#PHOMEOFFSET0` keeps the plain park exactly as before.
- New phase numbers in the `HOME phase` lines: 12 = backing off, 8 = coming back, 13 = the last ticks,
  11 = done. The count at `phase 12` is where the park stopped.

Re-test: Droid Bench `2026-12-12-uppity-homeoffset-retest` (replaces the first job), steps below.

## Re-test (4.0.0-beta.3-test1)

| # | Where | Send | Look for |
|---|---|---|---|
| 1 | any | `#PCONFIG` | Backup of the settings. |
| 2 | page | Setup → Firmware, `uppity-spinner-alt-4.0.0-beta.3-test1-update.bin` | Board restarts. |
| 3 | any | `#PSTATUS` | `VERSION=4.0.0-beta.3-test1 build 1343e5c4`. |
| 4 | top → down | `#PHOMEOFFSET0`, `:PP100`, `:PH50` | Plain park; which side is tight and by how much. |
| 5 | top | `:PP100`, `#PHOMEOFFSET20`, `:PA0` | Which way +20 (now a real 6°) turns the head. Do not lower with 20. |
| 6 | top | one of `#PHOMEOFFSET±3/±6/±10`, `:PA0` | Head moves a little, away from the tight side; a `HOME phase 13` line. |
| 7 | down | `:PH50` (`:PX` ready) | Lens enters without touching; gaps about even. |
| 8-10 | top → down, ×3 | `:PP100`, `:PA90`, `:PH50` | One step per descent, so each one's note matches its log lines. |
| 11 | any | `#PCONFIG` | `HOMEOFFSET=` holds the final value. |

### Re-test, 2026-12-12 (4.0.0-beta.3-test1, build `1343e5c4`): all 11 steps passed

Droid Bench `2026-12-12-uppity-homeoffset-retest`, log
`Droid Bench/logs/2026-12-12_181450_2026-12-12-uppity-homeoffset-retest.txt`. Installed from the page;
settings kept (`#PSAFESPIN=886`). Todd tried 20, -6, 3, -3, -10, -6 at the top and settled on
**`#PHOMEOFFSET-3`** (in the final `#PCONFIG`). No step was marked off and no notes were left, so the
lens went in without touching on every descent: 10 descents in all, 8 of them from a head turned to 90°
at the top and homed on the way down (the card asked for 3). No fault, refusal or E-STOP in the log.

What the log shows (counts relative to where the switch closed during that home's park):

| Offset | Homes | Where the head ended | Plain park rest |
|---|---|---|---|
| 0 | 2 | (plain park) | |
| +20 | 1 | +8 | -11 |
| -3 | 9 | **-14 or -15 every time** | -10 or -11 |
| -6 | 2 | -17, -17 | -10 |
| -10 | 1 | -21 | -11 |
| +3 | 1 | -9 | -11 |

- **Every offset now moves the head by its own ticks**, the small ones included: each value ends
  `offset` ticks from the mean park spot, within one tick (the next home's `phase 1` count is -1 to 0
  off the value every time). The bug from Run 1 (±3 never moving) is gone.
- **At the setting Todd kept, the head lands on the same tick ±0.5 (1 tick spread = 0.3°) over 9
  homes**, against the plain park's 10-13 tick coast scatter (about 1°). The switch closed again on
  the way back in within 0 to -4 ticks of the park's closing, so the reference holds still.
- 5 of 14 offset homes coasted more than a tick past on the first approach and took the one retry
  (a second `phase 12`/`phase 8`); each still ended on target. The extra swing adds about 0.3 s.
- Cosmetic: the `HOME PARKED` line's "last move" still says `DONE OVERSHOOT` (or `ALREADY_THERE`) on
  homes that landed on target. That field holds the last move that missed its window, here the
  pre-park wiggle's settle move (`RotaryAxis.h` line 259), not the offset move. Worth a
  tidy-up before release; it changes no motion.

Not yet run: a long random-mode run with `-3` (the scrape in the beta bench came 8 minutes into one).
Next: Droid Bench `2026-12-12-uppity-homeoffset-soak`.

Droid Bench `08-uppity-lens-scrape` (the umbrella job) is closed: both steps done 2026-12-12, covered by
this re-test.

### Soak, closed 2026-12-27 (4.0.0-beta.3-test1, build `1343e5c4`): passed on event use

Droid Bench `2026-12-12-uppity-homeoffset-soak`, log `Droid Bench/logs/2026-12-27_190452_monitor.txt`
(one `#PSTATUS`: `VERSION=4.0.0-beta.3-test1 build 1343e5c4`, up 3331 s, mesh on, no faults). The
timed bench run itself was not done. Todd's note instead: he ran the periscope at a couple of events
since 2026-12-12 for a long time with `#PHOMEOFFSET-3`, and saw or heard no lens scraping. He called the
fix good unless something else turns up. No log from the events, so this is Todd's watch, not counted
descents. The lens-scrape work is closed; the cosmetic `HOME PARKED` field above is the only item left
before beta.3.
