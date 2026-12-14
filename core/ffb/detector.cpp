#include "detector.hpp"
#include "keyvalue.hpp"
#include <cmath>

namespace rd::ffb {
namespace {
constexpr std::string_view keys[]{"detector_schema", "revision",     "band_rad_s", "amplitude_rad_s",
                                  "ratio",           "half_cycles",  "window_ns",  "max_gap_ns"};
}
std::optional<DetectorConfig> DetectorConfig::load(std::string_view text, ConfigError& error) {
    std::array<std::string_view, std::size(keys)> v{};
    if ((error = detail::lines(text, keys, v)))
        return {};
    DetectorConfig d{};
    const auto reject = [&](unsigned i, ConfigIssue why) -> std::optional<DetectorConfig> {
        error = {"config." + std::string(keys[i]), why};
        return {};
    };
    if (!detail::number(v[0], d.version))
        return reject(0, ConfigIssue::range);
    if (d.version != 1)
        return reject(0, ConfigIssue::version);
    if (!detail::number(v[1], d.revision) || !sequence(d.revision))
        return reject(1, ConfigIssue::range);
    double* reals[]{&d.band, &d.amplitude, &d.ratio};
    const double high[]{1e3, 1e4, 2};
    for (unsigned i = 0; i < 3; ++i)
        if (!detail::number(v[2 + i], *reals[i]) || !std::isnormal(*reals[i]) || *reals[i] <= 0 || *reals[i] > high[i])
            return reject(2 + i, ConfigIssue::range);
    if (!detail::number(v[5], d.halfCycles) || d.halfCycles < 2 || d.halfCycles > OscillationDetector::capacity)
        return reject(5, ConfigIssue::range);
    if (!detail::number(v[6], d.window) || !d.window || d.window > 10 * second)
        return reject(6, ConfigIssue::range);
    if (!detail::number(v[7], d.maxGap) || !d.maxGap || d.maxGap > second)
        return reject(7, ConfigIssue::range);
    if (d.amplitude < d.band)
        return reject(3, ConfigIssue::relation);
    return d;
}
void OscillationDetector::clear() noexcept {
    sign_ = 0;
    peak_ = 0;
    count_ = next_ = 0;
    ++resets_;
}
void OscillationDetector::reset() noexcept {
    clear();
    resets_ = 0;
    last_ = at_ = 0;
    // Reject unchecked aggregate construction, even after a reset.
    latched_ = !(c_.version == 1 && sequence(c_.revision) && std::isnormal(c_.band) &&
                 c_.band > 0 && c_.band <= 1e3 && std::isnormal(c_.amplitude) &&
                 c_.amplitude >= c_.band && c_.amplitude <= 1e4 && std::isnormal(c_.ratio) &&
                 c_.ratio > 0 && c_.ratio <= 2 && c_.halfCycles >= 2 && c_.halfCycles <= capacity &&
                 c_.window && c_.window <= 10 * second && c_.maxGap && c_.maxGap <= second);
}
bool OscillationDetector::observe(Ns sampled, double velocity) noexcept {
    if (latched_)
        return true;
    if (!std::isfinite(velocity) || (last_ && (sampled <= last_ || sampled - last_ > c_.maxGap))) {
        clear();
        last_ = std::isfinite(velocity) && sampled > last_ ? sampled : last_;
        return false;
    }
    last_ = sampled;
    const double magnitude = std::abs(velocity);
    const int now = velocity > c_.band ? 1 : velocity < -c_.band ? -1 : sign_;
    if (!sign_) {
        sign_ = now;
        peak_ = now ? magnitude : 0;
        return false;
    }
    if (now == sign_) {
        peak_ = std::max(peak_, magnitude);
        return false;
    }
    // Half-cycle closed at this sample. Record its peak and the crossing time.
    times_[next_] = sampled;
    peaks_[next_] = peak_;
    next_ = (next_ + 1) % capacity;
    count_ = std::min(count_ + 1, capacity);
    sign_ = now;
    peak_ = magnitude;
    if (count_ < c_.halfCycles)
        return false;
    const auto at = [&](unsigned back) { return (next_ + capacity - 1 - back) % capacity; };
    if (times_[at(0)] - times_[at(c_.halfCycles - 1)] > c_.window)
        return false;
    for (unsigned k = 0; k < c_.halfCycles; ++k) {
        if (peaks_[at(k)] < c_.amplitude)
            return false;
        if (k + 1 < c_.halfCycles && peaks_[at(k)] < c_.ratio * peaks_[at(k + 1)])
            return false;
    }
    latched_ = true;
    at_ = sampled;
    return true;
}
} // namespace rd::ffb
