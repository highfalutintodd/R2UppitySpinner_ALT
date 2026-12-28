#include "rig.h"
using namespace uppity;
using namespace uppity::rig;
using namespace uppity::sim;

// Lifter parked at the top (Known, above safe height), rotary enabled, no reference yet.
static Rig* upRig(bool small = false) {
    Rig* g = new Rig(gregConfig(false));
    if (small) { g->hal.rotary.setParams(smallRotary()); MotionConfig c = gregConfig(false); c.rotary.ticksPerRev = 250.f; g->sup.setConfig(c); }
    g->hal.lifter.setPosition(450);
    return g;
}

// ---------------------------------------------------------------- homing

TEST(home_finds_edge_from_every_start_angle_both_fixtures) {
    for (int fixture = 0; fixture < 2; ++fixture) {
        double tpr = fixture ? 250.0 : 1184.6;
        for (int k = 0; k < 13; ++k) {
            Rig* g = upRig(fixture == 1);
            double frac = k / 12.0;                                   // 0 .. 360 degrees incl. on-switch
            g->setRotaryAngleFromCentre(frac * tpr);
            g->boot();
            g->req(JobKind::RotaryHome);
            g->runUntilIdle(120000);
            bool done = g->snap().lastResult == JobResult::Done;
            CHECK(done);
            CHECK(g->sup.rotary().confidence == HomeConfidence::Latched || g->sup.rotary().confidence == HomeConfidence::SwitchLive);
            Ticks err = g->homeErrorTicks();
            CHECK(absl(err) <= (fixture ? 3 : 8));
            if (!done || absl(err) > (fixture ? 3 : 8)) std::printf("   fixture=%d k=%d result=%d reason=%d err=%ld swept=%ld\n", fixture, k, (int)g->snap().lastResult, (int)g->snap().lastReason, (long)err, (long)g->sup.lastHome().swept);
            delete g;
        }
    }
}

TEST(home_search_bound_is_distance_not_time) {
    Rig* g = upRig(true);
    g->hal.rotary.setSwitchDisconnected(true);
    g->boot();
    Ms t0 = g->hal.nowMs();
    g->req(JobKind::RotaryHome);
    g->runUntilIdle(120000);
    CHECK(g->snap().lastResult == JobResult::Failed);
    CHECK(g->snap().lastReason == static_cast<uint8_t>(Reason::NoEdge));
    const Event* e = g->last(Ev::JobEnd);
    CHECK(e != nullptr);
    CHECK(g->sup.lastHome().swept == 0);                               // no home was recorded
    CHECK(elapsed(g->hal.nowMs(), t0) < 50000u);                      // both sweeps done well inside the backstop
    // it swept at least 1.25 rev in each direction: the head travelled ~2.5 rev in total
    CHECK(g->hal.rotary.travelled() > 2.4 * 250.0);
    CHECK(g->hal.rotary.travelled() < 3.2 * 250.0);
    delete g;
}

TEST(home_zero_is_centred_for_both_approach_directions) {
    Rig* g = upRig();
    g->setRotaryAngleFromCentre(-60); g->boot();
    g->req(JobKind::RotaryHome); g->runUntilIdle(120000);
    CHECK(g->snap().lastResult == JobResult::Done);
    Ticks e1 = g->homeErrorTicks();
    // second home from the other side; pass 1 exists now (referenced) and always sweeps the same way
    g->setRotaryAngleFromCentre(+60); g->runMs(5);
    g->req(JobKind::RotaryHome); g->runUntilIdle(120000);
    CHECK(g->snap().lastResult == JobResult::Done);
    Ticks e2 = g->homeErrorTicks();
    CHECK(absl(e1) <= 8); CHECK(absl(e2) <= 8);
    CHECK(absl(e1 - e2) <= 4);
    delete g;
}

TEST(failed_home_never_rezeroes) {
    Rig* g = upRig();
    g->setRotaryAngleFromCentre(200); g->boot();
    g->hal.setEncoder(Axis::Rotary, 500);                             // some frame
    g->runMs(2);
    Ticks before = g->snap().rotaryTicks - g->hal.rotary.encoder();
    g->hal.rotary.setSwitchDisconnected(true);
    g->req(JobKind::RotaryHome); g->runUntilIdle(120000);
    CHECK(g->snap().lastResult == JobResult::Failed);
    Ticks after = g->snap().rotaryTicks - g->hal.rotary.encoder();
    CHECK_EQ(before, after);
    CHECK(g->sup.rotary().confidence != HomeConfidence::Latched);
    delete g;
}

