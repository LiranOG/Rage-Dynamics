// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <chrono>
#include <cstdint>

namespace rd::bridge {
// INT-01A-R1 AUD-01. One absolute deadline on one monotonic counter for one requested operation.
// Pure arithmetic over caller-supplied counter values, so every logical decision is testable without a
// clock. The budget is converted to counter ticks rounding down, so the deadline is never later than
// requested. It expires at equality. No stage renews it: native waits receive only the remaining time,
// rounded up to whole milliseconds and never INFINITE, and the caller must re-check after each wake.
// The host may still wake late. That lateness is observed and reported; it is never a logical extension.
class Deadline {
  public:
    using Budget = std::chrono::nanoseconds;
    static constexpr Budget maximum = std::chrono::seconds(30);
    static constexpr std::uint64_t maximumHz = 10'000'000'000ULL;
    // Invalid for a negative budget, a budget above maximum, a zero or implausible frequency, or an end
    // beyond the counter range. A zero budget is valid and already expired.
    static constexpr Deadline after(std::uint64_t now, std::uint64_t hz, Budget budget) noexcept {
        Deadline d;
        const auto ns = budget.count();
        if (ns < 0 || budget > maximum || !hz || hz > maximumHz)
            return d;
        constexpr std::uint64_t perSecond = 1'000'000'000ULL;
        const auto n = std::uint64_t(ns);
        // floor(n * hz / 1e9) without overflow: n <= 3e10 and hz <= 1e10.
        const std::uint64_t ticks = (n / perSecond) * hz + (n % perSecond) * (hz / perSecond) +
                                    ((n % perSecond) * (hz % perSecond)) / perSecond;
        if (now > UINT64_MAX - ticks)
            return d;
        d.end_ = now + ticks;
        d.hz_ = hz;
        d.valid_ = true;
        return d;
    }
    constexpr bool valid() const noexcept { return valid_; }
    constexpr std::uint64_t end() const noexcept { return end_; }
    // Expired at or after the end, and always when invalid.
    constexpr bool expired(std::uint64_t now) const noexcept { return !valid_ || now >= end_; }
    // Remaining time for a native wait in whole milliseconds, rounded up. Zero when expired or invalid.
    // Never above maximum, so never the INFINITE sentinel.
    constexpr std::uint32_t waitMs(std::uint64_t now) const noexcept {
        if (expired(now))
            return 0;
        const std::uint64_t left = end_ - now; // <= 30 s * 1e10 Hz = 3e11, times 1000 fits
        return std::uint32_t((left * 1000 + hz_ - 1) / hz_);
    }

  private:
    std::uint64_t end_{}, hz_{};
    bool valid_{};
};
} // namespace rd::bridge
