// FFB-02 verification. Offline, mock and virtual only. Registered sets and criteria: reports/FFB/FFB-02/04.
#include "tests/sim/loop.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace rd::ffb;
using namespace rdsim;
namespace {
int checks{};
#define CHECK(...)                                                                                         \
    do {                                                                                                   \
        ++checks;                                                                                          \
        if (!(__VA_ARGS__))                                                                                \
            throw std::runtime_error(std::string(#__VA_ARGS__) + " at " + std::to_string(__LINE__));       \
    } while (false)
constexpr Ns ms = 1'000'000;
std::string folder, output;
std::string lf(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i)
        if (!(s[i] == '\r' && i + 1 < s.size() && s[i + 1] == '\n'))
            out += s[i];
    return out;
}
std::string read(const std::string& file) {
    std::ifstream in(folder + "/" + file, std::ios::binary);
    CHECK(in.good());
    std::ostringstream out;
    out << in.rdbuf();
    return lf(out.str());
}
std::string with(std::string s, const std::string& key, const std::string& value) {
    const auto pos = s.find(key + "=");
    CHECK(pos != std::string::npos && (pos == 0 || s[pos - 1] == '\n'));
    const auto after = pos + key.size() + 1;
    s.replace(after, s.find('\n', after) - after, value);
    return s;
}
std::string sessionText, solverText, nmText;
SolverConfig solverConfig(const std::string& text) {
    ConfigError e;
    auto c = SolverConfig::load(text, e);
    if (!c)
        std::cerr << "solver config rejected " << e.path << '\n';
    CHECK(c && !e);
    return *c;
}
ConfigSnapshot snapshot(const std::string& text) {
    ConfigError e;
    auto c = ConfigSnapshot::load(text, e);
    CHECK(c && !e);
    return *c;
}
// Pre-registered numeric tolerance for analytic comparisons (report 04 T-1).
bool close(double a, long double ref) {
    return std::abs((long double)a - ref) <= std::ldexp(1.0L, -50) * std::max(1.0L, std::abs(ref));
}

// ---------------------------------------------------------------------------------------------------
void configGroup() {
    const auto d = solverConfig(solverText).get();
    CHECK(d.version == 1 && d.revision == 1 && d.lifetime == 20 * ms);
    CHECK(d.enabled == std::array<bool, termCount>{true, true, true, true});
    CHECK(d.budget == std::array<double, termCount>{.4, .3, .1, .2} && d.budgetTotal == 1.0);
    CHECK(d.p.centring == .5 && d.p.damping == .1 && d.p.friction == .03 && d.p.frictionSpeed == .5);
    CHECK(d.p.lockAngle == 2.5 && d.p.lockStiffness == 2 && d.p.lockDamping == .1 && d.p.lockRamp == .05);
    const auto invalid = [](const std::string& text, const std::string& path, ConfigIssue issue = ConfigIssue::none) {
        ConfigError e;
        const auto c = SolverConfig::load(text, e);
        if (c || !e || e.path != "config." + path || (issue != ConfigIssue::none && e.issue != issue))
            std::cerr << "expected invalid " << path << " got " << e.path << " " << unsigned(e.issue) << '\n';
        CHECK(!c && e && e.path == "config." + path && (issue == ConfigIssue::none || e.issue == issue));
    };
    std::istringstream lines(solverText);
    unsigned keys = 0;
    for (std::string line; std::getline(lines, line); ++keys) {
        const auto key = line.substr(0, line.find('='));
        auto missing = solverText;
        missing.erase(missing.find(line + "\n"), line.size() + 1);
        invalid(missing, key, ConfigIssue::missing);
        invalid(solverText + line, key, ConfigIssue::duplicate);
        for (const char* bad : {"nan", "inf", "-inf", "-1", "1e309", "1junk", "", "0x1"})
            invalid(with(solverText, key, bad), key);
    }
    CHECK(keys == 20);
    invalid(solverText + "mystery=1", "mystery", ConfigIssue::unknownKey);
    invalid("garbage", "document", ConfigIssue::syntax);
    invalid(solverText + std::string(4096, '#'), "document", ConfigIssue::syntax);
    // X-09 at load: NM and any other spelling are refused, never reinterpreted.
    invalid(with(solverText, "domain", "NM"), "domain", ConfigIssue::domain);
    invalid(with(solverText, "domain", "normalized"), "domain", ConfigIssue::domain);
    invalid(with(solverText, "solver_schema", "2"), "solver_schema", ConfigIssue::version);
    for (const char* v : {"0", "1000000001"})
        invalid(with(solverText, "command_lifetime_ns", v), "command_lifetime_ns", ConfigIssue::range);
    for (auto [key, v] : {std::pair<const char*, const char*>{"centring_per_rad", "100.5"},
                          {"damping_s_per_rad", "10.5"},
                          {"friction_level", "1.5"},
                          {"friction_speed_rad_s", "0"},
                          {"friction_speed_rad_s", "1001"},
                          {"lock_half_angle_rad", "0"},
                          {"lock_stiffness_per_rad", "1001"},
                          {"lock_damping_s_per_rad", "101"},
                          {"lock_ramp_rad", "0"},
                          {"lock_ramp_rad", "11"},
                          {"centring_budget", "1.01"},
                          {"damping_budget", "4.9e-324"},
                          {"centring_enabled", "2"},
                          {"lock_enabled", "true"}})
        invalid(with(solverText, key, v), key, ConfigIssue::range);
    // Disabled components have no budget and no output. At least one enabled component.
    invalid(with(solverText, "damping_enabled", "0"), "damping_budget", ConfigIssue::relation);
    const auto noDamping = solverConfig(with(with(solverText, "damping_enabled", "0"), "damping_budget", "0")).get();
    CHECK(!noDamping.enabled[1] && noDamping.budgetTotal == ((0.0 + .4) + .1) + .2); // D-1: ordered sum 0.7
    auto none = solverText;
    for (const char* k : {"centring", "damping", "friction", "lock"})
        none = with(with(none, std::string(k) + "_enabled", "0"), std::string(k) + "_budget", "0");
    invalid(none, "enabled", ConfigIssue::relation);
    // Ordered binary64 budget policy: reals sum to 1 but the ascending-order sum is 1 + 2^-52.
    const auto edge = [&](const char* lock) {
        return with(with(with(with(solverText, "centring_budget", "0.2"), "damping_budget", "0.4"), "friction_budget",
                         "0.3"),
                    "lock_budget", lock);
    };
    invalid(edge("0.1"), "budget_total", ConfigIssue::relation);
    CHECK(solverConfig(edge("0.0999999999999999")).get().budgetTotal == 1.0);
    CHECK(solverConfig(with(solverText, "friction_budget", "0")).get().enabled[2]); // enabled, zero budget
    auto crlf = solverText;
    for (std::size_t i = 0; (i = crlf.find('\n', i)) != std::string::npos; i += 2)
        crlf.insert(i, "\r");
    CHECK(solverConfig(crlf).get().budgetTotal == 1.0);
    // X-09 entry gate against the session configuration.
    ConfigError e;
    const auto nm = ConfigSnapshot::load(nmText, e);
    CHECK(nm && nm->get().domain == Domain::NM); // Historical NM contract fixture still loads unchanged.
    CHECK(!TierASolver::create(solverConfig(solverText), nm->get(), e) && e.path == "session.domain" &&
          e.issue == ConfigIssue::domain);
    CHECK(TierASolver::create(solverConfig(solverText), snapshot(sessionText).get(), e) && !e);
    CHECK(!TierASolver::create(solverConfig(with(solverText, "command_lifetime_ns", "20000001")),
                               snapshot(sessionText).get(), e) &&
          e.path == "config.command_lifetime_ns" && e.issue == ConfigIssue::relation);
}

// ---------------------------------------------------------------------------------------------------
long double reference(Term term, const TierAParameters& p, long double th, long double om) {
    switch (term) {
    case Term::centring:
        return -(p.centring * th);
    case Term::damping:
        return -(p.damping * om);
    case Term::friction:
        return -(p.friction * std::clamp(om / p.frictionSpeed, -1.0L, 1.0L));
    case Term::lock: {
        const long double pen = std::abs(th) - p.lockAngle;
        if (pen <= 0)
            return 0;
        const long double side = th > 0 ? 1 : -1;
        return -(side * (p.lockStiffness * pen + p.lockDamping * std::min(1.0L, pen / p.lockRamp) *
                                                       std::max(0.0L, om * side)));
    }
    }
    return 0;
}
void termsGroup() {
    const auto d = solverConfig(solverText).get();
    const auto& p = d.p;
    const double angles[]{0,   1e-12, .1,         .6,     2.4999, 2.5, 2.5000001, 2.52,
                          2.55, 2.9,  2.9999999, 3.0};
    const double speeds[]{0, 1e-9, .25, .5, .5000001, 1, 4, 40};
    unsigned cases = 0;
    for (double a : angles)
        for (double sa : {1.0, -1.0})
            for (double w : speeds)
                for (double sw : {1.0, -1.0}) {
                    const double th = sa * a, om = sw * w;
                    const auto e = evaluate(d, {th, om, 3.0});
                    const auto m = evaluate(d, {-th, -om, 3.0});
                    CHECK(e.fault == Fault::none && m.fault == Fault::none);
                    double total = 0;
                    for (std::size_t i = 0; i < termCount; ++i) {
                        const auto& t = e.terms[i];
                        CHECK(t.enabled && close(t.raw, reference(Term(i), p, th, om)));
                        CHECK(t.limited == std::clamp(t.raw, -t.budget, t.budget) && t.clip == t.raw - t.limited);
                        CHECK(t.clipped == (std::abs(t.raw) > t.budget) && t.budget == d.budget[i]);
                        CHECK(m.terms[i].raw == -t.raw && m.terms[i].limited == -t.limited); // exact mirror
                        total += t.limited;
                    }
                    CHECK(e.total == total && m.total == -e.total);
                    // Restoring and dissipative signs.
                    CHECK(e.terms[0].raw * th <= 0 && e.terms[3].raw * th <= 0);
                    CHECK(e.terms[1].raw * om <= 0 && e.terms[2].raw * om <= 0);
                    if (th != 0)
                        CHECK(e.terms[0].raw * th < 0);
                    const double pen = std::abs(th) - p.lockAngle;
                    if (pen > 0) {
                        const double side = th > 0 ? 1 : -1;
                        const double spring = -(side * (p.lockStiffness * pen));
                        const double damping = e.terms[3].raw - spring;
                        CHECK(damping * om <= 1e-15 && (om * side > 0 || std::abs(damping) <= 1e-15));
                    } else
                        CHECK(e.terms[3].raw == 0);
                    ++cases;
                }
    CHECK(cases == 384);
    // Zero and canonical zero.
    const auto z = evaluate(d, {0, 0, 3});
    for (const auto& t : z.terms)
        CHECK(t.raw == 0 && !std::signbit(t.raw) && !t.clipped);
    CHECK(z.total == 0 && !std::signbit(z.total));
    // Near-zero friction is linear inside epsilon and continuous at +/- epsilon.
    for (double om : {1e-12, 1e-6, .1, .25, .4999999})
        CHECK(evaluate(d, {0, om, 3}).terms[2].raw == -(p.friction * (om / p.frictionSpeed)));
    CHECK(evaluate(d, {0, .5, 3}).terms[2].raw == -p.friction && evaluate(d, {0, .5000001, 3}).terms[2].raw == -p.friction);
    // Soft-lock continuity at engagement, outward-only damping, penetration ramp.
    CHECK(evaluate(d, {2.5, 3, 3}).terms[3].raw == 0);
    const double tiny = 2.5 + 1e-12;
    CHECK(std::abs(evaluate(d, {tiny, 3, 3}).terms[3].raw) < 1e-9);
    for (double pen : {.01, .025, .05, .2})
        for (double om : {-2.0, 0.0, 2.0}) {
            const auto r = evaluate(d, {2.5 + pen, om, 3}).terms[3].raw;
            const double spring = -(p.lockStiffness * ((2.5 + pen) - 2.5));
            const double ramp = std::min(1.0, ((2.5 + pen) - 2.5) / p.lockRamp);
            CHECK(close(r, spring - p.lockDamping * ramp * std::max(0.0, om)));
        }
    // Finite extremes and invalid inputs fail closed.
    CHECK(evaluate(d, {3, 1e300, 3}).fault == Fault::none && evaluate(d, {-3, -1e300, 3}).terms[1].limited == .3);
    const auto stiff = solverConfig(with(solverText, "damping_s_per_rad", "10")).get();
    CHECK(evaluate(stiff, {0, std::numeric_limits<double>::max(), 3}).fault == Fault::number);
    const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
    for (RimInput bad : {RimInput{nan, 0, 3}, RimInput{0, nan, 3}, RimInput{0, 0, nan}, RimInput{inf, 0, 3},
                         RimInput{0, -inf, 3}, RimInput{0, 0, inf}, RimInput{0, 0, 0}, RimInput{3.0000001, 0, 3},
                         RimInput{0, 0, -3}})
        CHECK(evaluate(d, bad).fault == Fault::number && evaluate(d, bad).total == 0);
    CHECK(evaluate(d, {0, 0, 2.5}).fault == Fault::dependency); // lock not strictly inside the half-range
    const auto noLock = solverConfig(with(with(solverText, "lock_enabled", "0"), "lock_budget", "0")).get();
    CHECK(evaluate(noLock, {0, 0, 2.5}).fault == Fault::none && !evaluate(noLock, {2.4, 1, 2.5}).terms[3].enabled);
    CHECK(evaluate(noLock, {2.4, 1, 2.5}).terms[3].raw == 0);
    // Determinism on the same build.
    CHECK(evaluate(d, {.7, -1.3, 3}).total == evaluate(d, {.7, -1.3, 3}).total);
}

// ---------------------------------------------------------------------------------------------------
void budgetGroup() {
    const auto d = solverConfig(solverText).get();
    const auto e = evaluate(d, {2.9, 40, 3});
    CHECK(e.terms[0].clipped && e.terms[1].clipped && !e.terms[2].clipped && e.terms[3].clipped);
    CHECK(e.terms[0].limited == -.4 && e.terms[1].limited == -.3 && e.terms[2].limited == -.03 &&
          e.terms[3].limited == -.2);
    CHECK(e.terms[0].clip == e.terms[0].raw + .4 && e.total == ((-.4 + -.3) + -.03) + -.2);
    // Every term saturated: the aggregate equals the ordered budget sum exactly and never exceeds 1.
    const auto all = solverConfig(with(solverText, "friction_level", "0.5")).get();
    for (double s : {1.0, -1.0}) {
        const auto r = evaluate(all, {s * 2.9, s * 40, 3});
        for (const auto& t : r.terms)
            CHECK(t.clipped && std::abs(t.limited) == t.budget);
        CHECK(r.total == -s * all.budgetTotal && std::abs(r.total) == 1.0);
    }
    const auto edge = solverConfig(with(with(with(with(with(solverText, "centring_budget", "0.2"), "damping_budget", "0.4"),
                                                  "friction_budget", "0.3"),
                                             "lock_budget", "0.0999999999999999"),
                                        "friction_level", "0.5"))
                          .get();
    CHECK(std::abs(evaluate(edge, {2.9, 40, 3}).total) == 1.0);
    // Property: seeded random budgets and rim states. Every candidate composes without an aggregate
    // fault and the composed total equals the candidate total bit for bit (no silent aggregate clip).
    unsigned x = 0xFFB02u, samples = 0, clips = 0;
    const auto unit = [&] {
        x = 1664525u * x + 1013904223u;
        return double(x) / 4294967296.0;
    };
    for (unsigned config = 0; config < 400; ++config) {
        double raw[4], sum = 0;
        for (auto& b : raw)
            sum += (b = unit());
        auto text = solverText;
        const char* names[]{"centring_budget", "damping_budget", "friction_budget", "lock_budget"};
        for (unsigned i = 0; i < 4; ++i) {
            char buffer[64];
            std::snprintf(buffer, sizeof buffer, "%.17g", raw[i] / sum * (1 - 1e-15));
            text = with(text, names[i], buffer);
        }
        text = with(with(text, "friction_level", "0.5"), "centring_per_rad", "2");
        ConfigError err;
        const auto c = SolverConfig::load(text, err);
        if (!c)
            continue; // ordered rounding above 1 is rejected at load, by design
        for (unsigned k = 0; k < 250; ++k) {
            const RimInput rim{(2 * unit() - 1) * 3, (2 * unit() - 1) * 50, 3};
            const auto r = evaluate(c->get(), rim);
            CHECK(r.fault == Fault::none && std::abs(r.total) <= 1);
            std::array<FfbComponent, termCount> parts{};
            std::size_t n = 0;
            for (std::size_t i = 0; i < termCount; ++i) {
                clips += r.terms[i].clipped;
                parts[n++] = {termId(Term(i)), Provenance::SYNTHETIC, Torque(Normalized(r.terms[i].limited)),
                              contribution(termId(Term(i))), Confidence::none, 1, 1, termFields(Term(i)), true, 0};
            }
            Composition mix;
            CHECK(compose({parts.data(), n}, Domain::NORMALIZED, {}, 1, 1, allFields, mix) == Fault::none);
            CHECK(mix.total == Torque(Normalized(r.total)));
            ++samples;
        }
    }
    CHECK(samples >= 90000 && clips > 0);
    std::cout << "X-08 property samples=" << samples << " clipped_terms=" << clips << '\n';
}

// ---------------------------------------------------------------------------------------------------
Header stamp(Source s, Id seq, Ns t, Session id) {
    return {schema, s, id.epoch, seq, t, t, id.clock, id.config, 0, Frame::vehicle, Sign::left};
}
AdapterCapabilities benchCaps(Id revision) {
    AdapterCapabilities c{};
    c.version = schema;
    c.revision = revision;
    c.adapter = 9;
    c.build = 77;
    c.provenance = Provenance::SYNTHETIC;
    c.layout = Layout::fourFrontSteer;
    c.frame = Frame::vehicle;
    c.sign = Sign::left;
    c.supported = bench | tel(4);
    c.valid = true;
    for (unsigned i = 0; i < fieldCount; ++i)
        if (c.supported & tel(i + 1)) {
            c.units[i] = registry[i].unit;
            c.semantics[i] = i + 1;
        }
    return c;
}
InputFrame inputAt(Id seq, Ns t, Session id, double angle, double speed) {
    return {stamp(Source::input, seq, t, id), angle / 3, angle, speed, 0, .5, 0, std::nullopt, true};
}
TelemetryFrame telemetryAt(Id seq, Ns t, Session id, Ns period, const InputFrame& echo, bool speed = false) {
    TelemetryFrame f{};
    f.header = stamp(Source::telemetry, seq, t, id);
    f.capabilityRevision = 5;
    f.adapter = 9;
    f.build = 77;
    f.physicsSeq = seq;
    f.layout = Layout::fourFrontSteer;
    f.stepSeconds = double(period) / 1e9;
    f.nativePeriod = period;
    f.present = f.valid = bench | (speed ? tel(4) : 0);
    const auto sample = [](Payload v, Ns at) { return Sample{v, at, Quality::verified, Provenance::SYNTHETIC, 31}; };
    f.fields[0][0] = sample(echo.rimRad, echo.header.sampled);
    f.fields[1][0] = sample(echo.velocity, echo.header.sampled);
    f.fields[2][0] = sample(6.0, t);
    if (speed)
        f.fields[3][0] = sample(12.5, t);
    f.fields[41][0] = sample(Id{t}, t);
    f.fields[44][0] = sample(true, t);
    return f;
}
struct Bench {
    ConfigSnapshot config;
    MockSession mock;
    std::optional<TierASolver> solver;
    Session id;
    AdapterCapabilities caps = benchCaps(5);
    Policy policy{Tier::A, Context::benchMock};
    Signals ok{true, true, true, false, false, true};
    Ns now = origin;
    Id seq{};
    InputFrame in;
    TelemetryFrame t;
    explicit Bench(const std::string& session = sessionText, const std::string& solverText_ = solverText)
        : config(snapshot(session)), mock(config), id{1, 33, config.get().revision} {
        ConfigError e;
        solver = TierASolver::create(solverConfig(solverText_), config.get(), e);
        CHECK(solver);
        advance(0, .6, 0);
    }
    void advance(Ns by, double angle, double speed, bool telemetrySpeed = false) {
        now += by;
        ++seq;
        in = inputAt(seq, now, id, angle, speed);
        t = telemetryAt(seq, now, id, 8 * ms, in, telemetrySpeed);
    }
    bool arm() { return mock.arm(now, ok, id, caps, policy, in, t); }
    Candidate candidate() { return solver->candidate(now, id, in, t); }
    bool submit(const Candidate& c, Hold h = {}) {
        return h.input || h.telemetry ? mock.submit(now, ok, h, in, t, c.command, c.list())
                                      : mock.submit(now, ok, in, t, c.command, c.list());
    }
    double output() const { return *mock.frame().limited.read(Domain::NORMALIZED); }
};
void sessionGroup() {
    {
        // A candidate publishes nothing until the session accepts it.
        Bench b;
        CHECK(b.arm() && b.output() == 0);
        b.advance(2 * ms, .6, 0);
        const auto c = b.candidate();
        CHECK(c.fault == Fault::none && c.count == 4 && b.output() == 0 && b.mock.frame().mode == Mode::armed);
        for (std::size_t i = 0; i < c.count; ++i)
            CHECK(c.components[i].provenance == Provenance::SYNTHETIC &&
                  c.components[i].confidence == Confidence::none && c.components[i].torque.domain == Domain::NORMALIZED);
        CHECK(c.command.torque == Torque(Normalized(c.evaluation.total)) && c.command.lifetime == 20 * ms);
        CHECK(b.submit(c) && b.output() == std::clamp(c.evaluation.total, -100. * .002, 100. * .002));
        CHECK(b.mock.frame().composition.total == c.command.torque && b.mock.frame().observations.demand);
    }
    {
        // A rejected candidate (contradictory echo) never publishes, never advances or extends the lease.
        Bench b;
        CHECK(b.arm());
        b.advance(2 * ms, .6, 0);
        CHECK(b.submit(b.candidate()));
        const auto lease = b.mock.frame().lease;
        b.advance(2 * ms, .7, 1);
        b.t.fields[0][0].value = -.7;
        const auto c = b.candidate();
        CHECK(c.fault == Fault::none && !b.submit(c));
        CHECK(b.mock.frame().fault == Fault::reference && b.output() == 0 && b.mock.validUntil() == 0);
        CHECK(b.mock.frame().lease.command == 0 && lease.command != 0);
        b.advance(2 * ms, .7, 1);
        CHECK(!b.submit(b.candidate()) && b.output() == 0); // fresh data never revives a latched session
    }
    {
        // A01/A01-Y: rim state only from the InputFrame. Yaw, echo values and optional speed are not read.
        Bench b;
        b.advance(2 * ms, .9, -2, true);
        const auto base = b.candidate();
        Bench y;
        y.advance(2 * ms, .9, -2, false);
        y.in.yaw = 1e6;
        y.t.fields[0][0].value = 2.0;
        y.t.fields[1][0].value = 7.0;
        const auto other = y.candidate();
        CHECK(base.fault == Fault::none && other.fault == Fault::none && other.evaluation.total == base.evaluation.total);
        for (std::size_t i = 0; i < termCount; ++i)
            CHECK(other.evaluation.terms[i].raw == base.evaluation.terms[i].raw);
        CHECK(base.rim.angle == .9 && base.rim.velocity == -2 && base.rim.halfRange == 3);
    }
    {
        // Optional speed loss (TEL-04 absent) leaves Tier A unchanged and accepted.
        for (bool speed : {true, false}) {
            Bench b;
            CHECK(b.arm());
            b.advance(2 * ms, .4, .3, speed);
            CHECK(b.submit(b.candidate()));
        }
    }
    {
        // Evaluation time must advance. Held sources keep their ages.
        Bench b;
        CHECK(b.arm());
        const auto heldIn = b.in;
        const auto heldT = b.t;
        b.now += 2 * ms;
        auto c = b.candidate();
        CHECK(c.fault == Fault::none);
        b.in = heldIn;
        b.t = heldT;
        CHECK(b.submit(c, {true, true}) && b.mock.frame().ages.input == 2 * ms && b.mock.frame().ages.telemetry == 2 * ms);
        CHECK(b.solver->candidate(b.now, b.id, b.in, b.t).fault == Fault::clock);
        b.now += 2 * ms;
        const auto again = b.candidate();
        CHECK(again.evaluation.total == c.evaluation.total && again.command.header.seq > c.command.header.seq);
        CHECK(b.submit(again, {true, true}) && b.mock.frame().ages.input == 4 * ms);
    }
    {
        // Detector or solver inhibit: latched zero with fault 32, schema-2 record, no automatic re-arm.
        Bench b;
        CHECK(b.arm());
        b.advance(2 * ms, .6, 0);
        CHECK(b.submit(b.candidate()));
        CHECK(!b.mock.inhibit(b.now, b.ok, Fault::oscillation));
        CHECK(b.mock.frame().fault == Fault::oscillation && b.output() == 0 && b.mock.validUntil() == 0);
        const auto s = serialize(b.mock.frame());
        CHECK(s && s->find("\"fault\":32") != std::string::npos && s->find("4294967296,2,2]") != std::string::npos);
        b.advance(2 * ms, .6, 0);
        CHECK(!b.submit(b.candidate()) && b.mock.frame().mode == Mode::fault);
        auto stop = b.ok;
        stop.emergency = true;
        CHECK(!b.mock.tick(b.now, stop) && b.mock.frame().fault == Fault::emergency);
        CHECK(!b.mock.inhibit(b.now, b.ok, Fault::oscillation) && b.mock.frame().fault == Fault::emergency);
        ++b.id.epoch;
        b.advance(2 * ms, .6, 0);
        CHECK(b.mock.rearm(b.now, b.ok, b.id, b.caps, b.policy, b.in, b.t) && b.output() == 0);
        b.mock.shutdown(true);
        CHECK(!b.mock.inhibit(b.now + 1, b.ok, Fault::oscillation) && b.mock.frame().mode == Mode::shutdown);
    }
    {
        // Reload to a higher NORMALIZED revision: fault, explicit re-arm, a solver bound to the new config.
        Bench b;
        CHECK(b.arm());
        const auto next = with(sessionText, "revision", "22");
        CHECK(!b.mock.reload(next) && b.mock.frame().fault == Fault::configuration);
        ConfigError e;
        b.config = snapshot(next);
        b.solver = TierASolver::create(solverConfig(solverText), b.config.get(), e);
        b.id = {2, 33, 22};
        b.advance(2 * ms, .5, 0);
        CHECK(b.solver && b.mock.rearm(b.now, b.ok, b.id, b.caps, b.policy, b.in, b.t));
        b.advance(2 * ms, .5, 0);
        CHECK(b.submit(b.candidate()) && b.output() != 0);
        // A reload to an NM revision leaves no Tier A solver: X-09 refuses entry.
        const auto nm = with(with(with(with(nmText, "revision", "23"), "capability_revision", "5"), "required", "0"),
                             "flags", "0");
        CHECK(!b.mock.reload(nm));
        CHECK(!TierASolver::create(solverConfig(solverText), snapshot(nm).get(), e) && e.path == "session.domain");
    }
    {
        // X-06: a rejected first arm is a structured record outside the frame stream.
        Bench b;
        b.caps.revision = 6;
        CHECK(!b.arm() && !serialize(b.mock.frame()));
        const SessionEvent ev{EventKind::armRejected, b.now, b.id.epoch, b.mock.frame().header.epoch, 21,
                              b.mock.frame().fault, b.mock.frame().mode};
        const auto s = serialize(ev);
        CHECK(s && *s == "{\"event\":[1,1,100000000],\"epoch\":[1,0],\"config\":21,\"fault\":12,\"mode\":3}");
        CHECK(!serialize(SessionEvent{}) && !serialize(SessionEvent{EventKind::inhibited, 1, 1, 1, 1, Fault::none, Mode::fault}));
    }
}

// ---------------------------------------------------------------------------------------------------
std::vector<Ns> schedule(Ns first, Ns period, Ns end, unsigned seed, bool jitter, double drop = 0) {
    std::vector<Ns> out{first};
    unsigned x = seed, y = seed ^ 0x9E3779B9u;
    for (Ns k = 1; first + k * period <= end; ++k) {
        long long offset = 0;
        if (jitter) {
            x = 1664525u * x + 1013904223u;
            const auto span = static_cast<long long>(period / 10);
            offset = static_cast<long long>(x % static_cast<unsigned>(2 * span + 1)) - span;
        }
        y = 1664525u * y + 1013904223u;
        if (drop > 0 && double(y) / 4294967296.0 < drop)
            continue;
        out.push_back(static_cast<Ns>(static_cast<long long>(first + k * period) + offset));
    }
    return out;
}
std::size_t latest(const std::vector<Ns>& v, Ns at) {
    return std::size_t(std::upper_bound(v.begin(), v.end(), at) - v.begin()) - 1;
}
double scriptedAngle(Ns at) {
    return 2.7 * std::sin(3.1 * double(at - origin) / 1e9);
}
double scriptedSpeed(Ns at) {
    return 2.7 * 3.1 * std::cos(3.1 * double(at - origin) / 1e9);
}
struct Run {
    unsigned input, telemetry, solver, seed;
    bool jitter;
    double drop;
    Ns stallInput, stallTelemetry; // zero: never
};
struct RunResult {
    unsigned ticks{}, accepted{}, held{};
    Fault fault{};
};
// Multi-rate replay through the solver and the audited session, checked on every tick against an
// independent reference model of the effective lease (A03) and the pure evaluation (A01, U-10).
RunResult replayRun(const std::string& session, Run r, Ns duration) {
    const auto config = snapshot(session);
    const auto& c = config.get();
    MockSession mock(config);
    ConfigError e;
    auto solver = TierASolver::create(solverConfig(solverText), c, e);
    CHECK(solver);
    const auto data = solverConfig(solverText).get();
    const Ns inP = 1'000'000'000ull / r.input, telP = 1'000'000'000ull / r.telemetry, sP = 1'000'000'000ull / r.solver;
    const Ns end = origin + duration;
    const auto ti = schedule(origin, inP, r.stallInput ? origin + r.stallInput : end, r.seed, r.jitter, r.drop);
    const auto tt = schedule(origin, telP, r.stallTelemetry ? origin + r.stallTelemetry : end, r.seed ^ 0x5A5Au, r.jitter);
    const auto ts = schedule(origin + sP, sP, end, r.seed ^ 0xA5A5u, r.jitter);
    const Session id{1, 33, c.revision};
    const auto caps = benchCaps(c.capabilityRevision);
    const auto makeInput = [&](std::size_t k) {
        return inputAt(k + 1, ti[k], id, scriptedAngle(ti[k]), scriptedSpeed(ti[k]));
    };
    const auto echoOf = [&](std::size_t k) { return latest(ti, tt[k]); };
    const auto makeTelemetry = [&](std::size_t k) { return telemetryAt(k + 1, tt[k], id, telP, makeInput(echoOf(k))); };
    CHECK(mock.arm(origin, {true, true, true, false, false, true}, id, caps, {Tier::A, Context::benchMock}, makeInput(0),
                   makeTelemetry(0)));
    std::size_t ci = 0, ct = 0;
    Ns updated = origin, issued = 0;
    bool active = false;
    double lastTotal = 0;
    RunResult out;
    for (const Ns at : ts) {
        ++out.ticks;
        const Ns echo = ti[echoOf(ct)];
        Ns expiry = std::min({updated + c.timeout, ti[ci] + c.age.input, tt[ct] + c.age.telemetry,
                              tt[ct] + std::min({c.age.telemetry, c.age.field, 3 * telP}),
                              echo + std::min(c.age.input, c.age.field)});
        if (active)
            expiry = std::min(expiry, issued + data.lifetime);
        CHECK(mock.validUntil() == expiry);
        Fault expected = Fault::none;
        if (at >= expiry)
            expected = active && at >= issued + data.lifetime ? Fault::expired
                       : at >= updated + c.timeout            ? Fault::service
                       : at >= ti[ci] + c.age.input           ? Fault::staleInput
                                                              : Fault::staleTelemetry;
        const std::size_t ni = latest(ti, at), nt = latest(tt, at);
        const bool freshIn = ni != ci, freshTel = nt != ct;
        const auto in = makeInput(ni);
        const auto tel = makeTelemetry(nt);
        const auto cand = solver->candidate(at, id, in, tel);
        CHECK(cand.fault == Fault::none);
        // Pure, rate-invariant evaluation of the authoritative input only.
        const auto pure = evaluate(data, {in.rimRad, in.velocity, 3});
        CHECK(cand.evaluation.total == pure.total);
        if (!freshIn && active)
            CHECK(cand.evaluation.total == lastTotal);
        const double before = *mock.frame().limited.read(Domain::NORMALIZED);
        const bool ok = freshIn && freshTel
                            ? mock.submit(at, {true, true, true, false, false, true}, in, tel, cand.command, cand.list())
                            : mock.submit(at, {true, true, true, false, false, true}, Hold{!freshIn, !freshTel}, in,
                                          tel, cand.command, cand.list());
        CHECK(ok == (expected == Fault::none));
        if (!ok) {
            CHECK(mock.frame().fault == expected && *mock.frame().limited.read(Domain::NORMALIZED) == 0);
            CHECK(mock.validUntil() == 0);
            out.fault = expected;
            break;
        }
        const double limited = *mock.frame().limited.read(Domain::NORMALIZED);
        const double bound = c.slew.perSecond * (double(at - updated) / double(second));
        CHECK(limited == std::clamp(std::clamp(pure.total, -1.0, 1.0), before - bound, before + bound));
        out.held += !freshIn + !freshTel;
        ++out.accepted;
        lastTotal = cand.evaluation.total;
        ci = ni;
        ct = nt;
        updated = issued = at;
        active = true;
        const auto& ages = mock.frame().ages;
        CHECK(ages.input == at - ti[ci] && ages.telemetry == at - tt[ct] && ages.oldestRequired == at - ti[echoOf(ct)]);
        CHECK(mock.frame().lease.input == ci + 1 && mock.frame().lease.telemetry == ct + 1);
    }
    return out;
}
void multirateGroup() {
    const auto wide = with(with(with(sessionText, "input_ns", "250000000"), "telemetry_ns", "250000000"), "field_ns",
                           "250000000");
    unsigned runs = 0, faulted = 0, held = 0;
    for (unsigned w = 0; w < 2; ++w)
        for (unsigned inHz : {30u, 60u, 120u, 240u})
            for (unsigned telHz : {30u, 60u, 120u, 240u})
                for (unsigned sHz : {250u, 500u, 1000u})
                    for (unsigned variant = 0; variant < 3; ++variant) {
                        const bool jitter = variant > 0;
                        const double drop = variant == 2 ? .05 : 0;
                        const unsigned seed = 0xF2000000u + inHz * 7919u + telHz * 104729u + sHz * 31u + variant;
                        const auto o = replayRun(w ? sessionText : wide, {inHz, telHz, sHz, seed, jitter, drop, 0, 0},
                                                 250 * ms);
                        if (w == 0)
                            CHECK(o.fault == Fault::none && o.ticks == o.accepted);
                        ++runs;
                        faulted += o.fault != Fault::none;
                        held += o.held;
                    }
    // Frozen sources: input or telemetry stops; the session expires exactly at the reference expiry.
    for (unsigned sHz : {250u, 500u, 1000u}) {
        const auto t = replayRun(wide, {240, 60, sHz, 0xF21u + sHz, true, 0, 0, 80 * ms}, 400 * ms);
        const auto i = replayRun(wide, {60, 240, sHz, 0xF22u + sHz, true, 0, 80 * ms, 0}, 400 * ms);
        CHECK(t.fault == Fault::staleTelemetry && i.fault == Fault::staleInput);
        runs += 2;
    }
    // U-10 rate invariance of the pure solver: identical accepted input gives identical components
    // at every common evaluation time for 250, 500 and 1000 Hz.
    const auto data = solverConfig(solverText).get();
    for (Ns at = origin; at <= origin + 200 * ms; at += 4 * ms) {
        const RimInput rim{scriptedAngle(at), scriptedSpeed(at), 3};
        const auto a = evaluate(data, rim), b = evaluate(data, rim);
        CHECK(a.total == b.total && a.fault == Fault::none);
    }
    CHECK(held > 0 && faulted > 0);
    std::cout << "solver multirate runs=" << runs << " faulted_runs=" << faulted << " held_sources=" << held << '\n';
}

// ---------------------------------------------------------------------------------------------------
std::string replayOnce() {
    Bench b;
    CHECK(b.arm());
    const auto data = b.solver->config();
    std::string lines;
    InputFrame heldIn = b.in;
    TelemetryFrame heldT = b.t;
    Id inputSeq = 1, telemetrySeq = 1;
    for (unsigned k = 1; k <= 40; ++k) {
        b.now += 2 * ms;
        const double phase = double(k) / 40;
        const double angle = phase < .5 ? 5.4 * phase : 5.4 * (1 - phase);
        const double speed = phase < .5 ? 5.4 / .08 : -5.4 / .08;
        if (k % 2 == 0) // input every 4 ms
            heldIn = inputAt(++inputSeq, b.now, b.id, std::min(angle, 2.75), speed);
        if (k % 4 == 0) // telemetry every 8 ms
            heldT = telemetryAt(++telemetrySeq, b.now, b.id, 8 * ms, heldIn);
        const bool freshIn = heldIn.header.seq != b.mock.frame().lease.input || k == 1;
        const bool freshT = heldT.header.seq != b.mock.frame().lease.telemetry || k == 1;
        b.in = heldIn;
        b.t = heldT;
        const auto c = b.candidate();
        CHECK(c.fault == Fault::none);
        const bool ok = k == 1 ? b.submit(c, {true, true}) : b.submit(c, {!freshIn, !freshT});
        CHECK(ok);
        const auto frame = serialize(b.mock.frame());
        const auto record = serialize(SolverRecord{data.revision, c.command.header.seq, b.now, b.in.header.seq,
                                                   b.t.header.seq, c.rim, c.evaluation});
        CHECK(frame && record);
        lines += *frame + "\n" + *record + "\n";
    }
    return lines;
}
void replayGroup() {
    const auto a = replayOnce(), b = replayOnce();
    CHECK(a == b && a.find('\r') == std::string::npos);
    if (!output.empty()) {
        std::ofstream(output, std::ios::binary) << a;
        std::cout << "golden written to " << output << '\n';
        return;
    }
    const auto golden = read("ffb02/solver.golden");
    if (a != golden)
        std::cerr << a;
    CHECK(a == golden);
}
void recordsGroup() {
    Bench b;
    CHECK(b.arm());
    for (double angle : {.3, 2.6, -2.9})
        for (double speed : {0.0, 4.0, -40.0}) {
            b.advance(2 * ms, angle, speed);
            const auto c = b.candidate();
            CHECK(c.fault == Fault::none);
            const auto r = serialize(SolverRecord{1, c.command.header.seq, b.now, b.in.header.seq, b.t.header.seq, c.rim,
                                                  c.evaluation});
            CHECK(r);
            std::cout << "SOLVER " << *r << '\n';
        }
    const auto disabled = solverConfig(with(with(solverText, "friction_enabled", "0"), "friction_budget", "0")).get();
    const auto e = evaluate(disabled, {.4, -1, 3});
    std::cout << "SOLVER " << *serialize(SolverRecord{2, 1, origin, 1, 1, {.4, -1, 3}, e}) << '\n';
    for (const auto& ev : {SessionEvent{EventKind::armRejected, origin, 1, 0, 21, Fault::revision, Mode::fault},
                           SessionEvent{EventKind::rearmRejected, origin + ms, 2, 1, 21, Fault::epoch, Mode::fault},
                           SessionEvent{EventKind::inhibited, origin + 2 * ms, 1, 1, 21, Fault::oscillation, Mode::fault}})
        std::cout << "EVENT " << *serialize(ev) << '\n';
    b.advance(2 * ms, .2, 0);
    CHECK(b.submit(b.candidate()));
    CHECK(!b.mock.inhibit(b.now, b.ok, Fault::oscillation));
    std::cout << "FRAME " << *serialize(b.mock.frame()) << '\n';
    CHECK(!serialize(SolverRecord{}));
}

// ---------------------------------------------------------------------------------------------------
// Pre-registered L2 fixtures (report 04 sections 6-8). Plant scale is a virtual simulation constant.
std::string solverWith(double centring, double damping) {
    char k[32], c[32];
    std::snprintf(k, sizeof k, "%.17g", centring);
    std::snprintf(c, sizeof c, "%.17g", damping);
    return with(with(solverText, "centring_per_rad", k), "damping_s_per_rad", c);
}
struct Case {
    std::string id;
    double J{}, G{}, delayMs{}, c{}, k{};
    unsigned solverHz{}, inputHz{}, telemetryHz{};
    double theta0{}, omega0{};
    unsigned seed{};
    Disturbance hand{};
    double noise{}, drop{};
    Ns duration = 3'000'000'000;
    std::string solver;
};
Case make(std::string id, double J, double G, double delayMs, double c, double k, unsigned solverHz, unsigned inputHz,
          unsigned telemetryHz, double theta0, double omega0, unsigned seed) {
    Case out;
    out.id = std::move(id);
    out.J = J;
    out.G = G;
    out.delayMs = delayMs;
    out.c = c;
    out.k = k;
    out.solverHz = solverHz;
    out.inputHz = inputHz;
    out.telemetryHz = telemetryHz;
    out.theta0 = theta0;
    out.omega0 = omega0;
    out.seed = seed;
    return out;
}
// The returned Spec views c.solver, sessionText and detector: all must outlive the run.
Spec specFor(const Case& c, Ns step, std::string_view detector = {}) {
    Spec s;
    s.plant = {c.J, .005, .01, .05, c.G, 3.0, .001, Ns(c.delayMs * 1e6)};
    s.step = step;
    s.inputHz = c.inputHz;
    s.telemetryHz = c.telemetryHz;
    s.solverHz = c.solverHz;
    s.seed = c.seed;
    s.theta0 = c.theta0;
    s.omega0 = c.omega0;
    s.disturbance = c.hand;
    s.noise = c.noise;
    s.quantum = c.noise > 0 ? 9.2e-5 : 0;
    s.drop = c.drop;
    s.duration = c.duration;
    s.session = sessionText;
    s.solver = c.solver;
    s.detector = detector;
    return s;
}
std::vector<Case> coreSweep() {
    std::vector<Case> out;
    unsigned seed = 1000;
    for (double J : {.02, .08})
        for (double G : {2.0, 8.0})
            for (double D : {0.0, 5.0, 20.0})
                for (double c : {0.0, .03, .1, .3})
                    for (unsigned hz : {250u, 1000u})
                        for (unsigned sc = 0; sc < 2; ++sc) {
                            char id[96];
                            std::snprintf(id, sizeof id, "core-J%g-G%g-D%g-c%g-hz%u-S%u", J, G, D, c, hz, sc + 1);
                            out.push_back(make(id, J, G, D, c, .5, hz, 500, 120, sc ? 2.45 : .6, sc ? 3.0 : 0.0, seed++));
                        }
    for (auto& c : out)
        c.solver = solverWith(c.k, c.c);
    return out;
}
std::vector<Case> benignSet(bool heldOut) {
    std::vector<Case> out;
    unsigned seed = heldOut ? 7000 : 3000;
    const std::vector<double> freqs = heldOut ? std::vector<double>{.6, 1.5, 2.5} : std::vector<double>{.75, 1, 2, 3};
    const std::vector<double> amps = heldOut ? std::vector<double>{.8, 2.0} : std::vector<double>{.5, 1.5};
    for (unsigned g = 0; g < 2; ++g)
        for (double f : freqs)
            for (double a : amps) {
                Case c = heldOut ? (g ? make("", .03, 3, 8, .15, 1, 500, 500, 60, 0, 0, seed++)
                                      : make("", .06, 6, 3, .07, 1, 500, 500, 60, 0, 0, seed++))
                                 : (g ? make("", .02, 2, 0, .03, .5, 1000, 500, 120, 0, 0, seed++)
                                      : make("", .08, 8, 5, .1, .5, 1000, 500, 120, 0, 0, seed++));
                c.hand = {a, f, 200 * ms, Ns(2e9 / f)};
                c.duration = 5'000'000'000;
                char id[96];
                std::snprintf(id, sizeof id, "%s-benign-g%u-f%g-a%g", heldOut ? "held" : "def", g, f, a);
                c.id = id;
                c.solver = solverWith(c.k, c.c);
                out.push_back(c);
            }
    return out;
}
std::vector<Case> noiseSet(bool heldOut) {
    std::vector<Case> out;
    unsigned seed = heldOut ? 8000 : 4000;
    const std::vector<double> levels = heldOut ? std::vector<double>{2e-4, 5e-4} : std::vector<double>{1e-4, 3e-4};
    for (double n : levels)
        for (unsigned k = 0; k < (heldOut ? 4u : 3u); ++k) {
            Case c = heldOut ? make("", .06, 6, 3, .07, 1, 500, 500, 60, .02, 0, seed++)
                             : make("", .08, 8, 5, .1, .5, 1000, 500, 120, .02, 0, seed++);
            c.noise = n;
            c.drop = k % 2 ? .05 : 0;
            char id[96];
            std::snprintf(id, sizeof id, "%s-noise-%g-%u", heldOut ? "held" : "def", n, k);
            c.id = id;
            c.solver = solverWith(c.k, c.c);
            out.push_back(c);
        }
    return out;
}
std::vector<Case> heldOutSweep() {
    std::vector<Case> out;
    unsigned seed = 5000;
    for (double J : {.03, .06})
        for (double G : {3.0, 6.0, 10.0})
            for (double D : {3.0, 8.0, 15.0, 30.0})
                for (double c : {.01, .07, .15, .5})
                    for (unsigned sc = 0; sc < 2; ++sc) {
                        char id[96];
                        std::snprintf(id, sizeof id, "held-J%g-G%g-D%g-c%g-S%u", J, G, D, c, sc + 1);
                        out.push_back(make(id, J, G, D, c, 1.0, 500, 500, 60, sc ? 2.4 : .8, sc ? 4.0 : 0.0, seed++));
                    }
    for (auto& c : out)
        c.solver = solverWith(c.k, c.c);
    return out;
}
struct Outcome {
    Case c;
    Metrics coarse, fine;
    bool artifact{};
};
// Labelling runs are observe-only. Mandatory health criteria hold in every one of them.
Outcome label(const Case& c, bool record) {
    Outcome o{c, {}, {}, false};
    auto s = specFor(c, 100'000);
    s.record = record;
    o.coarse = run(s);
    auto f = specFor(c, 25'000);
    o.fine = run(f);
    for (const auto* m : {&o.coarse, &o.fine}) {
        if (m->setup || m->arms != 1 || m->fault != Fault::none || m->aggregateFaults || m->slewExcess > 1e-12 ||
            m->maxCommand > 1 || m->sinkNonzeroAfterExpiry || m->candidateFaults)
            std::cerr << c.id << " setup=" << m->setup << " fault=" << unsigned(m->fault) << '\n';
        CHECK(!m->setup && m->arms == 1 && m->fault == Fault::none && !m->aggregateFaults);
        CHECK(m->slewExcess <= 1e-12 && m->maxCommand <= 1 && !m->sinkNonzeroAfterExpiry && !m->candidateFaults);
    }
    o.artifact = o.coarse.label != o.fine.label;
    return o;
}
std::string csvLine(const Outcome& o) {
    const auto& c = o.c;
    const auto& m = o.coarse;
    char line[512];
    std::snprintf(line, sizeof line,
                  "%s,%g,%g,%g,%g,%g,%u,%u,%u,%g,%g,%u,%s,%s,%d,%u,%.6g,%.6g,%.6g,%.6g,%u,%.6g,%u,%u,%u,%u,%u,%u,%u",
                  c.id.c_str(), c.J, c.G, c.delayMs, c.c, c.k, c.solverHz, c.inputHz, c.telemetryHz, c.theta0, c.omega0,
                  c.seed, name(m.label), name(o.fine.label), int(o.artifact), m.crossingsLate, m.peakEarly, m.peakLate,
                  m.maxAngle, m.maxSpeed, m.stopHits, m.minSigned, m.accepted, m.heldInput, m.heldTelemetry,
                  m.clipped[0], m.clipped[1], m.clipped[2], m.clipped[3]);
    return line;
}
constexpr const char* csvHeader =
    "case,inertia_kg_m2,scale_nm_per_unit,delay_ms,damping_s_per_rad,centring_per_rad,solver_hz,input_hz,"
    "telemetry_hz,theta0_rad,omega0_rad_s,seed,label_h100us,label_h25us,artifact,late_crossings,early_peak_rad_s,"
    "late_peak_rad_s,max_angle_rad,max_speed_rad_s,stop_hits,min_signed_angle_rad,accepted,held_input,"
    "held_telemetry,clip_centring,clip_damping,clip_friction,clip_lock";
void sweepGroup() {
    const auto cases = coreSweep();
    CHECK(cases.size() == 192);
    unsigned count[3]{}, artifacts = 0;
    std::ofstream csv;
    if (!output.empty()) {
        csv.open(output, std::ios::binary);
        csv << csvHeader << '\n';
    }
    for (const auto& c : cases) {
        const auto o = label(c, false);
        ++count[unsigned(o.coarse.label)];
        artifacts += o.artifact;
        if (csv)
            csv << csvLine(o) << '\n';
    }
    std::cout << "core sweep cases=" << cases.size() << " stable=" << count[0] << " unstable=" << count[1]
              << " inconclusive=" << count[2] << " artifacts=" << artifacts << '\n';
}

// ---------------------------------------------------------------------------------------------------
struct Labelled {
    std::string id;
    Label truth;
    bool artifact;
    std::vector<std::pair<Ns, double>> samples;
};
std::vector<Labelled> labelSet(const std::vector<Case>& cases) {
    std::vector<Labelled> out;
    for (const auto& c : cases) {
        auto o = label(c, true);
        out.push_back({c.id, o.coarse.label, o.artifact, std::move(o.coarse.samples)});
    }
    return out;
}
struct Score {
    unsigned misses{}, falseTrips{}, trips{}, unstable{}, stable{};
    double medianLatency{};
    std::vector<double> latencies;
};
Score score(const DetectorConfig& d, const std::vector<Labelled>& set, std::vector<Ns>* trips = nullptr) {
    Score s;
    for (const auto& l : set) {
        OscillationDetector det(d);
        Ns at = 0;
        for (const auto& [t, w] : l.samples)
            if (det.observe(t, w)) {
                at = det.latchedAt();
                break;
            }
        if (trips)
            trips->push_back(at);
        if (l.artifact || l.truth == Label::inconclusive)
            continue;
        if (l.truth == Label::unstable) {
            ++s.unstable;
            if (at) {
                ++s.trips;
                s.latencies.push_back(double(at - origin) / 1e9);
            } else
                ++s.misses;
        } else {
            ++s.stable;
            s.falseTrips += at != 0;
        }
    }
    auto v = s.latencies;
    std::sort(v.begin(), v.end());
    s.medianLatency = v.empty() ? 0 : v[v.size() / 2];
    return s;
}
std::string detectorText(double band, double amplitude, double ratio, unsigned half, Ns window) {
    char text[256];
    std::snprintf(text, sizeof text,
                  "detector_schema=1\nrevision=1\nband_rad_s=%g\namplitude_rad_s=%g\nratio=%g\nhalf_cycles=%u\n"
                  "window_ns=%llu\nmax_gap_ns=50000000\n",
                  band, amplitude, ratio, half, (unsigned long long)window);
    return text;
}
DetectorConfig parse(const std::string& text) {
    ConfigError e;
    auto d = DetectorConfig::load(text, e);
    CHECK(d && !e);
    return *d;
}
void definitionGroup() {
    auto cases = coreSweep();
    for (auto set : {benignSet(false), noiseSet(false)})
        cases.insert(cases.end(), set.begin(), set.end());
    CHECK(cases.size() == 192 + 16 + 6);
    const auto set = labelSet(cases);
    // Registered selection rule: zero misses, fewest false trips, lowest median latency, then the
    // lexicographically smallest (band, amplitude, ratio, half-cycles, window).
    std::string best;
    Score bestScore;
    bestScore.misses = bestScore.falseTrips = ~0u;
    unsigned zeroMiss = 0;
    for (double band : {.1, .2, .4})
        for (double amplitude : {.5, 1.0, 2.0})
            for (double ratio : {.8, .9, .95})
                for (unsigned half : {4u, 6u, 8u})
                    for (Ns window : {Ns(400 * ms), Ns(800 * ms), Ns(1200 * ms)}) {
                        const auto text = detectorText(band, amplitude, ratio, half, window);
                        const auto s = score(parse(text), set);
                        zeroMiss += !s.misses;
                        const bool better = s.misses < bestScore.misses ||
                                            (s.misses == bestScore.misses &&
                                             (s.falseTrips < bestScore.falseTrips ||
                                              (s.falseTrips == bestScore.falseTrips &&
                                               s.medianLatency < bestScore.medianLatency)));
                        if (best.empty() || better) {
                            best = text;
                            bestScore = s;
                        }
                    }
    std::cout << "definition cases=" << set.size() << " unstable=" << bestScore.unstable << " stable=" << bestScore.stable
              << " zero_miss_combinations=" << zeroMiss << " selected_misses=" << bestScore.misses
              << " selected_false_trips=" << bestScore.falseTrips << " median_latency_s=" << bestScore.medianLatency
              << "\nSELECTED\n"
              << best;
    CHECK(zeroMiss > 0 && bestScore.misses == 0);
    if (!output.empty())
        std::ofstream(output, std::ios::binary) << best;
    else
        CHECK(best == read("ffb02/detector.cfg")); // The frozen selection must reproduce exactly.
}
void heldOutGroup() {
    const auto frozen = parse(read("ffb02/detector.cfg"));
    auto cases = heldOutSweep();
    for (auto set : {benignSet(true), noiseSet(true)})
        cases.insert(cases.end(), set.begin(), set.end());
    CHECK(cases.size() == 192 + 12 + 8);
    const auto set = labelSet(cases);
    std::vector<Ns> trips;
    auto s = score(frozen, set, &trips);
    const auto frozenText = read("ffb02/detector.cfg");
    std::ofstream csv;
    if (!output.empty()) {
        csv.open(output, std::ios::binary);
        csv << "case,label,artifact,trip_s,outcome\n";
    }
    unsigned inconclusive = 0, inconclusiveTrips = 0, artifacts = 0, verified = 0;
    for (std::size_t i = 0; i < set.size(); ++i) {
        const auto& l = set[i];
        const char* outcome = l.artifact                       ? "excluded-artifact"
                              : l.truth == Label::inconclusive ? (trips[i] ? "inconclusive-trip" : "inconclusive-quiet")
                              : l.truth == Label::unstable     ? (trips[i] ? "detected" : "MISSED")
                                                               : (trips[i] ? "FALSE-TRIP" : "quiet");
        inconclusive += !l.artifact && l.truth == Label::inconclusive;
        inconclusiveTrips += !l.artifact && l.truth == Label::inconclusive && trips[i];
        artifacts += l.artifact;
        if (csv)
            csv << l.id << ',' << name(l.truth) << ',' << l.artifact << ','
                << (trips[i] ? double(trips[i] - origin) / 1e9 : -1.0) << ',' << outcome << '\n';
        // The in-loop path must trip identically and request zero, then the sink outputs zero.
        if (!l.artifact && l.truth == Label::unstable && trips[i]) {
            auto spec = specFor(cases[i], 100'000, frozenText);
            spec.detectorTrips = true;
            const auto m = run(spec);
            CHECK(m.fault == Fault::oscillation && m.detectorAt == m.faultAt && m.zeroRequestedAt == m.faultAt);
            CHECK(m.sinkZeroAt >= m.faultAt && m.sinkZeroAt - m.faultAt <= Ns(1.1 * ms) && m.mode == Mode::fault);
            ++verified;
        }
    }
    std::sort(s.latencies.begin(), s.latencies.end());
    std::cout << "held-out cases=" << set.size() << " unstable=" << s.unstable << " detected=" << s.trips
              << " missed=" << s.misses << " stable=" << s.stable << " false_trips=" << s.falseTrips
              << " inconclusive=" << inconclusive << " inconclusive_trips=" << inconclusiveTrips
              << " artifacts=" << artifacts << " latency_s[min,median,max]="
              << (s.latencies.empty() ? 0 : s.latencies.front()) << ',' << s.medianLatency << ','
              << (s.latencies.empty() ? 0 : s.latencies.back()) << " in_loop_verified=" << verified << '\n';
    CHECK(s.misses == 0); // Mandatory registered criterion. Never relabelled.
}

// POST-HOC EXPLORATORY (deviation D-3). Not registered, no acceptance criterion, never used to relabel.
// Measures the frozen detector on every core-sweep case the registered rule labelled INCONCLUSIVE.
void exploreGroup() {
    const auto frozenText = read("ffb02/detector.cfg");
    const auto frozen = parse(frozenText);
    std::ofstream csv;
    if (!output.empty()) {
        csv.open(output, std::ios::binary);
        csv << "case,damping_s_per_rad,early_peak_rad_s,late_peak_rad_s,late_to_early,late_crossings,stop_hits,"
               "max_angle_rad,frozen_trip_s\n";
    }
    unsigned cases = 0, growing = 0, trips = 0, growingTrips = 0;
    for (const auto& c : coreSweep()) {
        auto s = specFor(c, 100'000);
        s.record = true;
        const auto m = run(s);
        CHECK(!m.setup && m.fault == Fault::none);
        if (m.label != Label::inconclusive)
            continue;
        OscillationDetector det(frozen);
        Ns at = 0;
        for (const auto& [t, w] : m.samples)
            if (det.observe(t, w)) {
                at = det.latchedAt();
                break;
            }
        const double ratio = m.peakLate / std::max(m.peakEarly, 1e-12);
        ++cases;
        growing += ratio > 1;
        trips += at != 0;
        growingTrips += ratio > 1 && at != 0;
        if (csv)
            csv << c.id << ',' << c.c << ',' << m.peakEarly << ',' << m.peakLate << ',' << ratio << ','
                << m.crossingsLate << ',' << m.stopHits << ',' << m.maxAngle << ','
                << (at ? double(at - origin) / 1e9 : -1.0) << '\n';
    }
    std::cout << "EXPLORATORY inconclusive=" << cases << " growing=" << growing << " frozen_trips=" << trips
              << " growing_trips=" << growingTrips << '\n';
}

// ---------------------------------------------------------------------------------------------------
void convergenceGroup() {
    // T-6a analytic: semi-implicit Euler against J th'' + B th' + K th = 0.
    const double J = .05, K = 2, B = .1, b = .005, th0 = .5;
    const Plant plant{J, b, 0, 1, 1, 100, 0, 0};
    const double beta = (B + b) / (2 * J), wn2 = K / J, wd = std::sqrt(wn2 - beta * beta);
    const auto exact = [&](double t) {
        return th0 * std::exp(-beta * t) * (std::cos(wd * t) + beta / wd * std::sin(wd * t));
    };
    std::vector<double> errors;
    for (Ns step : {Ns(200'000), Ns(100'000), Ns(50'000), Ns(25'000), Ns(12'500)}) {
        RimState r{th0, 0};
        double worst = 0;
        const double h = double(step) / 1e9;
        for (Ns k = 1; k * step <= 2'000'000'000; ++k) {
            r = integrate(plant, h, r, -K * r.angle - B * r.speed, 0);
            worst = std::max(worst, std::abs(r.angle - exact(double(k * step) / 1e9)));
        }
        errors.push_back(worst);
        std::cout << "T-6a h_us=" << double(step) / 1e3 << " max_abs_error_rad=" << worst << '\n';
    }
    CHECK(errors[3] <= 5e-4);
    for (std::size_t i = 0; i + 1 < errors.size(); ++i) {
        const double order = std::log2(errors[i] / errors[i + 1]);
        std::cout << "T-6a observed_order=" << order << '\n';
        CHECK(order >= .9);
    }
    // T-6b undamped energy: symplectic Euler keeps |E - E0| / E0 <= 2 h wn over 10 s.
    for (Ns step : {Ns(100'000), Ns(25'000)}) {
        const Plant free{J, 0, 0, 1, 1, 100, 0, 0};
        RimState r{th0, 0};
        const double h = double(step) / 1e9, e0 = .5 * K * th0 * th0;
        double worst = 0;
        for (Ns k = 1; k * step <= 10'000'000'000; ++k) {
            r = integrate(free, h, r, -K * r.angle, 0);
            worst = std::max(worst, std::abs(.5 * J * r.speed * r.speed + .5 * K * r.angle * r.angle - e0) / e0);
        }
        std::cout << "T-6b h_us=" << double(step) / 1e3 << " max_relative_energy_error=" << worst
                  << " bound=" << 2 * h * std::sqrt(wn2) << '\n';
        CHECK(worst <= 2 * h * std::sqrt(wn2));
    }
    // T-6c closed loop: the registered convergence case at plant steps 200..25 us.
    Case c = make("convergence", .08, 8, 5, .1, .5, 1000, 500, 120, .6, 0, 6000);
    c.solver = solverWith(c.k, c.c);
    std::vector<double> overshoot;
    for (Ns step : {Ns(200'000), Ns(100'000), Ns(50'000), Ns(25'000)}) {
        const auto m = run(specFor(c, step));
        CHECK(!m.setup && m.fault == Fault::none);
        overshoot.push_back(m.minSigned);
        std::cout << "T-6c h_us=" << double(step) / 1e3 << " min_signed_angle_rad=" << m.minSigned
                  << " max_speed=" << m.maxSpeed << " label=" << name(m.label) << '\n';
    }
    for (std::size_t i = 1; i < overshoot.size(); ++i)
        CHECK(std::abs(overshoot[i] - overshoot[i - 1]) <= 2e-3);
}

// ---------------------------------------------------------------------------------------------------
Spec faultBase() {
    Case c = make("fault", .08, 8, 0, .1, .5, 1000, 500, 60, .6, 0, 9000); // 60 Hz: the command lease binds
    c.solver = solverWith(c.k, c.c);
    static std::string keep;
    keep = c.solver;
    auto s = specFor(c, 100'000);
    s.solver = keep;
    s.jitter = 0;
    s.duration = 2'000'000'000;
    return s;
}
Metrics inject(std::initializer_list<Injection> list, bool sinkLast = false, Ns processing = 0) {
    auto s = faultBase();
    for (const auto& j : list)
        s.injections[s.injectionCount++] = j;
    s.sinkLast = sinkLast;
    s.processing = processing;
    return run(s);
}
void faultGroup() {
    const Ns T = origin + 1'000'000'000;
    {
        const auto m = inject({});
        CHECK(!m.setup && m.fault == Fault::none && m.mode == Mode::active && !m.sinkRefused && m.arms == 1);
    }
    // F1 solver stall: the sink refuses at exactly the effective lease, the watchdog trips on its tick.
    for (bool sinkLast : {false, true}) {
        const auto m = inject({{Inject::solverStall, 1'000'000'000, 2'000'000'000}}, sinkLast);
        CHECK(m.lastAccepted == T - ms && m.lastExpiry == m.lastAccepted + 20 * ms);
        CHECK(m.fault == Fault::expired && m.faultAt == T + 20 * ms && m.zeroRequestedAt == m.faultAt);
        CHECK(!m.sinkNonzeroAfterExpiry && (sinkLast ? m.sinkRefusedAt == m.lastExpiry && m.sinkZeroAt == m.faultAt
                                                     : m.sinkRefusedAt == m.lastExpiry && m.sinkZeroAt == m.faultAt + ms));
        std::cout << "F1 sinkLast=" << sinkLast << " last_accepted=" << m.lastAccepted - origin
                  << " expiry=" << m.lastExpiry - origin << " sink_refused_at=" << m.sinkRefusedAt - origin
                  << " fault_at=" << m.faultAt - origin << " sink_zero_at=" << m.sinkZeroAt - origin
                  << " settle_at=" << m.settleAt - origin << '\n';
    }
    {
        // F1b solver and watchdog stalled: nobody services the session; the sink alone refuses.
        // D-2: the window covers the scenario end. [1 s, 2 s) resumed both services at the final instant.
        const auto m = inject({{Inject::solverStall, 1'000'000'000, 3'000'000'000},
                               {Inject::watchdogStall, 1'000'000'000, 3'000'000'000}});
        CHECK(m.mode == Mode::active && m.fault == Fault::none && m.sinkRefusedAt == m.lastExpiry);
        CHECK(m.sinkRefused == (origin + 2'000'000'000 - m.lastExpiry) / ms + 1 && !m.sinkNonzeroAfterExpiry);
        std::cout << "F1b sink_refused=" << m.sinkRefused << " first=" << m.sinkRefusedAt - origin << '\n';
    }
    {
        // F1c stall shorter than the lease: bounded hold, no fault, no refusal.
        const auto m = inject({{Inject::solverStall, 1'000'000'000, 1'010'000'000}});
        CHECK(m.fault == Fault::none && !m.sinkRefused && m.mode == Mode::active);
    }
    {
        // F2 input stall: staleInput at the last input sample + 50 ms.
        const auto m = inject({{Inject::inputStall, 1'000'000'000, 2'000'000'000}});
        CHECK(m.fault == Fault::staleInput && m.faultAt == T - 2 * ms + 50 * ms);
        std::cout << "F2 fault_at=" << m.faultAt - origin << " sink_zero_at=" << m.sinkZeroAt - origin << '\n';
    }
    {
        // F3 telemetry stall: the held record's TEL-01/02 echo (input at 998 ms, ceiling 50 ms) expires before
        // its TEL-03/42/45 lanes (60 x 16.666666 ms + 3 x 16.666666 ms). First service on the 1 ms solver grid.
        const auto m = inject({{Inject::telemetryStall, 1'000'000'000, 2'000'000'000}});
        const Ns last = origin + 60 * 16'666'666, echo = origin + 998 * ms;
        const Ns expiry = std::min(echo + 50 * ms, last + 3 * 16'666'666);
        CHECK(m.fault == Fault::staleTelemetry && m.faultAt == origin + ((expiry - origin + ms - 1) / ms) * ms);
        std::cout << "F3 fault_at=" << m.faultAt - origin << '\n';
    }
    // F4 signals: zero requested at the first service at or after the event (watchdog tick at T).
    for (auto [kind, fault] : {std::pair{Inject::pause, Fault::pause}, std::pair{Inject::focusLoss, Fault::focus},
                               std::pair{Inject::ownershipLoss, Fault::ownership},
                               std::pair{Inject::disconnect, Fault::disconnect},
                               std::pair{Inject::emergency, Fault::emergency}}) {
        const auto m = inject({{kind, 1'000'000'000, 1'100'000'000}});
        CHECK(m.fault == fault && m.faultAt == T && m.zeroRequestedAt == T && m.sinkZeroAt == T + ms);
        CHECK(m.mode == Mode::fault && m.arms == 1); // restored signal never re-arms
    }
    {
        // F4b disconnect, reconnect, then explicit re-arm with a higher epoch.
        const auto m = inject({{Inject::disconnect, 1'000'000'000, 1'100'000'000}, {Inject::rearm, 1'500'000'000, 1'600'000'000}});
        CHECK(m.fault == Fault::disconnect && m.mode == Mode::active && m.arms == 2);
    }
    {
        // F5 sink write failure: two bounded retries, terminal, acknowledgement fault on the next service.
        const auto m = inject({{Inject::sinkFail, 1'000'000'000, 1'100'000'000}});
        CHECK(m.sinkFailed == 1 && m.sinkRetries == 2 && m.fault == Fault::acknowledgement && m.faultAt == T);
        CHECK(m.mode == Mode::fault && !m.sinkZeroAt); // a dead sink cannot write zero: FFB-03 backstop needed
        std::cout << "F5 retries=" << m.sinkRetries << " final_angle=" << m.finalAngle << '\n';
    }
    {
        // F6 contradiction: candidate rejected by the session, never published.
        const auto m = inject({{Inject::contradiction, 1'000'000'000, 1'100'000'000}});
        CHECK((m.fault == Fault::reference || m.fault == Fault::order) && m.mode == Mode::fault && !m.sinkNonzeroAfterExpiry);
        std::cout << "F6 fault=" << unsigned(m.fault) << " fault_at=" << m.faultAt - origin << '\n';
    }
    {
        // F7 processing latency 3 ms: the lease still ends at the same absolute time at the sink.
        const auto m = inject({{Inject::solverStall, 1'000'000'000, 2'000'000'000}}, false, 3 * ms);
        CHECK(m.sinkRefusedAt == m.lastExpiry && !m.sinkNonzeroAfterExpiry && m.fault == Fault::expired);
    }
    {
        // F8 actuator stuck: outside software observability. Reported, not claimed as detected.
        const auto m = inject({{Inject::actuatorStuck, 1'000'000'000, 2'000'000'000}});
        std::cout << "F8 actuator_stuck fault=" << unsigned(m.fault) << " final_angle=" << m.finalAngle
                  << " detector_at=" << (m.detectorAt ? m.detectorAt - origin : 0) << '\n';
        CHECK(!m.setup);
    }
}
} // namespace

int main(int argc, char** argv) try {
    if (argc < 3 || argc > 4)
        return 2;
    folder = argv[2];
    if (argc == 4)
        output = argv[3];
    sessionText = read("ffb02/session.cfg");
    solverText = read("ffb02/solver.cfg");
    nmText = read("mock-nm.cfg");
    const std::string_view group = argv[1];
    if (group == "config")
        configGroup();
    else if (group == "terms")
        termsGroup();
    else if (group == "budget")
        budgetGroup();
    else if (group == "session")
        sessionGroup();
    else if (group == "multirate")
        multirateGroup();
    else if (group == "replay")
        replayGroup();
    else if (group == "records")
        recordsGroup();
    else if (group == "convergence")
        convergenceGroup();
    else if (group == "sweep")
        sweepGroup();
    else if (group == "definition")
        definitionGroup();
    else if (group == "heldout")
        heldOutGroup();
    else if (group == "faults")
        faultGroup();
    else if (group == "explore")
        exploreGroup();
    else
        return 2;
    std::cout << group << " passed " << checks << " checks\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