TEST(rest_contact_corrects_a_wrong_frame_loudly) {
    Rig* g = upRig();
    g->setRotaryAngleFromCentre(100); g->boot();
    g->req(JobKind::RotaryHome); g->runUntilIdle(120000);
    CHECK(g->snap().lastResult == JobResult::Done);
    // homing now ends resting on the switch, so lift the head off it first (the frame stays LATCHED)
    g->setRotaryAngleFromCentre(40); g->runMs(500);
    CHECK(g->sup.rotary().confidence == HomeConfidence::Latched);
    int base = g->count(Ev::HomeFrameCorrected);
    // corrupt the frame by 130 ticks (~40 degrees), then park the head on the switch
    g->hal.setEncoder(Axis::Rotary, g->snap().rotaryTicks + 130); g->runMs(2);
    CHECK(g->count(Ev::HomeFrameCorrected) == base);
    g->setRotaryAngleFromCentre(0.5); g->runMs(600);
    CHECK(g->count(Ev::HomeFrameCorrected) == base + 1);
    CHECK(absl(g->snap().rotaryTicks) <= 2);
    CHECK(g->sup.rotary().confidence == HomeConfidence::SwitchLive);
    delete g;
}

TEST(resting_open_read_does_not_block_descent) {
    Rig* g = upRig();
    g->setRotaryAngleFromCentre(150); g->boot();
    g->req(JobKind::RotaryHome); g->runUntilIdle(120000);
    CHECK(g->snap().lastResult == JobResult::Done);
    g->setRotaryAngleFromCentre(5.0); g->runMs(500);                // in the band, open at rest (held past the 400 ms rest filter)
    CHECK(!g->snap().homeSwitch);
    CHECK(g->sup.rotary().confidence == HomeConfidence::Latched);
    g->seek(0, 700); g->runUntilIdle(30000);
    CHECK(g->snap().lastResult == JobResult::DoneLimit || g->snap().lastResult == JobResult::DoneTarget);
    CHECK(g->snap().lifterTicks <= 5);
    CHECK_EQ(g->count(Ev::SeekClamped), 0);
    delete g;
}

// ---------------------------------------------------------------- absolute / relative

TEST(absolute_move_lands_within_tolerance_and_takes_shortest_path) {
    Rig* g = upRig();
    g->setRotaryAngleFromCentre(0.5); g->boot();                     // SwitchLive at boot: referenced
    CHECK(g->sup.rotary().confidence == HomeConfidence::SwitchLive);
    g->req(JobKind::RotaryAbsolute, 90, 500, 0); g->runUntilIdle(60000);
    CHECK(g->snap().lastResult == JobResult::DoneTarget || g->snap().lastResult == JobResult::Done);
    CHECK(circularDistance(g->snap().rotaryDeg, 90) <= 6);
    double p1 = g->hal.rotary.position();
    g->req(JobKind::RotaryAbsolute, 350, 500, 0); g->runUntilIdle(60000);   // shortest path: -100 deg, not +260
    CHECK(circularDistance(g->snap().rotaryDeg, 350) <= 6);
    CHECK(g->hal.rotary.position() < p1);
    delete g;
}

TEST(pd_720_and_minus_720_rotate_two_full_revolutions_and_speed_is_honoured) {
    Rig* g = upRig();
    g->setRotaryAngleFromCentre(0.5); g->boot();
    double p0 = g->hal.rotary.position();
    Ms t0 = g->hal.nowMs();
    g->req(JobKind::RotaryRelative, 720, 500, 0); g->runUntilIdle(120000);
    Ms slow = elapsed(g->hal.nowMs(), t0);
    CHECK(g->snap().lastResult == JobResult::DoneTarget || g->snap().lastResult == JobResult::Done);
    CHECK(std::fabs((g->hal.rotary.position() - p0) - 2 * 1184.6) < 40);
    t0 = g->hal.nowMs();
    g->req(JobKind::RotaryRelative, -720, 900, 0); g->runUntilIdle(120000);
    Ms fast = elapsed(g->hal.nowMs(), t0);
    CHECK(std::fabs(g->hal.rotary.position() - p0) < 60);
    CHECK(fast < slow);
    CHECK(circularDistance(g->snap().rotaryDeg, 0) <= 12);           // frame still valid after 4 revs (two 5-degree landings)
    delete g;
}

