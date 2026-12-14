#pragma once
#include "solver.hpp"
#include "detector.hpp"
#include <cmath>

namespace rd::ffb::offline {
constexpr Ns ms = 1'000'000;
constexpr DetectorConfig frozen{1, 1, .1, .5, .8, 4, 400 * ms, 50 * ms};
enum class Trip { clear, growth, speed, invalid, fast };

// Feed exactly once per accepted fresh input. No timer or synthetic crossings on Hold.
class Monitor final {
    OscillationDetector fast_{frozen};
    Id epoch_{};
    Ns last_{}, crossing_{};
    int sign_{};
    double peak_{}, older_{}, prior_{};
    Trip reason_{Trip::invalid};
public:
    bool begin(Id epoch) noexcept {
        if (!sequence(epoch) || epoch <= epoch_) {
            reason_ = Trip::invalid;
            return false;
        }
        *this = Monitor{};
        epoch_ = epoch;
        reason_ = Trip::clear;
        return true;
    }
    Trip observe(Id epoch, Ns at, double v) noexcept {
        if (reason_ != Trip::clear)
            return reason_;
        if (epoch != epoch_ || !at || at == UINT64_MAX || !std::isfinite(v) ||
            (last_ && (at <= last_ || at - last_ > 10 * ms)))
            return reason_ = Trip::invalid;
        last_ = at;
        const double magnitude = std::abs(v);
        if (magnitude >= 2.5)
            return reason_ = Trip::speed;
        if (fast_.observe(at, v))
            return reason_ = Trip::fast;
        const int side = v > .1 ? 1 : v < -.1 ? -1 : sign_;
        if (sign_ && sign_ != side) {
            if (crossing_ && at - crossing_ >= 150 * ms && at - crossing_ <= 850 * ms) {
                if (older_ >= .4 && prior_ > 1.03 * older_ && peak_ > 1.03 * prior_ &&
                    peak_ > 1.12 * older_)
                    return reason_ = Trip::growth;
                older_ = prior_;
                prior_ = peak_;
            } else {
                older_ = prior_ = 0;
            }
            crossing_ = at;
            peak_ = 0;
        }
        sign_ = side;
        peak_ = std::max(peak_, magnitude);
        return reason_;
    }
};

struct ModelV1 {
    double inertia{.08}, scale{2};
    Ns delay{};
    unsigned hz{500}, inputHz{500}, telemetryHz{120};
};
inline bool eligible(const SolverData& d, const ConfigData& s, ModelV1 m) noexcept {
    const auto& p = d.p;
    return m.inertia == .08 && m.scale == 2 && !m.delay && m.inputHz == 500 && m.telemetryHz == 120 &&
        (m.hz == 250 || m.hz == 500 || m.hz == 1000) &&
        d.version == 1 && d.revision == 1 && d.lifetime == 20 * ms &&
        d.enabled == std::array{true,true,true,true} && d.budget == std::array{.4,.3,.1,.2} &&
        d.budgetTotal == 1 && p.centring == .5 && p.damping == .1 && p.friction == .03 &&
        p.frictionSpeed == .5 && p.lockAngle == 2.5 && p.lockStiffness == 2 &&
        p.lockDamping == .1 && p.lockRamp == .05 &&
        s.version == schema && s.revision == 21 && s.policyRevision == 1 && !s.flags &&
        s.capabilityRevision == 5 && s.domain == Domain::NORMALIZED && s.magnitude.read(s.domain) == 1 &&
        s.slew.domain == s.domain && s.slew.perSecond == 100 && s.userGain == 1 && s.mixGain == 1 &&
        s.age.input == 50 * ms && s.age.telemetry == 70 * ms && s.age.field == 70 * ms &&
        s.timeout == 50 * ms && s.lifetime == d.lifetime && s.maxLife == s.lifetime && !s.required;
}
inline bool effective(const Candidate& c, const FfbFrame& f) noexcept {
    const auto& d = c.evaluation.terms[1];
    if (c.fault != Fault::none || c.evaluation.fault != Fault::none || f.mode != Mode::active ||
        f.tier != Tier::A || f.fault != Fault::none || f.slewed || f.clipped ||
        !(std::abs(c.rim.angle) <= .6 && std::abs(c.rim.velocity) < 2.5 && c.rim.halfRange == 3) ||
        !d.enabled || d.budget != .3 || d.limited != -.1 * c.rim.velocity ||
        (c.rim.velocity != 0 && d.limited == 0) ||
        f.limited.read(Domain::NORMALIZED) != c.evaluation.total)
        return false;
    for (const auto& term : c.evaluation.terms)
        if (term.clipped)
            return false;
    return true;
}
} // namespace rd::ffb::offline
