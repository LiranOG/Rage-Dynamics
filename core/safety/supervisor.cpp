#include "supervisor.hpp"
#include <algorithm>
#include <cmath>

namespace rd::safety {
bool Supervisor::trip(Fault why) noexcept {
    sink_.accept(0);
    if (mode_ != Mode::shutdown) {
        mode_ = Mode::fault;
        if (fault_ == Fault::none || why == Fault::emergency)
            fault_ = why;
    }
    return false;
}
bool Supervisor::check(Ns t, Signals s) noexcept {
    if (s.emergency)
        return trip(Fault::emergency);
    if (t < observed_)
        return trip(Fault::clock);
    observed_ = t;
    if (!s.connected)
        return trip(Fault::disconnected);
    if (s.paused)
        return trip(Fault::paused);
    if (!s.focused)
        return trip(Fault::focus);
    if (!s.owner)
        return trip(Fault::ownership);
    if (!s.inputValid)
        return trip(Fault::input);
    if (!s.telemetryValid || !s.telemetryTime || s.telemetryTime > t ||
        s.telemetryTime < lastTelemetry_ || t - s.telemetryTime >= telemetryNs)
        return trip(Fault::telemetry);
    if (sink_.failing())
        return trip(Fault::backend);
    if (mode_ == Mode::active || mode_ == Mode::armed) {
        if (t - heartbeat_ >= watchdogNs)
            return trip(Fault::watchdog);
        // Refresh cannot hide a lost update or revive an already expired command.
        if (mode_ == Mode::active && t - prior_.issued >= prior_.lifetime)
            return trip(Fault::expired);
    }
    lastTelemetry_ = s.telemetryTime;
    return true;
}
bool Supervisor::enable(Mode expected, Signals s) noexcept {
    const auto t = clock_.timeNs();
    if (mode_ == Mode::shutdown || !check(t, s) || mode_ != expected)
        return false;
    if (!sink_.accept(0))
        return trip(Fault::backend);
    heartbeat_ = armedAt_ = t;
    mode_ = Mode::armed;
    fault_ = Fault::none;
    return true;
}
bool Supervisor::arm(Signals s) noexcept { return enable(Mode::idle, s); }
bool Supervisor::rearm(Signals s) noexcept { return enable(Mode::fault, s); }
bool Supervisor::tick(Signals s) noexcept {
    return mode_ != Mode::shutdown && check(clock_.timeNs(), s) &&
           (mode_ == Mode::armed || mode_ == Mode::active);
}
bool Supervisor::submit(TorqueCommand c, Signals s) noexcept {
    const auto t = clock_.timeNs();
    if (mode_ == Mode::shutdown || !check(t, s) ||
        (mode_ != Mode::armed && mode_ != Mode::active))
        return false;
    if (c.version != 1 || !c.valid || !std::isfinite(c.newtonMetres) ||
        c.sequence <= prior_.sequence || c.issued < armedAt_ || c.issued < prior_.issued ||
        c.issued > t || !c.lifetime || c.lifetime > maxLifeNs || t - c.issued >= c.lifetime)
        return trip(Fault::invalidCommand);
    const double target = std::clamp(c.newtonMetres, -magnitudeNm, magnitudeNm);
    const double step = slewNmPerSec * double(t - heartbeat_) / 1e9;
    const double last = sink_.value();
    if (!sink_.accept(std::clamp(target, last - step, last + step)))
        return trip(Fault::backend);
    heartbeat_ = t;
    prior_ = c;
    mode_ = Mode::active;
    return true;
}
void Supervisor::simulateFailure(bool fail) noexcept {
    sink_.failWrites(fail);
    if (fail)
        trip(Fault::backend);
}
void Supervisor::emergencyStop() noexcept { trip(Fault::emergency); }
void Supervisor::shutdown() noexcept {
    sink_.accept(0);
    mode_ = Mode::shutdown;
}
} // namespace rd::safety
