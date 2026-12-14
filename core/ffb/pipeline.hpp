#pragma once
#include "output.hpp"

namespace rd::ffb::offline {
// A producer belongs to one thread and one epoch. Replays may use a synthetic timeline.
class Producer final {
    const ConfigSnapshot config_;
    const SolverConfig solverConfig_;
    const ModelV1 model_;
    MockSession session_;
    std::optional<TierASolver> solver_;
    Session id_{};
    Monitor monitor_;
    bool compatible(const InputFrame&, const TelemetryFrame&, Hold, Ns) const noexcept;
public:
    Producer(ConfigSnapshot cfg, SolverConfig solver, ModelV1 model)
        : config_(cfg), solverConfig_(solver), model_(model), session_(cfg) {}
    bool arm(Id, Ns, Signals, const AdapterCapabilities&, const InputFrame&, const TelemetryFrame&);
    std::optional<Packet> accept(Ns, Signals, Hold, const InputFrame&, const TelemetryFrame&);
    const FfbFrame& frame() const noexcept { return session_.frame(); }
    void inhibit(Ns now, Fault why) { session_.inhibit(now,{true,true,true,false,false,true},why); }
};

// No externally supplied command or lease. One controller thread including finish/rearm.
// Independent cancellation from Runtime::watch does not touch producer state.
class Pipeline final {
    ConfigSnapshot cfg_;
    SolverConfig solver_;
    ModelV1 model_;
    std::optional<Producer> producer_;
    std::unique_ptr<Runtime> runtime_;
    Id epoch_{};
    Ns after_{};
    bool blocked_{};
public:
    Pipeline(ConfigSnapshot cfg, SolverConfig solver, ModelV1 model)
        : cfg_(cfg), solver_(solver), model_(model) {}
    bool begin(Id, Signals, const AdapterCapabilities&, const InputFrame&, const TelemetryFrame&, Faults={});
    bool step(Signals, Hold, const InputFrame&, const TelemetryFrame&);
    bool active() const noexcept { return runtime_ && !runtime_->closed(); }
    Id committed() const noexcept { return runtime_ ? runtime_->committed() : 0; }
    // Invalidates even a syntactically valid pending reload. Unsupported revisions stay blocked.
    void reload(ConfigSnapshot, SolverConfig) noexcept;
    const Report* finish() noexcept;
};
} // namespace rd::ffb::offline
