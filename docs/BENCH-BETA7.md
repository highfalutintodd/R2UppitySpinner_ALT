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

**Superseded the same day, before publishing:** Greg's mesh notes go into beta.7 too, so build `c32eb428` will not be released.

# Second part: Greg's mesh notes (4.0.0-beta.7-test2)

Build `f5a9b786`, 1,274,979 bytes (64 %), 277 host tests, page checked against the simulated board. **On the droid since 2026-12-30; the mesh list is still to check.**
Droid Bench `2026-12-30-uppity-mesh-list`. No motion code changed.

- Setup, WCB Mesh lists every board heard with its name and firmware, whatever `#PMESHQTY` is; `#PSTATUS` has a
  `MESHBOARD=` line each. Boards above the quantity send no heartbeats this board follows, so they go by their
  adverts (one a minute, gone after three quiet minutes).
- Greg's quantity 4 showed WCB2 and WCB3 as missing: the page counted with the new number while the mesh still ran
  on the old one until a restart (his second picture has "takes effect after #PRESTART" and counters that never
  restarted). The page now uses the number the mesh was started with. This board no longer lists itself.
- The search on other channels no longer starts while boards above the quantity are heard.
- `#PMESHNAME` (settings schema 7; an older build keeps running on these settings but forgets the name when it saves).
- The announcement's tags are `dome.periscope &PERI` (`dome.periscope` is in Greg's WDP_DEVICE_ANNOUNCE.md).
  His sequence builder already matches the name "Uppity Spinner", but skips client devices when it picks a port.
- Show button on the password boxes, for what is being typed only.

## Results (test2)

2026-12-30: installed over USB by Claude (build `f5a9b786`), periscope stowed and at rest. `SETTINGS=migrated from schema 6 (288 bytes) to 7`, calibration loaded; `#PCONFIG` identical apart from the version line and the new empty `#PMESHNAME=`. No other board was on the air (none heard for four minutes before the install either), so `#PSTATUS` showed `MESHBOARD=1` to `3` offline. The list with boards in it is still to be seen.

2026-12-30, Todd on the droid (Droid Bench `2026-12-30-uppity-mesh-list`, steps 1-2 passed, step 3 failed): with the quantity at 3 the list had WCB1 'Body', WCB2 'Plate', **WCB3 online with no name**, Roam-A-Dome and Sabé. With the quantity at 1, WCB1, WCB2, 4 and 20 stayed and **WCB3 dropped out**. Cause, read through DroidNet: WCB3 (7.0.1, same octets, channel and password) answers `?WDP,STATUS` with `en=0`, WCB1 with `en=1`. With WDP off it sends heartbeats but no advert, so Sabé and DroidNet do not list it either, and this board saw it only while it was within the quantity. Steps 4-6 not run; the droid was left at `#PMESHQTY1`.

# Third part: a board that sends no advert (4.0.0-beta.7-test3)

1,275,119 bytes (64 %), 278 host tests, page script checked; **not on hardware yet**. No motion code changed.

- A board heard by any frame in the last 50 s is listed and online, whatever the quantity and whether or not it
  advertises (`MeshBoardFacts::heard`, test `mesh_lists_a_board_that_sends_no_advert`). The page says
  "sends no name (WDP is off on it)" for a WCB like that. Within the quantity the heartbeats still decide, and the
  channel search still goes by heartbeats and adverts only.
- Second local patch to the vendored WCB_Client: `heardLately(id)`, a read-only window on `_csHeard()` (VENDORED.md).
- Droid Bench `2026-12-30-uppity-mesh-list-2` (replaces the first): install, the quantity-1 check with WDP still off
  on WCB3, quantity back to 3, WDP on for WCB3 (Todd's call), then the name and Show steps that were not run.

2026-12-30: at Todd's word `?WDP,ON` sent to WCB3 through DroidNet. It learned WCB1, WCB2 and the periscope at once and WCB1's `?WDP,LIST` shows `3 Dome live`. So the no-advert case can no longer be seen on his droid without switching WDP off again: test3's fix for it stays simulator-only. Whether the setting survives a power cycle is a step in the job.

## Results (test3)

2026-12-30, Todd on the droid (Droid Bench `2026-12-30-uppity-mesh-list-2`, every step passed; step 7 skipped
by choice; log `Droid Bench/logs/2026-12-30_133908_2026-12-30-uppity-mesh-list.txt`). Build `033d6e1b` installed over USB
from Droid Bench, periscope stowed.

- Quantity 1 (`wcbs=1/1 online`): all five boards listed and online, WCB1 'Body', WCB2 'Plate', **WCB3 'Dome'**,
  4 'Roam-A-Dome' (fw 2.0.0), 20 'Sabé' (fw 0.47.1-reviewfix). The board above the old quantity now has a name
  because WDP is on.
- `#PMESHQTY3` + `#PRESTART`: `MESH=joined as id 5 (3 WCBs …)`, then `wcbs=3/3 online`, same five boards.
- Dome power-cycled: WCB3 still listed as 'Dome' about two minutes later, so `?WDP,ON` is kept across a power cycle on 7.0.1.
- `#PMESHNAME=Todd Periscope` saved and in use after the restart; Todd kept it (step 7, putting the name back, not run).
  Greg's sequence builder matches the name "Uppity Spinner", so on Todd's droid it will go by the `dome.periscope` tag.
- Show on the Mesh password box shows and hides what is typed (nothing saved).
- Boot prints the vendored library's own `[WCB_Client] WARNING: device_id 5 is above wcb_quantity 3 …` line (USB only,
  since Phase 5): harmless, we call `setIdentity()` and the WCBs learn id 5.
