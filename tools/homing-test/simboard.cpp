// A stand-in board for homing_test.py: the real firmware core driving the simulated periscope in
// real time, speaking the board's serial text on stdin/stdout. Checks the tool, not the droid.
//   c++ -std=c++17 -I../../UppityFirmware/test/native -o simboard simboard.cpp ../../UppityFirmware/src/core/MotionSupervisor.cpp
#include "../../UppityFirmware/test/native/test_command.cpp"
#include "../../UppityFirmware/src/core/EventFormat.h"
#include <chrono>
#include <fcntl.h>
#include <string>
#include <thread>
#include <unistd.h>
int main(int argc, char** argv) {
    double fast = argc > 1 ? atof(argv[1]) : 1;
    MotionConfig c = gregConfig(false); c.rotary.homeOffsetTicks = -3; c.rotary.parkOnLeadingEdge = true;
    // Todd's play and a head that runs on through it by a different amount each time; the old dance at -3 is
    // usually centered and sometimes not, as on Todd's droid, and the new one has to be lined up.
    const double centre = 0; unsigned rs = argc > 2 ? atoi(argv[2]) : 7;
    c.safeSpinTicks = 350; CmdRig r(c); r.g.watchSafe = 350; if (argc > 3) r.g.hal.lifter.setPosition(atof(argv[3]));
    fcntl(0, F_SETFL, O_NONBLOCK); setvbuf(stdout, nullptr, _IOLBF, 0);
    const double fr[] = {0.02, 0.015, 0.01, 0.0067, 0.005};
    auto head = [&] { sim::RotaryParams p; p.backlashTicks = 12; p.chatterP = 0; p.halfWidthRest = 20; p.halfWidthMoving = 21; p.tauBrakeMs = 8; p.deadPulseMs = 25; rs = rs * 1103515245u + 12345u; p.headFriction = fr[(rs >> 16) % 5]; r.g.hal.rotary.setParams(p); };
    head(); size_t ev = 0, tx = 0;  std::string in; char b[256];
    auto t0 = std::chrono::steady_clock::now();
    for (long ms = 0;; ++ms) {
        ssize_t n = read(0, b, sizeof b); if (n == 0) break; if (n > 0) in.append(b, n);
        size_t e; while ((e = in.find('\n')) != std::string::npos) {
            std::string l = in.substr(0, e); in.erase(0, e + 1); Snapshot s = r.g.snap();
            if (l == ":PX") r.g.estop.trip(EstopLatch::Source::SerialUsb, r.g.hal.nowMs());
            else if (l == "#PRESUME") printf("%s\n", r.g.estop.release(r.g.hal.nowMs()) ? "ESTOP=released" : "ESTOP=not_latched");
            else if (l == "#PSTATUS") printf("VERSION=SIMULATED (not a droid)\n");
            else if (l == "#PCONFIG") printf("#PSAFESPIN=886\n#PHOMEOFFSET=-3\n#PSOFTHOME=%d\n", c.rotary.softHome);
            else if (int v; sscanf(l.c_str(), "#PSOFTHOME%d", &v) == 1) { c.rotary.softHome = v; r.g.sup.setConfig(c); printf("#PSOFTHOME=%d (saved)\n", v); }
            else if (l == "#PSTATE") printf("STATE=%s lifter=%ld\nLIMITS=top:%d bot:%d home:%d faults=0x%lx estop=%d(x)\nJOB=\nSEQ=%s random=off\n", stateName((int)s.state), (long)s.lifterTicks, s.topLimit, s.bottomLimit, s.homeSwitch, (unsigned long)s.faults, s.estop, r.seq.active() ? "running" : "idle");
            else r.line(l.c_str());
        }
        if (argc > 4 && ms == atol(argv[4])) r.g.hal.lifter.setPosition(300);      // the mast slips down on its own
        r.step();
        for (; ev < r.g.log.size(); ++ev) { char t[240]; formatEvent(r.g.log[ev], t, sizeof t); puts(t);
            if (strstr(t, "HOME DONE")) { const auto& p = r.g.hal.rotary.params(); printf("SIM head is %+.1f ticks from center\n", std::remainder(r.g.hal.rotary.position() - p.camCentreTicks - centre, p.ticksPerRev)); head(); } }
        for (; tx < r.out.lines.size(); ++tx) puts(r.out.lines[tx].c_str());
        if (r.g.rotaryBelowSafe || r.g.turnedBelowSafe) { puts("SIM UNSAFE: turned below the safe height, INVALID"); r.g.rotaryBelowSafe = r.g.turnedBelowSafe = 0; }
        std::this_thread::sleep_until(t0 + std::chrono::microseconds((long)(ms * 1000 / fast)));
    }
}
