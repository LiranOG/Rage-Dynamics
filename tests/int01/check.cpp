// SPDX-License-Identifier: GPL-3.0-only
#include "apps/offline/synthetic.hpp"
#include "core/bridge/deadline.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <iostream>
#include <memory>
#include <thread>
#include <chrono>
#include <utility>
#include <vector>
#ifdef _MSC_VER
#include <crtdbg.h>
#endif
using namespace rd::bridge;
using namespace rd::bridge::fixture;
using namespace rd::ffb;
namespace {
unsigned checks{};
#define CHECK(x)                                                                                           \
    do {                                                                                                   \
        ++checks;                                                                                          \
        if (!(x))                                                                                          \
            throw std::runtime_error(std::to_string(__LINE__) + " " #x);                                   \
    } while (false)
void golden(View v, const char* file) {
    auto s = read(file);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r'))
        s.pop_back();
    CHECK(s.size() == 2 * v.size());
    for (size_t n = 0; n < v.size(); n++)
        CHECK(std::stoul(s.substr(n * 2, 2), nullptr, 16) == v[n]);
}
void mutate(auto& packet, size_t pos, Id value, unsigned width = 1) {
    for (unsigned i = 0; i < width; i++)
        packet.at(pos + i) = Byte(value >> (8 * i));
    auto sum = crc(View(packet).first(packet.size() - 4));
    for (unsigned i = 0; i < 4; i++)
        packet[packet.size() - 4 + i] = Byte(sum >> (8 * i));
}
void malformed(auto good, auto decode) {
    for (size_t n = 0; n < good.size(); n++)
        CHECK(!decode(View(good).first(n)));
    std::vector<Byte> bigger(good.begin(), good.end());
    bigger.push_back(0);
    CHECK(!decode(bigger));
    for (unsigned k = 0; k < 512; k++) {
        auto x = good;
        x[(k * 97) % x.size()] ^= Byte(1U << (k % 8));
        CHECK(!decode(x));
    }
    for (auto offset : {0u, 4u, 5u, 6u, 7u, 8u, 9u, 12u, 15u, 16u, 32u, 40u, 48u, 56u, 64u, 72u}) {
        auto x = good;
        mutate(x, offset, offset == 32 ? UINT64_MAX : 255, offset < 16 ? 1 : 8);
        CHECK(!decode(x));
    }
    auto x = good;
    mutate(x, 4, 256, 2);
    CHECK(!decode(x));
    mutate(x, 4, 1, 2);
    mutate(x, 24, UINT64_MAX, 8);
    CHECK(!decode(x));
}
void inputs() {
    auto b = binding();
    auto r = axes();
    auto bytes = require(encode(r));
    golden(bytes, "schemas/rdb1-input.hex");
    auto decode = [&](View data) { return input(data, b, origin); };
    CHECK(decode(bytes) == r);
    malformed(bytes, decode);
    for (double x : {-1., -0., 0., 1.}) {
        r.frame.steering = x;
        r.frame.rimRad = x * 3;
        r.frame.brake = std::abs(x);
        CHECK(decode(require(encode(r))) == r);
    }
    auto state = rd::InputState{};
    state.sequence = 1;
    state.timestamp = origin;
    state.status = {};
    state.steering = .5;
    state.steeringRad = 1.5;
    state.accelerator = 1.;
    state.brake = 0.;
    auto f = require(canonical({1, Frame::wp03, Sign::right, state, 1., 2.}, session, origin));
    CHECK(f.steering == -.5 && f.rimRad == -1.5 && f.velocity == -1. && f.yaw == -2.);
    r.frame = f;
    r.present = r.valid = r.supported = 63;
    CHECK(!require(decode(require(encode(r)))).frame.clutch);
    r.supported = 127;
    r.frame.valid = false;
    CHECK(!require(decode(require(encode(r)))).frame.valid);
    r.present = 127;
    r.frame.clutch = 0.;
    CHECK(!require(decode(require(encode(r)))).frame.valid);
    r.status = rd::Code::disconnected;
    auto fault = require(decode(require(encode(r))));
    Actions a;
    CHECK(!a.accept(fault) && a.lost());
    for (double v : {INFINITY, -INFINITY, NAN}) {
        auto x = axes();
        x.frame.clutch = v;
        CHECK(!encode(x));
        x = axes();
        x.frame.velocity = v;
        CHECK(!encode(x));
    }
    for (unsigned offset : {80u, 81u, 82u, 83u, 84u, 85u, 87u, 152u}) {
        auto x = bytes;
        mutate(x, offset, 254);
        CHECK(!decode(x));
    }
    auto x = bytes;
    mutate(x, 88, 0x7ff8000000000000ULL, 8);
    CHECK(!decode(x));
    x = bytes;
    mutate(x, 120, 0x4000000000000000ULL, 8);
    CHECK(!decode(x));
    CHECK(!input(bytes, b, origin - 1) && !input(bytes, b, r.until));
    b.session.epoch++;
    CHECK(!decode(bytes));
    // AUD-04 (M6). A usable record with contradictory steering and rim signs is not representable.
    b = binding();
    for (auto [steer, rim] : {std::pair{.5, -1.}, std::pair{-.5, 1.}, std::pair{.5, 0.}, std::pair{0., 1.}}) {
        auto s = axes();
        s.frame.steering = steer;
        s.frame.rimRad = rim;
        CHECK(!encode(s));
        auto y = require(encode(axes()));
        mutate(y, 88, std::bit_cast<Id>(steer), 8);
        mutate(y, 96, std::bit_cast<Id>(rim), 8);
        CHECK(!input(y, b, origin));
        s.status = rd::Code::disconnected; // Unusable records keep a bounded diagnostic value.
        s.frame.valid = false;
        CHECK(require(input(require(encode(s)), b, origin)).frame.rimRad == rim);
    }
    // canonical() runs once, before encoding. The wire carries the converted value and decoding adds no sign.
    auto once = axes();
    once.frame = f;
    once.present = once.valid = once.supported = 63;
    auto enc = require(encode(once));
    Id word = 0;
    for (unsigned i = 0; i < 8; i++)
        word |= Id(enc[88 + i]) << (8 * i);
    CHECK(std::bit_cast<double>(word) == -.5 && require(input(enc, b, origin)).frame.steering == -.5);
}
void actions() {
    auto b = binding();
    Fifo<InputBytes, 16> q;
    for (unsigned k = 0; k < 10; k++) {
        auto r = axes(k + 1, origin + k * 2'000'000ULL);
        r.buttons[1] = k == 1 || k == 4;
        r.buttons[2] = k == 4;
        r.hats[0] = k == 4 ? 0U : 0xffffffffU;
        CHECK(q.push(require(encode(r))) == Result::ok);
    }
    InputBytes bytes{};
    Actions stream;
    std::vector<Change> list;
    for (unsigned k = 0; k < 10; k++) {
        CHECK(q.pop(bytes) == Result::ok);
        auto group = require(stream.accept(require(input(bytes, b, origin + 19'000'000))));
        CHECK(group.baseline == (k == 0));
        for (unsigned j = 0; j < group.count; j++)
            list.push_back(group.events[j]);
    }
    CHECK(list.size() == 8 && list[0].value == 1 && list[1].value == 0 && list[2].seq == 5);
    CHECK(list[2].slot == 1 && list[3].slot == 2 && list[4].slot == 128);
    CHECK(q.pop(bytes) == Result::empty);
    for (unsigned k = 0; k < 6; k++) {
        Actions a;
        CHECK(a.accept(axes()));
        CHECK(a.accept(axes(2, origin + 1)));
        auto r = axes(3, origin + 2);
        if (k == 0)
            r.frame.header.seq = 2;
        if (k == 1)
            r.frame.header.seq = 1;
        if (k == 2)
            r.frame.header.seq = 4;
        if (k == 3)
            r.frame.header.epoch++;
        if (k == 4)
            r.buttons[2].reset();
        if (k == 5)
            r.device++;
        CHECK(!a.accept(r) && a.lost() && !a.accept(axes()));
    }
    Actions reset;
    auto r = axes();
    r.frame.header.epoch++;
    r.buttons[2] = true;
    CHECK(require(reset.accept(r)).count == 0);
    Fifo<InputBytes, 1> small;
    CHECK(small.push(bytes) == Result::ok && small.push(bytes) == Result::lost &&
          small.pop(bytes) == Result::lost);
}
void fields() {
    auto b = binding();
    auto r = samples();
    auto bytes = require(encode(r, b));
    golden(bytes, "schemas/rdb1-telemetry.hex");
    auto decode = [&](View data) { return telemetry(data, b, origin); };
    CHECK(decode(bytes) == r);
    malformed(bytes, decode);
    for (unsigned p :
         {80u, 81u, 82u, 88u, 96u, 104u, 144u, 152u, 216u, 217u, 218u, 219u, 224u, 248u, 264u}) {
        auto x = bytes;
        mutate(x, p, 255);
        CHECK(!decode(x));
    }
    for (Id bad : {0x7ff0000000000000ULL, 0xfff0000000000000ULL, 0x7ff8000000000000ULL}) {
        auto x = bytes;
        mutate(x, 240, bad, 8);
        CHECK(!decode(x));
    }
    for (unsigned n : {1u, 2u, 3u, 42u, 45u}) {
        // AUD-03. Offset 144 is the valid mask: a present invalid required lane is representable and
        // denied by eligibility. Offset 136 is the present mask: valid without present is malformed.
        auto x = bytes;
        mutate(x, 144, bench ^ tel(n), 8);
        auto t = decode(x);
        CHECK(t && eligibility(*t, b, origin) == Fault::dependency && encode(*t, b) == x);
        x = bytes;
        mutate(x, 136, bench ^ tel(n), 8);
        Reason w{};
        CHECK(!telemetry(x, b, origin, &w) && w == (Reason{Wire::structure, Fault::mask}));
    }
    auto x = bytes;
    mutate(x, 218, 3);
    CHECK(!decode(x));
    // AUD-03. TEL-45 focused false is a valid wire state. It round-trips and is denied by eligibility.
    x = bytes;
    mutate(x, 216 + 44 * 192 + 24, 0);
    Reason why{Wire::format};
    auto unfocused = telemetry(x, b, origin, &why);
    CHECK(unfocused && why == Reason{} && std::get<bool>(unfocused->frame.fields[44][0].value) == false);
    CHECK(eligibility(*unfocused, b, origin) == Fault::focus && encode(*unfocused, b) == x);
    x = bytes;
    mutate(x, 128, UINT64_MAX, 8);
    CHECK(!decode(x));
    auto bad = r;
    bad.frame.fields[0][0].value = true;
    CHECK(!encode(bad, b));
    bad = r;
    bad.frame.fields[2][0].value = -1.;
    CHECK(!encode(bad, b));
    bad = r;
    bad.frame.fields[0][0].sampled++;
    CHECK(!encode(bad, b));
    // An unverified required lane is representable and never usable.
    bad = r;
    bad.frame.fields[0][0].quality = Quality::unverified;
    auto unverified = encode(bad, b);
    CHECK(unverified && decode(*unverified) == bad && eligibility(bad, b, origin) == Fault::dependency);
    bad = r;
    bad.frame.fields[0][0].provenance = Provenance::MEASURED;
    CHECK(!encode(bad, b, &why) && why == Reason{Wire::format});
    // Field staleness is eligibility. The record lease end is wire validity.
    const Ns stale = origin + 3 * r.frame.nativePeriod;
    auto old = telemetry(bytes, b, stale, &why);
    CHECK(old && why == Reason{} && eligibility(*old, b, stale) == Fault::staleTelemetry);
    CHECK(eligibility(r, b, stale - 1) == Fault::none);
    CHECK(!telemetry(bytes, b, r.until, &why) && why == Reason{Wire::lease});
    CHECK(telemetry(bytes, b, r.until - 1) && eligibility(r, b, r.until) == Fault::expired);
    // AUD-04. Quality and provenance bytes are checked as read, at the lane, before any later use.
    for (unsigned q : {0u, 3u, 128u, 255u}) {
        x = bytes;
        mutate(x, 217, q);
        CHECK(!telemetry(x, b, origin, &why) && why == Reason{Wire::format});
    }
    for (unsigned q : {1u, 2u}) {
        x = bytes;
        mutate(x, 217, q);
        auto lane = telemetry(x, b, origin, &why);
        CHECK(lane && why == Reason{} && unsigned(lane->frame.fields[0][0].quality) == q);
        CHECK(eligibility(*lane, b, origin) == (q == 2 ? Fault::none : Fault::dependency));
    }
    for (unsigned p : {0u, 2u, 3u, 255u}) {
        x = bytes;
        mutate(x, 218, p);
        CHECK(!telemetry(x, b, origin, &why) && why == Reason{Wire::format});
    }
    b.caps.units[0] = Unit::nm;
    CHECK(!telemetry(bytes, b, origin, &why) && why == (Reason{Wire::structure, Fault::capabilities}));
}
Telemetry complete() {
    auto r = samples();
    auto& t = r.frame;
    for (unsigned n = 1; n <= fieldCount; n++) {
        Payload v = 1.;
        switch (registry[n - 1].kind) {
        case rd::ffb::Kind::vector:
        case rd::ffb::Kind::heading:
            v = Vector{1., 0., 0.};
            break;
        case rd::ffb::Kind::cg:
            v = Vector{1., 1., .5};
            break;
        case rd::ffb::Kind::dimensions:
            v = Dimensions{2., 1.};
            break;
        case rd::ffb::Kind::flag:
            v = n != 44;
            break;
        case rd::ffb::Kind::damage:
            v = Damage::intact;
            break;
        case rd::ffb::Kind::material:
            v = Material::paved;
            break;
        case rd::ffb::Kind::tick:
            v = t.physicsSeq;
            break;
        case rd::ffb::Kind::timestamp:
            v = origin;
            break;
        case rd::ffb::Kind::owner:
            v = Ownership{7, true};
            break;
        case rd::ffb::Kind::vehicle:
            v = Vehicle::car;
            break;
        case rd::ffb::Kind::build:
            v = Build{3, allFields};
            break;
        default:
            if (n == 41)
                v = t.stepSeconds;
            break;
        }
        for (unsigned j = 0; j < (registry[n - 1].wheel ? 4u : 1u); j++)
            field(t, n, v, j);
    }
    field(t, 1, 0.);
    field(t, 2, 0.);
    field(t, 3, 6.);
    return r;
}
void tiers() {
    auto b = binding(allFields);
    auto r = complete();
    b.caps.native = Native::column;
    b.policy.context = Context::gameFixture;
    b.policy.vehicle = 7;
    auto p = require(encode(r, b));
    for (auto tier : {Tier::A, Tier::B, Tier::C2}) {
        b.policy.tier = tier;
        CHECK(telemetry(p, b, origin) == r);
        CHECK(eligibility(r, b, origin) == Fault::none);
    }
    // AUD-03. Dependencies are eligibility, never wire validity: each case decodes, then is denied.
    Reason why{Wire::format};
    auto denied = [&](View bytes, Fault expected) {
        auto t = telemetry(bytes, b, origin, &why);
        return t && why == Reason{} && eligibility(*t, b, origin) == expected;
    };
    auto x = p;
    mutate(x, 184, r.frame.wheelValid[0] ^ tel(13), 8);
    CHECK(denied(x, Fault::dependency)); // C2 needs front-left contact
    b.policy.tier = Tier::B;
    CHECK(denied(x, Fault::none));
    x = p;
    mutate(x, 144, allFields ^ tel(4), 8);
    CHECK(denied(x, Fault::dependency)); // B needs a valid TEL-04
    x = p;
    mutate(x, 136, allFields ^ tel(4), 8);
    CHECK(!telemetry(x, b, origin, &why) && why == (Reason{Wire::structure, Fault::mask}));
    x = p;
    mutate(x, 216 + 3 * 192 + 1, 1);
    CHECK(denied(x, Fault::dependency)); // B needs verified TEL-04
    b.policy.tier = Tier::A;
    CHECK(denied(x, Fault::none));
    b.policy.tier = Tier::B;
    b.domain = Domain::NM;
    CHECK(!telemetry(p, b, origin, &why) && why == Reason{Wire::binding}); // domain byte differs
    auto nm = encode(r, b);
    CHECK(nm && denied(*nm, Fault::dependency)); // Nm needs a declared profile
    b.policy.profileFields = bProfile;
    b.policy.profileEvidence = 1;
    auto physicalUnits = require(encode(r, b));
    CHECK(telemetry(physicalUnits, b, origin) == r && eligibility(r, b, origin) == Fault::none);
    b.policy.tier = Tier::C1;
    CHECK(denied(physicalUnits, Fault::dependency)); // C1 needs measured native torque
    b.policy.tier = Tier::A;
    x = physicalUnits;
    mutate(x, 216 + 43 * 192 + 24, 1);
    CHECK(denied(x, Fault::pause));
    b.caps.unavailable = tel(1);
    CHECK(!telemetry(physicalUnits, b, origin, &why) && why == (Reason{Wire::structure, Fault::mask}));
}

// AUD-04. Independent oracle: the frozen model admits exactly these cadences and nothing between them.
constexpr std::array frozenSolverHz{250u, 500u, 1000u};
bool admitted(unsigned inputHz, unsigned teleHz, unsigned solverHz) {
    return inputHz == 500 && teleHz == 120 &&
           std::find(frozenSolverHz.begin(), frozenSolverHz.end(), solverHz) != frozenSolverHz.end();
}
Id trace(unsigned inputHz, unsigned teleHz, unsigned solverHz) {
    Setup setup;
    auto model = offline::ModelV1{.08, 2, 0, solverHz, inputHz, teleHz};
    bool allowed = admitted(inputHz, teleHz, solverHz);
    CHECK(offline::eligible(setup.params.get(), setup.cfg.get(), model) == allowed);
    auto a = axes();
    auto t = samples(1, origin, origin, teleHz);
    auto gate = setup.make();
    CHECK(gate.begin(origin, model, require(encode(a)), require(encode(t, setup.b))) == allowed);
    // Independent virtual producers. Inspect freshness even when the model gate stays closed.
    Id digest = 0, ni = 1, nt = 1;
    for (unsigned k = 1; k <= solverHz / 5; k++) {
        Ns now = origin + k * second / solverHz + (k % 2) * 17000;
        while (origin + ni * second / inputHz <= now) {
            a = axes(ni + 1, origin + ni * second / inputHz);
            ni++;
            CHECK(input(require(encode(a)), setup.b, now) == a);
        }
        while (origin + nt * second / teleHz <= now) {
            Ns at = origin + nt * second / teleHz;
            Ns echo = origin + ((at - origin) * inputHz / second) * second / inputHz;
            t = samples(nt + 1, at, echo, teleHz);
            nt++;
            CHECK(telemetry(require(encode(t, setup.b)), setup.b, at) == t);
        }
        auto result = inspect(t.frame, setup.b.caps, session, now, limits, setup.b.policy,
                              Domain::NORMALIZED, 0, false);
        CHECK(result.fault == Fault::none && coherent(a.frame, t.frame, {}) == Fault::none);
        digest = digest * 31 + ni * 7 + nt + now - t.frame.header.sampled;
    }
    return digest;
}
void rates() {
    // Every cadence from 0 to 4000 Hz in each position, against the exact frozen set.
    {
        Setup setup;
        for (unsigned hz = 0; hz <= 4000; hz++) {
            for (auto triple : {std::array{500u, hz, 500u}, std::array{hz, 120u, 500u}, std::array{500u, 120u, hz}}) {
                auto model = offline::ModelV1{.08, 2, 0, triple[2], triple[0], triple[1]};
                CHECK(offline::eligible(setup.params.get(), setup.cfg.get(), model) ==
                      admitted(triple[0], triple[1], triple[2]));
            }
        }
    }
    for (unsigned hz : {60u, 120u, 250u, 300u, 500u, 750u, 1000u, 2000u}) {
        for (auto triple :
             {std::array{500u, hz, 500u}, std::array{hz, 120u, 500u}, std::array{500u, 120u, hz}}) {
            auto d = trace(triple[0], triple[1], triple[2]);
            CHECK(d == trace(triple[0], triple[1], triple[2]));
            std::cout << "Hz " << triple[0] << " " << triple[1] << " " << triple[2] << " digest=" << d
                      << '\n';
        }
    }
    Setup setup;
    auto gate = setup.make();
    Ns observed = origin;
    auto a = require(encode(axes()));
    auto t = require(encode(samples(), setup.b));
    CHECK(gate.begin(origin, {.08, 2, 0, 1000, 500, 120}, a, t));
    for (unsigned k = 1; k <= 100; k++) {
        auto now = origin + k * 1'000'000ULL + (k % 3) * 5000;
        bool freshI = k % 2 == 0, freshT = k * 120 / 1000 != (k - 1) * 120 / 1000;
        if (freshI) {
            observed = now;
            a = require(encode(axes(k / 2 + 1, now)));
        }
        if (freshT)
            t = require(encode(samples(k * 120 / 1000 + 1, now, observed, 120), setup.b));
        auto accepted = gate.step(now, freshI ? std::optional<View>(a) : std::nullopt,
                                  freshT ? std::optional<View>(t) : std::nullopt);
        if (!accepted)
            std::cerr << "rejected step " << k << " t=" << now << "\n";
        CHECK(accepted);
    }
}
void expiry() {
    Setup s;
    auto a = require(encode(axes()));
    auto t = require(encode(samples(), s.b));
    // Begin lease from the documented rules: required TEL-03/42/45 expire after three native periods,
    // before the 50 ms input, 50 ms service and 70 ms telemetry limits.
    const Ns firstLease = origin + 3 * (second / 120);
    for (unsigned k = 0; k < 13; k++) {
        auto replay = s.make();
        CHECK(replay.begin(origin, {}, a, t));
        CHECK(replay.deadline() == firstLease); // AUD-04: asserted at begin, not only after a step
        CHECK(replay.step(origin + 1000, {}, {}));
        auto now = origin + 2'000'000;
        auto r = axes(2, now);
        auto z = samples(2, now, now);
        if (k == 0)
            now = origin;
        if (k == 1)
            now = UINT64_MAX;
        if (k == 2)
            now = replay.deadline();
        if (k == 3)
            r.frame.header.epoch++;
        if (k == 4)
            r.frame.header.seq++;
        if (k == 5)
            r.frame.header.seq--;
        if (k == 6)
            r.device++;
        if (k == 7)
            r.frame.header.captured++;
        if (k == 8)
            z.frame.physicsSeq++;
        if (k == 9)
            z.frame.header.seq++;
        if (k == 10)
            z.frame.fields[0][0].value = .1;
        if (k == 11)
            r.frame.header.clock++;
        if (k == 12)
            z.frame.fields[1][0].value = 1.;
        CHECK(!replay.step(now, require(encode(r)), require(encode(z, s.b))));
        CHECK(!replay.deadline() && !replay.begin(now, {}, a, t));
    }
    auto shortLease = axes();
    shortLease.until = origin + 3000;
    auto replay = s.make();
    CHECK(replay.begin(origin, {}, require(encode(shortLease)), t));
    CHECK(replay.deadline() == shortLease.until); // AUD-04 (M4a): the record lease bounds begin
    {
        auto shortTel = samples();
        shortTel.until = origin + 4000;
        auto other = s.make();
        CHECK(other.begin(origin, {}, a, require(encode(shortTel, s.b))) && other.deadline() == shortTel.until);
        CHECK(other.step(origin + 3999, {}, {}) && other.deadline() == shortTel.until);
        CHECK(!other.step(shortTel.until, {}, {}) && !other.deadline());
    }
    CHECK(replay.step(origin + 1000, {}, {}));
    CHECK(replay.step(origin + 2000, {}, {}));
    CHECK(replay.deadline() == shortLease.until);
    CHECK(!replay.step(shortLease.until, require(encode(axes(2, shortLease.until))), {}));
    auto missing = s.make();
    CHECK(missing.begin(origin, {}, a, t));
    CHECK(!missing.step(origin + 1, View{}, {}));
    auto stale = s.make();
    CHECK(stale.begin(origin, {}, a, t));
    for (unsigned k = 1; k <= 12; k++)
        CHECK(stale.step(origin + k * 2'000'000ULL, require(encode(axes(k + 1, origin + k * 2'000'000ULL))),
                         {}));
    CHECK(stale.deadline() == origin + 3 * (second / 120));
    CHECK(!stale.step(stale.deadline(), {}, {}));
    // INT-00 E3: an arm consumes the first pair. Reuse without Hold must not expose a demand.
    MockSession mock(s.cfg);
    constexpr Signals ok{true, true, true, false, false, true};
    auto in = axes().frame;
    auto telFrame = samples().frame;
    CHECK(mock.arm(origin, ok, session, s.b.caps, s.b.policy, in, telFrame));
    auto c = s.solver.candidate(origin + 1, session, in, telFrame);
    CHECK(!mock.submit(origin + 2, ok, in, telFrame, c.command, c.list()));
    CHECK(mock.frame().mode == Mode::fault && !mock.frame().observations.demand && !mock.validUntil());
}
void threads() {
    Fifo<InputBytes, 4> q;
    std::atomic<unsigned> sent{}, received{};
    std::atomic<bool> fail{};
    auto end = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    auto wait = [&](const std::atomic<unsigned>& count, unsigned expected) {
        while (count.load(std::memory_order_relaxed) != expected) {
            if (fail || std::chrono::steady_clock::now() > end)
                return false;
            std::this_thread::yield();
        }
        return true;
    };
    std::jthread producer([&] {
        for (unsigned i = 1; i <= 10000; i++) {
            if (!wait(received, i - 1) || q.push(require(encode(axes(i, origin + i)))) != Result::ok) {
                fail = true;
                return;
            }
            sent.store(i, std::memory_order_relaxed);
        }
    });
    for (unsigned i = 1; i <= 10000; i++) {
        InputBytes row{};
        if (!wait(sent, i) || q.pop(row) != Result::ok ||
            input(row, binding(), origin + i) != axes(i, origin + i)) {
            fail = true;
            break;
        }
        received.store(i, std::memory_order_relaxed);
    }
    producer.join();
    CHECK(!fail && received == 10000);
}
// AUD-01. Deadline arithmetic only, with synthetic counter values. No clock, no waiting.
// Independent oracle for floor(n * hz / 1e9): 64x64 -> 128-bit product in 32-bit limbs, then long division.
Id reference(Id n, Id hz) {
    const Id a[2]{n & 0xffffffffULL, n >> 32}, b[2]{hz & 0xffffffffULL, hz >> 32};
    Id limb[4]{};
    for (unsigned i = 0; i < 2; i++) {
        Id carry = 0;
        for (unsigned j = 0; j < 2; j++) {
            const Id cur = a[i] * b[j] + limb[i + j] + carry;
            limb[i + j] = cur & 0xffffffffULL;
            carry = cur >> 32;
        }
        limb[i + 2] += carry;
    }
    Id quotient[4]{}, rest = 0;
    for (int i = 3; i >= 0; i--) {
        const Id cur = (rest << 32) | limb[i];
        quotient[i] = cur / 1'000'000'000ULL;
        rest = cur % 1'000'000'000ULL;
    }
    if (quotient[2] || quotient[3])
        throw std::runtime_error("reference overflow");
    return (quotient[1] << 32) | quotient[0];
}
void budget() {
    using namespace std::chrono;
    using rd::bridge::Deadline;
    constexpr Id hz = 10'000'000; // 100 ns counter
    auto d = Deadline::after(1000, hz, milliseconds(5));
    CHECK(d.valid() && d.end() == 1000 + 50'000);
    CHECK(!d.expired(1000) && !d.expired(50'999) && d.expired(51'000) && d.expired(UINT64_MAX));
    CHECK(d.waitMs(1000) == 5 && d.waitMs(41'000) == 1 && d.waitMs(41'001) == 1 && d.waitMs(40'999) == 2);
    CHECK(d.waitMs(50'999) == 1 && d.waitMs(51'000) == 0 && d.waitMs(UINT64_MAX) == 0);
    // Rounding: the deadline is never later than requested.
    CHECK(Deadline::after(7, hz, nanoseconds(99)).end() == 7 && Deadline::after(7, hz, nanoseconds(99)).expired(7));
    CHECK(Deadline::after(7, hz, nanoseconds(100)).end() == 8 && Deadline::after(7, hz, nanoseconds(199)).end() == 8);
    // Zero is valid and already expired. Negative, oversized, zero-rate and unrepresentable are invalid.
    auto z = Deadline::after(42, hz, nanoseconds(0));
    CHECK(z.valid() && z.expired(42) && z.waitMs(42) == 0 && z.waitMs(41) == 1);
    for (auto bad : {Deadline::after(5, hz, nanoseconds(-1)), Deadline::after(5, hz, Deadline::maximum + nanoseconds(1)),
                     Deadline::after(5, 0, milliseconds(1)), Deadline::after(5, Deadline::maximumHz + 1, milliseconds(1)),
                     Deadline::after(UINT64_MAX - 10, hz, milliseconds(5)), Deadline{}}) {
        CHECK(!bad.valid() && bad.expired(0) && bad.expired(5) && bad.waitMs(0) == 0);
    }
    auto top = Deadline::after(UINT64_MAX - 50'000, hz, milliseconds(5));
    CHECK(top.valid() && top.end() == UINT64_MAX && !top.expired(UINT64_MAX - 1) && top.expired(UINT64_MAX));
    auto longest = Deadline::after(0, hz, Deadline::maximum);
    CHECK(longest.valid() && longest.end() == 300'000'000ULL && longest.waitMs(0) == 30'000);
    auto fastest = Deadline::after(0, Deadline::maximumHz, Deadline::maximum);
    CHECK(fastest.valid() && fastest.end() == 300'000'000'000ULL && fastest.waitMs(0) == 30'000);
    CHECK(Deadline::after(0, 3'579'545, milliseconds(5)).end() == 17'897); // floor of 17897.725
    CHECK(Deadline::after(0, 2'399'999'999, Deadline::maximum).end() == 71'999'999'970ULL);
    // Deterministic sweep against the independent oracle, and monotone non-increasing waits.
    Id state = 0x9e3779b97f4a7c15ULL;
    auto next = [&] {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return state >> 11;
    };
    for (unsigned k = 0; k < 20000; k++) {
        const Id n = next() % (Id(Deadline::maximum.count()) + 1);
        const Id rate = 1 + next() % Deadline::maximumHz;
        const Id now = next() % (Id{1} << 62);
        auto e = Deadline::after(now, rate, nanoseconds(n));
        CHECK(e.valid() && e.end() == now + reference(n, rate));
        Id prior = UINT32_MAX;
        for (Id step : {Id{0}, (e.end() - now) / 3, (e.end() - now) / 2, e.end() - now - (e.end() > now),
                        e.end() - now}) {
            const auto w = e.waitMs(now + step);
            CHECK(w <= prior && w <= 30'000 && (w == 0) == e.expired(now + step));
            prior = w;
        }
    }
}
// AUD-03 fixtures. Bench context with optional lifecycle lanes supported and present.
Binding lifecycleBinding() { return binding(bench | tel(43) | tel(44) | tel(48)); }
Telemetry healthy(Id seq = 1, Ns when = origin, Ns echo = origin) {
    auto r = samples(seq, when, echo);
    field(r.frame, 43, Ownership{7, true});
    field(r.frame, 44, false);
    field(r.frame, 48, Vehicle::car);
    return r;
}
struct Denial {
    const char* name;
    unsigned n;
    Payload value;
    Fault fault;
};
const Denial denials[]{{"unfocused", 45, false, Fault::focus},
                       {"paused", 44, true, Fault::pause},
                       {"unowned", 43, Ownership{7, false}, Fault::ownership},
                       {"unsupported", 48, Vehicle::unsupported, Fault::layout}};
void deny(Telemetry& r, const Denial& d) { r.frame.fields[d.n - 1][0].value = d.value; }
constexpr Signals steady{true, true, true, false, false, true};
bool inhibited(const FfbFrame& f) {
    return f.mode == Mode::fault && !f.observations.demand && f.limited.read(Domain::NORMALIZED) == 0.;
}
// Separate frames: each check keeps only a few large records alive, under Debug and ASan too.
#if defined(_MSC_VER)
#define R1_NOINLINE __declspec(noinline)
#else
#define R1_NOINLINE __attribute__((noinline))
#endif
struct DenialFixture {
    Setup s;
    Binding lb = lifecycleBinding();
    InputBytes a = require(encode(axes()));
};
R1_NOINLINE void denialState(const DenialFixture& f, const Denial& d) {
    [[maybe_unused]] const auto& s = f.s;
    [[maybe_unused]] const auto& lb = f.lb;
    [[maybe_unused]] const auto& a = f.a;
    [[maybe_unused]] Reason why{Wire::format};
    // 1. Structural round trip of a valid denial state.
    auto r = healthy();
    deny(r, d);
    auto bytes = encode(r, lb, &why);
    CHECK(bytes && why == Reason{});
    auto back = telemetry(*bytes, lb, origin, &why);
    CHECK(back == r && why == Reason{} && encode(*back, lb) == bytes);
    // 2. Separate eligibility: exact reason, whatever the bench context requires.
    CHECK(lifecycleDenial(r.frame) == d.fault && eligibility(*back, lb, origin) == d.fault);
    // 3. Mock replay is inhibited at arming. No lease, no demand, zero torque.
    Replay first(lb, s.cfg, s.solver);
    CHECK(!first.begin(origin, {}, a, *bytes) && first.fault() == d.fault && !first.deadline());
    CHECK(inhibited(first.frame()) && !first.step(origin + 1, {}, {}));
    // 4. A denial in a running stream ends it with its reason and renews nothing.
    Replay live(lb, s.cfg, s.solver);
    CHECK(live.begin(origin, {}, a, require(encode(healthy(), lb))));
    const Ns now = origin + 2'000'000;
    CHECK(live.step(now, require(encode(axes(2, now))), {}));
    const Ns lease = live.deadline();
    CHECK(lease > now);
    auto late = healthy(2, now + 1, now);
    deny(late, d);
    CHECK(!live.step(now + 1, {}, require(encode(late, lb))));
    CHECK(live.fault() == d.fault && !live.deadline() && inhibited(live.frame()));
    // No automatic rearm: later healthy input or telemetry is refused, and begin cannot reuse it.
    auto after = require(encode(healthy(2, now + 2, now), lb));
    CHECK(!live.step(now + 2, {}, after) && !live.begin(now + 3, {}, a, after) && live.fault() == d.fault);
    // 5. Recovery is an explicit new replay epoch with healthy records.
    Replay fresh(lb, s.cfg, s.solver);
    CHECK(fresh.begin(origin, {}, a, require(encode(healthy(), lb))) && fresh.fault() == Fault::none);
    CHECK(fresh.step(now, require(encode(axes(2, now))), {}));
    // 6. Game fixture context: the FFB-01 policy reports the same exact reason.
    auto gb = binding(allFields);
    gb.caps.native = Native::column;
    gb.policy.context = Context::gameFixture;
    gb.policy.vehicle = 7;
    auto g = complete();
    CHECK(eligibility(g, gb, origin) == Fault::none);
    deny(g, d);
    auto gbytes = encode(g, gb, &why);
    CHECK(gbytes && why == Reason{} && telemetry(*gbytes, gb, origin) == g);
    CHECK(eligibility(g, gb, origin) == d.fault);
    MockSession mock(s.cfg);
    auto in = axes().frame;
    CHECK(!mock.arm(origin, steady, session, gb.caps, gb.policy, in, g.frame) && mock.frame().fault == d.fault);
    CHECK(inhibited(mock.frame()) && !mock.validUntil());
    auto solver = s.solver; // candidate() advances solver state; use a private copy
    auto c = solver.candidate(origin + 1, session, in, g.frame);
    CHECK(!mock.submit(origin + 2, steady, in, g.frame, c.command, c.list()) && inhibited(mock.frame()));
    // Explicit rearm needs a new epoch and healthy records. The same epoch is refused.
    auto healthyGame = complete();
    CHECK(!mock.rearm(origin + 3, steady, session, gb.caps, gb.policy, in, healthyGame.frame));
    const rd::ffb::Session next{2, 1, 21};
    in.header.epoch = 2;
    healthyGame.frame.header.epoch = 2;
    MockSession again(s.cfg);
    CHECK(!again.arm(origin, steady, session, gb.caps, gb.policy, axes().frame, g.frame));
    CHECK(again.rearm(origin + 4, steady, next, gb.caps, gb.policy, in, healthyGame.frame));
    CHECK(again.frame().mode == Mode::armed && again.frame().fault == Fault::none && again.validUntil());
}
R1_NOINLINE void denialCombinations(const DenialFixture& f) {
    [[maybe_unused]] const auto& s = f.s;
    [[maybe_unused]] const auto& lb = f.lb;
    [[maybe_unused]] const auto& a = f.a;
    [[maybe_unused]] Reason why{Wire::format};
    // 7. Combinations keep the FFB-01 precedence: focus, pause, ownership, vehicle.
    for (unsigned set = 1; set < 16; set++) {
        auto r = healthy();
        Fault first = Fault::none;
        for (unsigned k = 0; k < 4; k++)
            if (set & (1u << k)) {
                deny(r, denials[k]);
                if (first == Fault::none)
                    first = denials[k].fault;
            }
        auto bytes = encode(r, lb, &why);
        CHECK(bytes && why == Reason{} && telemetry(*bytes, lb, origin) == r);
        CHECK(lifecycleDenial(r.frame) == first && eligibility(r, lb, origin) == first);
        Replay replay(lb, s.cfg, s.solver);
        CHECK(!replay.begin(origin, {}, a, *bytes) && replay.fault() == first);
    }
}
R1_NOINLINE void denialLanes(const DenialFixture& f) {
    [[maybe_unused]] const auto& s = f.s;
    [[maybe_unused]] const auto& lb = f.lb;
    [[maybe_unused]] const auto& a = f.a;
    [[maybe_unused]] Reason why{Wire::format};
    // 8. A present denial lane cannot be lifted by clearing its valid bit. Absence is the policy's call.
    {
        auto r = healthy();
        r.frame.valid &= ~tel(45);
        deny(r, denials[0]);
        CHECK(encode(r, lb) && lifecycleDenial(r.frame) == Fault::focus);
        CHECK(eligibility(r, lb, origin) == Fault::dependency); // bench requires a valid TEL-45
        Replay replay(lb, s.cfg, s.solver);
        CHECK(!replay.begin(origin, {}, a, require(encode(r, lb))) && replay.fault() == Fault::focus);
        r = healthy();
        r.frame.valid &= ~tel(44);
        deny(r, denials[1]);
        CHECK(encode(r, lb) && lifecycleDenial(r.frame) == Fault::pause && eligibility(r, lb, origin) == Fault::pause);
        r = healthy();
        r.frame.valid &= ~tel(44); // invalid "not paused" neither denies nor is relied on in bench
        CHECK(lifecycleDenial(r.frame) == Fault::none && eligibility(r, lb, origin) == Fault::none);
        r = healthy();
        r.frame.present &= ~tel(45);
        r.frame.valid &= ~tel(45);
        r.frame.fields[44][0] = {};
        CHECK(encode(r, lb) && lifecycleDenial(r.frame) == Fault::none && eligibility(r, lb, origin) == Fault::dependency);
    }
}
R1_NOINLINE void denialRepresentable(const DenialFixture& f) {
    [[maybe_unused]] const auto& s = f.s;
    [[maybe_unused]] const auto& lb = f.lb;
    [[maybe_unused]] const auto& a = f.a;
    [[maybe_unused]] Reason why{Wire::format};
    // 9. Valid zero, signed zero, missing, present invalid and unverified lanes are all representable.
    {
        const auto b = binding();
        auto r = samples();
        r.frame.fields[0][0].value = -0.;
        auto bytes = require(encode(r, b));
        Id word = 0;
        for (unsigned i = 0; i < 8; i++)
            word |= Id(bytes[216 + 24 + i]) << (8 * i);
        auto back = require(telemetry(bytes, b, origin));
        CHECK(word == 0x8000000000000000ULL && std::signbit(std::get<double>(back.frame.fields[0][0].value)));
        CHECK(eligibility(back, b, origin) == Fault::none);
        CHECK(std::get<double>(require(telemetry(require(encode(samples(), b)), b, origin)).frame.fields[0][0].value) == 0.);
        auto missing = samples();
        missing.frame.present &= ~tel(2);
        missing.frame.valid &= ~tel(2);
        missing.frame.fields[1][0] = {};
        auto invalid = samples();
        invalid.frame.valid &= ~tel(2);
        auto unverified = samples();
        unverified.frame.fields[2][0].quality = Quality::unverified;
        for (const auto* v : {&missing, &invalid, &unverified}) {
            auto e = encode(*v, b, &why);
            CHECK(e && why == Reason{} && telemetry(*e, b, origin) == *v);
            CHECK(eligibility(*v, b, origin) == Fault::dependency);
            Replay replay(b, s.cfg, s.solver);
            CHECK(!replay.begin(origin, {}, a, *e) && inhibited(replay.frame()));
        }
    }
}
R1_NOINLINE void denialMalformed(const DenialFixture& f) {
    [[maybe_unused]] const auto& s = f.s;
    [[maybe_unused]] const auto& lb = f.lb;
    [[maybe_unused]] const auto& a = f.a;
    [[maybe_unused]] Reason why{Wire::format};
    // 10. Malformed or unauthorized frames still fail closed, with a wire reason.
    {
        const auto good = require(encode(healthy(), lb));
        auto reason = [&](auto x, Ns now = origin) {
            Reason w{};
            CHECK(!telemetry(x, lb, now, &w));
            return w;
        };
        auto patched = [&](size_t pos, Id value, unsigned width = 1) {
            auto x = good;
            mutate(x, pos, value, width);
            return x;
        };
        const size_t focusLane = 216 + 44 * 192, vehicleLane = 216 + 47 * 192;
        for (Id q : {0u, 3u, 255u})
            CHECK(reason(patched(focusLane + 1, q)) == Reason{Wire::format});
        for (Id p : {0u, 2u, 255u})
            CHECK(reason(patched(focusLane + 2, p)) == Reason{Wire::format});
        CHECK(reason(patched(focusLane, 11)) == Reason{Wire::format});          // unknown tag
        CHECK(reason(patched(focusLane + 24, 2, 8)) == Reason{Wire::format});   // boolean outside 0/1
        CHECK(reason(patched(focusLane + 32, 1, 8)) == Reason{Wire::format});   // unused word set
        CHECK(reason(patched(vehicleLane + 24, 3, 8)) == Reason{Wire::format}); // vehicle outside 0-2
        CHECK(reason(patched(vehicleLane + 24, 0, 8)) == (Reason{Wire::structure, Fault::payload}));
        CHECK(reason(patched(216 + 24, 0x7ff8000000000000ULL, 8)) == (Reason{Wire::structure, Fault::payload}));
        CHECK(reason(patched(216 + 2 * 192 + 24, std::bit_cast<Id>(0.), 8)) == (Reason{Wire::structure, Fault::payload}));
        CHECK(reason(patched(4, 2, 2)) == Reason{Wire::format}); // unknown version
        CHECK(reason(patched(6, 1)) == Reason{Wire::format});    // input kind on the telemetry stream
        CHECK(reason(patched(16, 2, 8)) == (Reason{Wire::structure, Fault::epoch}));
        CHECK(reason(patched(24, 0, 8)) == Reason{Wire::format}); // sequence sentinel
        CHECK(reason(patched(80, 1)) == Reason{Wire::binding});   // domain differs from the binding
        CHECK(reason(good, origin + limits.telemetry) == Reason{Wire::lease});
        CHECK(reason(good, origin - 1) == (Reason{Wire::structure, Fault::time})); // captured in the future
        std::vector<Byte> shorter(good.begin(), good.end() - 1), longer(good.begin(), good.end());
        longer.push_back(0);
        CHECK(reason(View(shorter)) == Reason{Wire::format} && reason(View(longer)) == Reason{Wire::format});
        auto other = lb;
        other.stream++;
        Reason w{};
        CHECK(!telemetry(good, other, origin, &w) && w == Reason{Wire::binding});
        other = lb;
        other.caps.provenance = Provenance::MEASURED;
        CHECK(!telemetry(good, other, origin, &w) && w == Reason{Wire::binding});
        CHECK(eligibility(require(telemetry(good, lb, origin)), other, origin) != Fault::none);
    }
}
R1_NOINLINE void denialRenewal(const DenialFixture& f) {
    [[maybe_unused]] const auto& s = f.s;
    [[maybe_unused]] const auto& lb = f.lb;
    [[maybe_unused]] const auto& a = f.a;
    [[maybe_unused]] Reason why{Wire::format};
    // 11. Duplicate, replayed and held telemetry renew nothing.
    {
        Replay replay(lb, s.cfg, s.solver);
        CHECK(replay.begin(origin, {}, a, require(encode(healthy(), lb))));
        const Ns lease = replay.deadline();
        CHECK(replay.step(origin + 1000, {}, {}) && replay.deadline() <= lease); // Hold never extends
        CHECK(!replay.step(origin + 2000, {}, require(encode(healthy(1, origin, origin), lb)))); // duplicate
        CHECK(!replay.deadline());
        Replay older(lb, s.cfg, s.solver);
        CHECK(older.begin(origin + 10, {}, require(encode(axes(1, origin + 10))), require(encode(healthy(1, origin + 10, origin + 10), lb))));
        CHECK(!older.step(origin + 20, {}, require(encode(healthy(2, origin + 5, origin + 5), lb))) && !older.deadline());
    }
}
void denial() {
    const auto f = std::make_unique<DenialFixture>();
    for (const auto& d : denials)
        denialState(*f, d);
    denialCombinations(*f);
    denialLanes(*f);
    denialRepresentable(*f);
    denialMalformed(*f);
    denialRenewal(*f);
}
// Vectors for tests/int01/vectors.py, which rebuilds every frame from schemas/RDB1.md alone.
void emit() {
    const auto b = binding(), lb = lifecycleBinding();
    auto line = [&](const char* name, const Telemetry& r, const Binding& with) {
        auto bytes = require(encode(r, with));
        auto back = require(telemetry(bytes, with, origin));
        std::cout << name << ' ' << unsigned(eligibility(back, with, origin)) << ' ' << unsigned(lifecycleDenial(back.frame))
                  << ' ' << (back == r) << ' ';
        for (auto x : bytes)
            std::cout << "0123456789abcdef"[x >> 4] << "0123456789abcdef"[x & 15];
        std::cout << '\n';
    };
    line("healthy", healthy(), lb);
    for (const auto& d : denials) {
        auto r = healthy();
        deny(r, d);
        line(d.name, r, lb);
    }
    auto all = healthy();
    for (const auto& d : denials)
        deny(all, d);
    line("combined", all, lb);
    auto r = samples();
    r.frame.fields[44][0].value = false;
    line("benchUnfocused", r, b);
    r = samples();
    r.frame.fields[0][0].quality = Quality::unverified;
    line("unverified", r, b);
    r = samples();
    r.frame.valid &= ~tel(2);
    line("invalid", r, b);
    r = samples();
    r.frame.present &= ~tel(2);
    r.frame.valid &= ~tel(2);
    r.frame.fields[1][0] = {};
    line("absent", r, b);
    r = samples();
    r.frame.fields[0][0].value = -0.;
    line("signedZero", r, b);
}
} // namespace
int main(int argc, char** argv) try {
#ifdef _MSC_VER
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
    if (argc != 2)
        return 2;
    std::string_view test = argv[1];
    if (test == "input")
        inputs();
    else if (test == "actions")
        actions();
    else if (test == "fields")
        fields();
    else if (test == "tiers")
        tiers();
    else if (test == "rates")
        rates();
    else if (test == "expiry")
        expiry();
    else if (test == "threads")
        threads();
    else if (test == "budget")
        budget();
    else if (test == "denial")
        denial();
    else if (test == "emit") {
        emit();
        return 0;
    } else
        return 2;
    std::cout << test << " PASS checks=" << checks << '\n';
    return 0;
} catch (const std::exception& e) {
    std::cerr << "check " << checks << " failed " << e.what() << '\n';
    return 1;
}