TEST(absolute_on_unreferenced_head_homes_first) {
    Rig* g = upRig();
    g->setRotaryAngleFromCentre(400); g->boot();
    CHECK(g->sup.rotary().confidence == HomeConfidence::Unknown);
    g->req(JobKind::RotaryAbsolute, 180, 500, 0); g->runUntilIdle(120000);
    int homes = 0, abs = 0;
    for (auto& e : g->log) if (e.code == Ev::JobStart) { if (e.a == (int)JobKind::RotaryHome) ++homes; if (e.a == (int)JobKind::RotaryAbsolute) ++abs; }
    CHECK_EQ(homes, 1); CHECK_EQ(abs, 1);
    CHECK(g->sup.rotary().confidence == HomeConfidence::Latched);
    CHECK(circularDistance(g->snap().rotaryDeg, 180) <= 6);
    delete g;
}

TEST(rotary_request_below_safe_height_auto_raises_then_rotates) {
    Rig g(gregConfig(false)); g.hal.lifter.setPosition(100); g.hal.rotary.setPosition(g.hal.rotary.params().camCentreTicks); g.boot();
    g.seek(450, 0, true); g.runUntilIdle(20000);                     // reference the lifter
    g.seek(100, 700); g.runUntilIdle(20000);
    CHECK(g.snap().lifterTicks < 225);
    g.req(JobKind::RotaryRelative, 90, 500, 0); g.runUntilIdle(120000);
    int raises = 0; for (auto& e : g.log) if (e.code == Ev::JobStart && e.a == (int)JobKind::LifterSeek && e.b == 450) ++raises;
    CHECK_EQ(raises, 2);                                              // the explicit one plus the auto-raise
    CHECK_EQ(g.snap().lifterTicks, 450);
    CHECK(g.snap().lastResult == JobResult::DoneTarget || g.snap().lastResult == JobResult::Done);
    CHECK_EQ(g.count(Ev::Refused), 0);
}

// ---------------------------------------------------------------- spin / jog

TEST(spin_runs_until_preempted_and_stalls_when_jammed) {
    Rig* g = upRig(); g->boot();
    g->req(JobKind::RotarySpin, 500); g->runMs(1500);
    CHECK(g->sup.activeJob() == JobKind::RotarySpin);
    double p = g->hal.rotary.position(); CHECK(p > 100);
    g->req(JobKind::RotarySpin, -500); g->runMs(50);                  // pre-empts the first spin
    CHECK(g->sup.activeJob() == JobKind::RotarySpin);
    g->runMs(1500);
    CHECK(g->hal.rotary.position() < p);
    g->hal.rotary.setJammed(true); g->runMs(1000);
    CHECK(g->sup.activeJob() == JobKind::None);
    CHECK(g->snap().lastResult == JobResult::Stalled);
    delete g;
}

TEST(jog_floors_at_12_percent_and_needs_override_below_safe_height) {
    Rig g(gregConfig(false)); g.hal.lifter.setPosition(100); g.hal.rotary.setPosition(500); g.boot();
    g.seek(450, 0, true); g.runUntilIdle(20000);
    g.req(JobKind::RotaryHome); g.runUntilIdle(60000);                // home, so the descent below the safe height is allowed
    g.seek(100, 700); g.runUntilIdle(20000);                          // (a turned head now stops above it: Phase 5 Part A)
    CHECK(g.snap().lifterTicks < 225);
    g.queue.jogKeepalive(g.hal.nowMs());
    g.req(JobKind::RotaryJog, 50); g.runMs(20);
    const Event* e = g.last(Ev::Refused); CHECK(e != nullptr); if (e) CHECK_EQ(e->b, (int)Reason::BelowSafeHeight);
    g.queue.setOverride(g.hal.nowMs() + CommandQueue::kOverrideMs);
    g.queue.jogKeepalive(g.hal.nowMs());
    g.req(JobKind::RotaryJog, 50); g.runMs(30);
    CHECK(g.sup.activeJob() == JobKind::RotaryJog);
    CHECK_EQ(g.hal.command(Axis::Rotary).duty, 120);                  // floored at 12 %
    g.runMs(1000);                                                    // 12 % does not turn this rotor: since 2026-10-03 the
    CHECK(g.sup.activeJob() == JobKind::None);                        // jog stops itself instead of pushing for the whole lease
    CHECK(g.snap().lastResult == JobResult::Stalled);
    g.queue.jogKeepalive(g.hal.nowMs());                              // at a power that turns it, the lease ends it
    g.req(JobKind::RotaryJog, 500); g.runMs(1500);
    CHECK(g.sup.activeJob() == JobKind::RotaryJog);
    g.runMs(1000);
    CHECK(g.sup.activeJob() == JobKind::None);
    CHECK(g.snap().lastReason == (uint8_t)Reason::LeaseExpired);
}

