// Code review 2026-12 (before 4.0.0): each test fails on the code as it was.
#include "rig.h"
#include "../../src/core/Settings.h"
#include "../../src/core/RestartGate.h"
#include <string>
using namespace uppity;
using namespace uppity::rig;

// A head that catches during the home's last move (to the #PHOMEOFFSET spot) used to end the home as
// DONE: no stall fault, the home counted as fresh, and ":PH" lowered the mast on it.
TEST(review2_a_head_that_stalls_in_the_offset_move_is_not_a_home) {
    for (int phase : {12, 8, 13}) for (int off : {-20, 20, -3}) {
        MotionConfig c = gregConfig(false); c.rotary.homeOffsetTicks = static_cast<int16_t>(off);
        Rig g(c); g.hal.rotary.setParams([]{ sim::RotaryParams p; p.chatterP = 0; p.halfWidthRest = 20; p.halfWidthMoving = 21; p.tauBrakeMs = 8; return p; }());
        g.hal.lifter.setPosition(450); g.setRotaryAngleFromCentre(200); g.boot();
        g.req(JobKind::SafeLower); bool jammed = false; int n = 0;
        for (int i = 0; i < 60000; ++i) {
            g.stepOnce(); const Event* p = g.last(Ev::Phase);
            if (!jammed && p && p->a == (int)JobKind::RotaryHome && p->b == phase && ++n == 3) { g.hal.rotary.setJammed(true); jammed = true; }
            if (i > 100 && g.sup.activeJob() == JobKind::None && g.queue.size() == 0) break;
        }
        if (!jammed) continue;                                       // this offset never reached that phase
        // a jam after the head has already arrived (it was at rest on its mark) stalls nothing
        bool stalled = g.sup.faults().has(F_RotaryStall);
        if (!stalled) { CHECK(absl(g.snap().rotaryTicks - off) <= 3); continue; }
        CHECK(!g.snap().bottomLimit); CHECK(g.hal.lifter.position() > 440);          // the mast stayed up
        CHECK(g.snap().lastReason == static_cast<uint8_t>(Reason::HomeFailed));
        CHECK(g.snap().homeConf != HomeConfidence::Latched);                           // no home was taken from it (resting on the switch may still read SWITCH_LIVE)
        g.hal.rotary.setJammed(false);
        g.req(JobKind::SafeLower); g.runUntilIdle(60000);                              // freed: it homes again, then lowers
        CHECK(g.snap().bottomLimit);
    }
}

TEST(review2_the_stall_is_actually_met_in_the_offset_move) {
    // the test above skips cases that never stall; this one must
    MotionConfig c = gregConfig(false); c.rotary.homeOffsetTicks = 20;
    Rig g(c); g.hal.rotary.setParams([]{ sim::RotaryParams p; p.chatterP = 0; p.halfWidthRest = 20; p.halfWidthMoving = 21; p.tauBrakeMs = 8; return p; }());
    g.hal.lifter.setPosition(450); g.setRotaryAngleFromCentre(200); g.boot();
    g.req(JobKind::RotaryHome); bool jammed = false; int n = 0;
    for (int i = 0; i < 60000; ++i) {
        g.stepOnce(); const Event* p = g.last(Ev::Phase);
        if (!jammed && p && p->a == (int)JobKind::RotaryHome && p->b == 8 && ++n == 3) { g.hal.rotary.setJammed(true); jammed = true; }
        if (i > 100 && g.sup.activeJob() == JobKind::None && g.queue.size() == 0) break;
    }
    CHECK(jammed);
    CHECK(g.snap().lastResult == JobResult::Stalled);
    CHECK(g.sup.faults().has(F_RotaryStall));
}

// The mesh's channel move asks for a restart without the "nothing is moving" check a typed #PRESTART
// gets, and the 5 s backstop used to fire with a spin or a calibration still running.
TEST(review2_a_restart_never_goes_ahead_with_a_job_running) {
    CHECK(restartGate(false, false, false, 100) == RestartGo::Wait);       // the answer line gets out first
    CHECK(restartGate(false, false, false, 301) == RestartGo::Now);
    CHECK(restartGate(true, true, false, 301) == RestartGo::Wait);
    CHECK(restartGate(true, true, false, 600000) == RestartGo::Wait);      // a spin, a calibration: as long as it takes
    CHECK(restartGate(false, true, false, 3000) == RestartGo::Wait);       // drivers still on after the move
    CHECK(restartGate(false, false, true, 3000) == RestartGo::Wait);       // a save still to land
    CHECK(restartGate(false, false, true, 5001) == RestartGo::NowLate);    // a save that never lands does not block for ever
    CHECK(restartGate(false, true, false, 5001) == RestartGo::NowLate);
}

// "#PAPPASS=<40 characters>" was cut to 32 and saved: the password the builder typed no longer worked.
TEST(review2_a_text_setting_that_does_not_fit_is_refused_whole) {
    const StringKey* ap = findStringKey("APPASS", 6); const StringKey* ssid = findStringKey("SSID", 4); const StringKey* pass = findStringKey("PASS", 4);
    CHECK(ap && ssid && pass);
    CHECK(acceptStringValue(*ap, std::string(32, 'a').c_str())); CHECK(!acceptStringValue(*ap, std::string(33, 'a').c_str()));
    CHECK(acceptStringValue(*ssid, std::string(32, 's').c_str())); CHECK(!acceptStringValue(*ssid, std::string(33, 's').c_str()));
    CHECK(acceptStringValue(*pass, std::string(64, 'p').c_str())); CHECK(!acceptStringValue(*pass, std::string(65, 'p').c_str()));
    CHECK(acceptStringValue(*ssid, "")); CHECK(acceptStringValue(*pass, ""));
    for (int i = 0; i < kStringKeyCount; ++i) CHECK(std::string(stringValueRule(kStringKeys[i])) != "not accepted");   // every refusal says why
}
