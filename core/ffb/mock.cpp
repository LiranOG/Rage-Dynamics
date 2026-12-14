#include "mock.hpp"
#include <algorithm>
#include <cmath>

namespace rd::ffb {
namespace {
Torque tagged(Domain d, double value) {
    return d == Domain::NM ? Torque(Nm(value)) : Torque(Normalized(value));
}
} // namespace
MockSession::MockSession(ConfigSnapshot config) : config_(config) {
    zero();
}
void MockSession::zero() {
    frame_.limited = tagged(config_.get().domain, 0);
    frame_.requestedZero = true;
    frame_.acknowledgedMockZero = responsive_;
    frame_.lease = {};
    command_ = {};
    frame_.slewed = frame_.clipped = false;
    frame_.observations = {};
}
void MockSession::record() {
    auto& h = frame_.header;
    if (!session_.epoch)
        return;
    const auto flags = frame_.fault == Fault::none ? Mask{} : Mask{1} << unsigned(frame_.fault);
    h = {schema,         Source::diagnostics, session_.epoch, h.seq + 1,      now_,      now_,
         session_.clock, session_.config,     flags,          Frame::vehicle, Sign::left};
    frame_.processingInterval = now_ - updated_;
    frame_.nativePeriod = telemetry_.nativePeriod;
    auto oldest = telemetry_.header.sampled;
    for (unsigned i = 0; i < fieldCount; ++i)
        if (frame_.required & tel(i + 1)) {
            for (unsigned j = 0; j < (registry[i].wheel ? 2u : 1u); ++j)
                oldest = std::min(oldest, telemetry_.fields[i][j].sampled);
        }
    frame_.ages = {now_ - input_.header.sampled, now_ - telemetry_.header.sampled, now_ - oldest};
}
bool MockSession::trip(Fault f) {
    if (frame_.mode == Mode::shutdown)
        return false;
    if (frame_.mode != Mode::fault || f == Fault::emergency)
        frame_.fault = f;
    frame_.mode = Mode::fault;
    zero();
    record();
    return false;
}
void MockSession::shutdown(bool mockResponsive) {
    if (frame_.mode == Mode::shutdown)
        return;
    responsive_ = mockResponsive;
    zero();
    frame_.mode = Mode::shutdown;
    record();
}
ConfigError MockSession::reload(std::string_view text) {
    ConfigError err;
    auto next = ConfigSnapshot::load(text, err);
    if (frame_.mode == Mode::shutdown)
        return {"config.session", ConfigIssue::relation};
    if (!err && next->get().revision <= config_.get().revision)
        err = {"config.revision", ConfigIssue::revision};
    reloadFailed_ = bool(err);
    trip(Fault::configuration);
    if (!err) {
        config_ = *next; // Single-caller transaction. No old command, gain or slew history survives.
        frame_.composition = {};
        frame_.postGain = {};
        frame_.clips = frame_.clipDuration = 0;
        zero();
    }
    return err;
}
bool MockSession::observe(Ns now, Signals s) {
    if (frame_.mode == Mode::shutdown)
        return false;
    responsive_ = s.mockResponsive;
    const bool backward = now < now_;
    if (!backward)
        now_ = now;
    if (s.emergency)
        return trip(Fault::emergency);
    if (backward || !now)
        return trip(Fault::clock);
    if (!s.connected)
        return trip(Fault::disconnect);
    if (!s.focused)
        return trip(Fault::focus);
    if (!s.owner)
        return trip(Fault::ownership);
    if (s.paused)
        return trip(Fault::pause);
    if (!responsive_)
        return trip(Fault::acknowledgement);
    if (reloadFailed_)
        return trip(Fault::configuration);
    return true;
}

bool MockSession::sources(const InputFrame& in, const TelemetryFrame& t, const InputFrame* priorInput,
                          const TelemetryFrame* priorTelemetry, bool keepRequired, Eligibility& status) {
    const auto& cfg = config_.get();
    const auto error =
        validate(in.header, Source::input, session_, now_, priorInput ? &priorInput->header : nullptr);
    if (error != Fault::none)
        return trip(error);
    if (!validInput(in))
        return trip(Fault::payload);
    if (now_ - in.header.sampled >= cfg.age.input)
        return trip(Fault::staleInput);
    const Mask required = cfg.required | pinned_ | (keepRequired ? frame_.required : 0);
    status = inspect(t, capabilities_, session_, now_, cfg.age, policy_, cfg.domain, required,
                     (cfg.flags & 1) != 0, priorTelemetry, &history_);
    if (status.fault != Fault::none)
        return trip(status.fault);
    const auto* range = std::get_if<double>(&t.fields[2][0].value);
    if (!range)
        return trip(Fault::payload);
    if (std::abs(in.rimRad) > *range / 2)
        return trip(Fault::number);
    if (const auto f = coherent(in, t, {rims_.data(), std::min(rimCount_, rimHistory)}); f != Fault::none)
        return trip(f);
    return true;
}
void MockSession::accept(const InputFrame& in, const TelemetryFrame& t, bool freshInput) {
    input_ = in;
    telemetry_ = t;
    remember(t, history_);
    if (freshInput)
        rims_[rimCount_++ % rimHistory] = {in.header.sampled, in.rimRad, in.velocity};
}
Ns MockSession::validUntil() const noexcept {
    if (frame_.mode != Mode::armed && frame_.mode != Mode::active)
        return 0;
    const auto& cfg = config_.get();
    const auto at = [](Ns base, Ns span) { return base > UINT64_MAX - span ? UINT64_MAX : base + span; };
    Ns end = std::min({at(updated_, cfg.timeout), at(input_.header.sampled, cfg.age.input),
                       at(telemetry_.header.sampled, cfg.age.telemetry)});
    if (frame_.mode == Mode::active)
        end = std::min(end, at(command_.issued, command_.lifetime));
    const Mask required = cfg.required | pinned_ | frame_.required;
    for (unsigned i = 0; i < fieldCount; ++i)
        if (required & tel(i + 1))
            for (unsigned j = 0; j < (registry[i].wheel ? 2u : 1u); ++j)
                end = std::min(end, at(telemetry_.fields[i][j].sampled,
                                       fieldExpiry(i + 1, cfg.age, telemetry_.nativePeriod)));
    return end;
}
bool MockSession::enable(Mode from, Ns now, Signals s, Session next, const AdapterCapabilities& c, Policy p,
                         const InputFrame& in, const TelemetryFrame& t) {
    if (!observe(now, s))
        return false;
    if (frame_.mode != from)
        return trip(Fault::invalidState);
    if (!sequence(next.epoch) || next.epoch <= session_.epoch)
        return trip(Fault::epoch);
    if (next.config != config_.get().revision || c.revision != config_.get().capabilityRevision)
        return trip(Fault::revision);
    if (!next.clock || (session_.clock && session_.clock != next.clock))
        return trip(Fault::clock);
    // A rejected epoch is consumed. Never attach a previous session's sources to it.
    session_ = next;
    capabilities_ = c;
    policy_ = p;
    pinned_ = 0;
    frame_ = {};
    input_ = {};
    telemetry_ = {};
    history_ = {}; // Chronology and authority history are scoped to one epoch.
    rimCount_ = 0;
    updated_ = armed_ = now;
    Eligibility status;
    if (!sources(in, t, nullptr, nullptr, true, status))
        return false;
    accept(in, t, true);
    pinned_ = frame_.required = status.required;
    frame_.missingOptional = status.missingOptional;
    frame_.tier = p.tier;
    frame_.mode = Mode::armed;
    zero();
    record();
    return true;
}
bool MockSession::arm(Ns now, Signals s, Session next, const AdapterCapabilities& c, Policy p,
                      const InputFrame& in, const TelemetryFrame& t) {
    return enable(Mode::idle, now, s, next, c, p, in, t);
}
bool MockSession::rearm(Ns now, Signals s, Session next, const AdapterCapabilities& c, Policy p,
                        const InputFrame& in, const TelemetryFrame& t) {
    return enable(Mode::fault, now, s, next, c, p, in, t);
}
bool MockSession::checkPrior(Ns now, Signals s) {
    if (!observe(now, s))
        return false;
    if (frame_.mode != Mode::active && frame_.mode != Mode::armed)
        return false;
    if (frame_.mode == Mode::active && now - command_.issued >= command_.lifetime)
        return trip(Fault::expired);
    if (now - updated_ >= config_.get().timeout)
        return trip(Fault::service);
    Eligibility status;
    if (!sources(input_, telemetry_, nullptr, nullptr, true, status))
        return false;
    frame_.missingOptional = status.missingOptional;
    return true;
}
bool MockSession::inhibit(Ns now, Signals s, Fault why) {
    if (!observe(now, s))
        return false;
    return trip(why == Fault::none || why > Fault::oscillation ? Fault::invalidState : why);
}
bool MockSession::tick(Ns now, Signals s) {
    if (!checkPrior(now, s))
        return false;
    record();
    return true;
}
bool MockSession::submit(Ns now, Signals s, const InputFrame& in, const TelemetryFrame& t,
                         const TorqueCommandV2& cmd, std::span<const FfbComponent> components) {
    return submit(now, s, Hold{}, in, t, cmd, components);
}
bool MockSession::submit(Ns now, Signals s, Hold held, const InputFrame& in, const TelemetryFrame& t,
                         const TorqueCommandV2& cmd, std::span<const FfbComponent> components) {
    // Check previously accepted work BEFORE replacement, even on a healthy new frame.
    if (!checkPrior(now, s))
        return false;
    // A held source is the exact accepted record, never a renewed or edited one. Fresh sources advance.
    if ((held.input && !(in == input_)) || (held.telemetry && !(t == telemetry_)))
        return trip(Fault::order);
    Eligibility status;
    if (!sources(in, t, held.input ? nullptr : &input_, held.telemetry ? nullptr : &telemetry_, false, status))
        return false;
    const auto& cfg = config_.get();
    const bool active = frame_.mode == Mode::active;
    const auto h =
        validate(cmd.header, Source::command, session_, now, active ? &command_.header : nullptr);
    if (h != Fault::none)
        return trip(h);
    if (!cmd.valid)
        return trip(Fault::invalidState);
    if (cmd.inputSeq != in.header.seq || cmd.telemetrySeq != t.header.seq)
        return trip(Fault::reference);
    if (cmd.header.sampled < std::max({armed_, in.header.captured, t.header.captured}) ||
        cmd.issued < cmd.header.captured || cmd.issued > now || (active && cmd.issued <= command_.issued))
        return trip(Fault::time);
    if (!cmd.lifetime || cmd.lifetime > cfg.lifetime || cmd.lifetime > cfg.maxLife)
        return trip(Fault::lease);
    if (now - cmd.issued >= cmd.lifetime)
        return trip(Fault::expired);
    const auto request = cmd.torque.read(cfg.domain);
    const auto cap = cfg.magnitude.read(cfg.domain);
    const auto previous = frame_.limited.read(cfg.domain);
    if (!request || !cap || !previous || cfg.slew.domain != cfg.domain)
        return trip(Fault::domain);
    Composition mix;
    const auto error = compose(components, cfg.domain, capabilities_.coverage, cmd.inputSeq,
                               cmd.telemetrySeq, status.usable, mix);
    if (error != Fault::none)
        return trip(error);
    if (mix.total != cmd.torque)
        return trip(Fault::component);
    Mask used = 0;
    for (const auto& item : components) {
        used |= item.fields;
        // REF-01/11 Tier A: synthetic components only, confidence NONE by design.
        if (policy_.tier == Tier::A &&
            (item.provenance != Provenance::SYNTHETIC || item.confidence != Confidence::none))
            return trip(Fault::component);
        if (item.id == ComponentId::native && policy_.tier != Tier::C1)
            return trip(Fault::component);
        if (item.id == ComponentId::native) {
            // Only column N*m binds to the supplied value. Rack force has no conversion contract.
            const auto* native = std::get_if<double>(&t.fields[28][0].value);
            if (capabilities_.native != Native::column || !native || item.torque.read(Domain::NM) != *native)
                return trip(Fault::reference);
        }
    }
    if (policy_.tier == Tier::C1 && mix.components[0].id != ComponentId::native)
        return trip(Fault::component);
    const double gained = *request * cfg.mixGain * cfg.userGain;
    const double target = std::clamp(gained, -*cap, *cap);
    const auto elapsed = now - updated_;
    const double bound = cfg.slew.perSecond * (double(elapsed) / double(second));
    const double limited = std::clamp(target, *previous - bound, *previous + bound);
    if (!std::isfinite(gained) || !std::isfinite(bound) || !std::isfinite(limited))
        return trip(Fault::number);

    accept(in, t, !held.input);
    command_ = cmd;
    frame_.lease = {cmd.header.seq, cmd.inputSeq, cmd.telemetrySeq, cmd.issued, cmd.lifetime};
    frame_.composition = mix;
    frame_.postGain = tagged(cfg.domain, gained);
    frame_.limited = tagged(cfg.domain, limited);
    frame_.clipped = target != gained;
    if (frame_.clipped) {
        ++frame_.clips;
        frame_.clipDuration += elapsed;
    }
    frame_.slewed = limited != target;
    frame_.requestedZero = frame_.acknowledgedMockZero = limited == 0;
    frame_.mode = Mode::active;
    if (cfg.domain == Domain::NM)
        frame_.observations.requested = Nm(*request);
    else
        frame_.observations.demand = Normalized(*request);
    frame_.required = status.required | used;
    frame_.missingOptional = status.missingOptional;
    record();
    updated_ = now;
    return true;
}
std::optional<safety::TorqueCommand> MockSession::bridgeToV1Mock(Ns now, Signals s) {
    if (!tick(now, s) || frame_.mode != Mode::active || command_.lifetime > safety::Supervisor::maxLifeNs)
        return {};
    const auto nm = frame_.limited.read(Domain::NM);
    if (!nm)
        return {};
    return safety::TorqueCommand{1, command_.header.seq, command_.issued, command_.lifetime, -*nm, true};
}
} // namespace rd::ffb
