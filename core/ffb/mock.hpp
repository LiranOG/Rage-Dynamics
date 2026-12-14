#pragma once
#include "configuration.hpp"

namespace rd::ffb {
enum class Mode : unsigned { idle, armed, active, fault, shutdown };
enum class Blend : unsigned { off };
struct Lease {
    Id command{}, input{}, telemetry{};
    Ns issued{}, lifetime{};
};
struct Ages {
    Ns input{}, telemetry{}, oldestRequired{};
};
struct FfbFrame {
    Header header;
    Tier tier{};
    Ages ages;
    Ns nativePeriod{}, processingInterval{};
    Mask required{}, missingOptional{};
    Composition composition;
    Torque postGain, limited;
    Id clips{};
    Ns clipDuration{};
    bool clipped{}, slewed{};
    Blend blend{};
    Fault fault{};
    Mode mode{};
    Lease lease;
    bool requestedZero{}, acknowledgedMockZero{};
    TorqueObservations observations;
};
std::optional<std::string> serialize(const FfbFrame&);

// FFB-02, X-06: structured records outside the epoch-bound frame stream. A rejected first arm has no
// valid session header, so it is logged here with the candidate epoch and configuration revision.
enum class EventKind : unsigned { armRejected = 1, rearmRejected, inhibited };
struct SessionEvent {
    EventKind kind{};
    Ns time{};
    Id candidateEpoch{}, sessionEpoch{}, configRevision{};
    Fault fault{};
    Mode mode{};
};
std::optional<std::string> serialize(const SessionEvent&);

struct Signals {
    bool connected{}, focused{}, owner{}, paused{}, emergency{}, mockResponsive{};
};
// FFB-01-AUDIT A03. Explicit declaration that a source is re-presented as the exact record accepted
// last. A held record keeps its original sequence, sample times and ages. Nothing is renewed.
struct Hold {
    bool input{}, telemetry{};
};

// Serviced by one offline caller. No scheduler, threads, callbacks or device handles.
class MockSession final {
  public:
    explicit MockSession(ConfigSnapshot config);
    MockSession(const MockSession&) = delete;
    MockSession& operator=(const MockSession&) = delete;
    ConfigError reload(std::string_view);
    bool arm(Ns, Signals, Session, const AdapterCapabilities&, Policy, const InputFrame&,
             const TelemetryFrame&);
    bool rearm(Ns, Signals, Session, const AdapterCapabilities&, Policy, const InputFrame&,
               const TelemetryFrame&);
    // Strict v2: both sources and the command advance. Unchanged FFB-01 semantics.
    bool submit(Ns, Signals, const InputFrame&, const TelemetryFrame&, const TorqueCommandV2&,
                std::span<const FfbComponent>);
    // Multi-rate: each held source must equal the accepted record. The command always advances.
    bool submit(Ns, Signals, Hold, const InputFrame&, const TelemetryFrame&, const TorqueCommandV2&,
                std::span<const FfbComponent>);
    bool tick(Ns, Signals);
    // FFB-02: latched zero requested by an external offline supervisor (solver candidate fault or the
    // oscillation detector). Signals are observed first; emergency keeps priority. Never re-arms.
    bool inhibit(Ns, Signals, Fault);
    void shutdown(bool mockResponsive);
    std::optional<safety::TorqueCommand> bridgeToV1Mock(Ns, Signals);
    const FfbFrame& frame() const noexcept { return frame_; }
    // Effective lease: the first time at which servicing fails with unchanged sources and healthy
    // signals. Minimum of command, service, input, telemetry and required field expiries. Zero when
    // neither armed nor active. Saturates at UINT64_MAX when beyond the representable timeline.
    Ns validUntil() const noexcept;

  private:
    ConfigSnapshot config_;
    bool reloadFailed_{}, responsive_{};
    Session session_{};
    AdapterCapabilities capabilities_{};
    Policy policy_{};
    InputFrame input_{};
    TelemetryFrame telemetry_{};
    TorqueCommandV2 command_{};
    FfbFrame frame_{};
    Ns now_{}, updated_{}, armed_{};
    Mask pinned_{};
    Chronology history_{};
    std::array<RimObservation, rimHistory> rims_{};
    std::size_t rimCount_{};
    bool enable(Mode, Ns, Signals, Session, const AdapterCapabilities&, Policy, const InputFrame&,
                const TelemetryFrame&);
    bool trip(Fault);
    bool observe(Ns, Signals);
    bool checkPrior(Ns, Signals);
    bool sources(const InputFrame&, const TelemetryFrame&, const InputFrame* priorInput,
                 const TelemetryFrame* priorTelemetry, bool keepRequired, Eligibility&);
    void accept(const InputFrame&, const TelemetryFrame&, bool freshInput);
    void record();
    void zero();
};
} // namespace rd::ffb