// ---------------------------------------------------------------- characterisation

TEST(characterise_measures_ticks_per_rev_and_writes_back_when_confident) {
    Rig* g = upRig();
    MotionConfig c = gregConfig(false); c.rotary.ticksPerRev = 1191.f; c.rotary.confident = false;   // the stale v3 number
    g->sup.setConfig(c);
    g->setRotaryAngleFromCentre(300); g->boot();
    g->req(JobKind::RotaryCharacterise, 3); g->runUntilIdle(120000);
    CHECK(g->snap().lastResult == JobResult::Done);
    const CharacteriseResult& r = g->sup.lastCharacterisation();
    CHECK_EQ(r.revs, 3);
    CHECK_EQ(r.detections, 4);
    CHECK(r.closures > r.detections);                                 // chatter counted, not mistaken for revolutions
    CHECK(std::fabs(r.meanTpr - 1184.6f) < 6.f);
    CHECK(r.spreadPct < 2.f);
    CHECK(r.confident);
    CHECK(std::fabs(g->sup.config().rotary.ticksPerRev - 1184.6f) < 6.f);
    CHECK(g->sup.takeCharacterisationUpdated());
    CHECK(g->sup.rotary().confidence == HomeConfidence::Latched);
    CHECK(absl(g->homeErrorTicks()) <= 8);
    delete g;
}

TEST(characterise_from_home_does_not_count_the_switch_it_starts_on) {
    // Commissioning 2026-10-04 started parked on the switch: the first "revolution" ran from the park
    // spot to the next leading edge (1179), and 1179 + 1185 + 1185 stored 1183.0 for a 1185.5 rotary.
    for (double off : {-1.0, 0.0}) {
        Rig* g = upRig();
        MotionConfig c = gregConfig(false); c.rotary.ticksPerRev = 1191.f; c.rotary.confident = false;
        g->sup.setConfig(c);
        g->setRotaryAngleFromCentre(off); g->boot();
        CHECK(g->hal.rotary.homeSwitch());                                  // parked on the switch
        g->req(JobKind::RotaryCharacterise, 3); g->runUntilIdle(120000);
        CHECK(g->snap().lastResult == JobResult::Done);
        const CharacteriseResult& r = g->sup.lastCharacterisation();
        CHECK_EQ(r.revs, 3); CHECK_EQ(r.detections, 4);
        CHECK(std::fabs(r.meanTpr - 1184.6f) < 1.5f);
        CHECK(r.minTpr > 1182.f);                                           // no short first revolution
        delete g;
    }
}

TEST(operator_rotary_test_parks_the_head_at_home_afterwards) {
    // Re-test 3 (2026-10-04): #PROTARYTEST stopped just past the switch, about 11 degrees off home,
    // so the head counted as turned. The operator's test (c bit 8) now homes when it is done.
    Rig* g = upRig();
    g->setRotaryAngleFromCentre(0); g->boot();
    g->req(JobKind::RotaryCharacterise, 3, 0, 8); g->runUntilIdle(120000); g->runMs(5);
    CHECK(g->snap().lastResult == JobResult::Done);
    CHECK(std::fabs(g->sup.lastCharacterisation().meanTpr - 1184.6f) < 1.5f);
    const Event* s = g->last(Ev::JobStart); CHECK(s && s->a == (int32_t)JobKind::RotaryHome);
    CHECK(absl(g->homeErrorTicks()) <= 8);
    CHECK(!g->sup.alignmentSuspect());
    g->seek(0, 650, true); g->runUntilIdle(20000);                        // and the mast may go down without a clamp
    CHECK(g->snap().lastResult == JobResult::DoneLimit);
    CHECK_EQ(g->count(Ev::SeekClamped), 0);
    delete g;
}

TEST(characterise_reports_no_switch_and_writes_nothing) {
    Rig* g = upRig();
    g->hal.rotary.setSwitchDisconnected(true); g->boot();
    g->req(JobKind::RotaryCharacterise, 2); g->runUntilIdle(120000);
    CHECK(g->snap().lastResult == JobResult::Failed);
    CHECK(g->snap().lastReason == (uint8_t)Reason::NoEdge);
    CHECK(!g->sup.takeCharacterisationUpdated());
    CHECK(std::fabs(g->sup.config().rotary.ticksPerRev - 1184.6f) < 0.01f);
    delete g;
}

