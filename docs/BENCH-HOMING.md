# Bench card: why the head sometimes lands off center

Droid Bench job `2026-12-28-uppity-homing-video`. Build 4.0.0-beta.3-test4, `6814608f`, 1,232,723 B.
Tool: `tools/homing-test/homing_test.py`: 24 homes **at the top**, filmed from above; the head's angle is
measured from the video. It cannot send a lift, a lower or a setting, needs the top switch closed to start,
and latches the E-STOP if the mast leaves the top. Dome off, controller off.

## The run of 2026-12-28 that went wrong (test2, `39bae8a7`)

Log `Droid Bench/logs/2026-12-28_135616_homing-test.txt`. A trial dance (`#PTAKEUP`: walk the last ticks in one
at a time, then walk back by the play) plus a tool that lowered the head after each home and moved
`HOMEOFFSET` by Todd's answers. After 10 drops the head was about 18° clockwise (photo and count agree),
went under the lifter frame, and the next raise stalled. Freed from the Rescue page. **Cause, two faults:**

1. **One-tick pulses turn the count without turning the head the same amount.** Already recorded on
   2026-09-20 and explained away as play. After the very first of these homes the count was ~33 ticks out.
   The home switch was open at rest after 11 of 11 of them, against closed after 43 of 45 normal homes (the
   other two were deliberate +20 offsets). Nothing looked at it.
2. **The tool had the direction backwards**: a rising count turns the head **clockwise** seen from above.

It also broke hard rule 12: it lowered the head on a clearance nobody had measured.

**Fixed:** `#PTAKEUP` removed (its settings byte is retired). A home is now confirmed by the switch
(`RotaryHome::conclude`): parked on a closed switch, zone 30+ ticks wide, count well inside it, switch open
at rest = the home fails (`NOT_REPEATABLE`), trust drops to STALE, no descent below the safe height. Replayed on
the logs: 11 of 11 bad homes fail, 45 of 45 normal ones pass. 249 host tests; not on hardware.

**Open:** the ordinary offset move also walks its last 0-5 ticks in pulses; compare walked and unwalked homes in
the video. The clockwise photo of 2026-12-27 is the *trailing* side of the play, not the run-ahead side, so
"the head runs ahead" is not shown either. Measure first; no new dance until the video says what happens.

## What was known before the run (2026-12-28)

Todd's photo (EXIF 2026-12-27 19:20:47): head about 5° clockwise of the frame. The monitor log closed at
19:21:00, which places the photo after the log's last home (t=4242 to 4244.5, then the drop).

- **That home ran and reported success**: motor 15 ticks past the switch closing; the 11 completed homes
  that evening ended 13-15 past it. So the count cannot see this error.
- **Play is the lead suspect, not proven.** The switch opens and closes 13-25 ticks apart (mean 20.5) by
  direction; about 13 of that is debounce at creep speed, leaving roughly 7 ticks (2-3°) of play plus
  switch differential. That is less than the 5° in the photo, so something else may add to it.
