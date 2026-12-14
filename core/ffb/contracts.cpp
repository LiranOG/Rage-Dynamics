#include "telemetry.hpp"
#include <algorithm>
#include <cmath>

namespace rd::ffb {
std::optional<double> Torque::read(Domain expected) const noexcept {
    if (domain != expected)
        return {};
    if (auto p = std::get_if<Nm>(&amount); domain == Domain::NM && p && std::isfinite(p->value))
        return p->value;
    if (auto p = std::get_if<Normalized>(&amount);
        domain == Domain::NORMALIZED && p && std::isfinite(p->value) && std::abs(p->value) <= 1)
        return p->value;
    return {};
}

Fault validate(const Header& h, Source stream, Session s, Ns now, const Header* prior) noexcept {
    if (h.version != schema)
        return Fault::version;
    if (stream < Source::input || stream > Source::diagnostics || h.source != stream)
        return Fault::source;
    if (!sequence(h.epoch) || h.epoch != s.epoch)
        return Fault::epoch;
    if (!h.config || h.config != s.config)
        return Fault::revision;
    if (!h.clock || h.clock != s.clock)
        return Fault::clock;
    if (h.frame != Frame::vehicle || h.sign != Sign::left)
        return Fault::coordinate;
    if (h.reasons)
        return Fault::invalidState;
    if (!h.sampled || h.sampled > h.captured || h.captured > now)
        return Fault::time;
    if (prior && (prior->source != stream || prior->epoch != s.epoch || prior->config != s.config ||
                  prior->clock != s.clock || !sequence(prior->seq)))
        return Fault::reference;
    if (!sequence(h.seq) ||
        (prior && (h.seq <= prior->seq || h.sampled < prior->sampled || h.captured < prior->captured ||
                   (stream != Source::diagnostics && h.sampled == prior->sampled))))
        return Fault::order;
    return Fault::none;
}
bool validInput(const InputFrame& f) noexcept {
    auto pedal = [](double v) { return std::isfinite(v) && v >= 0 && v <= 1; };
    return f.valid && std::isfinite(f.steering) && std::abs(f.steering) <= 1 && std::isfinite(f.rimRad) &&
           std::isfinite(f.velocity) && std::isfinite(f.yaw) && pedal(f.accelerator) && pedal(f.brake) &&
           (!f.clutch || pedal(*f.clutch));
}
std::optional<InputFrame> canonical(const LegacyObservation& o, Session s, Ns captured) noexcept {
    const auto& r = o.sample;
    if (o.version != InputState::version || o.frame != Frame::wp03 || o.sign != Sign::right || !r.status ||
        r.timestamp <= 0 || !r.steering || !r.steeringRad || !r.accelerator || !r.brake)
        return {};
    Header h{schema,  Source::input, s.epoch, r.sequence,     Ns(r.timestamp), captured,
             s.clock, s.config,      0,       Frame::vehicle, Sign::left};
    InputFrame f{h,        -*r.steering, -*r.steeringRad, -o.velocity, -o.yaw, *r.accelerator, *r.brake,
                 r.clutch, true};
    if (validate(h, Source::input, s, captured) != Fault::none || !validInput(f))
        return {};
    return f;
}
bool Coverage::valid() const noexcept {
    return !(included & excluded) &&
           !((included | excluded) & ~(contributions & ~contribution(ComponentId::native)));
}
Fault compose(std::span<const FfbComponent> list, Domain domain, Coverage coverage, Id input, Id telemetry,
              Mask usable, Composition& out) noexcept {
    out = {};
    if (!known(domain))
        return Fault::domain;
    if (!coverage.valid() || (usable & ~allFields))
        return Fault::mask;
    if (!sequence(input) || !sequence(telemetry))
        return Fault::reference;
    if (list.empty() || list.size() > capacity)
        return Fault::component;
    Composition result;
    Mask seen = 0;
    for (const auto& c : list) {
        const auto bit = contribution(c.id);
        if (!bit || (seen & bit) || !c.valid || c.reasons || !known(c.provenance) ||
            c.confidence > Confidence::high)
            return Fault::component;
        if (!c.torque.read(domain))
            return Fault::domain;
        if (c.inputSeq != input || c.telemetrySeq != telemetry)
            return Fault::reference;
        if ((c.fields & ~usable) || (c.provenance == Provenance::MEASURED && !c.fields))
            return Fault::dependency;
        const bool native = c.id == ComponentId::native;
        if (c.inclusion != (native ? (bit | coverage.included) : bit))
            return Fault::mask;
        if (native &&
            (domain != Domain::NM || c.provenance != Provenance::MEASURED || !(c.fields & tel(29))))
            return Fault::component;
        if (!native && (c.fields & tel(29)))
            return Fault::overlap;
        seen |= bit;
        result.components[result.count++] = c;
    }
    // A native steering channel always owns alignment. Unknown coverage cannot be stacked.
    const Mask secondary = seen & ~contribution(ComponentId::native);
    const Mask restoring = contribution(ComponentId::aligning) | contribution(ComponentId::centring);
    if ((seen & contribution(ComponentId::native)) &&
        ((secondary & ~coverage.excluded) || (secondary & restoring)))
        return Fault::overlap;
    if ((seen & restoring) == restoring)
        return Fault::overlap;
    std::sort(result.components.begin(), result.components.begin() + result.count,
              [](const auto& a, const auto& b) { return a.id < b.id; });
    double sum = 0;
    for (std::size_t i = 0; i < result.count; ++i) {
        sum += *result.components[i].torque.read(domain);
        if (!std::isfinite(sum))
            return Fault::number;
    }
    result.total = domain == Domain::NM ? Torque(Nm(sum)) : Torque(Normalized(sum));
    if (!result.total.read(domain))
        return Fault::number;
    out = result;
    return Fault::none;
}
} // namespace rd::ffb
