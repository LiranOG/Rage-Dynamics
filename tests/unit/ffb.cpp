#include "core/ffb/mock.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <type_traits>
#include <vector>

using namespace rd::ffb;
namespace {
int checks{};
#define CHECK(...)                                                                                         \
    do {                                                                                                   \
        ++checks;                                                                                          \
        if (!(__VA_ARGS__))                                                                                \
            throw std::runtime_error(std::string(#__VA_ARGS__) + " at " + std::to_string(__LINE__));       \
    } while (false)
constexpr Ns ms = 1000000;
constexpr Ns origin = 100 * ms;
constexpr double inf = std::numeric_limits<double>::infinity(),
                 nanValue = std::numeric_limits<double>::quiet_NaN();
constexpr double extreme = std::numeric_limits<double>::max();
constexpr Session initial{1, 33, 7};
constexpr Signals healthy{true, true, true, false, false, true};
constexpr Policy basic{Tier::A, Context::benchMock};
constexpr Freshness limits{14 * ms, 16 * ms, 15 * ms};
std::string folder;
// FFB-01-AUDIT A04. Fixtures are text. The comparison boundary maps each CRLF pair to LF on every
// platform, which is exactly what the Windows text stream did before. A lone CR is kept and fails.
std::string lf(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i)
        if (!(s[i] == '\r' && i + 1 < s.size() && s[i + 1] == '\n'))
            out += s[i];
    return out;
}
std::string read(const char* file) {
    std::ifstream in(folder + "/" + file, std::ios::binary);
    CHECK(in.good());
    std::ostringstream out;
    out << in.rdbuf();
    return lf(out.str());
}
std::string nmConfig, normalizedConfig;
ConfigSnapshot load(const std::string& data) {
    ConfigError error;
    auto result = ConfigSnapshot::load(data, error);
    CHECK(result && !error);
    return *result;
}
Torque value(double v, Domain d = Domain::NM) {
    return d == Domain::NM ? Torque(Nm(v)) : Torque(Normalized(v));
}
Header header(Source source, Id seq, Ns time, Session session = initial) {
    return {schema,         source, session.epoch,  seq,       time, time, session.clock,
            session.config, 0,      Frame::vehicle, Sign::left};
}
AdapterCapabilities caps(Mask supported = allFields) {
    AdapterCapabilities c{};
    c.version = schema;
    c.revision = 3;
    c.adapter = 9;
    c.build = 77;
    c.provenance = Provenance::SYNTHETIC;
    c.layout = Layout::fourFrontSteer;
    c.frame = Frame::vehicle;
    c.sign = Sign::left;
    c.supported = supported;
    c.valid = true;
    if (supported & tel(29))
        c.native = Native::column;
    for (unsigned i = 0; i < fieldCount; ++i)
        if (supported & tel(i + 1)) {
            c.units[i] = registry[i].unit;
            c.semantics[i] = i + 1;
        }
    return c;
}
Payload payload(unsigned n, Id seq, Ns time) {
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
        return time;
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
TelemetryFrame data(Mask present = bench, Id seq = 1, Ns time = origin, Session session = initial) {
    TelemetryFrame t{};
    t.header = header(Source::telemetry, seq, time, session);
    t.capabilityRevision = 3;
    t.adapter = 9;
    t.build = 77;
    t.physicsSeq = seq;
    t.layout = Layout::fourFrontSteer;
    t.stepSeconds = .008;
    t.nativePeriod = 8 * ms;
    t.present = t.valid = present;
    t.wheelValid.fill(present & wheels);
    t.wheelPresent = t.wheelValid;
    for (unsigned n = 1; n <= fieldCount; ++n)
        if (present & tel(n)) {
            for (unsigned j = 0; j < (registry[n - 1].wheel ? 4u : 1u); ++j)
                t.fields[n - 1][j] = {payload(n, seq, time), time, Quality::verified,
                                      n == 29 ? Provenance::MEASURED : Provenance::SYNTHETIC, 31};
        }
    return t;
}
Eligibility check(const TelemetryFrame& t, Policy p = basic, Domain d = Domain::NM,
                  const AdapterCapabilities& c = caps(), Ns now = origin) {
    return inspect(t, c, initial, now, limits, p, d, 0, true);
}
FfbComponent part(Id seq, Torque torque, ComponentId id = ComponentId::damping) {
    return {id, Provenance::SYNTHETIC, torque, contribution(id), Confidence::none, seq, seq, tel(2), true,
            0};
}
struct Rig {
    Domain d;
    MockSession mock;
    Session session = initial;
    Signals flags = healthy;
    Ns now = origin;
    Id seq{};
    AdapterCapabilities capabilities = caps();
    Policy policy = basic;
    InputFrame in;
    TelemetryFrame t;
    TorqueCommandV2 cmd;
    FfbComponent component;
    explicit Rig(Domain domain = Domain::NM)
        : d(domain), mock(load(d == Domain::NM ? nmConfig : normalizedConfig)) {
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
        component = part(seq, cmd.torque);
    }
    bool arm() { return mock.arm(now, flags, session, capabilities, policy, in, t); }
    bool rearm() { return mock.rearm(now, flags, session, capabilities, policy, in, t); }
    bool send() { return mock.submit(now, flags, in, t, cmd, {&component, 1}); }
    const FfbFrame& frame() const { return mock.frame(); }
    double output() const { return frame().limited.read(d).value(); }
    void active() {
        CHECK(arm());
        advance();
        CHECK(send());
        CHECK(output() > 0);
    }
    void latched(Fault why = Fault::none, bool ack = true) {
        CHECK(frame().mode == Mode::fault && frame().fault != Fault::none && output() == 0);
        CHECK(frame().requestedZero && frame().acknowledgedMockZero == ack && frame().lease.lifetime == 0);
        if (why != Fault::none)
            CHECK(frame().fault == why);
        CHECK(!mock.tick(now, healthy) && output() == 0);
    }
};
template <class Change> void fails(Change change, Fault why = Fault::none) {
    Rig r;
    r.active();
    r.advance();
    change(r);
    CHECK(!r.send());
    r.latched(why, r.flags.mockResponsive);
}
template <class T, class U>
concept Addable = requires(T a, U b) { a + b; };
void contracts() {
    static_assert(!std::is_convertible_v<double, Nm> && !std::is_convertible_v<double, Normalized>);
    static_assert(!std::is_convertible_v<Nm, Normalized> && !Addable<Nm, Normalized>);
    static_assert(!std::is_convertible_v<TorqueCommandV2, rd::safety::TorqueCommand>);
    const TorqueCalibration cal;
    CHECK(cal.emptyInvalid());
    for (double bad : {nanValue, inf, -inf})
        for (auto field :
             {&TorqueCalibration::minimum, &TorqueCalibration::maximum, &TorqueCalibration::uncertainty}) {
            auto candidate = cal;
            candidate.*field = Nm(bad);
            CHECK(!candidate.emptyInvalid());
        }
    CHECK(!cal.valid && !cal.device && !cal.uncertainty && !cal.maximum && !cal.measurementSource);
    for (double x : {-.25, 0., .25}) {
        LegacyObservation old{1, Frame::wp03, Sign::right, {}, x, x};
        old.sample.sequence = 1;
        old.sample.timestamp = origin;
        old.sample.status = {};
        old.sample.steering = x;
        old.sample.steeringRad = 2 * x;
        old.sample.accelerator = .3;
        old.sample.brake = .2;
        old.sample.clutch = .7;
        auto f = canonical(old, initial, origin);
        CHECK(f && f->steering == -x && f->rimRad == -2 * x && f->velocity == -x && f->yaw == -x);
        CHECK(f->accelerator == .3 && f->brake == .2 && f->clutch == .7 && old.sample.steering == x);
        Rig r;
        CHECK(r.arm());
        r.advance(4 * ms, -f->steering);
        CHECK(r.send() && (x == 0 ? r.output() == 0 : r.output() * f->steering < 0));
        auto v1 = r.mock.bridgeToV1Mock(r.now, healthy);
        CHECK(v1 && v1->version == 1 && v1->newtonMetres == -x && v1->issued == r.cmd.issued);
        CHECK(-v1->newtonMetres == r.output() && v1->lifetime == r.cmd.lifetime);
        struct Clock final : rd::safety::Clock {
            Ns timeNs() const noexcept override { return origin + 4 * ms; }
        } clock;
        rd::safety::Supervisor v1Mock(clock);
        rd::safety::Signals ok{r.now, true, true, true, true, true, false, false};
        CHECK(v1Mock.arm(ok) && v1Mock.submit(*v1, ok));
        v1->version = 2;
        ++v1->sequence;
        CHECK(!v1Mock.submit(*v1, ok) && v1Mock.mode() == rd::safety::Mode::fault);
        old.sign = Sign::left;
        CHECK(!canonical(old, initial, origin));
        old.sign = Sign::right;
        old.frame = Frame(99);
        CHECK(!canonical(old, initial, origin));
        old.frame = Frame::wp03;
        old.version = 2;
        CHECK(!canonical(old, initial, origin));
        old.version = 1;
        old.sample.steeringRad.reset();
        CHECK(!canonical(old, initial, origin));
    }
    Rig n(Domain::NORMALIZED);
    n.active();
    CHECK(!n.mock.bridgeToV1Mock(n.now, healthy));
    for (double v : {-1., 0., 1.})
        CHECK(value(v, n.d).read(n.d) == v);
    for (double v : {-1.0001, 1.0001, extreme})
        CHECK(!value(v, n.d).read(n.d));
    CHECK(!value(.25).read(n.d));
    fails([](Rig& r) { r.cmd.header.version = 1; }, Fault::version);
    fails([](Rig& r) { r.cmd.header.source = Source(99); }, Fault::source);
    fails([](Rig& r) { r.cmd.header.reasons = 1; });
    fails([](Rig& r) { r.cmd.header.frame = Frame(7); }, Fault::coordinate);
    fails([](Rig& r) { r.in.header.sign = Sign(42); }, Fault::coordinate);
    fails([](Rig& r) { r.cmd.torque.domain = Domain(3); }, Fault::domain);
    fails([](Rig& r) { r.cmd.torque.domain = Domain::NORMALIZED; }, Fault::domain);
    fails([](Rig& r) { r.cmd.torque = value(.25, Domain::NORMALIZED); }, Fault::domain);
    fails([](Rig& r) { r.cmd.valid = false; });
    fails([](Rig& r) { r.in.valid = false; });
    fails([](Rig& r) { r.cmd.inputSeq = 0; }, Fault::reference);
    fails([](Rig& r) { ++r.cmd.telemetrySeq; }, Fault::reference);
    fails([](Rig& r) { ++r.cmd.header.config; }, Fault::revision);
}
void telemetry() {
    CHECK(check(data(allFields)).fault == Fault::none && check(data(allFields)).usable == allFields);
    for (unsigned i = 0; i < fieldCount; ++i) {
        auto c = caps();
        c.units[i] = Unit(255);
        CHECK(validate(c) == Fault::capabilities);
        c = caps();
        c.semantics[i] = 0;
        CHECK(validate(c) == Fault::capabilities);
        auto t = data(allFields);
        t.fields[i][0].value = std::monostate{};
        CHECK(check(t).fault == Fault::payload);
        t = data(allFields);
        t.fields[i][0].quality = Quality(3);
        CHECK(check(t).fault == Fault::payload);
        t = data(allFields);
        t.fields[i][0].provenance = Provenance(99);
        CHECK(check(t).fault == Fault::payload);
        t = data(allFields);
        t.fields[i][0].sampled++;
        CHECK(check(t).fault == Fault::time);
        t = data(allFields);
        t.fields[i][0].evidence = 0;
        CHECK(check(t).fault == Fault::payload);
    }
    auto c = caps(bench);
    c.unsupported = tel(7);
    c.unavailable = tel(1);
    CHECK(validate(c) == Fault::none && c.support(1) == Support::unavailable &&
          c.support(7) == Support::unsupported && c.support(6) == Support::unknown &&
          c.support(2) == Support::available);
    CHECK(check(data(), basic, Domain::NM, c).fault == Fault::mask);
    c = caps();
    c.supported |= tel(49) << 1;
    CHECK(validate(c) == Fault::mask);
    c = caps();
    c.unsupported = tel(4);
    CHECK(validate(c) == Fault::mask);
    c = caps();
    c.revision = 0;
    CHECK(validate(c) == Fault::capabilities);
    c = caps();
    c.valid = false;
    CHECK(validate(c) == Fault::capabilities);
    c = caps();
    c.version = 5;
    CHECK(validate(c) == Fault::version);
    c = caps();
    c.layout = Layout(3);
    CHECK(validate(c) == Fault::layout);
    c = caps();
    c.sign = Sign::right;
    CHECK(validate(c) == Fault::coordinate);
    c = caps();
    c.native = Native(3);
    CHECK(validate(c) == Fault::capabilities);
    c = caps();
    c.build = 0;
    CHECK(validate(c) == Fault::capabilities);
    fails([](Rig& r) { r.t.header.version = 3; }, Fault::version);
    fails([](Rig& r) { r.t.header.source = Source::input; }, Fault::source);
    fails([](Rig& r) { r.t.present |= Mask{1} << 55; }, Fault::mask);
    fails([](Rig& r) { r.t.valid |= tel(5); }, Fault::mask);
    fails([](Rig& r) { r.t.wheelValid[1] |= tel(10); }, Fault::mask);
    fails([](Rig& r) { r.t.wheelPresent[3] |= tel(5); }, Fault::mask);
    fails([](Rig& r) { r.t.layout = Layout(10); }, Fault::layout);
    fails([](Rig& r) { r.t.adapter = 0; }, Fault::capabilities);
    fails([](Rig& r) { r.t.build++; }, Fault::capabilities);
    fails([](Rig& r) { r.t.capabilityRevision++; }, Fault::capabilities);
    fails([](Rig& r) { r.t.header.config++; }, Fault::revision);
    fails([](Rig& r) { r.t.fields[2][0].value = 0.; });
    fails([](Rig& r) { r.t.fields[0][0].value = 3.1; });
    fails([](Rig& r) { r.t.valid &= ~tel(1); });
    for (unsigned n : {23u, 47u, 48u}) {
        auto t = data(allFields);
        auto& v = t.fields[n - 1][0].value;
        if (n == 23)
            v = Damage(5);
        if (n == 47)
            v = Material(5);
        if (n == 48)
            v = Vehicle(5);
        CHECK(check(t).fault == Fault::payload);
    }
}
void dependencies() {
    auto ok = [](Mask m, Policy p, Domain d = Domain::NM, AdapterCapabilities c = caps()) {
        return check(data(m), p, d, c).fault == Fault::none;
    };
    CHECK(ok(bench, basic) && check(data()).missingOptional & tel(4));
    Policy game{Tier::A, Context::gameFixture, 55};
    const Mask common = bench | lifecycle;
    CHECK(ok(common, game));
    for (unsigned i = 1; i <= fieldCount; ++i)
        if (common & tel(i))
            CHECK(!ok(common & ~tel(i), game));
    auto a = data(common);
    a.fields[2][0].quality = Quality::unverified;
    CHECK(check(a).fault == Fault::none && check(a, game).fault == Fault::dependency);
    CHECK(inspect(a, caps(), initial, origin, limits, basic, Domain::NM, 0, false).fault ==
          Fault::dependency);
    a = data(common);
    a.fields[42][0].value = Ownership{55, false};
    CHECK(check(a, game).fault == Fault::ownership);
    a = data(common);
    a.fields[43][0].value = true;
    CHECK(check(a, game).fault == Fault::pause);
    a = data(common);
    a.fields[44][0].value = false;
    CHECK(check(a, game).fault == Fault::focus);
    a = data(common);
    a.fields[47][0].value = Vehicle::unsupported;
    CHECK(check(a, game).fault == Fault::layout);
    a = data(common);
    a.fields[48][0].value = Build{88, allFields};
    CHECK(check(a, game).fault == Fault::payload);
    a = data(common);
    a.fields[39][0].value = Id{5};
    CHECK(check(a, game).fault == Fault::payload);
    Policy b{Tier::B, Context::benchMock};
    const auto motion = bench | bMotion;
    const auto direct = motion | tel(7) | tel(10);
    constexpr auto norm = Domain::NORMALIZED;
    CHECK(ok(direct, b, norm) && !ok(direct, b));
    for (unsigned n : {4u, 5u, 6u, 7u, 10u})
        CHECK(!ok(direct & ~tel(n), b, norm));
    CHECK(!ok(motion | steeringMap | tel(7), b, norm));
    b.mapEvidence = 12;
    CHECK(ok(motion | steeringMap | tel(7), b, norm));
    CHECK(!ok(motion | tel(9) | tel(7), b, norm) && !ok(motion | tel(11) | tel(7), b, norm));
    b.derivativeEvidence = 13;
    CHECK(ok(motion | steeringMap, b, norm) && ok(motion | tel(10), b, norm));
    CHECK(!ok(direct | bProfile, b));
    b.profileEvidence = 9;
    b.profileFields = bProfile;
    CHECK(ok(direct | bProfile, b));
    for (unsigned n : {12u, 30u, 31u, 33u, 34u, 35u})
        CHECK(!ok((direct | bProfile) & ~tel(n), b));
    Policy c1{Tier::C1, Context::benchMock};
    auto c = caps();
    CHECK(ok(bench | tel(29), c1) && !ok(bench, c1) && !ok(bench | tel(29), c1, norm));
    c.native = Native::unknown;
    CHECK(!ok(bench | tel(29), c1, Domain::NM, c));
    c.native = Native::rack;
    c.units[28] = Unit::newtons;
    CHECK(!ok(bench | tel(29), c1, Domain::NM, c));
    c1.rackGeometry = 25;
    CHECK(ok(bench | tel(29), c1, Domain::NM, c));
    Policy c2{Tier::C2, Context::benchMock};
    const auto base = bench | cWheel;
    for (Mask slip : {tel(17), cKinematics}) {
        const auto k = base | slip;
        CHECK(ok(k | tel(26), c2));
        for (unsigned n : {10u, 12u, 13u, 14u})
            CHECK(!ok((k | tel(26)) & ~tel(n), c2));
        CHECK(!ok(k | tel(22), c2));
        c2.modelEvidence = 22;
        CHECK(ok(k | tel(22), c2) && !ok(k, c2));
        c2.modelEvidence = 0;
        a = data(k | tel(26));
        a.wheelValid[1] &= ~tel(14);
        CHECK(check(a, c2).fault == Fault::dependency);
        a = data(k | tel(26));
        a.fields[13][1].sampled -= 16 * ms;
        CHECK(check(a, c2).fault == Fault::staleTelemetry);
    }
    CHECK(!ok(base | tel(15) | tel(26), c2) && !ok(base | tel(16) | tel(26), c2));
    a = data(bench | tel(4));
    a.fields[3][0].sampled -= 16 * ms;
    CHECK(check(a).fault == Fault::none && (check(a).missingOptional & tel(4)));
    CHECK(!ok(common, Policy{Tier(6), Context::benchMock}));
    CHECK(!ok(common, Policy{Tier::A, Context(5)}));
}
void composition() {
    auto a = part(2, value(.25)), b = part(2, value(.125), ComponentId::friction);
    Composition result;
    auto sum = [&](std::initializer_list<FfbComponent> list, Coverage c = Coverage{}) {
        return compose(list, Domain::NM, c, 2, 2, allFields, result);
    };
    CHECK(sum({b, a}) == Fault::none && result.components[0].id == a.id && result.total == value(.375));
    CHECK(sum({a, b}) == Fault::none && result.components[1].id == b.id && result.total == value(.375));
    CHECK(sum({a, a}) == Fault::component && !result.count);
    CHECK(sum({}) == Fault::component);
    std::array<FfbComponent, capacity + 1> tooMany{};
    CHECK(compose(tooMany, Domain::NM, {}, 2, 2, allFields, result) == Fault::component);
    auto n = part(2, value(.125), ComponentId::native);
    n.provenance = Provenance::MEASURED;
    n.fields = tel(29);
    CHECK(sum({n}) == Fault::none && sum({n, b}) == Fault::overlap);
    CHECK(sum({n, b}, {0, b.inclusion}) == Fault::none);
    CHECK(sum({n, b}, {b.inclusion, b.inclusion}) == Fault::mask);
    n.inclusion |= b.inclusion;
    CHECK(sum({b, n}, {b.inclusion, 0}) == Fault::overlap);
    CHECK(sum({n, a}, {b.inclusion, a.inclusion}) == Fault::none);
    b.torque = value(.125, Domain::NORMALIZED);
    CHECK(sum({a, b}) == Fault::domain);
    a.torque = value(1, Domain::NORMALIZED);
    std::array pair{a, b};
    CHECK(compose(pair, Domain::NORMALIZED, {}, 2, 2, allFields, result) == Fault::number);
    a.torque = b.torque = value(extreme);
    CHECK(sum({a, b}) == Fault::number);
    fails([](Rig& r) { r.component.id = ComponentId(9); });
    fails([](Rig& r) { r.component.inclusion = UINT64_MAX; });
    fails([](Rig& r) { r.component.provenance = Provenance(0); });
    fails([](Rig& r) { r.component.confidence = Confidence(4); });
    fails([](Rig& r) { r.component.inputSeq++; });
    fails([](Rig& r) { r.component.fields = tel(9); });
    fails([](Rig& r) { r.component.reasons = 4; });
    fails([](Rig& r) { r.component.valid = false; });
    fails([](Rig& r) { r.component.torque = value(.3); });
}
std::string replace(std::string s, std::string key, std::string v) {
    const auto pos = s.find(key + "=");
    CHECK(pos != std::string::npos);
    const auto after = pos + key.size() + 1;
    s.replace(after, s.find('\n', after) - after, v);
    return s;
}
void config() {
    auto invalid = [](const std::string& text, const std::string& path) {
        ConfigError e;
        auto parsed = ConfigSnapshot::load(text, e);
        if (parsed || !e || e.path != "config." + path)
            std::cerr << "expected invalid " << path << ", got " << e.path << " input:\n" << text << '\n';
        CHECK(!parsed && e && e.path == "config." + path);
    };
    for (auto& file : {nmConfig, normalizedConfig}) {
        std::istringstream lines(file);
        for (std::string line; std::getline(lines, line);) {
            const auto key = line.substr(0, line.find('='));
            auto missing = file;
            missing.erase(file.find(line), line.size() + 1);
            invalid(missing, key);
            invalid(file + line, key);
            for (auto bad : {"nan", "inf", "-inf", "-1", "1e309", "1junk", ""})
                invalid(replace(file, key, bad), key);
            const bool floating =
                key.starts_with("magnitude_") || key.starts_with("slew_") || key.ends_with("_gain");
            invalid(replace(file, key, floating ? "1.7976931348623157e308" : "18446744073709551616"), key);
            if (key != "required" && key != "flags")
                invalid(replace(file, key, "0"), key);
        }
    }
    invalid("garbage", "document");
    CHECK(
        load(replace(nmConfig, "magnitude_nm", "18446744073709551616")).get().magnitude.read(Domain::NM) ==
        0x1p64);
    invalid(nmConfig + "mystery=1", "mystery");
    invalid(nmConfig + "magnitude_normalized=1", "magnitude_normalized");
    invalid(replace(nmConfig, "domain", "normalized"), "domain");
    invalid(replace(nmConfig, "schema", "3"), "schema");
    invalid(replace(nmConfig, "flags", "2"), "flags");
    invalid(replace(nmConfig, "policy_revision", "2"), "policy_revision");
    invalid(replace(nmConfig, "required", "562949953421312"), "required");
    invalid(replace(nmConfig, "max_life_ns", "20000001"), "max_life_ns");
    invalid(replace(nmConfig, "lifetime_ns", "20000001"), "lifetime_ns");
    invalid(replace(nmConfig, "user_gain", "1.1"), "user_gain");
    invalid(replace(normalizedConfig, "magnitude_normalized", "1.01"), "magnitude_normalized");
    CHECK(load(replace(normalizedConfig, "magnitude_normalized", "1"))
              .get()
              .magnitude.read(Domain::NORMALIZED) == 1);
    CHECK(load(replace(nmConfig, "lifetime_ns", "20000000")).get().lifetime == 20 * ms);
    Rig r;
    r.active();
    CHECK(r.mock.reload("bad"));
    r.latched(Fault::configuration);
    ++r.session.epoch;
    r.advance();
    CHECK(!r.rearm());
    CHECK(r.mock.reload(nmConfig).issue == ConfigIssue::revision);
    auto next = replace(replace(nmConfig, "revision", "9"), "user_gain", "0.5");
    CHECK(!r.mock.reload(next));
    r.session.config = 9;
    r.advance();
    CHECK(r.rearm() && r.output() == 0);
    r.advance();
    CHECK(r.send() && r.output() == .25);
    Rig swap;
    swap.active();
    CHECK(!swap.mock.reload(normalizedConfig));
    swap.d = Domain::NORMALIZED;
    swap.latched(Fault::configuration);
    CHECK(!swap.send() && !swap.rearm());
    ++swap.session.epoch;
    swap.session.config = 8;
    swap.advance();
    CHECK(swap.rearm() && swap.output() == 0 && swap.frame().clips == 0);
    swap.advance();
    CHECK(swap.send() && swap.output() == .2);
}
void timing() {
    fails([](Rig& r) { ++r.cmd.issued; }, Fault::time);
    fails([](Rig& r) { --r.cmd.issued; }, Fault::time);
    fails([](Rig& r) { r.cmd.lifetime = 0; }, Fault::lease);
    fails([](Rig& r) { r.cmd.lifetime++; }, Fault::lease);
    fails(
        [](Rig& r) {
            r.cmd.lifetime = ms;
            r.now += ms;
        },
        Fault::expired);
    fails([](Rig& r) { r.cmd.header.clock++; }, Fault::clock);
    fails([](Rig& r) { r.in.header.clock = 0; }, Fault::clock);
    fails([](Rig& r) { r.t.header.clock++; }, Fault::clock);
    fails([](Rig& r) { r.in.header.captured++; }, Fault::time);
    fails([](Rig& r) { r.in.header.captured--; }, Fault::time);
    fails([](Rig& r) { r.t.header.sampled = UINT64_MAX; }, Fault::time);
    fails([](Rig& r) { r.now = 1; }, Fault::clock);
    fails([](Rig& r) { r.t.header.epoch = 0; }, Fault::epoch);
    fails([](Rig& r) { r.cmd.header.epoch++; }, Fault::epoch);
    fails([](Rig& r) { r.in.header.epoch++; }, Fault::epoch);
    for (Id n : std::array<Id, 4>{0, 1, 2, UINT64_MAX}) {
        fails([&](Rig& r) { r.t.physicsSeq = n; }, Fault::order);
        fails([&](Rig& r) { r.in.header.seq = n; }, Fault::order);
        fails([&](Rig& r) { r.cmd.header.seq = n; }, Fault::order);
        fails([&](Rig& r) { r.t.header.seq = n; }, Fault::order);
    }
    fails([](Rig& r) { r.t.fields[1][0].sampled -= 5 * ms; }, Fault::order);
    fails(
        [](Rig& r) {
            r.t.fields[1][0].sampled -= 4 * ms;
            r.t.fields[1][0].value = .1;
        },
        Fault::order);
    fails(
        [](Rig& r) {
            r.t.nativePeriod = ms;
            r.t.fields[44][0].sampled -= 3 * ms;
        },
        Fault::capabilities);
    Rig cadence;
    cadence.t.nativePeriod = ms;
    CHECK(cadence.arm());
    cadence.advance(2 * ms);
    cadence.t.nativePeriod = ms;
    CHECK(cadence.send());
    CHECK(!cadence.mock.tick(cadence.now + 3 * ms, healthy));
    cadence.latched(Fault::staleTelemetry);
    for (bool renew : {false, true}) {
        Rig r;
        CHECK(r.arm());
        r.advance();
        r.cmd.lifetime = 5 * ms;
        CHECK(r.send());
        CHECK(r.mock.tick(r.now + 5 * ms - 1, healthy));
        CHECK(r.frame().lease.issued == r.now && r.frame().ages.input == 5 * ms - 1);
        r.advance(5 * ms);
        CHECK(!(renew ? r.send() : r.mock.tick(r.now, healthy)));
        r.latched(Fault::expired);
    }
    Rig replay;
    replay.active();
    CHECK(!replay.send());
    replay.latched(Fault::order);
    Rig frozen;
    frozen.active();
    const auto fixed = frozen.t.fields[1][0];
    for (int i = 0; i < 4; ++i) {
        frozen.advance();
        frozen.t.fields[1][0] = fixed;
        CHECK(frozen.send() == (i < 3));
    }
    frozen.latched(Fault::staleTelemetry);
    Rig end;
    end.now = UINT64_MAX - 10 * ms;
    end.advance(0);
    CHECK(end.arm());
    end.advance();
    CHECK(end.send());
    CHECK(end.mock.tick(UINT64_MAX, healthy));
    CHECK(!end.mock.tick(0, healthy));
    end.latched(Fault::clock);
}
void safetyChecks() {
    fails([](Rig& r) { r.t.fields[44][0].quality = Quality::unverified; }, Fault::dependency);
    for (unsigned n : {40u, 41u, 43u, 44u, 45u, 48u, 49u}) {
        Rig game;
        game.policy = {Tier::A, Context::gameFixture, 55};
        game.t = data(bench | lifecycle);
        CHECK(game.arm());
        game.advance(4 * ms, .25, bench | lifecycle);
        CHECK(game.send());
        game.advance(4 * ms, .25, bench | lifecycle);
        game.t.valid &= ~tel(n);
        CHECK(!game.send());
        game.latched(Fault::dependency);
    }
    Rig native;
    native.policy.tier = Tier::C1;
    native.t = data(bench | tel(29));
    CHECK(native.arm());
    for (double requested : {.125, .25}) {
        native.advance(4 * ms, requested, bench | tel(29));
        native.component = part(native.seq, native.cmd.torque, ComponentId::native);
        native.component.provenance = Provenance::MEASURED;
        native.component.fields = tel(29);
        CHECK(native.send() == (requested == .125));
    }
    native.latched(Fault::reference);
    Rig optional;
    CHECK(optional.arm());
    optional.advance(4 * ms, .25, bench | tel(4));
    optional.component.fields = tel(4);
    optional.t.fields[3][0].sampled -= 10 * ms;
    CHECK(optional.send() && optional.output() != 0);
    CHECK(!optional.mock.tick(optional.now + 5 * ms, healthy));
    optional.latched(Fault::staleTelemetry);
    fails(
        [](Rig& r) {
            r.flags.emergency = true;
            r.flags.connected = false;
            r.cmd.torque = value(nanValue);
        },
        Fault::emergency);
    fails([](Rig& r) { r.flags.focused = false; }, Fault::focus);
    fails([](Rig& r) { r.t.fields[44][0].value = false; }, Fault::focus);
    fails([](Rig& r) { r.flags.owner = false; }, Fault::ownership);
    fails([](Rig& r) { r.flags.paused = true; }, Fault::pause);
    fails([](Rig& r) { r.flags.connected = false; }, Fault::disconnect);
    fails([](Rig& r) { r.flags.mockResponsive = false; }, Fault::acknowledgement);
    Rig r;
    r.active();
    auto emergency = healthy;
    emergency.emergency = true;
    CHECK(!r.mock.tick(r.now, emergency));
    r.latched(Fault::emergency);
    CHECK(!r.send() && !r.arm() && !r.rearm());
    ++r.session.epoch;
    r.advance();
    CHECK(r.rearm() && r.output() == 0);
    r.advance();
    r.cmd.header.epoch = 1;
    CHECK(!r.send());
    r.latched(Fault::epoch);
    ++r.session.epoch;
    r.advance();
    CHECK(r.rearm());
    r.advance();
    CHECK(r.send());
    r.mock.shutdown(true);
    CHECK(r.output() == 0 && r.frame().mode == Mode::shutdown && !r.send() && !r.rearm());
    Rig stale;
    stale.active();
    CHECK(!stale.mock.tick(stale.now + 14 * ms, healthy));
    stale.latched(Fault::staleInput);
    Rig tele;
    tele.t = data(bench, 1, origin - 4 * ms);
    CHECK(tele.arm());
    CHECK(!tele.mock.tick(origin + 12 * ms, healthy));
    tele.latched(Fault::staleTelemetry);
    Rig timeout;
    CHECK(timeout.arm());
    CHECK(!timeout.mock.tick(origin + 20 * ms, healthy));
    timeout.latched(Fault::service);
    Rig idle;
    CHECK(!idle.send() && idle.output() == 0);
    Rig mismatch;
    mismatch.capabilities.revision = 12;
    CHECK(!mismatch.arm());
    mismatch.latched(Fault::revision);
    Rig unverified;
    unverified.policy.context = Context::gameFixture;
    CHECK(!unverified.arm());
    unverified.latched(Fault::dependency);
}
void mutations() {
    unsigned injections = 0;
    for (double bad : {nanValue, inf, -inf}) {
        for (auto member : {&InputFrame::steering, &InputFrame::rimRad, &InputFrame::velocity,
                            &InputFrame::yaw, &InputFrame::accelerator, &InputFrame::brake})
            fails([&](Rig& r) { r.in.*member = bad; });
        fails([&](Rig& r) { r.in.clutch = bad; });
        fails([&](Rig& r) { r.t.stepSeconds = bad; });
        for (auto d : {Domain::NM, Domain::NORMALIZED}) {
            for (bool command : {true, false}) {
                Rig r(d);
                r.active();
                r.advance();
                (command ? r.cmd.torque : r.component.torque) = value(bad, d);
                CHECK(!r.send());
                r.latched();
            }
        }
        for (unsigned n = 1; n <= fieldCount; ++n) {
            const auto example = payload(n, 3, origin);
            const unsigned count = std::holds_alternative<Vector>(example)       ? 3u
                                   : std::holds_alternative<Dimensions>(example) ? 2u
                                   : std::holds_alternative<double>(example)     ? 1u
                                                                                 : 0u;
            for (unsigned coord = 0; coord < count; ++coord) {
                for (unsigned j = 0; j < (registry[n - 1].wheel ? 4u : 1u); ++j) {
                    fails(
                        [&](Rig& r) {
                            r.t = data(allFields, r.seq, r.now);
                            auto& v = r.t.fields[n - 1][j].value;
                            if (auto p = std::get_if<Vector>(&v))
                                (coord == 0 ? p->x : coord == 1 ? p->y : p->z) = bad;
                            else if (auto q = std::get_if<Dimensions>(&v))
                                (coord == 0 ? q->wheelbase : q->track) = bad;
                            else
                                v = bad;
                        },
                        Fault::payload);
                    ++injections;
                }
            }
        }
    }
    std::cout << "U-03 telemetry floating injections=" << injections << '\n';
    for (double bad : {0., -1., 1., extreme})
        fails([&](Rig& r) { r.t.stepSeconds = bad; }, Fault::time);
    for (double bad : {0., -1.})
        for (unsigned n = 1; n <= fieldCount; ++n)
            if (registry[n - 1].kind == Kind::positive) {
                auto t = data(allFields);
                t.fields[n - 1][0].value = bad;
                CHECK(check(t).fault == Fault::payload);
            }
    fails([](Rig& r) { r.t.fields[0][0].value = extreme; });
    fails([](Rig& r) { r.in.brake = -.01; });
    fails([](Rig& r) { r.in.steering = 1.01; });
    fails([](Rig& r) { r.t.nativePeriod = 0; });
    auto t = data(allFields);
    t.fields[13][0].value = -.01;
    CHECK(check(t).fault == Fault::payload);
    t = data(allFields);
    t.fields[15][0].value = Vector{1, 1, 0};
    CHECK(check(t).fault == Fault::payload);
    t = data(allFields);
    t.fields[8][0].value = 1.01;
    CHECK(check(t).fault == Fault::payload);
    t = data(allFields);
    t.fields[30][0].value = Vector{1, 0, 1};
    CHECK(check(t).fault == Fault::payload);
    t = data(allFields);
    t.valid &= ~tel(4);
    t.fields[3][0].value = nanValue;
    CHECK(check(t).fault == Fault::payload);
    Rig r;
    CHECK(r.arm());
    r.advance(6 * ms, extreme);
    CHECK(r.send() && r.output() == .5);
    auto frame = r.frame();
    frame.limited = value(nanValue);
    CHECK(!serialize(frame));
    frame = r.frame();
    frame.postGain = value(inf);
    CHECK(!serialize(frame));
    frame = r.frame();
    frame.composition.components[0].torque = value(-inf);
    CHECK(!serialize(frame));
}
void property() {
    for (auto d : {Domain::NM, Domain::NORMALIZED})
        for (unsigned hz : {250u, 500u, 1000u}) {
            Rig r(d);
            CHECK(r.arm());
            const bool nm = d == Domain::NM;
            const double bound = nm ? .5 : .25, rate = nm ? 100. : 50.;
            const unsigned seed = 0xFFB01000u + hz + unsigned(d) * 10000u;
            unsigned x = seed, clips = 0, slews = 0;
            const auto dt = second / hz;
            for (unsigned i = 0; i < 4096; ++i) {
                x = 1664525u * x + 1013904223u;
                const double v = (double(x) / double(UINT32_MAX) * 2 - 1) * (nm ? 2 : 1);
                const auto last = r.output();
                r.advance(dt, v);
                CHECK(r.send());
                CHECK(std::abs(r.output()) <= bound);
                CHECK(std::abs(r.output() - last) <= rate * double(dt) / double(second) + 1e-12);
                CHECK(r.frame().clipped == (std::abs(v) > bound));
                clips += r.frame().clipped;
                slews += r.frame().slewed;
            }
            CHECK(clips && slews && r.frame().clips == clips && r.frame().clipDuration == clips * dt);
            std::cout << "U-05 " << (nm ? "mock-nm" : "mock-normalized") << " hz=" << hz << " seed=" << seed
                      << " samples=4096 clips=" << clips << " slews=" << slews << '\n';
            auto stop = healthy;
            stop.emergency = true;
            CHECK(!r.mock.tick(r.now, stop));
            r.latched(Fault::emergency);
        }
}
std::string replayOnce() {
    Rig r;
    CHECK(r.arm());
    std::istringstream input(read("commands.txt"));
    std::string lines;
    Ns dt;
    double target;
    while (input >> dt >> target) {
        r.advance(dt, target);
        CHECK(r.send());
        auto s = serialize(r.frame());
        CHECK(s);
        lines += *s + "\n";
    }
    CHECK(input.eof() && !lines.empty());
    return lines;
}
void replay() {
    const auto a = replayOnce(), b = replayOnce();
    CHECK(a == b);
    if (a != read("expected.golden"))
        std::cerr << a;
    CHECK(a == read("expected.golden"));
    Rig r(Domain::NORMALIZED);
    r.active();
    CHECK(serialize(r.frame())->find("normalized_demand") != std::string::npos);
    auto s = healthy;
    s.mockResponsive = false;
    CHECK(!r.mock.tick(r.now, s));
    auto record = serialize(r.frame());
    CHECK(record && record->find("\"zero\":[1,0]") != std::string::npos);
}
// ---------------------------------------------------------------------------------------------------
// FFB-01-AUDIT groups. Each closes or gates a finding in reports/FFB/FFB-01-AUDIT/03.
bool hold(Rig& r, bool input, bool telemetrySource) {
    return r.mock.submit(r.now, r.flags, Hold{input, telemetrySource}, r.in, r.t, r.cmd, {&r.component, 1});
}
void refer(Rig& r, Id input, Id telemetrySource) {
    r.cmd.inputSeq = r.component.inputSeq = input;
    r.cmd.telemetrySeq = r.component.telemetrySeq = telemetrySource;
}
void authority() {
    // A01 reviewer probe in both domains: contradictory echo at the authoritative sample time.
    for (auto d : {Domain::NORMALIZED, Domain::NM}) {
        Rig r(d);
        CHECK(r.arm());
        r.advance();
        r.in.rimRad = .5;
        r.in.steering = .5 / 3;
        r.in.velocity = 1;
        r.t.fields[0][0].value = -.5;
        r.t.fields[1][0].value = -1.;
        CHECK(!r.send());
        r.latched(Fault::reference);
    }
    // Mirror cases. Identical canonical echoes pass for both signs. A sign flip of either echo fails.
    for (double x : {-.5, .5})
        for (unsigned flip = 0; flip < 4; ++flip) {
            Rig r;
            CHECK(r.arm());
            r.advance();
            r.in.rimRad = x;
            r.in.steering = x / 3;
            r.in.velocity = 2 * x;
            r.t.fields[0][0].value = flip & 1 ? -x : x;
            r.t.fields[1][0].value = flip & 2 ? -2 * x : 2 * x;
            CHECK(r.send() == !flip);
            if (flip)
                r.latched(Fault::reference);
            else
                CHECK(r.output() > 0);
        }
    // Legacy ingress converts once. An echo of the unconverted right-positive record is rejected.
    for (bool converted : {true, false}) {
        LegacyObservation old{1, Frame::wp03, Sign::right, {}, .75, 0};
        old.sample.sequence = 2;
        old.sample.timestamp = origin + 4 * ms;
        old.sample.status = {};
        old.sample.steering = .25;
        old.sample.steeringRad = .75;
        old.sample.accelerator = .5;
        old.sample.brake = 0;
        Rig r;
        CHECK(r.arm());
        r.advance();
        const auto f = canonical(old, r.session, r.now);
        CHECK(f && f->rimRad == -.75 && f->velocity == -.75 && f->steering == -.25);
        r.in = *f;
        r.t.fields[0][0].value = converted ? f->rimRad : *old.sample.steeringRad;
        r.t.fields[1][0].value = converted ? f->velocity : old.velocity;
        CHECK(r.send() == converted);
        if (!converted)
            r.latched(Fault::reference);
    }
    // An older echo at the time of a retained accepted input must equal that input.
    const auto retained = [](double echo) {
        Rig r;
        CHECK(r.arm());
        r.advance();
        r.in.rimRad = .3;
        r.in.steering = .1;
        r.t.fields[0][0].sampled = origin; // echo of the accepted arming input, rimRad 0
        CHECK(r.send());
        r.advance();
        r.in.rimRad = .3;
        r.in.steering = .1;
        r.t.fields[0][0].sampled = origin + 4 * ms; // echo of accepted input 2, rimRad .3
        r.t.fields[0][0].value = echo;
        const bool ok = r.send();
        if (!ok)
            r.latched(Fault::reference);
        return ok;
    };
    CHECK(retained(.3) && !retained(.9));
    // An older unmatched echo is unverified. It is never a value source and expires on its own time.
    std::string serialized[2];
    for (int k = 0; k < 2; ++k) {
        Rig r;
        CHECK(r.arm());
        r.advance();
        r.t.fields[0][0].sampled = origin + ms; // no accepted input has this time
        r.t.fields[0][0].value = k ? -.77 : .77;
        CHECK(r.send());
        serialized[k] = *serialize(r.frame());
        CHECK(r.mock.validUntil() == origin + 15 * ms);
        CHECK(r.mock.tick(origin + 15 * ms - 1, healthy));
        CHECK(!r.mock.tick(origin + 15 * ms, healthy));
        r.latched(Fault::staleTelemetry);
    }
    CHECK(serialized[0] == serialized[1]);
    // Echo newer than the authoritative input: the solver input would be stale relative to telemetry.
    {
        Rig r;
        CHECK(r.arm());
        r.advance();
        r.in.header.sampled = r.in.header.captured = r.now - 1;
        CHECK(!r.send());
        r.latched(Fault::reference);
    }
    // A held input with a fresh echo newer than it is rejected. The echo of the held input passes.
    for (bool echoHeld : {false, true}) {
        Rig r;
        CHECK(r.arm());
        const auto heldIn = r.in;
        r.advance();
        r.in = heldIn;
        if (echoHeld)
            r.t.fields[0][0].sampled = r.t.fields[1][0].sampled = origin;
        refer(r, heldIn.header.seq, r.seq);
        CHECK(hold(r, true, false) == echoHeld);
        if (!echoHeld)
            r.latched(Fault::reference);
    }
    // A stale authoritative input is never rescued by its echo.
    {
        Rig r;
        r.active();
        CHECK(r.mock.tick(r.now + 14 * ms - 1, healthy));
        CHECK(!r.mock.tick(r.now + 14 * ms, healthy));
        r.latched(Fault::staleInput);
    }
    // Normalized steering and rim angle are one observation: equal signs, zero with zero.
    struct Case {
        double steering, angle;
        bool ok;
    };
    for (auto c : {Case{.25, .75, true}, Case{-.25, -.75, true}, Case{0, 0, true}, Case{-0., 0, true},
                   Case{.25, -.75, false}, Case{0, .75, false}, Case{-.25, 0, false}}) {
        Rig r;
        CHECK(r.arm());
        r.advance();
        r.in.steering = c.steering;
        r.in.rimRad = c.angle;
        r.t.fields[0][0].value = c.angle;
        CHECK(r.send() == c.ok);
        if (!c.ok)
            r.latched(Fault::reference);
    }
    // Invalid echoes are not observations. The bench prerequisite then fails closed.
    {
        Rig r;
        CHECK(r.arm());
        r.advance();
        r.t.valid &= ~tel(1);
        r.t.fields[0][0].value = 1.;
        CHECK(!r.send());
        r.latched(Fault::dependency);
    }
    // Checked access: a wrongly typed echo is a payload fault, and inspect rejects it first.
    auto bad = data();
    bad.fields[0][0].value = true;
    const InputFrame still{header(Source::input, 1, origin), 0, 0, 0, 0, .5, 0, {}, true};
    CHECK(coherent(still, bad, {}) == Fault::payload && check(bad).fault == Fault::payload);
}

template <class First, class Change>
void reintroduce(First first, Change change, Fault expected, Domain d = Domain::NM) {
    // TEL-04 present at t+4, absent at t+8 and reintroduced at t+12.
    Rig r(d);
    CHECK(r.arm());
    r.advance(4 * ms, .25, bench | tel(4));
    first(r);
    CHECK(r.send());
    const auto kept = r.t.fields[3][0];
    r.advance(4 * ms, .25, bench);
    CHECK(r.send());
    r.advance(4 * ms, .25, bench | tel(4));
    change(r, kept);
    const bool ok = r.send();
    CHECK(ok == (expected == Fault::none));
    if (!ok)
        r.latched(expected);
}
void chronology() {
    const auto plain = [](Rig&) {};
    const auto invalid = [](Rig& r) { r.t.valid &= ~tel(4); };
    const auto stale = [](Rig& r) { r.t.fields[3][0].sampled = r.now - 16 * ms; };
    // Reviewer probe: absent, then older and altered, in both domains.
    for (auto d : {Domain::NM, Domain::NORMALIZED})
        reintroduce(
            plain,
            [](Rig& r, const Sample& k) {
                r.t.fields[3][0].sampled = k.sampled - ms;
                r.t.fields[3][0].value = .5;
            },
            Fault::order, d);
    reintroduce(plain, [](Rig& r, const Sample& k) { r.t.fields[3][0].sampled = k.sampled - ms; }, Fault::order);
    // Same time with any payload or metadata change.
    reintroduce(
        plain,
        [](Rig& r, const Sample& k) {
            r.t.fields[3][0] = k;
            r.t.fields[3][0].value = .5;
        },
        Fault::order);
    reintroduce(
        plain,
        [](Rig& r, const Sample& k) {
            r.t.fields[3][0] = k;
            r.t.fields[3][0].quality = Quality::unverified;
        },
        Fault::order);
    reintroduce(
        plain,
        [](Rig& r, const Sample& k) {
            r.t.fields[3][0] = k;
            ++r.t.fields[3][0].evidence;
        },
        Fault::order);
    reintroduce(
        plain,
        [](Rig& r, const Sample& k) {
            r.t.fields[3][0] = k;
            r.t.fields[3][0].provenance = Provenance::ESTIMATED_MODEL;
        },
        Fault::order);
    // Same unchanged and newer observations remain admissible.
    reintroduce(plain, [](Rig& r, const Sample& k) { r.t.fields[3][0] = k; }, Fault::none);
    reintroduce(plain, [](Rig&, const Sample&) {}, Fault::none);
    // Invalid to valid at the same time regains eligibility without a new observation.
    reintroduce(invalid, [](Rig& r, const Sample& k) { r.t.fields[3][0] = k; }, Fault::order);
    reintroduce(
        invalid,
        [](Rig& r, const Sample& k) {
            r.t.fields[3][0] = k;
            r.t.valid &= ~tel(4);
        },
        Fault::none);
    reintroduce(invalid, [](Rig&, const Sample&) {}, Fault::none);
    // Stale optional samples keep their chronology too.
    reintroduce(stale, [](Rig& r, const Sample& k) { r.t.fields[3][0].sampled = k.sampled - ms; }, Fault::order);
    reintroduce(stale, [](Rig& r, const Sample& k) { r.t.fields[3][0] = k; }, Fault::none);
    // A re-presented sample keeps its original age. Rereading never renews it.
    {
        Rig r;
        CHECK(r.arm());
        r.advance(4 * ms, .25, bench | tel(4));
        CHECK(r.send());
        const auto kept = r.t.fields[3][0];
        r.advance(4 * ms, .25, bench);
        CHECK(r.send());
        r.advance(4 * ms, .25, bench | tel(4));
        r.t.fields[3][0] = kept;
        r.component.fields = tel(2) | tel(4);
        CHECK(r.send());
        CHECK(r.frame().ages.oldestRequired == 8 * ms);
        CHECK(r.mock.validUntil() == origin + 19 * ms);
        CHECK(r.mock.tick(origin + 19 * ms - 1, healthy));
        CHECK(!r.mock.tick(origin + 19 * ms, healthy));
        r.latched(Fault::staleTelemetry);
    }
    // Per-wheel lanes keep independent chronology across absence.
    const auto lane = [](unsigned j, Ns at, Fault expected) {
        Rig r;
        CHECK(r.arm());
        r.advance(4 * ms, .25, bench | tel(14));
        CHECK(r.send());
        const auto kept = r.t.fields[13][j];
        r.advance(4 * ms, .25, bench | tel(14));
        r.t.wheelPresent[j] &= ~tel(14);
        r.t.wheelValid[j] &= ~tel(14);
        r.t.fields[13][j] = {};
        CHECK(r.send());
        r.advance(4 * ms, .25, bench | tel(14));
        r.t.fields[13][j] = kept;
        r.t.fields[13][j].sampled = at;
        r.t.fields[13][j].value = .5;
        const bool ok = r.send();
        CHECK(ok == (expected == Fault::none));
        if (!ok)
            r.latched(expected);
    };
    lane(2, origin + 2 * ms, Fault::order);
    lane(2, origin + 6 * ms, Fault::none); // older than other lanes, newer than its own last sample
    lane(0, origin + 3 * ms, Fault::order);
    lane(3, origin + 4 * ms, Fault::order);
    lane(1, origin + 5 * ms, Fault::none);
    // A new epoch starts a new chronology. Inside it, regression is rejected again.
    {
        Rig r;
        CHECK(r.arm());
        r.advance(4 * ms, .25, bench | tel(4));
        CHECK(r.send());
        auto stop = healthy;
        stop.emergency = true;
        CHECK(!r.mock.tick(r.now, stop));
        ++r.session.epoch;
        r.advance(4 * ms, .25, bench | tel(4));
        r.t.fields[3][0].sampled = origin + 2 * ms;
        CHECK(r.rearm());
        r.advance(4 * ms, .25, bench | tel(4));
        r.t.fields[3][0].sampled = origin + ms;
        CHECK(!r.send());
        r.latched(Fault::order);
    }
}

std::vector<Ns> schedule(Ns first, Ns period, Ns end, unsigned seed, bool jitter) {
    std::vector<Ns> out{first};
    unsigned x = seed;
    for (Ns k = 1; first + k * period <= end; ++k) {
        long long offset = 0;
        if (jitter) {
            x = 1664525u * x + 1013904223u;
            const auto span = static_cast<long long>(period / 10);
            offset = static_cast<long long>(x % static_cast<unsigned>(2 * span + 1)) - span;
        }
        out.push_back(static_cast<Ns>(static_cast<long long>(first + k * period) + offset));
    }
    return out;
}
constexpr double omega = 4.39822971502571; // 2 pi 0.7 Hz
double rimAngle(Ns at) {
    return .5 * std::sin(omega * double(at - origin) / double(second));
}
double rimSpeed(Ns at) {
    return .5 * omega * std::cos(omega * double(at - origin) / double(second));
}
struct Rates {
    unsigned input, telemetry, solver, seed;
    bool jitter, refresh;
    Ns stallInput, stallTelemetry; // zero means never
};
struct Outcome {
    unsigned ticks{}, commands{}, heldInput{}, heldTelemetry{}, heldBoth{}, refreshes{};
    Fault fault{};
    Ns at{};
};
std::size_t latest(const std::vector<Ns>& v, Ns at) {
    return std::size_t(std::upper_bound(v.begin(), v.end(), at) - v.begin()) - 1;
}
// Multi-rate replay against an independent reference model of the effective lease. Every tick
// asserts validUntil(), acceptance or the exact fault, lease references and unrenewed ages.
Outcome simulate(const std::string& text, Rates rate, Ns duration) {
    const auto snapshot = load(text);
    const auto& c = snapshot.get();
    MockSession mock(snapshot);
    const Ns inP = second / rate.input, telP = second / rate.telemetry, solverP = second / rate.solver;
    const Ns end = origin + duration;
    const auto ti = schedule(origin, inP, rate.stallInput ? origin + rate.stallInput : end, rate.seed, rate.jitter);
    const auto tt = schedule(origin, telP, rate.stallTelemetry ? origin + rate.stallTelemetry : end,
                             rate.seed ^ 0x5A5A5A5Au, rate.jitter);
    const auto ts = schedule(origin + solverP, solverP, end, rate.seed ^ 0xA5A5A5A5u, rate.jitter);
    const auto makeInput = [&](std::size_t k) {
        const Ns at = ti[k];
        return InputFrame{header(Source::input, k + 1, at), rimAngle(at) / 3, rimAngle(at), rimSpeed(at), 0, .5,
                          0, .25, true};
    };
    const auto echoOf = [&](std::size_t k) { return ti[latest(ti, tt[k])]; };
    const auto makeTelemetry = [&](std::size_t k) {
        auto f = data(bench, k + 1, tt[k]);
        f.nativePeriod = telP;
        const Ns echo = echoOf(k);
        f.fields[0][0] = {rimAngle(echo), echo, Quality::verified, Provenance::SYNTHETIC, 31};
        f.fields[1][0] = {rimSpeed(echo), echo, Quality::verified, Provenance::SYNTHETIC, 31};
        return f;
    };
    CHECK(mock.arm(origin, healthy, initial, caps(), basic, makeInput(0), makeTelemetry(0)));
    std::size_t ci = 0, ct = 0;
    Ns updated = origin, issued = 0;
    bool active = false;
    Id commandSeq = 0;
    Outcome out;
    const Ns lifetime = 18 * ms;
    for (const Ns at : ts) {
        ++out.ticks;
        const Ns echo = echoOf(ct);
        Ns expiry = std::min({updated + c.timeout, ti[ci] + c.age.input, tt[ct] + c.age.telemetry,
                              tt[ct] + std::min({c.age.telemetry, c.age.field, 3 * telP}),
                              echo + std::min(c.age.input, c.age.field)});
        if (active)
            expiry = std::min(expiry, issued + lifetime);
        CHECK(mock.validUntil() == expiry);
        Fault expected = Fault::none;
        if (at >= expiry) {
            if (active && at >= issued + lifetime)
                expected = Fault::expired;
            else if (at >= updated + c.timeout)
                expected = Fault::service;
            else if (at >= ti[ci] + c.age.input)
                expected = Fault::staleInput;
            else
                expected = Fault::staleTelemetry;
        }
        const std::size_t ni = latest(ti, at), nt = latest(tt, at);
        const bool freshIn = ni != ci, freshTel = nt != ct;
        const bool refresh = rate.refresh && active && !freshIn && !freshTel;
        bool ok;
        if (refresh) {
            ok = mock.tick(at, healthy);
            ++out.refreshes;
        } else {
            ++commandSeq;
            const auto in = makeInput(ni);
            const auto t = makeTelemetry(nt);
            const TorqueCommandV2 cmd{header(Source::command, commandSeq, at), at, lifetime, value(.1), true,
                                      ni + 1, nt + 1};
            const FfbComponent item{ComponentId::damping, Provenance::SYNTHETIC, cmd.torque,
                                    contribution(ComponentId::damping), Confidence::none, ni + 1, nt + 1, tel(2),
                                    true, 0};
            ok = freshIn && freshTel ? mock.submit(at, healthy, in, t, cmd, {&item, 1})
                                     : mock.submit(at, healthy, Hold{!freshIn, !freshTel}, in, t, cmd, {&item, 1});
        }
        CHECK(ok == (expected == Fault::none));
        if (!ok) {
            CHECK(mock.frame().fault == expected && mock.frame().mode == Mode::fault);
            CHECK(mock.frame().limited.read(Domain::NM) == 0 && mock.frame().requestedZero);
            out.fault = expected;
            out.at = at;
            break;
        }
        if (!refresh) {
            out.heldInput += !freshIn;
            out.heldTelemetry += !freshTel;
            out.heldBoth += !freshIn && !freshTel;
            ++out.commands;
            ci = ni;
            ct = nt;
            updated = issued = at;
            active = true;
            const auto& lease = mock.frame().lease;
            CHECK(lease.command == commandSeq && lease.input == ci + 1 && lease.telemetry == ct + 1);
        }
        const auto& ages = mock.frame().ages;
        CHECK(ages.input == at - ti[ci] && ages.telemetry == at - tt[ct] && ages.oldestRequired == at - echoOf(ct));
    }
    return out;
}
void multirate() {
    // Strict v2 submit keeps rejecting a held telemetry sequence (A03 reviewer probe, preserved).
    {
        Rig r;
        CHECK(r.arm());
        const auto heldT = r.t;
        r.advance();
        r.t = heldT;
        refer(r, r.seq, heldT.header.seq);
        CHECK(!r.send());
        r.latched(Fault::order);
    }
    // Held path: an advancing input with held telemetry is accepted without renewing telemetry age.
    // At equality the oldest prior lease expires even when a fresh replacement is in hand.
    {
        Rig r;
        CHECK(r.arm());
        const auto heldT = r.t;
        CHECK(r.mock.validUntil() == origin + 14 * ms);
        for (Ns at : {4 * ms, 8 * ms, 12 * ms, 14 * ms - 1}) {
            r.advance(origin + at - r.now);
            r.t = heldT;
            refer(r, r.seq, heldT.header.seq);
            CHECK(hold(r, false, true));
            CHECK(r.frame().ages.telemetry == at && r.frame().ages.input == 0);
            CHECK(r.frame().lease.telemetry == heldT.header.seq && r.frame().lease.input == r.seq);
            CHECK(r.mock.validUntil() == origin + 14 * ms); // echo TEL-01/02 min(input 14, field 15)
        }
        r.advance(1);
        CHECK(!r.send());
        r.latched(Fault::staleTelemetry);
        r.advance();
        CHECK(!r.send() && !hold(r, true, true) && !r.mock.tick(r.now, healthy));
        ++r.session.epoch;
        r.advance();
        CHECK(r.rearm() && r.output() == 0);
        r.advance();
        CHECK(r.send() && r.output() > 0);
    }
    // Both sources held: the solver and command sequences advance, the source ages keep growing.
    {
        Rig r;
        CHECK(r.arm());
        const auto heldIn = r.in;
        const auto heldT = r.t;
        for (Ns at : {ms, 2 * ms, 3 * ms}) {
            r.advance(ms);
            r.in = heldIn;
            r.t = heldT;
            refer(r, heldIn.header.seq, heldT.header.seq);
            CHECK(hold(r, true, true));
            CHECK(r.frame().ages.input == at && r.frame().ages.telemetry == at && r.frame().lease.command == r.seq);
        }
        r.advance(ms);
        r.in = heldIn;
        r.t = heldT;
        refer(r, heldIn.header.seq, heldT.header.seq);
        r.cmd.header.seq = r.seq - 1;
        CHECK(!hold(r, true, true));
        r.latched(Fault::order);
    }
    // A held claim for any record other than the accepted one is rejected.
    for (int k = 0; k < 3; ++k) {
        Rig r;
        CHECK(r.arm());
        auto heldT = r.t;
        auto heldIn = r.in;
        r.advance();
        if (k == 0) {
            heldT.fields[2][0].value = 5.;
            r.t = heldT;
            refer(r, r.seq, heldT.header.seq);
            CHECK(!hold(r, false, true));
        } else if (k == 1) {
            heldIn.accelerator = .6;
            r.in = heldIn;
            refer(r, heldIn.header.seq, r.seq);
            CHECK(!hold(r, true, false));
        } else
            CHECK(!hold(r, false, true)); // a fresh record declared held
        r.latched(Fault::order);
    }
    // Time reversal on the held path.
    {
        Rig r;
        CHECK(r.arm());
        const auto heldIn = r.in;
        const auto heldT = r.t;
        r.advance();
        r.in = heldIn;
        r.t = heldT;
        refer(r, heldIn.header.seq, heldT.header.seq);
        CHECK(hold(r, true, true));
        r.advance();
        r.now -= 5 * ms;
        r.in = heldIn;
        r.t = heldT;
        refer(r, heldIn.header.seq, heldT.header.seq);
        CHECK(!hold(r, true, true));
        r.latched(Fault::clock);
    }
    // Epoch change: a previous epoch's record can be neither held nor presented as fresh.
    for (bool declaredHeld : {true, false}) {
        Rig r;
        CHECK(r.arm());
        const auto oldT = r.t;
        auto stop = healthy;
        stop.emergency = true;
        CHECK(!r.mock.tick(r.now, stop));
        ++r.session.epoch;
        r.advance();
        CHECK(r.rearm());
        r.advance();
        r.t = oldT;
        refer(r, r.seq, oldT.header.seq);
        CHECK(!(declaredHeld ? hold(r, false, true) : r.send()));
        r.latched(declaredHeld ? Fault::order : Fault::epoch);
    }
    // Output refresh without a new command is bounded by the earliest expiry.
    {
        Rig r;
        r.active();
        const Ns until = r.mock.validUntil();
        CHECK(until == r.now + 14 * ms);
        CHECK(r.mock.tick(until - 1, healthy) && r.frame().lease.command == r.seq);
        CHECK(!r.mock.tick(until, healthy));
        r.latched(Fault::staleInput);
    }
    // Rate matrix: 30-240 Hz input and telemetry fixtures, 250/500/1000 Hz virtual solver, with and
    // without +/-10 % jitter. A wide fixture configuration must never fault. The mock-nm limits fault
    // exactly where the reference model predicts.
    const auto wide =
        replace(replace(replace(nmConfig, "input_ns", "120000000"), "telemetry_ns", "120000000"), "field_ns",
                "120000000");
    const std::string* configs[] = {&wide, &nmConfig};
    unsigned runs = 0, faults = 0, held = 0;
    for (unsigned w = 0; w < 2; ++w)
        for (unsigned inHz : {30u, 60u, 120u, 240u})
            for (unsigned telHz : {30u, 60u, 120u, 240u})
                for (unsigned solverHz : {250u, 500u, 1000u})
                    for (bool jitter : {false, true}) {
                        const unsigned seed = 0xA0300000u + inHz * 7919u + telHz * 104729u + solverHz + (jitter ? 1u : 0u);
                        const auto o =
                            simulate(*configs[w], {inHz, telHz, solverHz, seed, jitter, false, 0, 0}, 250 * ms);
                        if (w == 0)
                            CHECK(o.fault == Fault::none && o.ticks == o.commands);
                        ++runs;
                        faults += o.fault != Fault::none;
                        held += o.heldInput + o.heldTelemetry;
                        std::cout << "MR " << (w ? "mock-nm" : "wide") << " in=" << inHz << " tel=" << telHz
                                  << " solver=" << solverHz << " jitter=" << jitter << " seed=" << seed
                                  << " ticks=" << o.ticks << " held_in=" << o.heldInput
                                  << " held_tel=" << o.heldTelemetry << " held_both=" << o.heldBoth
                                  << " fault=" << unsigned(o.fault) << " at_ns=" << (o.at ? o.at - origin : 0)
                                  << '\n';
                    }
    // Stalled sources and refresh-only output under the wide configuration.
    for (unsigned telHz : {30u, 60u, 120u, 240u})
        for (unsigned solverHz : {250u, 500u, 1000u}) {
            const unsigned seed = 0xA0310000u + telHz + solverHz;
            const auto t = simulate(wide, {240, telHz, solverHz, seed, true, false, 0, 60 * ms}, 300 * ms);
            const auto i = simulate(wide, {telHz, 240, solverHz, seed, true, false, 60 * ms, 0}, 300 * ms);
            const auto f = simulate(wide, {telHz, telHz, solverHz, seed, true, true, 0, 0}, 300 * ms);
            CHECK(t.fault == Fault::staleTelemetry && i.fault == Fault::staleInput);
            CHECK(f.refreshes > 0 && (f.fault == Fault::none || f.fault == Fault::expired));
            runs += 3;
            std::cout << "MR stall tel=" << telHz << " solver=" << solverHz << " telemetry_fault_at_ns="
                      << t.at - origin << " input_fault_at_ns=" << i.at - origin << " refresh_only ticks="
                      << f.ticks << " refreshes=" << f.refreshes << " fault=" << unsigned(f.fault) << '\n';
        }
    CHECK(held > 0 && faults > 0);
    std::cout << "multirate runs=" << runs << " faulted_runs=" << faults << " held_sources=" << held << '\n';
}

void portability() {
    // A04 policy: CRLF pairs normalize to LF at the comparison boundary, nothing else.
    CHECK(lf("a\r\nb\r\n") == "a\nb\n" && lf("a\nb\n") == "a\nb\n" && lf("") == "");
    CHECK(lf("a\rb\n") == "a\rb\n" && lf("a\r\r\n") == "a\r\n" && lf("a\r") == "a\r");
    const auto golden = read("expected.golden");
    const auto produced = replayOnce();
    CHECK(golden.find('\r') == std::string::npos && produced.find('\r') == std::string::npos);
    CHECK(produced == golden && replayOnce() == produced);
    // Exact content stays strict: one changed digit, a dropped record or a stray CR fails.
    auto altered = golden;
    altered[altered.find("0.75")] = '1';
    CHECK(altered != produced);
    CHECK(golden.substr(0, golden.rfind('\n', golden.size() - 2) + 1) != produced);
    auto stray = golden;
    stray.insert(stray.find('\n'), "\r ");
    CHECK(lf(stray) != produced);
}

void closure() {
    // X-01. Tier A accepts SYNTHETIC components with confidence NONE only (REF-01/11 Tier A).
    fails([](Rig& r) { r.component.provenance = Provenance::MEASURED; }, Fault::component);
    fails([](Rig& r) { r.component.provenance = Provenance::ESTIMATED_MODEL; }, Fault::component);
    for (auto level : {Confidence::low, Confidence::medium, Confidence::high})
        fails([&](Rig& r) { r.component.confidence = level; }, Fault::component);
    // X-02. A rack force has no conversion contract, so no native N*m value can bind to it.
    {
        Rig r;
        r.policy = {Tier::C1, Context::benchMock};
        r.policy.rackGeometry = 25;
        r.capabilities.native = Native::rack;
        r.capabilities.units[28] = Unit::newtons;
        r.t = data(bench | tel(29));
        CHECK(r.arm());
        r.advance(4 * ms, .125, bench | tel(29));
        r.component = part(r.seq, r.cmd.torque, ComponentId::native);
        r.component.provenance = Provenance::MEASURED;
        r.component.fields = tel(29);
        CHECK(!r.send());
        r.latched(Fault::reference);
    }
    // A NORMALIZED aggregate outside [-1, 1] faults before gain or envelope. Nothing is clipped away,
    // even when the supplied command itself is in range. See report 04 for the FFB-02 budget design.
    {
        Rig r(Domain::NORMALIZED);
        CHECK(r.arm());
        r.advance(4 * ms, .75);
        const std::array pair{r.component, part(r.seq, value(.5, Domain::NORMALIZED), ComponentId::friction)};
        CHECK(!r.mock.submit(r.now, r.flags, r.in, r.t, r.cmd, pair));
        r.latched(Fault::number);
    }
    // Effective lease outside armed/active, exactly at equality while armed, and saturated at the end.
    {
        Rig r;
        CHECK(r.mock.validUntil() == 0);
        CHECK(r.arm() && r.mock.validUntil() == origin + 14 * ms);
        CHECK(r.mock.tick(origin + 14 * ms - 1, healthy) && !r.mock.tick(origin + 14 * ms, healthy));
        CHECK(r.mock.validUntil() == 0);
        Rig end;
        end.now = UINT64_MAX - 10 * ms;
        end.advance(0);
        CHECK(end.arm() && end.mock.validUntil() == UINT64_MAX);
    }
}

void records() {
    // Diagnostics in every state for tests/integration/ffb_schema.py. Idle, shutdown from idle and a
    // rejected first arm carry no session header and are not serializable (documented).
    int count = 0;
    const auto emit = [&](const char* state, const FfbFrame& f) {
        const auto s = serialize(f);
        CHECK(s);
        std::cout << "RECORD " << state << ' ' << *s << '\n';
        ++count;
    };
    {
        Rig r;
        CHECK(r.arm());
        emit("armed", r.frame());
        r.advance();
        CHECK(r.send());
        emit("active-nm", r.frame());
    }
    {
        Rig r(Domain::NORMALIZED);
        r.active();
        emit("active-normalized", r.frame());
    }
    {
        Rig r;
        CHECK(r.arm());
        const auto heldT = r.t;
        r.advance();
        r.t = heldT;
        refer(r, r.seq, heldT.header.seq);
        CHECK(hold(r, false, true));
        emit("active-held", r.frame());
    }
    {
        Rig r;
        r.active();
        auto stop = healthy;
        stop.emergency = true;
        CHECK(!r.mock.tick(r.now, stop));
        emit("fault-emergency", r.frame());
    }
    {
        Rig r;
        r.active();
        CHECK(!r.mock.tick(r.now + 14 * ms, healthy));
        emit("fault-stale", r.frame());
    }
    {
        Rig r;
        CHECK(r.arm());
        r.advance();
        r.in.rimRad = .5;
        r.in.steering = .1;
        r.t.fields[0][0].value = -.5;
        CHECK(!r.send());
        emit("fault-coherence", r.frame());
    }
    {
        Rig r;
        r.active();
        CHECK(r.mock.reload("bad"));
        emit("reload-failed", r.frame());
    }
    {
        Rig r;
        r.active();
        CHECK(!r.mock.reload(normalizedConfig));
        emit("reload-domain", r.frame());
    }
    {
        Rig r;
        r.active();
        r.mock.shutdown(true);
        emit("shutdown", r.frame());
    }
    {
        Rig idle;
        CHECK(!serialize(idle.frame()));
        idle.mock.shutdown(true);
        CHECK(!serialize(idle.frame()));
        Rig rejected;
        rejected.capabilities.revision = 12;
        CHECK(!rejected.arm() && !serialize(rejected.frame()));
    }
    std::cout << "records emitted=" << count << '\n';
}
} // namespace
int main(int argc, char** argv) try {
    if (argc != 3)
        return 2;
    folder = argv[2];
    nmConfig = read("mock-nm.cfg");
    normalizedConfig = read("mock-normalized.cfg");
    const std::string_view name = argv[1];
    if (name == "contracts")
        contracts();
    else if (name == "telemetry")
        telemetry();
    else if (name == "dependencies")
        dependencies();
    else if (name == "composition")
        composition();
    else if (name == "config")
        config();
    else if (name == "timing")
        timing();
    else if (name == "safety")
        safetyChecks();
    else if (name == "mutations")
        mutations();
    else if (name == "property")
        property();
    else if (name == "replay")
        replay();
    else if (name == "authority")
        authority();
    else if (name == "chronology")
        chronology();
    else if (name == "multirate")
        multirate();
    else if (name == "portability")
        portability();
    else if (name == "closure")
        closure();
    else if (name == "records")
        records();
    else
        return 2;
    std::cout << name << " passed " << checks << " checks\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
