#pragma once
#include <cstdint>

namespace rd::safety {
using Ns = std::uint64_t;
struct Clock {
    virtual Ns timeNs() const noexcept = 0;
    virtual ~Clock() = default;
};
struct TorqueCommand {
    unsigned version{1};
    std::uint64_t sequence{};
    Ns issued{}, lifetime{};
    double newtonMetres{};
    bool valid{};
};
struct Signals {
    Ns telemetryTime{};
    bool telemetryValid{}, inputValid{}, connected{}, focused{}, owner{};
    bool paused{}, emergency{};
};
enum class Mode { idle, armed, active, fault, shutdown };
enum class Fault {
    none, emergency, disconnected, paused, focus, ownership, input, telemetry, watchdog,
    expired, invalidCommand, clock, backend
};

// Deliberately concrete. This in-memory sink has no platform or hardware boundary.
class MockFfbOutput final {
  public:
    double value() const noexcept { return value_; }
    void failWrites(bool fail) noexcept { failing_ = fail; }
    bool failing() const noexcept { return failing_; }

  private:
    friend class Supervisor;
    double value_{};
    bool failing_{};
    bool accept(double value) noexcept {
        value_ = failing_ ? 0 : value;
        return !failing_;
    }
};
class Supervisor final {
  public:
    // Simulation parameters only, independent of any hardware rating.
    static constexpr double magnitudeNm = 1., slewNmPerSec = 100.;
    static constexpr Ns watchdogNs = 20000000, telemetryNs = 30000000, maxLifeNs = 25000000;
    explicit Supervisor(const Clock& clock) noexcept : clock_(clock) {}
    Supervisor(const Supervisor&) = delete;
    Supervisor& operator=(const Supervisor&) = delete;
    ~Supervisor() { shutdown(); }
    bool arm(Signals) noexcept;
    bool rearm(Signals) noexcept;
    bool submit(TorqueCommand, Signals) noexcept;
    bool tick(Signals) noexcept;
    void emergencyStop() noexcept;
    void shutdown() noexcept;
    Mode mode() const noexcept { return mode_; }
    Fault fault() const noexcept { return fault_; }
    const MockFfbOutput& output() const noexcept { return sink_; }
    void simulateFailure(bool fail) noexcept;

  private:
    const Clock& clock_;
    MockFfbOutput sink_;
    Mode mode_{Mode::idle};
    Fault fault_{Fault::none};
    Ns observed_{}, armedAt_{}, heartbeat_{}, lastTelemetry_{};
    TorqueCommand prior_{};
    bool trip(Fault) noexcept;
    bool check(Ns, Signals) noexcept;
    bool enable(Mode, Signals) noexcept;
};
} // namespace rd::safety
