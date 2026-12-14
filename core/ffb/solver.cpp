#include "solver.hpp"
#include "keyvalue.hpp"
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

namespace rd::ffb {
namespace {
constexpr std::string_view keys[]{"solver_schema",          "revision",
                                  "domain",                 "command_lifetime_ns",
                                  "centring_enabled",       "centring_budget",
                                  "centring_per_rad",       "damping_enabled",
                                  "damping_budget",         "damping_s_per_rad",
                                  "friction_enabled",       "friction_budget",
                                  "friction_level",         "friction_speed_rad_s",
                                  "lock_enabled",           "lock_budget",
                                  "lock_half_angle_rad",    "lock_stiffness_per_rad",
                                  "lock_damping_s_per_rad", "lock_ramp_rad"};
constexpr unsigned enabledKey[termCount]{4, 7, 10, 14};
struct Bound {
    unsigned key;
    double low, high;
    bool positive; // false: zero allowed
};
// Software format limits only. No device rating, vehicle value or recommendation follows from them.
constexpr Bound bounds[]{{5, 0, 1, false},     {6, 0, 100, false},  {8, 0, 1, false},  {9, 0, 10, false},
                         {11, 0, 1, false},    {12, 0, 1, false},   {13, 0, 1e3, true}, {15, 0, 1, false},
                         {16, 0, 1e3, true},   {17, 0, 1e3, false}, {18, 0, 100, false}, {19, 0, 10, true}};
std::optional<SolverConfig> fail(ConfigError& error, std::string_view key, ConfigIssue why) {
    error = {"config." + std::string(key), why};
    return {};
}
} // namespace

std::optional<SolverConfig> SolverConfig::load(std::string_view text, ConfigError& error) {
    error = {};
    std::array<std::string_view, std::size(keys)> v{};
    if (auto e = detail::lines(text, keys, v)) {
        error = e;
        return {};
    }
    if (v[2] != "NORMALIZED") // X-09: NM and anything else is refused, never reinterpreted.
        return fail(error, keys[2], ConfigIssue::domain);
    SolverData d{};
    if (!detail::number(v[0], d.version))
        return fail(error, keys[0], ConfigIssue::range);
    if (d.version != solverSchema)
        return fail(error, keys[0], ConfigIssue::version);
    if (!detail::number(v[1], d.revision) || !sequence(d.revision))
        return fail(error, keys[1], ConfigIssue::range);
    if (!detail::number(v[3], d.lifetime) || !d.lifetime || d.lifetime > second)
        return fail(error, keys[3], ConfigIssue::range);
    for (std::size_t i = 0; i < termCount; ++i) {
        const auto flag = v[enabledKey[i]];
        if (flag != "0" && flag != "1")
            return fail(error, keys[enabledKey[i]], ConfigIssue::range);
        d.enabled[i] = flag == "1";
    }
    std::array<double, std::size(keys)> x{};
    for (const auto& b : bounds) {
        double& value = x[b.key];
        if (!detail::number(v[b.key], value) || !std::isfinite(value) || value < b.low || value > b.high ||
            (value != 0 && !std::isnormal(value)) || (b.positive && value <= 0))
            return fail(error, keys[b.key], ConfigIssue::range);
    }
    d.budget = {x[5], x[8], x[11], x[15]};
    d.p = {x[6], x[9], x[12], x[13], x[16], x[17], x[18], x[19]};
    bool any = false;
    double total = 0; // Ordered binary64 sum, ascending term order, round to nearest (report 03 section 4).
    for (std::size_t i = 0; i < termCount; ++i) {
        if (!d.enabled[i]) {
            if (d.budget[i] != 0)
                return fail(error, keys[enabledKey[i] + 1], ConfigIssue::relation);
            continue;
        }
        any = true;
        total += d.budget[i];
        if (!(total <= 1))
            return fail(error, "budget_total", ConfigIssue::relation);
    }
    if (!any)
        return fail(error, "enabled", ConfigIssue::relation);
    d.budgetTotal = total;
    return SolverConfig(d);
}

static Evaluation evaluateValidated(const SolverData& c, RimInput r) noexcept {
    Evaluation e{};
    const auto& p = c.p;
    if (!std::isfinite(r.angle) || !std::isfinite(r.velocity) || !std::isfinite(r.halfRange) || !(r.halfRange > 0) ||
        std::abs(r.angle) > r.halfRange) {
        e.fault = Fault::number;
        return e;
    }
    if (c.enabled[3] && !(p.lockAngle < r.halfRange)) {
        e.fault = Fault::dependency; // The wall must lie strictly inside the accepted rim travel.
        return e;
    }
    const double theta = r.angle, omega = r.velocity;
    std::array<double, termCount> raw{};
    raw[0] = -(p.centring * theta);
    raw[1] = -(p.damping * omega);
    raw[2] = -(p.friction * std::clamp(omega / p.frictionSpeed, -1.0, 1.0));
    const double penetration = std::abs(theta) - p.lockAngle;
    if (penetration > 0) {
        const double side = theta > 0 ? 1.0 : -1.0;
        const double outward = std::max(0.0, omega * side);
        const double ramp = std::min(1.0, penetration / p.lockRamp);
        raw[3] = -(side * (p.lockStiffness * penetration + p.lockDamping * ramp * outward));
    }
    double total = 0;
    for (std::size_t i = 0; i < termCount; ++i) {
        auto& t = e.terms[i];
        t.enabled = c.enabled[i];
        t.budget = c.budget[i];
        if (!t.enabled)
            continue;
        if (!std::isfinite(raw[i])) {
            e = {};
            e.fault = Fault::number;
            return e;
        }
        t.raw = raw[i] + 0.0; // Canonical +0 for an exact zero; sign-symmetric otherwise.
        t.limited = std::clamp(t.raw, -t.budget, t.budget);
        t.clip = t.raw - t.limited;
        t.clipped = t.raw != t.limited;
        total += t.limited; // Same order and arithmetic as compose().
    }
    if (!std::isfinite(total) || std::abs(total) > 1) { // Unreachable under the budget policy.
        e = {};
        e.fault = Fault::number;
        return e;
    }
    e.total = total;
    return e;
}

// Raw callers do not hold the loader's proof. Reuse its field bounds before any arithmetic.
Evaluation evaluate(const SolverData& c, RimInput r) noexcept {
    Evaluation bad{};
    bad.fault = Fault::number;
    if (c.version != solverSchema || !sequence(c.revision) || !c.lifetime || c.lifetime > second)
        return bad;
    const auto& p = c.p;
    const double values[]{c.budget[0], p.centring, c.budget[1], p.damping, c.budget[2], p.friction,
                          p.frictionSpeed, c.budget[3], p.lockAngle, p.lockStiffness, p.lockDamping, p.lockRamp};
    static_assert(std::size(values) == std::size(bounds));
    for (unsigned i = 0; i < std::size(values); ++i) {
        const double v = values[i];
        const auto& b = bounds[i];
        if ((!std::isnormal(v) && v != 0) || v < b.low || v > b.high || (b.positive && v <= 0))
            return bad;
    }
    bool any = false;
    double total = 0;
    for (unsigned i = 0; i < termCount; ++i) {
        if (!c.enabled[i] && c.budget[i] != 0)
            return bad;
        any |= c.enabled[i];
        total += c.budget[i];
    }
    return any && total <= 1 && total == c.budgetTotal ? evaluateValidated(c, r) : bad;
}

std::optional<TierASolver> TierASolver::create(const SolverConfig& config, const ConfigData& session,
                                               ConfigError& error) {
    error = {};
    if (session.domain != Domain::NORMALIZED || session.magnitude.domain != Domain::NORMALIZED) {
        error = {"session.domain", ConfigIssue::domain};
        return {};
    }
    if (config.get().lifetime > session.lifetime) {
        error = {"config.command_lifetime_ns", ConfigIssue::relation};
        return {};
    }
    return TierASolver(config.get());
}

Candidate TierASolver::candidate(Ns now, Session s, const InputFrame& in, const TelemetryFrame& t) noexcept {
    Candidate c{};
    if (!now || now <= last_) {
        c.fault = Fault::clock;
        return c;
    }
    last_ = now;
    if (sequence_ >= UINT64_MAX - 1) {
        c.fault = Fault::order;
        return c;
    }
    ++sequence_;
    if (!validInput(in)) {
        c.fault = Fault::payload;
        return c;
    }
    const auto* range = std::get_if<double>(&t.fields[2][0].value);
    if (!(t.present & tel(3)) || !(t.valid & tel(3)) || !range) {
        c.fault = Fault::dependency;
        return c;
    }
    // A01: rim state only from the InputFrame. TEL-01/02 are never read. InputFrame.yaw is never read.
    c.rim = {in.rimRad, in.velocity, *range / 2};
    c.evaluation = evaluateValidated(config_, c.rim);
    if ((c.fault = c.evaluation.fault) != Fault::none)
        return c;
    for (std::size_t i = 0; i < termCount; ++i) {
        const auto& term = c.evaluation.terms[i];
        if (!term.enabled)
            continue;
        const auto id = termId(Term(i));
        c.components[c.count++] = {id,           Provenance::SYNTHETIC, Torque(Normalized(term.limited)),
                                   contribution(id), Confidence::none, in.header.seq, t.header.seq,
                                   termFields(Term(i)), true, 0};
    }
    c.command = {Header{schema, Source::command, s.epoch, sequence_, now, now, s.clock, s.config, 0, Frame::vehicle,
                        Sign::left},
                 now,
                 config_.lifetime,
                 Torque(Normalized(c.evaluation.total)),
                 true,
                 in.header.seq,
                 t.header.seq};
    return c;
}

std::optional<std::string> serialize(const SolverRecord& r) {
    const auto& e = r.evaluation;
    const auto finite = [](double v) { return std::isfinite(v); };
    if (!sequence(r.revision) || !sequence(r.index) || !r.time || !sequence(r.inputSeq) ||
        !sequence(r.telemetrySeq) || e.fault > Fault::oscillation || !finite(r.rim.angle) ||
        !finite(r.rim.velocity) || !finite(r.rim.halfRange) || !finite(e.total))
        return {};
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    out << "{\"solver\":[" << solverSchema << ',' << r.revision << ',' << r.index << ',' << r.time << ','
        << r.inputSeq << ',' << r.telemetrySeq << "],\"rim\":[" << r.rim.angle << ',' << r.rim.velocity << ','
        << r.rim.halfRange << "],\"terms\":[";
    for (std::size_t i = 0; i < termCount; ++i) {
        const auto& t = e.terms[i];
        if (!finite(t.raw) || !finite(t.limited) || !finite(t.clip) || !finite(t.budget) ||
            (!t.enabled && (t.raw != 0 || t.limited != 0 || t.clipped)))
            return {};
        out << (i ? "," : "") << '[' << unsigned(termId(Term(i))) << ',' << t.enabled << ',' << t.raw << ','
            << t.limited << ',' << t.clip << ',' << t.clipped << ',' << t.budget << ']';
    }
    out << "],\"total\":" << e.total << ",\"fault\":" << unsigned(e.fault) << '}';
    if (!out)
        return {};
    return out.str();
}
} // namespace rd::ffb
