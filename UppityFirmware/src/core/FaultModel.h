#pragma once
#include <cstdint>
#include "Units.h"
// Faults, their debouncers, and their clearing rules (docs/REWRITE-PLAN.md Appendix F.6).
// DIAG is read only while the drivers are enabled and the enable is at least kDiagArmMs old,
// because the TB9051FTG pulls DIAG low whenever it is disabled and during the ~80 us initial
// diagnosis after every enable (docs/TB9051FTG-NOTES.md).
//
// A lifter DIAG that goes low while the lifter is driven UP is ridden through for as long as the
// mast keeps rising (2026-10-25, a builder's board: DIAG low 5 ms into every upward start, on a
// board that lifted fine on v3, which never acted on DIAG). A driver that has really cut out
// holds its outputs off and cannot raise the mast, so the dip becomes the fault once the mast has
// not risen for kDiagRideStillMs, or has fallen kDiagRideFallTicks below the dip's highest count
// (with the outputs off the mast free-wheels down). Every other dip keeps the two-tick rule: going
// down, gravity moves the mast with the driver off, so motion proves nothing there.
namespace uppity {

enum Fault : uint32_t {
    F_None             = 0,
    F_LifterDiag       = 1u << 0,
    F_RotaryDiag       = 1u << 1,
    F_DiagRepeated     = 1u << 2,   // latching: >= 3 DIAG trips in 60 s
    F_LifterStall      = 1u << 3,
    F_RotaryStall      = 1u << 4,
    F_EncoderDirection = 1u << 5,
    F_EncoderNoise     = 1u << 6,
    F_LimitContradiction = 1u << 7, // latching while present
    F_LimitMismatch    = 1u << 8,
    F_HomeSwitchStuck  = 1u << 9,
    F_Expander         = 1u << 10,
    F_TickOverrun      = 1u << 11,
    F_PersistDeferred  = 1u << 12,
};

class FaultModel {
  public:
    static constexpr int  kDiagDebounceTicks = 2;
    static constexpr Ms   kDiagArmMs = 3;          // after enable ack, before DIAG is believed
    static constexpr Ms   kDiagClearMs = 100;      // DIAG high this long clears the fault
    static constexpr Ms   kDiagRideStillMs = 150;  // a dip while rising: no rise for this long = the fault
    static constexpr Ticks kDiagRideFallTicks = 3; // ... or this far below the dip's highest count
    static constexpr int  kDiagRepeatLimit = 3;
    static constexpr Ms   kDiagRepeatWindowMs = 60000;
    static constexpr int  kLimitDebounceTicks = 3;
    static constexpr Ms   kEnCycleLowMs = 50;      // EN held low to clear the driver's latch

    // What one DIAG line did while the drivers were on, for the log (taken when they switch off).
    struct DiagStats { uint32_t dips = 0, ridden = 0; Ms lowMs = 0, longestMs = 0; };

    // Per-tick update of the hardware-derived faults. `lifterUp`: the lifter is being driven up,
    // and `lifterTicks` its count, for the ride-through above.
    void updateDiag(bool lifterDiagRaw, bool rotaryDiagRaw, bool enabled, Ms sinceEnableMs, Ms now,
                    Ticks lifterTicks = 0, bool lifterUp = false) {
        bool armed = enabled && sinceEnableMs >= kDiagArmMs;
        if (!armed) rideAnnounced_ = false;            // one announcement per enable
        updateOneDiag(lifterDiagRaw, armed, now, F_LifterDiag, lifter_, lifterTicks, lifterUp);
        updateOneDiag(rotaryDiagRaw, armed, now, F_RotaryDiag, rotary_, 0, false);
    }

    // The first dip ridden through since the last stats were taken (once per enable): its count.
    bool takeRideStart(Ticks& at) { if (!rideStart_) return false; rideStart_ = false; at = rideStartTicks_; return true; }
    // A line's stats since they were last taken; false when it never read low.
    bool takeStats(bool rotary, DiagStats& out) {
        DiagLine& d = rotary ? rotary_ : lifter_;
        if (d.stats.dips == 0) return false;
        out = d.stats; d.stats = DiagStats{};
        return true;
    }
    void updateLimits(bool top, bool bottom) {
        if (top && bottom) { if (both_ < 255) ++both_; } else both_ = 0;
        if (both_ >= kLimitDebounceTicks) mask_ |= F_LimitContradiction;
        else if (!(top && bottom)) mask_ &= ~static_cast<uint32_t>(F_LimitContradiction);
    }