TEST(home_parks_repeatably_on_the_leading_edge_with_drive_play) {
    // Todd's rotary (2026-09-20): play at the motor shaft. The park must land on the same spot
    // from either approach: the first closure met while creeping in along the sweep direction.
    double parked[2] = {0, 0}; int k = 0;
    for (int dir = -1; dir <= 1; dir += 2) {
        Rig g(gregConfig(false));
        g.hal.rotary.setParams([]{ sim::RotaryParams p; p.backlashTicks = 8.0; p.chatterP = 0.0; return p; }());
        g.hal.lifter.setPosition(450); g.hal.rotary.setPosition(g.hal.rotary.params().camCentreTicks + dir * 300); g.boot();
        g.req(JobKind::RotaryHome); g.runUntilIdle(40000);
        CHECK(g.snap().lastResult == JobResult::Done);
        CHECK(g.hal.rotary.distToCentre() <= g.hal.rotary.params().halfWidthMoving + 2.0);   // on the arc
        const Event* e = g.last(Ev::HomeSettle);
        CHECK(e && (e->b & 0xff) >= 3);                                                     // the wiggle ran
        parked[k++] = std::fmod(g.hal.rotary.position(), g.hal.rotary.params().ticksPerRev);   // same revolution frame
    }
    CHECK(std::fabs(parked[0] - parked[1]) <= 3.0);                                         // same spot from both sides
}


TEST(home_wiggles_and_parks_even_before_ticks_per_rev_is_known) {
    // Bench 2026-09-20: first :PA0 of a RAM-only boot (ticksPerRev = 0) skipped the wiggle.
    MotionConfig c = gregConfig(false); c.rotary.ticksPerRev = 0.f; c.rotary.confident = false;
    Rig g(c);
    g.hal.rotary.setParams([]{ sim::RotaryParams p; p.backlashTicks = 4.0; p.tauBrakeMs = 40.0; return p; }());
    g.hal.lifter.setPosition(450); g.hal.rotary.setPosition(g.hal.rotary.params().camCentreTicks); g.boot();
    g.req(JobKind::RotaryHome); g.runUntilIdle(40000);
    const Event* e = g.last(Ev::HomeSettle);
    CHECK(e && (e->b & 0xff) >= 1);                          // the wiggle ran (a heavy head may cut it short after the first swing)
    CHECK(g.hal.rotary.distToCentre() <= g.hal.rotary.params().halfWidthMoving + 2.0);
}

TEST(home_offset_parks_the_head_where_it_looks_straight_and_moves_measure_from_there) {
    // Todd, 2026-09-20: v3 parked on the arc's leading edge, so his head looks straight ~6 deg
    // from the arc centre. #PHOMEOFFSET moves the parking spot; "home" and :PA angles follow it.
    MotionConfig c = gregConfig(false); c.rotary.homeOffsetTicks = -20;
    Rig g(c);
    g.hal.rotary.setParams([]{ sim::RotaryParams p; p.backlashTicks = 4.0; return p; }());
    g.hal.lifter.setPosition(450); g.hal.rotary.setPosition(g.hal.rotary.params().camCentreTicks + 250); g.boot();
    g.req(JobKind::RotaryHome); g.runUntilIdle(40000);
    CHECK(g.snap().lastResult == JobResult::Done);
    CHECK(absl(g.snap().rotaryTicks - (-20)) <= 6);                     // parked at the offset, in the switch frame
    CHECK_EQ(g.snap().rotaryDeg, 0);                                    // which reads as 0 degrees
    g.req(JobKind::SafeLower); g.runUntilIdle(40000);                   // and counts as home for the descent
    CHECK(g.snap().lastResult == JobResult::DoneLimit);
    CHECK_EQ(g.count(Ev::SeekClamped), 0);
    g.seek(450, 0, true); g.runUntilIdle(20000);
    g.req(JobKind::RotaryAbsolute, 90, 0, 0); g.runUntilIdle(30000);    // 90 deg from the visual home
    Ticks expect = -20 + static_cast<Ticks>(1184.6f * 90 / 360 + 0.5f);
    CHECK(absl(g.snap().rotaryTicks - expect) <= 20);
    CHECK(absl(g.snap().rotaryDeg - 90) <= 6);
}