- Not seen on hardware: a board with WDP off listed by heartbeats alone (test3's fix). WCB3 now advertises, so this rests on
  its host test. The motors were not moved in this check (no motion code changed).

**Mesh list check passed.**

# Fourth part: ending a show, and the heartbeat (4.0.0-beta.7-test4)

1,275,571 bytes (64 %), 279 host tests, page checked on the simulated board at phone and desktop width. No motion code changed. Droid Bench `2026-12-30-uppity-stop-stow`.

- Operate, Show: a box "End the show" with **Stop Show** (`/api/stop`, as before: stops where it is) and
  **Stop & Stow** (`:PH`, the same command as Stow Periscope).
- Greg's Claude found that `&PERI,HB` came out of every WCB serial port every 10 s. Confirmed in the WCB source
  (7.0.1 and current): text from the mesh that does not start with `{` goes to every port. `STATE`, `ACK`, `HELLO`
  and the fault fallback were broadcast too.
- Fix: every `&PERI` line goes to the controller (id 20) only, and only while it is online. With no controller
  nothing is sent; a heartbeat stays due and goes within a second of it appearing, and a standing fault is told then.
- JSON (Greg's first suggestion) was not used: Sabé 0.47 parses the text lines for her dashboard, and needs one heard
  within 30 s to claim the release of the periscope's E-STOP on her reset. She does not care whether a line was
  broadcast or sent to her, so she needs no change.
- Greg's NaviCore is id 20 on his droid, so it gets the lines instead of the WCBs. It ignores them unless one of its
  serial ports was opted in to broadcasts (none is by default).

**Installed 2026-12-30** over USB (build `50d04280`), periscope at rest, settings identical to test3. With no WCB or
controller on the mesh it reports `controller=not seen hb=0 lastHb=never`, as intended.

**Bench-passed 2026-12-30** on Todd's droid (log `2026-12-30_151829_2026-12-30-uppity-stop-stow.txt`):

- Mesh: 3/3 WCBs and the controller online, `hb=3`, no send failures; Todd saw Sabé's Periscope box filled in.
- Sabé's E-STOP latched the periscope over the mesh; her reset released it.
- Stop Show ended the show (`STOP=web`). Stop & Stow ended the next one, homed with the switch closed and lowered to
  the bottom switch (`SAFE_LOWER DONE_LIMIT`). 3 of 3 homes in the log had the switch closed.
- WCB1's serial output, read through DroidNet: over four minutes with test4 on the mesh, Sabé's and Roam-A-Dome's
  lines throughout and no `&PERI` line. WCB2 was heard clean too (second listen, below); WCB3 was not listened to.

**Listened through DroidNet 2026-12-30** (WCB1's USB, the only WCB on a Booster; WCB1 echoes mesh broadcasts to USB,
so a broadcast `&PERI` would show there): the periscope is on the mesh (`[WDP] learned WCB5 Todd Periscope`, FW
`4.0.0-beta.7-test4`), and in the latest ~110 s window `&RAD,HB` every 10 s and `&SABE,HB` every 30 s came through but
no `&PERI` line at all (11 heartbeats would have shown at the old 10 s rate); none in the earlier boot window either.
WCB2 and WCB3 ports were not listened to directly (no Booster on their USB); a broadcast reaches all three alike.

**Second listen, 15:24 the same day**, through DroidNet's serial stream (`/api/serial/ws`, which replays each port
since boot): WCB1's USB on droidnet-body (225 lines, ~90 min since the WCB booted) and WCB2's USB on droidnet-plate
(104 lines, the same span; WCB2 does have a Booster, the note above is wrong). No `&PERI,` data line on either; the
only mentions are WCB discovery (`[WDP] learned WCB5 Todd Periscope`, the `&PERI` capability tag). The periscope's
own serial port on WCB2 (S2) cannot be heard from USB, but a mesh broadcast reaches every port alike, and none was seen.

**4.0.0-beta.7 prepared 2026-12-30:** test4's code with the version string changed (commit `74f0e68`, build `200f3edd`,
1,275,571 bytes, 279 host tests, compiled clean). Release files made by `tools/release.sh`, checksums verified. This exact
build has not run on hardware; Todd installs it from the page once it is published (Droid Bench
`2026-12-30-uppity-beta7-release`, step 2).

4.0.0-beta.7 **published 2026-12-30**: `claude/random-seconds` pushed, `origin/v4` at `6e96fe5`, annotated tag `v4.0.0-beta.7` on `74f0e68`, GitHub pre-release (v3.6.0 stays Latest), `firmware` branch at `034cf2f`; the downloads and the update-check address verified against the Desktop files.

**On Todd's droid from the page 2026-12-30 15:32** (Droid Bench `2026-12-30-uppity-beta7-release`, all steps done):
"Check for an update" installed it; `VERSION=4.0.0-beta.7 build 200f3edd`, settings came through (`#PSOFTHOME=1`,
`#PHOMEOFFSET=-7`). A 20 s show on the released build (`:PMG,20S`): `RANDOM=on level=0 (gentle) for 20 s`, then
`RANDOM=off (time is up)` and `SAFE_LOWER DONE_LIMIT` at t=67.9 s, so it homed and stowed by itself. Todd told Greg
the same day (no answer noted yet).
