#include "adapters/hardware/mock/mock.hpp"
#include "core/input/normalize.hpp"
#include "core/timing/timing.hpp"
#include "adapters/hardware/directinput/decode.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
using namespace rd;
namespace {
int checks = 0;
#define CHECK(e)                                                                                           \
    do {                                                                                                   \
        ++checks;                                                                                          \
        if (!(e))                                                                                          \
            throw std::runtime_error(std::string(#e) + " line " + std::to_string(__LINE__));               \
    } while (false)

DeviceCapabilities beginSession(MockHardwareBackend& b) {
    Devices devices;
    CHECK(b.enumerate(devices));
    CHECK(devices.size() == 1);
    CHECK(b.open(devices.front().identity.instance));
    CHECK(b.state() == State::opening);
    return devices.front();
}
void directInput() {
    DeviceCapabilities layout;
    auto add = [&](Kind kind, unsigned slot) {
        Object object;
        object.kind = kind;
        object.nativeOffset = 500;
        object.slot = slot;
        layout.objects.push_back(object);
    };
    add(Kind::axis, 5);
    add(Kind::axis, 7);
    add(Kind::button, 127);
    add(Kind::pov, 3);
    DIJOYSTATE2 state{};
    state.lX = 456;
    state.lRz = -42;
    state.rglSlider[1] = 789;
    state.rgbButtons[127] = 0x80;
    state.rgdwPOV[3] = 0xffff;
    Fields fields;
    CHECK(di::decode(layout, state, fields));
    CHECK(!fields.axes[0] && fields.axes[5] == -42 && fields.axes[7] == 789);
    CHECK(!fields.buttons[0] && fields.buttons[127] == true && fields.pov[3] == UINT32_MAX);
    state.rgbButtons[127] = 1;
    state.rgdwPOV[3] = 27000;
    CHECK(di::decode(layout, state, fields) && fields.buttons[127] == false && fields.pov[3] == 27000u);
    add(Kind::axis, 8);
    CHECK(!di::decode(layout, state, fields));
    // DEF-01 placeholder signature, using the T300 inventory shape: ranged axes 0/1/5/6, buttons, one POV.
    DeviceCapabilities t300;
    auto bind = [&](Kind kind, unsigned slot, std::optional<std::int32_t> low = {},
                    std::optional<std::int32_t> high = {}) {
        Object object;
        object.kind = kind;
        object.slot = slot;
        object.minimum = low;
        object.maximum = high;
        t300.objects.push_back(object);
    };
    DIJOYSTATE2 synthetic{};
    CHECK(!di::placeholder(t300, synthetic)); // no ranged axis, no decision
    for (unsigned slot : {0u, 1u, 5u, 6u})
        bind(Kind::axis, slot, 0, 65535);
    for (unsigned slot = 0; slot < 13; ++slot)
        bind(Kind::button, slot);
    bind(Kind::pov, 0);
    synthetic.lX = synthetic.lY = synthetic.lRz = synthetic.rglSlider[0] = 32767;
    synthetic.rgdwPOV[0] = 0xffffffff;
    synthetic.lZ = 12345; // unbound fields are ignored
    CHECK(di::placeholder(t300, synthetic));
    auto real = synthetic;
    real.lY = 32768; // ceiling midpoint is within the signature
    CHECK(di::placeholder(t300, real));
    real.lY = 65535; // released pedal observed on the T300
    CHECK(!di::placeholder(t300, real));
    real = synthetic;
    real.lX = 32774;
    CHECK(!di::placeholder(t300, real));
    real = synthetic;
    real.rgbButtons[12] = 0x80;
    CHECK(!di::placeholder(t300, real));
    real = synthetic;
    real.rgdwPOV[0] = 9000;
    CHECK(!di::placeholder(t300, real));
    bind(Kind::axis, 7); // an unranged bound axis does not change the decision
    CHECK(di::placeholder(t300, synthetic));
    bind(Kind::axis, 9, 0, 10); // out-of-format slot is never a placeholder
    CHECK(!di::placeholder(t300, synthetic));
    auto expect = [](HRESULT hr, Code code) {
        auto status = di::error(hr, "fixture");
        CHECK(status.code == code && status.hr == hr);
    };
    expect(DIERR_NOTACQUIRED, Code::notAcquired);
    expect(DIERR_INPUTLOST, Code::lost);
    expect(DIERR_OTHERAPPHASPRIO, Code::denied);
    expect(static_cast<HRESULT>(DIERR_UNPLUGGED), Code::disconnected);
    expect(DIERR_NOTFOUND, Code::unavailable);
    expect(DIERR_UNSUPPORTED, Code::unsupported);
    expect(E_PENDING, Code::pending);
    expect(E_FAIL, Code::api);
}
void calibration() {
    MockHardwareBackend b;
    auto d = beginSession(b);
    auto p = fixtureProfile(d);
    auto s = b.read();
    auto n = normalize(s, p);
    CHECK(n.status && n.steering == 0 && !n.steeringRad && n.brake == 0 && n.accelerator == 0);
    p.rotationRad = 12.;
    s.fields.axes[2] = -900;
    s.fields.axes[0] = 1000;
    n = normalize(s, p);
    CHECK(n.steering == -1 && n.steeringRad == -6 && n.accelerator == 1 && n.brake == 0);
    s.fields.axes[2] = 900;
    s.fields.axes[3] = 0;
    n = normalize(s, p);
    CHECK(n.steering == 1 && n.steeringRad == 6 && n.accelerator == 1 && n.brake == 1);
    s.fields.axes[2] = -400;
    CHECK(normalize(s, p).steering == -0.5);
    s.fields.axes[2] = 500;
    CHECK(normalize(s, p).steering == 0.5);
    p.steering.invert = true;
    CHECK(normalize(s, p).steering == -0.5);
    p.deadzone = 0.1;
    s.fields.axes[2] = 105;
    CHECK(normalize(s, p).steering == 0);
    s.fields.axes[2] = 2000;
    s.fields.axes[0] = -10;
    n = normalize(s, p);
    CHECK(n.saturated && n.steering == -1 && n.accelerator == 0);
    s.fields.axes[0].reset();
    n = normalize(s, p);
    CHECK(!n.status && !n.steering && !n.brake);
    auto reject = [&](auto change) {
        auto invalid = p;
        change(invalid);
        CHECK(!validate(invalid, &d));
    };
    reject([](auto& x) { x.brake.high = x.brake.low; });
    reject([](auto& x) { x.accelerator.high = -1; });
    reject([](auto& x) { x.centre = 900; });
    reject([](auto& x) { x.centre = -901; });
    reject([](auto& x) { x.centre = std::numeric_limits<double>::quiet_NaN(); });
    reject([](auto& x) { x.rotationRad = std::numeric_limits<double>::infinity(); });
    reject([](auto& x) { x.brake.low = -std::numeric_limits<double>::infinity(); });
    reject([](auto& x) { x.deadzone = 1; });
    reject([](auto& x) { x.version = 2; });
    reject([](auto& x) { x.validated = false; });
    reject([](auto& x) { x.accelerator = {}; });
    reject([](auto& x) { x.brake.slot = x.accelerator.slot; });
    reject([](auto& x) { x.steering.slot = 7; });
    reject([](auto& x) { x.left = 128; });
    reject([](auto& x) { x.right = x.left; });
}
void contracts() {
    MockHardwareBackend b(trace(false), false);
    auto d = beginSession(b);
    CHECK(!d.has(Kind::axis, 1) && !d.identity.vendor && d.mappingComplete);
    auto p = fixtureProfile(d);
    auto s = b.read();
    CHECK(valid(s) && s.fields.pov[0] == UINT32_MAX && !s.fields.pov[1]);
    auto n = normalize(s, p);
    CHECK(n.status && !n.clutch && n.left == false && !n.buttons[37]);
    CHECK(n.timestamp == s.timestamp && n.sequence == s.sequence);
    p.device.instance = "wrong";
    CHECK(!normalize(s, p).status && !validate(p, &d));
    p = fixtureProfile(d);
    p.device.fingerprint = "changed";
    CHECK(!normalize(s, p).status);
    auto reject = [&](auto mutate) {
        auto copy = s;
        mutate(copy);
        CHECK(!valid(copy));
    };
    reject([](auto& x) { x.status = {Code::invalidSample, "injected"}; });
    reject([](auto& x) { x.connection = State::disconnected; });
    reject([](auto& x) { x.sequence = 0; });
    reject([](auto& x) { x.timestamp = 0; });
    reject([](auto& x) { x.device = 0; });
    reject([](auto& x) { x.fields = {}; });
    reject([](auto& x) { x.fields.pov[0] = 36000; });
    for (int i = 0; i < 3; ++i) {
        auto frames = trace();
        if (i == 0)
            frames[1].advance = -1;
        if (i == 1)
            frames[1].repeatSequence = true;
        if (i == 2)
            frames[1].fields = {};
        MockHardwareBackend bad(std::move(frames));
        beginSession(bad);
        CHECK(valid(bad.read()));
        auto error = bad.read();
        CHECK(error.status.code == Code::invalidSample && !error.fields.axes[0] &&
              bad.state() == State::fault);
    }
}
void mock() {
    MockHardwareBackend a, b;
    Devices list;
    CHECK(a.enumerate(list) && list.size() == 1);
    CHECK(list[0].identity.instance == "fixture-1" && list[0].objects.size() == 8);
    CHECK(a.open("Scripted wheel").code == Code::unavailable);
    CHECK(a.open("").code == Code::configuration);
    CHECK(a.open("fixture-1"));
    auto p = fixtureProfile(beginSession(b));
    Tick last{};
    for (int i = 0; i < 128; ++i) {
        auto s = a.read(), t = b.read();
        CHECK(valid(s) && valid(t) && s.fields == t.fields && s.timestamp == t.timestamp &&
              s.sequence == t.sequence);
        CHECK(s.timestamp > last && s.sequence == static_cast<unsigned>(i + 1));
        if (i > 0)
            CHECK(s.timestamp - last == 1000000 + (i % 4) * 50000);
        last = s.timestamp;
        auto n = normalize(s, p);
        CHECK(n.status && n.left == (i == 10) && n.right == (i == 11) && n.buttons[0] == (i == 9));
        CHECK(s.fields.pov[0] == (i == 12 ? 9000u : UINT32_MAX));
        if (i >= 2 && i <= 62)
            CHECK(s.fields.axes[2] == -900 + (i - 2) * 30);
        if (i == 30)
            CHECK(n.clutch == 1 && *n.accelerator > 0 && *n.brake > 0);
        if (i == 52)
            CHECK(n.accelerator == 1);
        if (i == 102)
            CHECK(n.brake == 1);
        if (i >= 123)
            CHECK(s.fields.axes[2] == 100 + (i % 3) - 1);
    }
    CHECK(a.read().status.code == Code::end);
    CHECK(a.close() && a.state() == State::closed);
}
void lifecycle() {
    MockHardwareBackend b;
    Devices list;
    CHECK(b.state() == State::uninitialized && !b.open("fixture-1"));
    CHECK(b.read().status.code == Code::notAcquired);
    b.present = false;
    CHECK(b.enumerate(list) && list.empty() && b.state() == State::disconnected);
    CHECK(b.open("fixture-1").code == Code::unavailable);
    b.present = true;
    b.acquireError = Code::denied;
    CHECK(b.enumerate(list));
    CHECK(b.open("fixture-1").code == Code::denied && b.state() == State::fault);
    CHECK(!b.enumerate(list) && b.close() && b.releases == 1);
    b.acquireError = Code::ok;
    for (unsigned i = 0; i < 32; ++i) {
        beginSession(b);
        CHECK(!b.open("fixture-1") && !b.enumerate(list));
        CHECK(valid(b.read()) && b.state() == State::active);
        CHECK(b.close() && b.close() && b.releases == i + 2);
        CHECK(!valid(b.read()) && b.state() == State::closed);
    }
    auto frames = trace();
    frames[1].error = Code::disconnected;
    MockHardwareBackend drop(frames);
    beginSession(drop);
    auto first = drop.read();
    auto stale = drop.read();
    CHECK(drop.state() == State::disconnected && !valid(stale) && !stale.fields.axes[0]);
    CHECK(!valid(drop.read()) && drop.close() && drop.enumerate(list) && list.empty());
    drop.present = true;
    beginSession(drop);
    auto fresh = drop.read();
    CHECK(valid(fresh) && fresh.timestamp > first.timestamp && fresh.sequence > first.sequence &&
          fresh.fields != first.fields);
    for (Code code : {Code::lost, Code::pending, Code::api, Code::notAcquired, Code::invalidSample}) {
        frames[1].error = code;
        MockHardwareBackend test(frames);
        beginSession(test);
        CHECK(valid(test.read()));
        auto failure = test.read();
        CHECK(!valid(failure) && failure.status.code == code && !failure.fields.buttons[0]);
        if (code == Code::lost || code == Code::pending) {
            CHECK(test.state() == State::opening && valid(test.read()) && test.state() == State::active);
        } else
            CHECK(test.state() == State::fault && !valid(test.read()));
        CHECK(test.retries == (code == Code::lost ? 1u : 0u));
    }
    frames[0].error = frames[1].error = Code::lost;
    MockHardwareBackend lost(frames);
    beginSession(lost);
    CHECK(!valid(lost.read()) && !valid(lost.read()) && lost.retries == 1 && lost.state() == State::fault);
    MockHardwareBackend denied(frames);
    denied.retryError = Code::denied;
    beginSession(denied);
    CHECK(denied.read().status.code == Code::denied && denied.retries == 1 &&
          denied.state() == State::fault);
}
void timing() {
    auto t = now();
    CHECK(now() >= t && t > 0);
    CHECK(!statistics({}));
    auto single = statistics({9});
    CHECK(single && single->p99 == 9 && single->jitter == 0 && single->count == 1);
    auto known = statistics({4, 1, 3, 2});
    CHECK(known && known->mean == 2.5 && known->p50 == 2 && known->minimum == 1 && known->maximum == 4);
    CHECK(std::abs(known->jitter - std::sqrt(1.25)) < 1e-12);
    std::vector<Tick> v;
    for (int i = 100; i > 0; --i)
        v.push_back(i);
    auto percentiles = statistics(v);
    CHECK(percentiles && percentiles->p50 == 50 && percentiles->p95 == 95 && percentiles->p99 == 99);
    Observations obs;
    MockHardwareBackend b;
    beginSession(b);
    for (int i = 0; i < 4; ++i)
        obs.observe(b.read());
    CHECK(obs.changes == 2 && obs.duplicates == 1 && obs.changeIntervals == std::vector<Tick>{1150000});
    obs.observe({});
    obs.observe(b.read());
    CHECK(obs.failed == 1 && obs.changes == 2 && obs.duplicates == 1);
}
void persistence() {
    namespace fs = std::filesystem;
    auto dir = fs::path("profile-test-" + std::to_string(now()));
    CHECK(fs::create_directory(dir));
    auto path = dir / "example.rdp1";
    MockHardwareBackend b;
    auto p = fixtureProfile(beginSession(b));
    p.device.productName = "test \"quoted\" wheel";
    CalibrationProfile q;
    CHECK(saveProfile(path, p) && loadProfile(path, q) && q == p);
    auto original = p;
    p.rotationRad = 12.12345678912345;
    CHECK(saveProfile(path, p) && loadProfile(path, q) && q == p);
    const auto backup = dir / "example.rdp1.bak";
    CHECK(loadProfile(backup, q) && q == original);
    CHECK(!saveProfile(path, p));
    p.version = 2;
    CHECK(!saveProfile(dir / "bad.rdp1", p) && !fs::exists(dir / "bad.rdp1"));
    std::ofstream(path, std::ios::app) << "unknown 1\n";
    CHECK(!loadProfile(path, q) && !q.validated);
    fs::remove(path);
    fs::remove(backup);
    fs::remove(dir);
}
} // namespace
int main(int argc, char** argv) try {
    if (argc != 2)
        return 2;
    std::string_view group = argv[1];
    if (group == "calibration")
        calibration();
    else if (group == "contracts")
        contracts();
    else if (group == "directinput")
        directInput();
    else if (group == "mock")
        mock();
    else if (group == "lifecycle")
        lifecycle();
    else if (group == "timing")
        timing();
    else if (group == "persistence")
        persistence();
    else
        return 2;
    std::cout << group << " passed " << checks << " checks\n" << std::flush;
    return checks ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
