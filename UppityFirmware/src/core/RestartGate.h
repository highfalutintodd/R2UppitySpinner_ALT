#pragma once
#include "Units.h"
// When a requested restart may go ahead (Console::update). It waits for the board to be idle: no
// job, the drivers off, every save landed. The backstop for a board that never gets there (a save
// that keeps failing) is kRestartLateMs, but never with a job running: a restart then would stop a
// motor mid-move and lose where the mast and the head are. A typed #PRESTART is refused while
// anything moves; the mesh's channel move asks for one without that check, and a spin or a
// calibration outlasts the backstop (code review 2026-12: it restarted after 5 s regardless).
namespace uppity {

constexpr Ms kRestartSettleMs = 300;
constexpr Ms kRestartLateMs = 5000;

enum class RestartGo : uint8_t { Wait, Now, NowLate };

inline RestartGo restartGate(bool jobActive, bool driversOn, bool savePending, Ms waitedMs) {
    if (waitedMs <= kRestartSettleMs || jobActive) return RestartGo::Wait;
    if (!driversOn && !savePending) return RestartGo::Now;
    return waitedMs > kRestartLateMs ? RestartGo::NowLate : RestartGo::Wait;
}

} // namespace uppity