// Bench 2026-12-12 (Todd, step 6 of the lens card): #PHOMEOFFSET3 and -3 never moved the head
// (the offset move's one-degree window said ALREADY_THERE), and a positive offset reversed against
// the park's approach, so the gearbox play ate part of it. Measured on the head, not the count.
static double homedHead(int offset, double lash, double startFromCentre, double tauBrakeMs = 2.0) {
    MotionConfig c = gregConfig(false); c.rotary.homeOffsetTicks = static_cast<int16_t>(offset);
    Rig g(c);
    g.hal.rotary.setParams([lash, tauBrakeMs]{ sim::RotaryParams p; p.backlashTicks = lash; p.tauBrakeMs = tauBrakeMs; return p; }());
    g.hal.lifter.setPosition(450); g.hal.rotary.setPosition(g.hal.rotary.params().camCentreTicks + startFromCentre); g.boot();
    g.req(JobKind::RotaryHome); g.runUntilIdle(40000);
    CHECK(g.snap().lastResult == JobResult::Done);
    CHECK_EQ(g.snap().rotaryDeg, 0);
    return g.hal.rotary.position();
}

TEST(home_offset_moves_the_head_by_its_ticks_even_small_ones_and_against_the_park) {
    // Same start, same park; only the offset differs. A long coast (tau 12 ms, ~5 ticks) as well.
    for (double tau : {2.0, 12.0}) for (double lash : {0.0, 8.0}) {
        for (double from : {250.0, -250.0}) {
            double base = homedHead(0, lash, from, tau);
            for (int off : {3, -3, 6, -6, 20, -20}) {
                double head = homedHead(off, lash, from, tau);
                double moved = head - base;
                if (std::fabs(moved - off) > 2.0) std::printf("    tau %.0f lash %.0f from %+.0f offset %+d: head moved %+.1f\n", tau, lash, from, off, moved);
                CHECK(std::fabs(moved - off) <= 2.0);
            }
        }
    }
}

TEST(home_offset_lands_the_same_spot_after_every_turn_at_the_top) {
    // Step 6's routine: turn 90, home, again and again, with the play in the drive.
    MotionConfig c = gregConfig(false); c.rotary.homeOffsetTicks = 3;
    Rig g(c);
    g.hal.rotary.setParams([]{ sim::RotaryParams p; p.backlashTicks = 8.0; return p; }());
    g.hal.lifter.setPosition(450); g.hal.rotary.setPosition(g.hal.rotary.params().camCentreTicks + 250); g.boot();
    double lo = 1e9, hi = -1e9;
    for (int i = 0; i < 6; ++i) {
        g.req(JobKind::RotaryAbsolute, 90, 0, 0); g.runUntilIdle(30000);
        g.req(JobKind::RotaryHome); g.runUntilIdle(40000);
        CHECK(g.snap().lastResult == JobResult::Done);
        double h = std::fmod(g.hal.rotary.position(), g.hal.rotary.params().ticksPerRev);
        lo = h < lo ? h : lo; hi = h > hi ? h : hi;
    }
    CHECK(hi - lo <= 2.0);
}

// Droid, 2026-12-28: the count said home, the head was 14-18 degrees off with the switch open, and the
// board lowered it under the lifter frame. Here the switch drops out once the head has parked on it: the
// count still lands on its target, and nothing may come down on it.
TEST(a_home_the_switch_does_not_confirm_fails_and_the_mast_stays_up) {
    for (bool drops : {false, true}) for (int off : {-3, -6}) {
        MotionConfig c = gregConfig(false); c.rotary.homeOffsetTicks = static_cast<int16_t>(off);
        Rig g(c);
        g.hal.rotary.setParams([]{ sim::RotaryParams p; p.halfWidthRest = 21; p.halfWidthMoving = 22; p.chatterP = 0; p.tauBrakeMs = 20; return p; }());
        g.hal.lifter.setPosition(450); g.setRotaryAngleFromCentre(200); g.boot();
        g.req(JobKind::SafeLower);
        size_t parkAt = 0; bool met = false;
        for (int i = 0; i < 60000; ++i) {
            g.stepOnce();
            for (size_t k = parkAt ? parkAt : 0; k < g.log.size(); ++k) {
                const Event& e = g.log[k];
                if (!parkAt && e.code == Ev::Phase && e.a == (int)JobKind::RotaryHome && e.b == 12) { parkAt = k; met = true; }   // backing off for the last approach
            }
            if (drops && met) g.hal.rotary.setSwitchDisconnected(true);
            if (i > 100 && g.sup.activeJob() == JobKind::None && g.queue.size() == 0) break;
        }
        CHECK(met);
        if (drops) {
            CHECK(!g.snap().bottomLimit); CHECK(g.hal.lifter.position() > 440);
            CHECK(g.snap().homeConf != HomeConfidence::Latched && g.snap().homeConf != HomeConfidence::SwitchLive);
            g.seek(0, 0, true); g.runUntilIdle(20000); g.runMs(500);
            CHECK(g.hal.lifter.position() >= 200);                  // a plain ":PP0" is held at the safe-spin height
        } else { CHECK(g.snap().bottomLimit); }
    }
}

