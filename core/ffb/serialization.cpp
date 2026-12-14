#include "mock.hpp"
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

namespace rd::ffb {
// Offline only. Serialize named members in a fixed order, never the C++ object representation.
std::optional<std::string> serialize(const FfbFrame& f) {
    const auto& h = f.header;
    Header clean = h;
    clean.reasons = 0;
    if (validate(clean, Source::diagnostics, {h.epoch, h.clock, h.config}, h.captured) != Fault::none ||
        f.tier < Tier::A || f.tier > Tier::C2 || f.blend != Blend::off || f.mode < Mode::armed ||
        f.mode > Mode::shutdown || f.fault > Fault::oscillation ||
        h.reasons != (f.fault == Fault::none ? 0 : Mask{1} << unsigned(f.fault)) ||
        (f.mode == Mode::fault && f.fault == Fault::none) ||
        ((f.mode == Mode::active || f.mode == Mode::armed) && f.fault != Fault::none) ||
        ((f.required | f.missingOptional) & ~allFields) || (f.required & f.missingOptional) ||
        f.observations.estimated || f.observations.measuredRim)
        return {};
    const auto domain = f.limited.domain;
    const auto limit = f.limited.read(domain);
    if (!limit || f.requestedZero != (*limit == 0) || (f.acknowledgedMockZero && !f.requestedZero) ||
        (f.mode != Mode::active && !f.requestedZero))
        return {};
    const auto& lease = f.lease;
    const auto& mix = f.composition;
    if (mix.count > capacity)
        return {};
    if (f.mode == Mode::active) {
        if (!sequence(lease.command) || !sequence(lease.input) || !sequence(lease.telemetry) ||
            !lease.issued || lease.issued > h.captured || !lease.lifetime || lease.lifetime > second ||
            h.captured - lease.issued >= lease.lifetime || !mix.count)
            return {};
    } else if (lease.command || lease.input || lease.telemetry || lease.issued || lease.lifetime)
        return {};
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    out << "{\"header\":[" << h.version << ',' << unsigned(h.source) << ',' << h.epoch << ',' << h.seq
        << ',' << h.sampled << ',' << h.captured << ',' << h.clock << ',' << h.config << ',' << h.reasons
        << ',' << unsigned(h.frame) << ',' << unsigned(h.sign) << "],\"tier\":" << unsigned(f.tier)
        << ",\"domain\":\"" << (domain == Domain::NM ? "NM" : "NORMALIZED") << "\",\"ages_ns\":["
        << f.ages.input << ',' << f.ages.telemetry << ',' << f.ages.oldestRequired << "],\"periods_ns\":["
        << f.nativePeriod << ',' << f.processingInterval << "],\"fields\":[" << f.required << ','
        << f.missingOptional << "],\"components\":[";
    Mask seen = 0;
    double sum = 0;
    for (std::size_t i = 0; i < mix.count; ++i) {
        const auto& a = mix.components[i];
        auto v = a.torque.read(domain);
        const auto bit = contribution(a.id);
        if (!v || !bit || !a.valid || a.reasons || !known(a.provenance) ||
            a.confidence > Confidence::high || (i && mix.components[i - 1].id >= a.id) ||
            (a.inclusion & ~contributions) || !(bit & a.inclusion) || (a.inclusion & seen) ||
            (a.fields & ~allFields) || !sequence(a.inputSeq) || !sequence(a.telemetrySeq) ||
            (f.mode == Mode::active && (a.inputSeq != lease.input || a.telemetrySeq != lease.telemetry)))
            return {};
        seen |= a.inclusion;
        sum += *v;
        if (i)
            out << ',';
        out << '[' << unsigned(a.id) << ',' << unsigned(a.provenance) << ',' << *v << ',' << a.inclusion
            << ',' << unsigned(a.confidence) << ',' << a.inputSeq << ',' << a.telemetrySeq << ','
            << a.fields << ',' << a.valid << ',' << a.reasons << ']';
    }
    out << "],\"target\":";
    if (mix.count) {
        auto total = mix.total.read(domain), post = f.postGain.read(domain);
        if (!total || *total != sum || !post)
            return {};
        out << *total << ",\"post_gain\":" << *post;
    } else {
        if (mix.total != Torque{} || f.postGain != Torque{})
            return {};
        out << "null,\"post_gain\":null";
    }
    out << ",\"limited\":" << *limit << ",\"clip\":[" << f.clips << ',' << f.clipDuration << ','
        << f.clipped << "],\"slewed\":" << f.slewed << ",\"blend\":" << unsigned(f.blend)
        << ",\"fault\":" << unsigned(f.fault) << ",\"mode\":" << unsigned(f.mode) << ",\"lease\":["
        << lease.command << ',' << lease.input << ',' << lease.telemetry << ',' << lease.issued << ','
        << lease.lifetime << "],\"zero\":[" << f.requestedZero << ',' << f.acknowledgedMockZero << ']';
    if (f.observations.requested) {
        if (domain != Domain::NM || f.mode != Mode::active || f.observations.requested->value != sum)
            return {};
        out << ",\"requested_nm\":" << sum;
    }
    if (f.observations.demand) {
        if (domain != Domain::NORMALIZED || f.mode != Mode::active || f.observations.demand->value != sum)
            return {};
        out << ",\"normalized_demand\":" << sum;
    }
    out << '}';
    if (!out)
        return {};
    return out.str();
}
std::optional<std::string> serialize(const SessionEvent& e) {
    if (e.kind < EventKind::armRejected || e.kind > EventKind::inhibited || !e.time || !sequence(e.candidateEpoch) ||
        e.fault == Fault::none || e.fault > Fault::oscillation || e.mode > Mode::shutdown)
        return {};
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "{\"event\":[1," << unsigned(e.kind) << ',' << e.time << "],\"epoch\":[" << e.candidateEpoch << ','
        << e.sessionEpoch << "],\"config\":" << e.configRevision << ",\"fault\":" << unsigned(e.fault)
        << ",\"mode\":" << unsigned(e.mode) << '}';
    if (!out)
        return {};
    return out.str();
}
} // namespace rd::ffb
