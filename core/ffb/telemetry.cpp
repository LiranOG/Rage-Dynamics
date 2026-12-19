#include "telemetry.hpp"
#include <algorithm>
#include <cmath>

namespace rd::ffb {
Support AdapterCapabilities::support(unsigned n) const noexcept {
    const auto b = tel(n);
    if (unavailable & b)
        return Support::unavailable;
    if (supported & b)
        return Support::available;
    return unsupported & b ? Support::unsupported : Support::unknown;
}
Fault validate(const AdapterCapabilities& c) noexcept {
    if (c.version != schema)
        return Fault::version;
    if (!c.valid || !c.adapter || !c.build || !c.revision || !known(c.provenance))
        return Fault::capabilities;
    if (c.layout != Layout::fourFrontSteer)
        return Fault::layout;
    if (c.frame != Frame::vehicle || c.sign != Sign::left)
        return Fault::coordinate;
    if (((c.supported | c.unsupported) & ~allFields) || (c.supported & c.unsupported) ||
        (c.unavailable & ~c.supported) || !c.coverage.valid())
        return Fault::mask;
    if (c.native > Native::rack ||
        (!(c.supported & tel(29)) &&
         (c.native != Native::unknown || c.coverage.included || c.coverage.excluded)))
        return Fault::capabilities;
    for (unsigned i = 0; i < fieldCount; ++i) {
        if (!(c.supported & tel(i + 1))) {
            if (c.units[i] != Unit{} || c.semantics[i])
                return Fault::capabilities;
            continue;
        }
        auto u = registry[i].unit;
        if (i == 28 && c.native == Native::rack)
            u = Unit::newtons;
        if (i == 37 && c.units[i] == Unit::nm)
            u = Unit::nm;
        if (c.units[i] != u || c.semantics[i] != i + 1)
            return Fault::capabilities;
    }
    return Fault::none;
}
namespace {
bool validPayload(unsigned n, const Payload& v, const TelemetryFrame& t, const AdapterCapabilities& c) {
    const auto kind = registry[n - 1].kind;
    if (auto p = std::get_if<double>(&v)) {
        if (!std::isfinite(*p))
            return false;
        switch (kind) {
        case Kind::positive:
            return *p > 0 && (n != 41 || *p == t.stepSeconds);
        case Kind::normalized:
            return std::abs(*p) <= 1;
        case Kind::load:
            return *p >= 0;
        case Kind::scalar:
            return true;
        default:
            return false;
        }
    }
    if (auto p = std::get_if<Vector>(&v)) {
        const auto [x, y, z] = *p;
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
            return false;
        if (kind == Kind::heading)
            return std::abs(std::hypot(x, y, z) - 1) <= 1e-9;
        if (kind == Kind::cg)
            return x > 0 && y > 0 && z >= 0 && std::isfinite(x + y);
        return kind == Kind::vector;
    }
    if (auto p = std::get_if<Dimensions>(&v))
        return kind == Kind::dimensions && std::isfinite(p->wheelbase) && p->wheelbase > 0 &&
               std::isfinite(p->track) && p->track > 0;
    if (auto p = std::get_if<Damage>(&v))
        return kind == Kind::damage && *p >= Damage::intact && *p <= Damage::burst;
    if (auto p = std::get_if<Material>(&v))
        return kind == Kind::material && *p >= Material::paved && *p <= Material::other;
    if (auto p = std::get_if<Vehicle>(&v))
        return kind == Kind::vehicle && (*p == Vehicle::car || *p == Vehicle::unsupported);
    if (auto p = std::get_if<Ownership>(&v))
        return kind == Kind::owner && p->vehicle;
    if (auto p = std::get_if<Id>(&v))
        return (kind == Kind::tick && *p == t.physicsSeq) ||
               (kind == Kind::timestamp && *p == t.header.sampled);
    if (auto p = std::get_if<Build>(&v))
        return kind == Kind::build && *p == Build{c.build, c.supported};
    return kind == Kind::flag && std::holds_alternative<bool>(v);
}

Fault masks(const TelemetryFrame& t, const AdapterCapabilities& c) {
    if ((t.present & ~c.supported) || (t.present & c.unavailable) || (t.valid & ~t.present))
        return Fault::mask;
    Mask present = 0, valid = 0;
    for (unsigned j = 0; j < 4; ++j) {
        const auto p = t.wheelPresent[j], v = t.wheelValid[j];
        if ((p & ~wheels) || (v & ~p))
            return Fault::mask;
        present |= p;
        valid |= v;
    }
    return (t.present & wheels) == present && (t.valid & wheels) == valid ? Fault::none : Fault::mask;
}

Fault samples(Eligibility& e, const TelemetryFrame& t, const AdapterCapabilities& c, Ns now, Freshness age,
              const TelemetryFrame* prior, const Chronology* history) {
    e.usable = t.valid;
    for (unsigned i = 0; i < fieldCount; ++i) {
        const unsigned n = i + 1;
        const Mask bit = tel(n);
        const bool wheel = registry[i].wheel;
        const Ns expiry = fieldExpiry(n, age, t.nativePeriod);
        for (unsigned j = 0; j < 4; ++j) {
            const auto& s = t.fields[i][j];
            const bool present = wheel ? (t.wheelPresent[j] & bit) != 0 : j == 0 && (t.present & bit);
            const bool requiredLane = wheel ? j < 2 : j == 0;
            if (requiredLane && wheel && !(t.wheelValid[j] & bit))
                e.usable &= ~bit;
            if (!present) {
                if (s != Sample{})
                    return Fault::mask;
                continue;
            }
            if (!s.sampled || s.sampled > t.header.sampled)
                return Fault::time;
            if (n == 42 && s.sampled != t.header.sampled)
                return Fault::time;
            if (!s.evidence || (s.quality != Quality::verified && s.quality != Quality::unverified) ||
                !known(s.provenance) || !validPayload(n, s.value, t, c))
                return Fault::payload;
            if (prior) {
                const auto& old = prior->fields[i][j];
                if (s.sampled < old.sampled || (s.sampled == old.sampled && s != old))
                    return Fault::order;
            }
            // Chronology survives absence. A repeated sample keeps its original time and cannot become valid.
            if (history && (history->seen[j] & bit)) {
                const auto& old = history->last[i][j];
                const bool valid = ((wheel ? t.wheelValid[j] : t.valid) & bit) != 0;
                if (s.sampled < old.sampled ||
                    (s.sampled == old.sampled && (s != old || (valid && !(history->valid[j] & bit)))))
                    return Fault::order;
            }
            if (requiredLane && now - s.sampled >= expiry) {
                e.stale |= bit;
                e.usable &= ~bit;
            }
            if (requiredLane && n != 3 && s.quality != Quality::verified)
                e.usable &= ~bit;
        }
    }
    return Fault::none;
}

Fault dependencies(Eligibility& e, const TelemetryFrame& t, const AdapterCapabilities& c, Policy p,
                   Domain d, bool allowUnverified) {
    const auto has = [&](Mask bits) { return (e.usable & bits) == bits; };
    const auto& fields = t.fields;
    if (!known(d))
        return Fault::domain;
    if (p.context != Context::gameFixture && p.context != Context::benchMock)
        return Fault::invalidState;
    const bool game = p.context == Context::gameFixture;
    e.required |= bench | (game ? lifecycle : 0);
    if (p.profileFields & ~allFields || (p.profileFields && !p.profileEvidence))
        return Fault::mask;
    Mask optional = tel(4) | tel(39) | tel(12);
    switch (p.tier) {
    case Tier::A:
        break;
    case Tier::B:
        e.required |= bMotion;
        e.required |= has(tel(10)) || !p.mapEvidence ? tel(10) : steeringMap;
        if (!p.derivativeEvidence || has(tel(7)))
            e.required |= tel(7);
        if (d == Domain::NM) {
            e.required |= bProfile;
            if ((p.profileFields & bProfile) != bProfile)
                return Fault::dependency;
        }
        optional |= tel(13) | tel(22) | tel(30) | tel(31) | tel(32) | tel(34) | tel(35) | tel(37) | tel(38);
        break;
    case Tier::C1:
        e.required |= tel(29);
        if (d != Domain::NM || c.native == Native::unknown || (c.native == Native::rack && !p.rackGeometry))
            return Fault::dependency;
        if (has(tel(29)) && (fields[28][0].quality != Quality::verified ||
                             fields[28][0].provenance != Provenance::MEASURED))
            return Fault::dependency;
        break;
    case Tier::C2:
        e.required |= cWheel;
        e.required |= has(tel(17)) ? tel(17) : cKinematics;
        e.required |= has(tel(26)) || !p.modelEvidence ? tel(26) : tel(22);
        optional |= tel(18) | tel(19) | tel(20) | tel(21) | tel(24) | tel(25) | tel(27) | tel(28) |
                    tel(34) | tel(35) | tel(36) | tel(37) | tel(38);
        break;
    default:
        return Fault::invalidState;
    }
    e.missingOptional = optional & ~e.required & ~e.usable;
    if (e.stale & e.required)
        return Fault::staleTelemetry;
    if (!has(e.required))
        return Fault::dependency;
    if (fields[2][0].quality != Quality::verified && (game || !allowUnverified))
        return Fault::dependency;
    // Usability implies these alternatives. Checked access keeps this noexcept path non-terminating.
    const auto* angle = std::get_if<double>(&fields[0][0].value);
    const auto* range = std::get_if<double>(&fields[2][0].value);
    const auto* focused = std::get_if<bool>(&fields[44][0].value);
    if (!angle || !range || !focused)
        return Fault::payload;
    if (std::abs(*angle) > *range / 2)
        return Fault::number;
    if (!*focused)
        return Fault::focus;
    if (game) {
        const auto* paused = std::get_if<bool>(&fields[43][0].value);
        const auto* owner = std::get_if<Ownership>(&fields[42][0].value);
        const auto* vehicle = std::get_if<Vehicle>(&fields[47][0].value);
        if (!paused || !owner || !vehicle)
            return Fault::payload;
        if (*paused)
            return Fault::pause;
        if (*owner != Ownership{p.vehicle, true})
            return Fault::ownership;
        if (*vehicle != Vehicle::car)
            return Fault::layout;
    }
    return Fault::none;
}
} // namespace
Ns fieldExpiry(unsigned n, Freshness age, Ns nativePeriod) noexcept {
    return n <= 2 ? std::min(age.input, age.field)
                  : std::min({age.telemetry, age.field, nativePeriod * (n == 29 ? 2 : 3)});
}
void remember(const TelemetryFrame& t, Chronology& h) noexcept {
    for (unsigned i = 0; i < fieldCount; ++i) {
        const Mask bit = tel(i + 1);
        const bool wheel = registry[i].wheel;
        for (unsigned j = 0; j < (wheel ? 4u : 1u); ++j) {
            if (!((wheel ? t.wheelPresent[j] : t.present) & bit))
                continue;
            h.last[i][j] = t.fields[i][j];
            h.seen[j] |= bit;
            h.valid[j] = ((wheel ? t.wheelValid[j] : t.valid) & bit) ? h.valid[j] | bit : h.valid[j] & ~bit;
        }
    }
}
Fault coherent(const InputFrame& in, const TelemetryFrame& t, std::span<const RimObservation> accepted) noexcept {
    // WP03 steeringRad = steering x (rotation / 2) with positive rotation: one observation, one sign.
    if ((in.steering > 0) != (in.rimRad > 0) || (in.steering < 0) != (in.rimRad < 0))
        return Fault::reference;
    for (unsigned n : {1u, 2u}) {
        if (!(t.valid & tel(n)))
            continue; // Invalid echoes are not observations. Required usability is enforced elsewhere.
        const auto& echo = t.fields[n - 1][0];
        const auto* v = std::get_if<double>(&echo.value);
        if (!v)
            return Fault::payload;
        const auto same = [&](double angle, double velocity) { return *v == (n == 1 ? angle : velocity); };
        if (echo.sampled > in.header.sampled)
            return Fault::reference;
        if (echo.sampled == in.header.sampled) {
            if (!same(in.rimRad, in.velocity))
                return Fault::reference;
            continue;
        }
        for (const auto& o : accepted)
            if (o.sampled == echo.sampled && !same(o.angle, o.velocity))
                return Fault::reference;
    }
    return Fault::none;
}
namespace {
// Frame-level structural checks, in the historical inspect() order.
Fault frame(const TelemetryFrame& t, const AdapterCapabilities& c, Session session, Ns now, Freshness age,
            const TelemetryFrame* prior) noexcept {
    if (auto error = validate(c); error != Fault::none)
        return error;
    if (auto error = validate(t.header, Source::telemetry, session, now, prior ? &prior->header : nullptr);
        error != Fault::none)
        return error;
    if (t.capabilityRevision != c.revision || t.adapter != c.adapter || t.build != c.build)
        return Fault::capabilities;
    if (t.layout != c.layout)
        return Fault::layout;
    if (prior && (t.nativePeriod != prior->nativePeriod || t.adapter != prior->adapter ||
                  t.build != prior->build || t.capabilityRevision != prior->capabilityRevision))
        return Fault::capabilities;
    if (!sequence(t.physicsSeq) || (prior && t.physicsSeq <= prior->physicsSeq))
        return Fault::order;
    if (!std::isfinite(t.stepSeconds) || t.stepSeconds <= 0 || t.stepSeconds >= 1 || !t.nativePeriod ||
        t.nativePeriod >= second)
        return Fault::time;
    if (now - t.header.sampled >= age.telemetry)
        return Fault::staleTelemetry;
    return Fault::none;
}
} // namespace
Fault structure(const TelemetryFrame& t, const AdapterCapabilities& c, Session session, Ns now, Freshness age,
                const TelemetryFrame* prior, const Chronology* history) noexcept {
    if (auto error = frame(t, c, session, now, age, prior); error != Fault::none)
        return error;
    if (auto error = masks(t, c); error != Fault::none)
        return error;
    Eligibility unused{}; // samples() also derives usability; only its structural verdict is kept here.
    return samples(unused, t, c, now, age, prior, history);
}
Eligibility inspect(const TelemetryFrame& t, const AdapterCapabilities& c, Session session, Ns now,
                    Freshness age, Policy policy, Domain d, Mask required, bool allowUnverified,
                    const TelemetryFrame* prior, const Chronology* history) noexcept {
    Eligibility e{};
    e.required = required;
    if (auto error = frame(t, c, session, now, age, prior); error != Fault::none)
        return {error};
    if (required & ~allFields)
        return {Fault::mask};
    if (auto error = masks(t, c); error != Fault::none)
        return {error};
    if (auto error = samples(e, t, c, now, age, prior, history); error != Fault::none)
        return {error};
    e.fault = dependencies(e, t, c, policy, d, allowUnverified);
    return e;
}
} // namespace rd::ffb
