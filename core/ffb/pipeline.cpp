#include "pipeline.hpp"

namespace rd::ffb::offline {
bool Producer::compatible(const InputFrame& in,const TelemetryFrame& t,Hold held,Ns now) const noexcept {
    const auto& angle=t.fields[0][0];
    const auto& velocity=t.fields[1][0];
    const auto* range=std::get_if<double>(&t.fields[2][0].value);
    if (now<in.header.sampled || now-in.header.sampled>10*ms || t.nativePeriod!=period ||
        t.stepSeconds!=double(period)/1e9 || !range || *range!=6 || std::abs(in.rimRad)>.6 ||
        t.present!=bench || t.valid!=bench || t.adapter!=9 || t.build!=77)
        return false;
    for (unsigned n:{1u,2u,3u,42u,45u}) {
        const auto& f=t.fields[n-1][0];
        if (f.provenance!=Provenance::SYNTHETIC || f.quality!=Quality::verified) return false;
    }
    // New telemetry can only echo the current authoritative sample. Held records
    // are checked for exact equality by MockSession, including their original ages.
    return held.telemetry || (angle.sampled==in.header.sampled && velocity.sampled==in.header.sampled);
}
bool Producer::arm(Id epoch,Ns now,Signals signals,const AdapterCapabilities& caps,
                   const InputFrame& in,const TelemetryFrame& t) {
    if (id_.epoch || !eligible(solverConfig_.get(),config_.get(),model_) ||
        caps.provenance!=Provenance::SYNTHETIC || caps.supported!=bench ||
        !compatible(in,t,{},now)) {
        inhibit(now,Fault::configuration);
        return false;
    }
    ConfigError error;
    solver_=TierASolver::create(solverConfig_,config_.get(),error);
    id_={epoch,33,config_.get().revision};
    if (!solver_ || !session_.arm(now,signals,id_,caps,{Tier::A,Context::benchMock},in,t)) return false;
    if (!monitor_.begin(epoch) || monitor_.observe(epoch,in.header.sampled,in.velocity)!=Trip::clear) {
        inhibit(now,Fault::oscillation);
        return false;
    }
    return true;
}
std::optional<Packet> Producer::accept(Ns now,Signals signals,Hold held,const InputFrame& in,
                                       const TelemetryFrame& t) {
    if (!solver_ || !session_.tick(now,signals)) return {};
    const auto c=solver_->candidate(now,id_,in,t);
    if (c.fault!=Fault::none || !compatible(in,t,held,now)) {
        inhibit(now,c.fault==Fault::none?Fault::dependency:c.fault);
        return {};
    }
    bool ok=held.input || held.telemetry ?
        session_.submit(now,signals,held,in,t,c.command,c.list()) :
        session_.submit(now,signals,in,t,c.command,c.list());
    if (!ok) return {};
    if (!held.input && monitor_.observe(id_.epoch,in.header.sampled,in.velocity)!=Trip::clear) {
        inhibit(now,Fault::oscillation);
        return {};
    }
    const auto& f=session_.frame();
    if (!effective(c,f) || f.lease.command!=c.command.header.seq || now>UINT64_MAX-70*ms) {
        inhibit(now,Fault::configuration);
        return {};
    }
    Packet p{id_.epoch,f.lease.command,f.lease.input,f.lease.telemetry,in.header.sampled,t.header.sampled,
             f.lease.issued,session_.validUntil(),*f.limited.read(Domain::NORMALIZED)};
    if (!deadline(p,id_.epoch,now,0)) {
        inhibit(now,Fault::lease);
        return {};
    }
    return p;
}
bool Pipeline::begin(Id epoch,Signals s,const AdapterCapabilities& caps,const InputFrame& in,
                     const TelemetryFrame& t,Faults faults) {
    if (runtime_ && !after_) {
        finish();
        return false;
    }
    runtime_.reset();
    if (blocked_ || !sequence(epoch) || epoch<=epoch_ || in.header.sampled<=after_ ||
        t.header.sampled<=after_) return false;
    epoch_=epoch;
    after_=0;
    producer_.emplace(cfg_,solver_,model_);
    if (!producer_->arm(epoch,stamp(),s,caps,in,t)) return false;
    runtime_=Runtime::start(epoch,faults);
    if (!runtime_) { producer_->inhibit(stamp(),Fault::acknowledgement); return false; }
    return true;
}
bool Pipeline::step(Signals signals,Hold held,const InputFrame& in,const TelemetryFrame& t) {
    if (!active()) return false;
    try {
        const auto p=producer_->accept(stamp(),signals,held,in,t);
        if (p && runtime_->publish(*p)) return true;
    } catch (...) {
        runtime_->stop();
        throw;
    }
    runtime_->stop();
    producer_->inhibit(stamp(),Fault::acknowledgement);
    return false;
}
const Report* Pipeline::finish() noexcept {
    if (!runtime_) return nullptr;
    const auto& r=runtime_->finish();
    blocked_|=!r.confirmed() || r.life!=Life::released;
    if (!after_) after_=stamp();
    return &r;
}
void Pipeline::reload(ConfigSnapshot cfg,SolverConfig solver) noexcept {
    finish();
    blocked_=true; // v1 has no second admitted revision. Never fall back to stale configuration.
    cfg_=cfg;
    solver_=solver;
}
} // namespace rd::ffb::offline