// Todd's droid, filmed 2026-12-28: the motor stopped within 2 ticks, the head anywhere in 4 degrees of play.
static double headSpread(bool soft, int offset, double tpr, int* worstCount) {
    double lo = 1e9, hi = -1e9; *worstCount = 0;
    for (double friction : {0.0, 0.02, 0.01, 0.006, 0.004}) for (double from : {0.21, -0.21, 0.05}) {
        MotionConfig c = gregConfig(false); c.rotary.homeOffsetTicks = static_cast<int16_t>(offset); c.rotary.softHome = soft; c.rotary.ticksPerRev = static_cast<float>(tpr);
        Rig g(c);
        g.hal.rotary.setParams([=]{ sim::RotaryParams p; p.ticksPerRev = tpr; p.kv = 1.4 * tpr / 1185; p.backlashTicks = tpr * 3.8 / 360; p.headFriction = friction * tpr / 1185;
                                    p.chatterP = 0; p.halfWidthRest = tpr * 0.017; p.halfWidthMoving = tpr * 0.018; p.tauBrakeMs = 8; p.deadPulseMs = 25; return p; }());
        g.hal.lifter.setPosition(450); g.setRotaryAngleFromCentre(from * tpr); g.boot();
        g.req(JobKind::RotaryHome); g.runUntilIdle(40000); g.runMs(300);
        CHECK(g.snap().lastResult == JobResult::Done);
        int miss = static_cast<int>(absl(g.snap().rotaryTicks - offset)); if (miss > *worstCount) *worstCount = miss;
        double h = std::fmod(g.hal.rotary.position(), tpr); if (h < 0) h += tpr;
        lo = h < lo ? h : lo; hi = h > hi ? h : hi;
    }
    return (hi - lo) * 360 / tpr;
}

TEST(soft_home_rests_the_head_in_one_place_whatever_its_play_does) {
    for (double tpr : {1185.0, 600.0}) for (int off : {0, -3}) {
        int cw, cn; double was = headSpread(false, off, tpr, &cw), now = headSpread(true, off, tpr, &cn);
        std::printf("    %.0f ticks/rev offset %+d: head spread %.1f deg as before, %.1f soft (count within %d)\n", tpr, off, was, now, cn);
        CHECK(was >= 2.0); CHECK(now <= 1.3); CHECK(cn <= 2);
    }
}

TEST(soft_home_uses_no_one_tick_steps_and_gives_up_cleanly_when_it_stalls) {
    for (bool jam : {false, true}) {
        MotionConfig c = gregConfig(false); c.rotary.homeOffsetTicks = -3; c.rotary.softHome = true;
        Rig g(c); g.hal.rotary.setParams([]{ sim::RotaryParams p; p.chatterP = 0; p.halfWidthRest = 20; p.halfWidthMoving = 21; return p; }());
        g.hal.lifter.setPosition(450); g.setRotaryAngleFromCentre(200); g.boot(); g.clearRecordsAndLog();
        g.req(JobKind::SafeLower); int soft = 0;
        for (int i = 0; i < 60000; ++i) {
            g.stepOnce(); const Event* p = g.last(Ev::Phase);
            if (p && p->a == (int)JobKind::RotaryHome && p->b == 8 && ++soft == 30 && jam) g.hal.rotary.setJammed(true);
            if (p && p->a == (int)JobKind::RotaryHome && p->b == 13 && !jam) CHECK(g.hal.command(Axis::Rotary).mode != Bridge::Drive);
            if (i > 100 && g.sup.activeJob() == JobKind::None && g.queue.size() == 0) break;
        }
        CHECK(soft > 30);
        if (jam) { CHECK(!g.snap().bottomLimit); CHECK(g.hal.lifter.position() > 440); } else CHECK(g.snap().bottomLimit);
    }
}

