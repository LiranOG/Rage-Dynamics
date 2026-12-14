// FFB-01-AUDIT reproduction harness. Offline, memory only, no device or platform API.
// Uses only the FFB-01 public interface so the same file builds against the original archive
// sources (before) and the remediated tree (after). Each probe prints the observed behaviour and
// whether it matches the intended contract. Exit status is the number of contract violations.
#include "core/ffb/mock.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

using namespace rd::ffb;
namespace {
constexpr Ns ms = 1000000, origin = 100 * ms;
constexpr Session initial{1, 33, 7};
constexpr Signals healthy{true, true, true, false, false, true};
std::string folder;
int violations = 0;

std::string bytes(const char* name) {
    std::ifstream in(folder + "/" + name, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}
ConfigSnapshot config(const std::string& text) {
    ConfigError e;
    auto c = ConfigSnapshot::load(text, e);
    if (!c) {
        std::printf("fixture config rejected: %s\n", e.path.c_str());
        std::exit(100);
    }
    return *c;
}
Torque value(double v, Domain d) { return d == Domain::NM ? Torque(Nm(v)) : Torque(Normalized(v)); }
Header header(Source s, Id seq, Ns t, Session session) {
    return {schema, s, session.epoch, seq, t, t, session.clock, session.config, 0, Frame::vehicle, Sign::left};
}
AdapterCapabilities caps() {
    AdapterCapabilities c{};
    c.version = schema;
    c.revision = 3;
    c.adapter = 9;
    c.build = 77;
    c.provenance = Provenance::SYNTHETIC;
    c.layout = Layout::fourFrontSteer;
    c.frame = Frame::vehicle;
    c.sign = Sign::left;
    c.supported = allFields;
    c.valid = true;
    c.native = Native::column;
    for (unsigned i = 0; i < fieldCount; ++i) {
        c.units[i] = registry[i].unit;
        c.semantics[i] = i + 1;
    }
    return c;
}
Payload payload(unsigned n, Id seq, Ns t) {
    switch (n) {
    case 1:
    case 2:
        return 0.;
    case 3:
        return 6.;
    case 13:
    case 39:
    case 45:
        return true;
    case 15:
    case 16:
    case 46:
        return Vector{1, 0, 0};
    case 23:
        return Damage::intact;
    case 31:
        return Vector{1, 1, .25};
    case 33:
        return Dimensions{2, 1};
    case 40:
        return seq;
    case 41:
        return .008;
    case 42:
        return t;
    case 43:
        return Ownership{55, true};
    case 44:
        return false;
    case 47:
        return Material::paved;
    case 48:
        return Vehicle::car;
    case 49:
        return Build{77, allFields};
    default:
        return .125;
    }
}
TelemetryFrame data(Mask present, Id seq, Ns t, Session s) {
    TelemetryFrame f{};
    f.header = header(Source::telemetry, seq, t, s);
    f.capabilityRevision = 3;
    f.adapter = 9;
    f.build = 77;
    f.physicsSeq = seq;
    f.layout = Layout::fourFrontSteer;
    f.stepSeconds = .008;
    f.nativePeriod = 8 * ms;
    f.present = f.valid = present;
    f.wheelValid.fill(present & wheels);
    f.wheelPresent = f.wheelValid;
    for (unsigned n = 1; n <= fieldCount; ++n)
        if (present & tel(n))
            for (unsigned j = 0; j < (registry[n - 1].wheel ? 4u : 1u); ++j)
                f.fields[n - 1][j] = {payload(n, seq, t), t, Quality::verified,
                                      n == 29 ? Provenance::MEASURED : Provenance::SYNTHETIC, 31};
    return f;
}
struct Probe {
    Domain d;
    MockSession mock;
    Session session = initial;
    Policy policy{Tier::A, Context::benchMock};
    AdapterCapabilities capabilities = caps();
    Ns now = origin;
    Id seq{};
    InputFrame in;
    TelemetryFrame t;
    TorqueCommandV2 cmd;
    FfbComponent part;
    Probe(Domain domain, const std::string& cfg) : d(domain), mock(config(cfg)) {
        if (d == Domain::NORMALIZED)
            session.config = 8;
        advance(0);
    }
    void advance(Ns by = 4 * ms, double request = .5, Mask fields = bench) {
        now += by;
        ++seq;
        in = {header(Source::input, seq, now, session), 0, 0, 0, 0, .5, 0, .25, true};
        t = data(fields, seq, now, session);
        cmd = {header(Source::command, seq, now, session), now, 18 * ms, value(request, d), true, seq, seq};
        part = {ComponentId::damping, Provenance::SYNTHETIC, cmd.torque, contribution(ComponentId::damping),
                Confidence::none, seq, seq, tel(2), true, 0};
    }
    bool arm() { return mock.arm(now, healthy, session, capabilities, policy, in, t); }
    bool send() { return mock.submit(now, healthy, in, t, cmd, {&part, 1}); }
    double out() const {
        auto v = mock.frame().limited.read(d);
        return v ? *v : 1e300;
    }
};
void verdict(const char* id, bool accepted, bool intendedAccept, const Probe& p, const char* note) {
    const bool ok = accepted == intendedAccept;
    violations += !ok;
    std::printf("%s accepted=%d intended=%s fault=%u mode=%u limited=%.17g %s | %s\n", id, accepted,
                intendedAccept ? "accept" : "reject", unsigned(p.mock.frame().fault),
                unsigned(p.mock.frame().mode), p.out(), ok ? "MATCH" : "VIOLATION", note);
}

void a01(const std::string& nm, const std::string& normalized) {
    {
        Probe p(Domain::NORMALIZED, normalized);
        p.arm();
        p.advance();
        p.in.rimRad = .5;
        p.in.velocity = 1;
        p.t.fields[0][0].value = -.5;
        p.t.fields[1][0].value = -1.;
        verdict("A01-1 reviewer contradiction same timestamp", p.send(), false, p,
                "InputFrame +0.5 rad/+1 rad/s vs TEL-01 -0.5/TEL-02 -1");
    }
    {
        Probe p(Domain::NORMALIZED, normalized);
        p.arm();
        p.advance();
        p.in.rimRad = p.in.steering = .5;
        p.in.velocity = 1;
        p.in.steering = .5 / 3;
        p.t.fields[0][0].value = .5;
        p.t.fields[1][0].value = 1.;
        verdict("A01-2 coherent echo control", p.send(), true, p, "identical canonical values");
    }
    {
        Probe p(Domain::NM, nm);
        p.arm();
        p.advance();
        p.in.steering = .25;
        p.in.rimRad = -.75;
        p.t.fields[0][0].value = -.75;
        verdict("A01-3 steering vs rimRad sign", p.send(), false, p, "normalized +0.25 vs angle -0.75 rad");
    }
    {
        Probe p(Domain::NM, nm);
        p.arm();
        p.advance();
        p.in.header.sampled = p.in.header.captured = p.now - 1;
        verdict("A01-4 echo newer than authoritative input", p.send(), false, p,
                "TEL-01/02 sampled 1 ns after InputFrame");
    }
}

void a02(const std::string& nm) {
    const auto run = [&](const char* id, auto mutate, bool intended, const char* note) {
        Probe p(Domain::NM, nm);
        p.arm();
        p.advance(4 * ms, .25, bench | tel(4));
        const bool first = p.send();
        const auto kept = p.t.fields[3][0];
        p.advance(4 * ms, .25, bench);
        const bool mid = p.send();
        p.advance(4 * ms, .25, bench | tel(4));
        mutate(p, kept);
        const bool third = p.send();
        std::printf("%s steps=%d,%d ", id, first, mid);
        verdict(id, first && mid && third, intended, p, note);
    };
    run(
        "A02-1 absent then older altered", [](Probe& p, const Sample& k) {
            p.t.fields[3][0].sampled = k.sampled - ms;
            p.t.fields[3][0].value = .5;
        },
        false, "TEL-04 t+4 -> absent t+8 -> t+3 at t+12");
    run(
        "A02-2 absent then same time altered",
        [](Probe& p, const Sample& k) {
            p.t.fields[3][0] = k;
            p.t.fields[3][0].value = .5;
        },
        false, "same sample time, changed payload");
    run("A02-3 absent then same unchanged", [](Probe& p, const Sample& k) { p.t.fields[3][0] = k; }, true,
        "identical re-presentation within original age");
    run("A02-4 absent then newer", [](Probe&, const Sample&) {}, true, "fresh sample");
    {
        Probe p(Domain::NM, nm);
        p.arm();
        p.advance(4 * ms, .25, bench | tel(14));
        const auto rl = p.t.fields[13][2];
        const bool first = p.send();
        p.advance(4 * ms, .25, bench | tel(14));
        p.t.wheelPresent[2] &= ~tel(14);
        p.t.wheelValid[2] &= ~tel(14);
        p.t.fields[13][2] = {};
        const bool mid = p.send();
        p.advance(4 * ms, .25, bench | tel(14));
        p.t.fields[13][2] = rl;
        p.t.fields[13][2].sampled -= 2 * ms;
        const bool third = p.send();
        std::printf("A02-5 steps=%d,%d ", first, mid);
        verdict("A02-5 per-wheel RL regression", first && mid && third, false, p,
                "TEL-14 RL lane absent then older");
    }
}

void a03(const std::string& nm) {
    Probe p(Domain::NM, nm);
    p.arm();
    const auto held = p.t;
    p.advance();
    p.t = held;
    p.cmd.telemetrySeq = p.part.telemetrySeq = held.header.seq;
    verdict("A03-1 strict submit with held telemetry", p.send(), false, p,
            "conservative v2 behaviour preserved; separate held path required");
}

void extra(const std::string& nm) {
    {
        Probe p(Domain::NM, nm);
        p.arm();
        p.advance();
        p.part.provenance = Provenance::MEASURED;
        verdict("X-01 Tier A MEASURED component", p.send(), false, p, "REF-01/11 Tier A is SYNTHETIC only");
    }
    {
        Probe p(Domain::NM, nm);
        p.policy.tier = Tier::C1;
        p.policy.rackGeometry = 25;
        p.capabilities.native = Native::rack;
        p.capabilities.units[28] = Unit::newtons;
        p.t = data(bench | tel(29), p.seq, p.now, p.session);
        p.arm();
        p.advance(4 * ms, .125, bench | tel(29));
        p.t.fields[28][0].value = 400.;
        p.part = {ComponentId::native, Provenance::MEASURED, p.cmd.torque, contribution(ComponentId::native),
                  Confidence::none, p.seq, p.seq, tel(29), true, 0};
        verdict("X-02 C1 rack native without conversion", p.send(), false, p,
                "0.125 N*m claimed from a 400 N rack force");
    }
}

void a04(const std::string& nm) {
    Probe p(Domain::NM, nm);
    p.arm();
    std::istringstream input(bytes("commands.txt"));
    std::string lines;
    Ns dt;
    double target;
    while (input >> dt >> target) {
        p.advance(dt, target);
        p.send();
        if (auto s = serialize(p.mock.frame()))
            lines += *s + "\n";
    }
    const auto golden = bytes("expected.golden");
    std::string lf;
    for (std::size_t i = 0; i < golden.size(); ++i)
        if (!(golden[i] == '\r' && i + 1 < golden.size() && golden[i + 1] == '\n'))
            lf += golden[i];
    std::size_t cr = 0;
    for (char c : golden)
        cr += c == '\r';
    std::printf("A04 golden bytes=%zu CR=%zu raw_equal=%d crlf_normalized_equal=%d %s\n", golden.size(), cr,
                lines == golden, lines == lf, lines == lf ? "MATCH" : "VIOLATION");
    violations += lines != lf;
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2)
        return 100;
    folder = argv[1];
    const auto nm = bytes("mock-nm.cfg"), normalized = bytes("mock-normalized.cfg");
    a01(nm, normalized);
    a02(nm);
    a03(nm);
    extra(nm);
    a04(nm);
    std::printf("violations=%d\n", violations);
    return violations;
}