    void set(Fault f) { mask_ |= f; }
    void clear(Fault f) { mask_ &= ~static_cast<uint32_t>(f); }
    bool has(Fault f) const { return (mask_ & f) != 0; }
    uint32_t mask() const { return mask_; }

    bool lifterBlocked() const { return has(F_LifterDiag) || has(F_LimitContradiction) || globalBlocked(); }
    bool rotaryBlocked() const { return has(F_RotaryDiag) || globalBlocked(); }
    bool globalBlocked() const { return has(F_DiagRepeated) || has(F_Expander); }

    // Operator "clear fault": drops the latching faults and the trip history. A driver fault is
    // dropped too: DIAG is only read with the drivers on, and they stay off while it is set, so a
    // fault that outlasted its EN cycle could otherwise only be cleared by a restart. The next
    // move enables the drivers (a rising EN clears the driver's own latch) and DIAG is read again.
    void operatorClear() {
        mask_ &= ~static_cast<uint32_t>(F_DiagRepeated | F_LifterStall | F_RotaryStall | F_EncoderDirection |
                                        F_EncoderNoise | F_LimitMismatch | F_HomeSwitchStuck | F_Expander |
                                        F_LifterDiag | F_RotaryDiag);
        lifter_.lowTicks = 0; rotary_.lowTicks = 0;
        tripCount_ = 0;
    }

    // A DIAG trip asks the supervisor for an EN cycle (rising edge of EN clears the driver's
    // over-current / over-temperature latch). The supervisor owns the cycle itself.
    bool takeEnCycleRequest() { bool r = enCycleRequested_; enCycleRequested_ = false; return r; }

    uint32_t diagTrips() const { return tripCount_; }

  private:
    struct DiagLine {
        uint8_t lowTicks = 0;
        Ms highSince = 0;
        bool low = false, riding = false;
        Ms lowSince = 0, rideRiseMs = 0;
        Ticks rideMax = 0;
        DiagStats stats;
    };
    void endDip(DiagLine& d, Ms now) {
        if (!d.low) return;
        Ms dur = elapsed(now, d.lowSince);
        d.stats.lowMs += dur;
        if (dur > d.stats.longestMs) d.stats.longestMs = dur;
        d.low = false; d.riding = false;
    }
    void updateOneDiag(bool low, bool armed, Ms now, Fault f, DiagLine& d, Ticks ticks, bool up) {
        if (!armed) { endDip(d, now); d.lowTicks = 0; d.highSince = now; return; }
        if (low) {
            if (!d.low) {
                d.low = true; d.lowSince = now; ++d.stats.dips;
                d.riding = up && !has(f);
                if (d.riding) {
                    d.rideMax = ticks; d.rideRiseMs = now; ++d.stats.ridden;
                    if (!rideAnnounced_) { rideAnnounced_ = true; rideStart_ = true; rideStartTicks_ = ticks; }
                }
            }
            if (d.lowTicks < 255) ++d.lowTicks;
            bool trip;
            if (d.riding) {
                if (ticks > d.rideMax) { d.rideMax = ticks; d.rideRiseMs = now; }
                trip = elapsed(now, d.rideRiseMs) >= kDiagRideStillMs || ticks <= d.rideMax - kDiagRideFallTicks;
            } else {
                trip = d.lowTicks >= kDiagDebounceTicks;
            }
            if (trip && !has(f)) {
                mask_ |= f;
                enCycleRequested_ = true;
                noteTrip(now);
            }
            d.highSince = now;
        } else {
            endDip(d, now);
            d.lowTicks = 0;
            if (has(f) && elapsed(now, d.highSince) >= kDiagClearMs) mask_ &= ~static_cast<uint32_t>(f);
        }
    }
    void noteTrip(Ms now) {
        if (tripCount_ == 0 || elapsed(now, firstTripAt_) > kDiagRepeatWindowMs) { tripCount_ = 0; firstTripAt_ = now; }
        ++tripCount_;
        if (tripCount_ >= static_cast<uint32_t>(kDiagRepeatLimit)) mask_ |= F_DiagRepeated;
    }

    uint32_t mask_ = 0;
    uint8_t both_ = 0;
    DiagLine lifter_, rotary_;
    bool rideAnnounced_ = false, rideStart_ = false;
    Ticks rideStartTicks_ = 0;
    bool enCycleRequested_ = false;
    uint32_t tripCount_ = 0;
    Ms firstTripAt_ = 0;
};

} // namespace uppity
