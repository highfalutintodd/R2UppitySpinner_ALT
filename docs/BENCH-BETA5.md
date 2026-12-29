# Bench: 4.0.0-beta.5-test2 (Greg's notes on beta.4, 2026-12-29)

Build `85e16b1e`, 1,272,283 B (64 %), 266 host tests. Installed on Todd's droid over USB 2026-12-29,
settings identical before and after; the new commands' refusals checked over USB, nothing moved.
The page was exercised against the simulated board only. Todd's steps are the Droid Bench job
`2026-12-29-uppity-beta5-greg-notes`.

1. The page on a phone: logo, labels, "Your settings now" (travel 1138, safe-spin 886, rotary 1185).
2. Stow Periscope, from the top with the head turned 90 degrees.
3. A 2-minute gentle show: counts down, finishes its last move, stows the periscope.
4. Safe-spin height, measured again from Tuning: lowered only to about 1036 (three 3 % steps), well above the
   886 measured with the dome on, stored there (about 1070, which is higher and so safer), then 886 back.
5. Check for an update: on the board's own WiFi it must explain itself. The install half cannot be tested
   until a release sits on the `firmware` branch.

## Results

2026-12-29, build `85e16b1e`, all steps marked as worked by Todd:

- `http://uppity.local` opens the page on the board's own WiFi with the mesh on. It is now given first
  everywhere, with 192.168.4.1 as the fallback (the redirect keeps the number: not every phone knows `.local`).
- Stow from the top with the head turned: home parked, bottom switch reached.
- Safe-spin measurement: four 3 % steps (each came to rest 30-33 ticks down for 34 asked), 1051 stored
  (1017 + 34), raised and homed, 886 put back. No clamp, stall or fault.
- Two-minute show: Todd ran it himself before opening the monitor and confirmed it worked fine, so its end
  (`RANDOM=off (time is up)`) is not in the log.
- Update check: marked as worked by Todd (the messages only; there was nothing to download yet).
- Mesh during the run: 3 of 3 WCBs and Sabe online. The board had counted 6 E-STOP presses from the page
  before the monitor was opened.

4.0.0-beta.5 = that build plus the address texts and the version. Published 2026-12-29.

**Update from GitHub, same day: passed.** From test2, on Todd's phone: "Check for an update" fetched beta.5 from
the real `firmware` branch, Install wrote it from the board's own WiFi, build `75e6eb34` came up, and one stow
from the top with the head turned reached the bottom switch.
