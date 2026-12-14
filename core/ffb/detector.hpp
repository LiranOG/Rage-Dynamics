#pragma once
// FFB-02 mock-only oscillation detector on the authoritative accepted rim angular velocity.
// Hysteretic sign changes delimit half-cycles; each closed half-cycle contributes its peak |omega|.
// Trip when the last N half-cycles fit in a time window, every peak reaches a floor and no peak decays
// by more than the allowed ratio. Latched until an explicit reset at re-arm. Bounded state.
#include "configuration.hpp"

namespace rd::ffb {
struct DetectorConfig {
    Id version{}, revision{};
    double band{};      // rad/s, hysteresis half-width around zero
    double amplitude{}; // rad/s, minimum half-cycle peak
    double ratio{};     // minimum peak[i] / peak[i-1], in (0, 2]
    unsigned halfCycles{};
    Ns window{}, maxGap{};
    static std::optional<DetectorConfig> load(std::string_view, ConfigError&);
};
class OscillationDetector final {
  public:
    static constexpr unsigned capacity = 16;
    explicit OscillationDetector(const DetectorConfig& c) noexcept : c_(c) { reset(); }
    // Samples must advance in time. A gap above maxGap or a nonadvancing or nonfinite sample clears
    // the history (never extrapolated). Returns true while latched.
    bool observe(Ns sampled, double velocity) noexcept;
    bool latched() const noexcept { return latched_; }
    Ns latchedAt() const noexcept { return at_; }
    unsigned halfCycles() const noexcept { return count_; }
    unsigned resets() const noexcept { return resets_; }
    void reset() noexcept; // Explicit, only together with a new session epoch.

  private:
    DetectorConfig c_;
    int sign_{};
    double peak_{};
    Ns last_{}, at_{};
    std::array<Ns, capacity> times_{};
    std::array<double, capacity> peaks_{};
    unsigned count_{}, next_{}, resets_{};
    bool latched_{};
    void clear() noexcept;
};
} // namespace rd::ffb
