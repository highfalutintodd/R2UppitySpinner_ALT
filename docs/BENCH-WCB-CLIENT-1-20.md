# Bench card: WCB_Client 1.20.0 and following a mesh channel move

Droid Bench `2026-12-28-uppity-wcb-library-check`. Build 4.0.0-beta.4-test1, `937dd3ef`, 1,259,171 B (64 %, +25 KB), 255 host tests.

**What changed:** the vendored library went from 1.17.1 to 1.20.0 (one local patch: no flash writes from `update()`, see
`UppityFirmware/libs/WCB_Client/VENDORED.md`). WCB 7.1+ can move the whole mesh to another WiFi channel (`?CHSYNC`, on by default).

- **Follow, live.** The access point is moved with `WiFi.softAP()` on the new channel (`Net::moveAp`), not by a restart as upstream does:
  a restart forgets where the mast and head are. `MeshChannelMover`: three tries, then a restart once nothing is moving.
- **Never lead, never wander.** Rank 255. With the default rank this board would lead any fleet whose WCBs are older than 7.1 (they
  do not take part), miss WCB3 whenever the dome is off, and leave the mesh for 1.5-2 s at a time to look for it, deaf to an E-STOP.
  `MeshStrayWatch` looks only after two minutes without any WCB or controller, with the motors off, then after 5, 15, 30 minutes.
- **Transmit watchdog on:** every 30 s it checks that the WCBs still hear this board; if not, it restarts ESP-NOW and says so.
- `#PMESHMOVE<1-11>` (USB or page only) moves the mesh by hand; it is also how this is tested without WCB 7.1.

## Done over USB by Claude, 2026-12-28 (WCBs on 7.0.1, all three and Sabé on; mast down, no motors)

- Joined: all four online within 11 s of boot. Settings and calibration identical to beta.3.
- `#PMESHMOVE6`, then `#PMESHMOVE1`, twice: radio on the new channel at the switch, `MESHCHAN` saved each time, uptime unbroken, height and
  home kept, no faults. The WCBs stayed on channel 1, as expected of 7.0.1.
- Left on channel 6 for 3.5 minutes: all boards offline at 43-48 s, one search 120 s after the last one went (1.5 s, nobody answered),
  stayed on 6. Moved back: all four online within 10 s.
- `#PMESHMOVE12` refused. Free memory 100.8 KB, unchanged through it.

## Not tested

- **A move made by the WCBs themselves** (needs 7.1 or later): so far only this board's own announcement of one.
- A move while a motor runs. The radio call is made from `loop()`, not the control task; no late ticks in the short runs. 70 late ticks in the
  long one, with the motors off, are what a settings save costs.
- The watchdog's recovery, a phone reconnecting after a move, Sabé's buttons and E-STOP on this library (the Droid Bench job).

## Order for upgrading the WCBs to 7.x

1. Pass the Droid Bench job, so the periscope is on this library.
2. **Before any WCB goes to 7.1+, plan to turn channel sync off on every WCB (`?CHSYNC,OFF`), and leave it off** until Sabé and Roam-A-Dome are
   on WCB_Client 1.19 or later too. On 2026-12-28 Sabé pins 1.9.10 and Roam-A-Dome vendors 1.13.0: if the mesh moved, both would be left
   behind, Sabé's E-STOP with them.
3. Upgrade all WCBs in one sitting (7.2.1 is current; Droid Bench `13-wcb-712-upgrade` was written for 7.1.2). Turn sync off on each as it comes up.
4. Then test a real move: sync on, `?CHSYNC,MOVE,6` on a WCB, and back.

## Results

### Todd's part, 2026-12-28: passed

Log `Droid Bench/logs/2026-12-28_184257_2026-12-28-uppity-wcb-library-check.txt`, all five steps.

- **Sabé's button** (`:PL7:PP100:PP0:PL1`, through WCB1): up and down as always.
- **Sabé's E-STOP during a rise:** `?STOP` from 20 over the mesh, `ESTOP LATCHED (source 4)` 0.7 s into the move, braked in 9 ticks,
  drivers off after 173 ms. Released from Sabé over the mesh; nothing moved until `:PH`.
- **iPhone across a channel move, both ways:** off for a moment (reason 2), back by itself with the same address. On channel 6 he also
  drove the periscope up and down from the page: homed, lowered, no fault.
- Seen: on channel 6, WCB1 and WCB2 showed as online again for a while though they were on channel 1, so close by a strong signal gets
  across channels. Harmless here; it can delay the two-minute stray search on a bench.

### 4.0.0-beta.4 on the droid, 2026-12-28

Build `afb8bb27`, 1,259,275 B, 256 host tests: beta.4-test1 plus two command fixes. Installed over USB by Claude, mast down; settings and
calibration identical, all three WCBs and Sabé online within 14 s. On the board: `&ESTOP,<reason>` over USB latches, `&ESTOP,RESET` and
`#PRESUME` release, `:PM0` answers `RANDOM=off` (sent with the E-STOP latched first, then without). No motion was run on this exact build.
