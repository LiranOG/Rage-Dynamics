#pragma once
// FFB-02 L2 simulation tooling (tests only). A hypothetical virtual rim plant closed around the Tier A
// solver and the audited MockSession on one deterministic virtual clock. The plant scale maps
// normalized demand to virtual N*m for this simulation only: it is not a device calibration, not a
// conversion contract and not evidence about the T300. No platform, device or game code.
#include "core/ffb/detector.hpp"
#include "core/ffb/solver.hpp"
#include <vector>

namespace rdsim {
using namespace rd::ffb;

struct Plant {
    double inertia{};      // J, kg m^2
    double viscous{};      // b, N m s/rad
    double coulomb{};      // plant Coulomb friction, N m
    double coulombSpeed{}; // linear saturation width, rad/s
    double scale{};        // virtual N m per normalized unit
    double travel{};       // hard end stop, rad (also TEL-03 / 2)
    double lag{};          // first-order actuator lag, s (0: none)
    Ns delay{};            // transport delay between mock sink and actuator
};
enum class Inject : unsigned {
    solverStall,
    watchdogStall,
    inputStall,
    telemetryStall,
    sinkFail,
    disconnect,
    focusLoss,
    ownershipLoss,
    pause,
    emergency,
    actuatorStuck,
    actuatorZero,
    rearm,
    contradiction
};
struct Injection {
    Inject kind{};
    Ns from{}, until{}; // active on [from, until) relative to the scenario origin
};
struct Disturbance {
    double amplitude{}, frequency{}; // sine hand torque, N m and Hz
    Ns onset{}, duration{};
};
struct Spec {
    Plant plant;
    Ns step = 100'000; // plant grid h
    unsigned inputHz = 500, telemetryHz = 120, solverHz = 1000, watchdogHz = 500, sinkHz = 1000;
    double jitter = 0.05; // fraction of each source period
    unsigned seed = 1;
    double quantum = 0, noise = 0, drop = 0; // angle quantum (rad), uniform noise half-width (rad), drop p
    double theta0 = 0, omega0 = 0;
    Disturbance disturbance;
    std::string_view session, solver, detector;
    bool detectorTrips = false; // false: observe-only labelling run
    bool watchdog = true;
    Ns duration = 3'000'000'000;
    Ns processing = 0; // modelled host processing latency from evaluation to publication
    unsigned sinkRetries = 2;
    std::array<Injection, 8> injections{};
    unsigned injectionCount = 0;
    bool record = false; // keep accepted (sample time, velocity) for offline detector replay
    bool sinkLast = false; // equal-time order: sink after services and publications (default: before)
};
enum class Label : unsigned { stable, unstable, inconclusive };
constexpr const char* name(Label l) {
    return l == Label::stable ? "STABLE" : l == Label::unstable ? "UNSTABLE" : "INCONCLUSIVE";
}
struct Metrics {
    int setup{}; // nonzero: configuration rejected (1 session, 2 solver, 3 entry gate, 4 detector)
    unsigned arms{}, armRejections{}, evaluations{}, accepted{}, heldInput{}, heldTelemetry{}, candidateFaults{};
    unsigned clipped[termCount]{}, aggregateFaults{}, events{};
    Fault fault{};
    Mode mode{};
    Ns faultAt{}, zeroRequestedAt{}, sinkZeroAt{}, detectorAt{}, settleAt{};
    Ns sinkRefusedAt{}, lastAccepted{}, lastExpiry{}; // first refusal, last accepted command, its lease
    unsigned sinkTicks{}, sinkRefused{}, sinkNonzeroAfterExpiry{}, sinkRetries{}, sinkFailed{};
    double maxAngle{}, maxSpeed{}, finalAngle{}, finalSpeed{}, minSigned{}, slewExcess{}, maxCommand{};
    unsigned stopHits{}, crossingsLate{};
    double peakEarly{}, peakLate{};
    Label label{};
    std::vector<std::pair<Ns, double>> samples; // only with Spec::record
    std::vector<SessionEvent> eventLog;
};
Metrics run(const Spec&);
struct RimState {
    double angle{}, speed{};
};
// One semi-implicit Euler step of J*theta_dd = torque + hand - b*omega - Fc*sat(omega/eps), with an
// inelastic end stop at +/-travel. Torque and hand torque are held over the step.
RimState integrate(const Plant&, double h, RimState, double torque, double hand) noexcept;
// Pre-registered truth labelling constants (report 04). Applied to plant angular velocity.
constexpr double labelBand = 0.05;
constexpr Ns earlyFrom = 500'000'000, earlyTo = 1'500'000'000, lateSpan = 1'000'000'000;
constexpr Ns origin = 100'000'000; // scenario time zero on the shared monotonic timeline
} // namespace rdsim