TEST(soft_home_whose_count_slips_against_the_head_is_not_a_home) {
    // the count jumps while the head comes in: once is made good by a fresh look at the switch, every time fails
    for (int times : {1, 99}) {
        MotionConfig c = gregConfig(false); c.rotary.homeOffsetTicks = -3; c.rotary.softHome = true;
        Rig g(c); g.hal.rotary.setParams([]{ sim::RotaryParams p; p.chatterP = 0; p.halfWidthRest = 20; p.halfWidthMoving = 21; p.tauBrakeMs = 8; return p; }());
        g.hal.lifter.setPosition(450); g.setRotaryAngleFromCentre(200); g.boot();
        g.req(JobKind::SafeLower); int left = times; Ms seen = 0;
        for (int i = 0; i < 120000; ++i) {
            g.stepOnce(); const Event* p = g.last(Ev::Phase);
            if (p && p->a == (int)JobKind::RotaryHome && p->b == 8 && p->tMs != seen) { seen = p->tMs; if (left-- > 0) g.hal.rotary.slipCount(12); }
            if (i > 100 && g.sup.activeJob() == JobKind::None && g.queue.size() == 0) break;
        }
        if (times == 1) { CHECK(g.snap().bottomLimit); CHECK(g.headOffDegReal() < 7.0); }
        else { CHECK(!g.snap().bottomLimit); CHECK(g.hal.lifter.position() > 440); }
    }
}

TEST(home_if_needed_homes_a_head_that_is_only_close_to_home) {
    // Close enough for the safety rule is not centered: a head 7 degrees off came down unhomed.
    for (int deg : {5, 9, 12, -5, -9}) {
        MotionConfig c = gregConfig(false); c.rotary.homeOffsetTicks = -3;
        Rig g(c); g.hal.lifter.setPosition(450); g.setRotaryAngleFromCentre(200); g.boot();
        g.req(JobKind::RotaryHome); g.runUntilIdle(40000);
        double home = g.hal.rotary.position();
        auto homes = [&g] { int n = 0; for (auto& e : g.log) if (e.code == Ev::JobStart && e.a == (int)JobKind::RotaryHome) ++n; return n; };
        int n0 = homes();
        g.req(JobKind::RotaryHome, 0, 0, 2); g.runUntilIdle(40000);
        CHECK_EQ(homes(), n0);                                       // nothing turned it: still skipped
        g.req(JobKind::RotaryAbsolute, deg); g.runUntilIdle(20000); g.runMs(600);
        g.watchSafe = 225;
        g.req(JobKind::SafeLower); g.runUntilIdle(60000);
        CHECK_EQ(homes(), n0 + 1);
        CHECK(std::fabs(g.hal.rotary.position() - home) <= 3.0);
        CHECK(g.snap().bottomLimit); CHECK_EQ(g.turnedBelowSafe, 0);
        g.req(JobKind::SafeLower); g.runUntilIdle(60000);
        CHECK_EQ(homes(), n0 + 1);                                   // already down and homed: no trip back up
    }
}

TEST(small_relative_moves_walk_in_single_ticks_and_land) {
    // Bench 2026-09-20: ":PD2" reported OVERSHOOT without moving, because a continuous move
    // brakes 16 ticks out. Moves under ~6 degrees now step one tick at a time.
    for (int lash = 0; lash <= 6; lash += 6) {
        Rig g(gregConfig(false));
        g.hal.rotary.setParams([lash]{ sim::RotaryParams p; p.backlashTicks = lash; return p; }());
        g.hal.lifter.setPosition(450); g.hal.rotary.setPosition(500); g.boot(); g.runMs(5);
        Ticks start = g.snap().rotaryTicks;
        g.req(JobKind::RotaryRelative, 2, 0, 0); g.runUntilIdle(20000);              // 2 deg = 7 ticks
        CHECK(g.snap().lastResult == JobResult::DoneTarget);
        CHECK(absl(g.snap().rotaryTicks - (start + 7)) <= 2);
        g.req(JobKind::RotaryRelative, -2, 0, 0); g.runUntilIdle(20000);
        CHECK(absl(g.snap().rotaryTicks - start) <= 3);
    }
}

TEST(home_parks_on_the_arc_even_when_the_encoder_slips_under_pulses) {
    // Todd, 2026-09-20: short pulses turn the count without the head (or the head without the
    // count). The park pass must land on the arc using the switch alone.
    Rig g(gregConfig(false));
    g.hal.rotary.setParams([]{ sim::RotaryParams p; p.phantomPerMsDriving = 0.15; p.backlashTicks = 6.0; return p; }());
    g.hal.lifter.setPosition(450); g.hal.rotary.setPosition(g.hal.rotary.params().camCentreTicks + 200); g.boot();
    g.req(JobKind::RotaryHome); g.runUntilIdle(40000);
    CHECK(g.snap().lastResult == JobResult::Done);
    CHECK(g.hal.rotary.distToCentre() <= g.hal.rotary.params().halfWidthMoving + 2.0);
}


