#pragma once
// FFB-02 Tier A synthetic solver. NORMALIZED, SYNTHETIC, confidence NONE only. Pure arithmetic on the
// authoritative accepted InputFrame (rimRad, velocity) and the TEL-03 rotation range. No device, game,
// clock or allocation. A candidate never publishes torque: only MockSession acceptance does.
#include "mock.hpp"

namespace rd::ffb {
constexpr unsigned solverSchema = 1;
// Term order equals ascending ComponentId, which is also the composition and summation order.
enum class Term : unsigned { centring, damping, friction, lock };
constexpr std::size_t termCount = 4;
constexpr ComponentId termId(Term t) {
    return t == Term::centring   ? ComponentId::centring
           : t == Term::damping  ? ComponentId::damping
           : t == Term::friction ? ComponentId::friction
                                 : ComponentId::lock;
}
// TEL fields each term depends on. Values come from the InputFrame; the echoes must be usable.
constexpr Mask termFields(Term t) {
    return t == Term::centring ? tel(1) : t == Term::lock ? (tel(1) | tel(2) | tel(3)) : tel(2);
}
struct TierAParameters {
    double centring{};      // k, 1/rad: -k theta
    double damping{};       // c, s/rad: -c omega
    double friction{};      // f, 1: -f sat(omega / epsilon)
    double frictionSpeed{}; // epsilon, rad/s, > 0
    double lockAngle{};     // theta_L, rad, soft-lock half-angle (not full rotation)
    double lockStiffness{}; // k_w, 1/rad, on penetration beyond theta_L
    double lockDamping{};   // c_w, s/rad, outward motion only
    double lockRamp{};      // p_r, rad, wall damping engages over min(1, penetration / p_r)
};
struct SolverData {
    Id version{}, revision{};
    Ns lifetime{};
    std::array<bool, termCount> enabled{};
    std::array<double, termCount> budget{};
    double budgetTotal{}; // ordered binary64 sum of enabled budgets, ascending term order
    TierAParameters p{};
};
class SolverConfig final {
    SolverData data_;
    explicit SolverConfig(SolverData d) : data_(d) {}

  public:
    const SolverData& get() const noexcept { return data_; }
    static std::optional<SolverConfig> load(std::string_view, ConfigError&);
};

struct RimInput {
    double angle{}, velocity{}, halfRange{};
};
struct TermResult {
    bool enabled{}, clipped{};
    double raw{}, limited{}, clip{}, budget{};
};
struct Evaluation {
    Fault fault{};
    std::array<TermResult, termCount> terms{};
    double total{};
};
// Pure Tier A evaluation. Mirror-odd in (angle, velocity). Each term is clamped to its own signed
// budget before composition; the aggregate is never clipped. Faults: number for nonfinite inputs or
// intermediate overflow, dependency for a soft-lock half-angle not strictly inside the half-range.
Evaluation evaluate(const SolverData&, RimInput) noexcept;

struct Candidate {
    Fault fault{};
    RimInput rim;
    Evaluation evaluation;
    TorqueCommandV2 command{};
    std::array<FfbComponent, termCount> components{};
    std::size_t count{};
    std::span<const FfbComponent> list() const noexcept { return {components.data(), count}; }
};

class TierASolver final {
  public:
    // X-09 entry gate: the session configuration must be NORMALIZED and the solver lifetime must fit
    // its lifetime ceiling. NM sessions are rejected, never reinterpreted.
    static std::optional<TierASolver> create(const SolverConfig&, const ConfigData& session, ConfigError&);
    // Candidate from records that are accepted or about to be submitted. Advances only the solver's
    // own evaluation counter and clock. Rejects nonadvancing evaluation time.
    Candidate candidate(Ns now, Session, const InputFrame&, const TelemetryFrame&) noexcept;
    const SolverData& config() const noexcept { return config_; }
    Id evaluations() const noexcept { return sequence_; }

  private:
    explicit TierASolver(const SolverData& c) : config_(c) {}
    SolverData config_;
    Id sequence_{};
    Ns last_{};
};

// Solver diagnostics schema 1: raw, limited, clip, flag and budget per term. Offline only.
struct SolverRecord {
    Id revision{}, index{}; // index: solver evaluation sequence (also the command sequence)
    Ns time{};
    Id inputSeq{}, telemetrySeq{};
    RimInput rim;
    Evaluation evaluation;
};
std::optional<std::string> serialize(const SolverRecord&);
} // namespace rd::ffb
