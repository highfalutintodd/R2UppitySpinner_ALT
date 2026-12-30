# WCB_Client, vendored

Greg Hulette's WCB_Client (MIT, https://github.com/greghulette/WCBClient), copied from commit
`499fe6a` (2026-10-23, 1.20.0). Before 2026-12-28 this was 1.17.1 (`534a6c9`).

**Two local patches**, marked `UPPITY PATCH`. In `src/WCB_Client.h`: `heardLately(id)`, a read-only public
window on `_csHeard()`, so the board list can show a WCB that is on the air above the quantity with WDP off
(Todd's WCB3, 2026-12-30: heartbeats but no adverts). In `src/WCB_Client.cpp`: `_csSaveNeverMiss()` returns at once.
Upstream it writes a small set to flash from `update()` whenever a temporary device first shows up, motors on
or off; on this board only `Persist` writes flash, and only with the motors off. Re-apply it on every update,
and look for new `Preferences` writes (`grep -n "Preferences" src/WCB_Client.cpp`): the learned-peer ones are
reached only with auto-join on, which `Mesh.cpp` turns off.

Only `src/`, `library.properties`, `LICENSE`, `README.md` and `keywords.txt` are copied; the
examples and the upstream design notes are left out. The `uppity` profile in `../../sketch.yaml`
builds against this folder (`- dir: libs/WCB_Client`), so every build uses exactly this code.

To update: copy the same files from a newer commit, note it here, rebuild, and re-run the mesh
part of the bench procedure (docs/BENCH-PHASE5.md).