- **Separate defect, confirmed in the simulator, not on the droid:** "home if needed" (random mode,
  `:PH`, the policy's `rotaryIsHome`) accepts anything within 10°, or anywhere on the closed switch, and
  skips the home. With offset -3, `:PA12` then `:PH` came down 7° off with no home. Not the cause of the
  photo. The rule is right as a safety limit and wrong as "is it centered". Fix after this run.
- 3 of the 11 homes saw a switch width of 0-1 ticks instead of about 40 (the pass at speed caught the
  edge), so the park backed off only 10-11 ticks. The end point against the switch looked the same.

### Todd's wobble video, 2026-12-28 (IMG_5503.mov, 8 s, head down, moved by hand)

Head and frame tracked separately in all 240 frames: about 3° per swing, 3.8° between the extremes
(10-13 motor ticks). It turns freely between two stops. That is more than the switch-timing estimate above
and makes play the main suspect. The absolute "5° clockwise" read from the photo is weaker than it looked:
the same corner method reads 3-4° clockwise in this video with the head at its counter-clockwise stop, so
camera angle or the reference is worth a few degrees. A photo of a good landing is needed as the zero.

Reasoning, not tested: the home always ends moving the same way, so the head should trail the motor, but
nothing holds it there. It can run ahead through the play on the stop, or be shaken through it on the drop.
Todd, same day: the head was still a little off when he let go at the counter-clockwise stop, so the resting
spot needs a trim as well as less scatter.

## Results

### Filmed run, 2026-12-28 (test4 `6814608f`, 40 % power, offset -3, mast at the top): the fault is measured

Log `Droid Bench/logs/2026-12-28_144735_homing-test.*`, video `IMG_5505.MOV` (Todd's Downloads). 24 of 24 homes,
switch closed after every one, no trouble. Head angle tracked at 9-11 points against a fixed camera.

- **Motor: 14-16 ticks past the switch every time. Head: spread over 4.2°** (sd 1.2°), the full width of the play.
  Relative to the median, in order: +1.7 -1.6 +0.1 -0.8 +0.3 0.0 +0.1 -2.2 -1.3 +1.0 +0.4 -1.0 -0.9 +0.6 -0.7 -2.1 +0.3
  +0.5 -2.5 +0.8 -2.4 -2.4 0.0 +0.8 (+ = clockwise).
- It happens at the top, so the drop is not needed to explain it. Once at rest the head stays put (0.05° or less over the pause).
- Around the stop the head swings on and in several homes comes back 1-2° (30 frames/s, so only roughly seen).
- No lead-in explains it: the same kind lands on both sides.

**Next:** Droid Bench `2026-12-28-uppity-homing-power-video`: the same film at 40, 32 and 26 % (`ROTARYMIN`, put back to 40),
8 homes each. No firmware change. Judge by the spread at each power; trim the offset afterwards.

### Second film, same day (test4, 40/32/26 % power mixed, offset -3, mast at the top): the cause

Log `2026-12-28_150618_homing-test.*`, video `IMG_5510.MOV`. 25 of 25 homes, switch closed after every one; 26 % never stalled.

- Head spread by power: 40 % 4.1° (9 homes), 32 % 3.3° (8, one stray), 26 % 3.7° (8, one stray). Power alone does not cure it.
- **Arrival speed does.** Both films together (49 homes), head angle against where the motor *arrived*: the 9 slowest arrivals
  (up to 0.165 ticks/ms, mean over closing-to-stop) sd 0.27°, range 1.0°; every faster group sd 0.9-1.6°, range 2.5-4.3°.
  The cut was chosen after seeing the data, and 8 of the 9 are from one film.
- **The one-tick steps at the end do nothing.** Head angle fits the arrival count, not the final count, and the film shows the
  head at 0.0° of travel while the count walks 5 ticks in 0.5 s.

**Built: `#PSOFTHOME` (0/1, default 0), 4.0.0-beta.3-test5, `0a883d33`, 1,233,811 B, 252 host tests, not on hardware.** The last approach is
speed-held at about 0.1 ticks/ms (scaled to ticks/rev), no one-tick steps, up to 3 more tries if off the mark by more than a
tick, and the home switch's edge must be within 2.5° of where the park met it, or the switch is looked up afresh and in the end
the home fails. Simulator: 3.2-3.9° spread as before, 0.4-0.8° soft. Next: Droid Bench `2026-12-28-uppity-gentle-finish-video`, 16 of each at the top.
Then trim `HOMEOFFSET`: with the head always on the trailing side the resting spot moves clockwise.

### Third film, same day (test5 `0a883d33`, installed over USB by Claude): the soft approach works on the droid

Log `2026-12-28_153117_homing-test.*`, video `IMG_5511.MOV`, camera untouched since the second film. 33 of 33 homes, switch
closed after every one, no slip, no refusal. Mast at the top, offset -3.

| | homes | head spread | sd |
|---|---|---|---|
| as before (`SOFTHOME` 0) | 17 | 4.52° | 1.51° |
| soft (`SOFTHOME` 1) | 16 | **0.74°** | 0.31° |

- Home time 2.5 s soft against 1.9 s. Half the soft homes needed 3-4 approaches: the learned lead overcorrects (stops 2 past,
  then 2 short, then on the mark). Costs time, not accuracy; a smaller correction step is worth trying before release.
- The soft homes rest about 2.1° clockwise of the old median, as expected (always the trailing side). Trim: offset -3 to **-10**.

**Next:** Droid Bench `2026-12-28-uppity-gentle-finish-trim`: `SOFTHOME` 1, offset -10, look at the top, first lowering as its own step, then
eight drops. After that: the dome back on, a long random run, and the default for other builders.

### First lowering with the soft approach, same day (test5, dome off): passed

Droid Bench `2026-12-28-uppity-gentle-finish-trim`, log `2026-12-28_153550_2026-12-28-uppity-gentle-finish-video.txt`. Offset -10 homed
and lowered at half speed; Todd trimmed to **`HOMEOFFSET=-7`** (`SOFTHOME=1`, both in the final `#PCONFIG`). Then eight drops
in a row (±90°, spins both ways, ±45°, 180°, none; four at half speed, four at full): Todd marked all eight centered.
In the log: 10 of 10 homes with the switch closed, motor 19-20 ticks past the switch at -7, 5 of 10 needed three approaches, no
refusal, clamp, fault or failed home.

**Next:** Droid Bench `2026-12-28-uppity-dome-on-random`: dome on, one slow drop, 25 minutes of random medium.

### Dome on, 25 minutes of random medium, same day (test5): passed

Droid Bench `2026-12-28-uppity-dome-on-random`, log `2026-12-28_170647_2026-12-28-uppity-dome-on-random.txt`. All six steps marked good, no
notes: no touch or scrape seen or heard. `SOFTHOME=1`, `HOMEOFFSET=-7`. The whole log:

- 65 homes, all with the switch closed at rest; motor 17-21 ticks past the switch (53 of 65 at 18-19). No failed home.
- 160 turns or spins, 157 descents, 145 of them below the safe-spin height; none of those came after a turn without a home.
- No refusal, clamp, stall, fault or E-STOP. Each driver's DIAG line read low once for 1 ms (below the 2 ms rule, no effect).
- 37 homes needed one approach, 24 two or three, 4 all four; 2.3 s on average, 3.8 s at most. The switch's edge was met within 6 ticks
  of the park's, against a slip limit of 8.

Compare October (beta.1, 22 minutes, 125 descents): one lens scrape. No scrape in 145 low descents is good evidence, not proof, for a
miss that rare. The off-center fault itself is measured by the films above.

### iPhone joins without the sign-in window, same day (test5): passed

Droid Bench `2026-12-28-uppity-iphone-popup-2`, same log from line 8064 (`VERSION=4.0.0-beta.3-test5 build 0a883d33`). Todd joined
`R2Uppity-1390` from the iPhone three times, once after Forget This Network: no window opened by itself, the phone stayed joined,
and `http://192.168.4.1` opened the page in Safari. The log shows four join / leave cycles from the same phone, each with an
address, no fault. Lowest free memory during it 53 KB (96 KB before the page loads): fine, but the lowest seen on this board.
Not yet tried: an Android phone, Windows, Firefox (same fix, `core/NetProbe.h`). Sabé's C6 has the same behaviour and could take the same change.

### iPhone check and 4.0.0-beta.3, 2026-12-28

- Droid Bench `2026-12-28-uppity-iphone-popup-2` (test5): all three steps passed. The iPhone joined several times with no sign-in
  window and stayed on; the page opened by hand.
- **4.0.0-beta.3**, build `4c795972`, 1,234,187 B, 252 host tests: test5 plus a log-field tidy, the page's explanation of the gentle
  finish, and docs. Installed over USB on Todd's droid: settings and calibration identical, no faults, on the mesh. No motion run on
  this exact build at the time of release; the motion code is test5's.
- Gentle finish off by default. In the simulator it also works at 250 and 400 ticks/rev (0.9-1.2° with 3.8° of play, no failed
  homes); not tried on such a rotary.
- WCB: 7.2.1 is current and older clients keep working. Its channel sync can move the mesh without this board (vendored library
  1.17.1; 1.19.0 added it). Moving to 1.20.x is a job of its own.

### Quick check on the released 4.0.0-beta.3, 2026-12-28: passed

Droid Bench `2026-12-28-uppity-beta3-quick-check`, log `2026-12-28_175558_…`. `VERSION=4.0.0-beta.3 build 4c795972`. Two
raise / turn / home / lower rounds: both homes parked on the leading edge with the switch closed at rest (`rest contact yes`,
wiggle 2 and 4, one park move each), both lowers ended on the bottom switch (`SAFE_LOWER DONE_LIMIT`). No fault, stall or refusal
in the log. Todd looked at the head before each drop. The released build now has motion on the droid.
