#include "adapters/hardware/directinput/device.hpp"
#include "adapters/hardware/mock/mock.hpp"
#include "apps/wheel_probe/report.hpp"
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace rd {
int testProbe(int, char**, std::unique_ptr<IHardwareBackend>);
}
using namespace rd;
namespace {
int checks{};
#define CHECK(x) do { ++checks; if (!(x)) throw std::runtime_error(std::string(#x) + " at " + \
    std::to_string(__LINE__)); } while (false)
struct Script final : di::InputDevice {
    DeviceCapabilities layout;
    DIJOYSTATE2 value{};
    HRESULT acquireHr = S_OK, pollHr = S_FALSE, stateHr = DI_OK, attachedHr = S_OK, releaseHr = S_OK;
    unsigned acquires{}, releases{}, disposals{}, prepared{}, reads{};
    bool changed{}, denied{}, guided{};
    Script() {
        layout.identity = {Backend::directInput, 1103, 46702, "script", "synthetic", {}};
        layout.axes = 4;
        layout.buttons = 13;
        layout.hats = 1;
        layout.countsValid = layout.objectsValid = true;
        for (unsigned i : {0u,1u,5u,6u})
            layout.objects.push_back({Kind::axis, i, "axis", {}, {}, i, 0, 65535, false});
        for (unsigned i = 0; i < 13; ++i)
            layout.objects.push_back({Kind::button, i+10, "button", {}, {}, i, {}, {}, false});
        layout.objects.push_back({Kind::pov, 30, "pov", {}, {}, 0, {}, {}, false});
        fingerprint(layout);
        midpoint();
    }
    void midpoint() {
        value = {};
        value.lX = value.lY = value.lRz = value.rglSlider[0] = 32767;
        value.rgdwPOV[0] = UINT32_MAX;
    }
    Status inventory(Devices& out) override {
        out.push_back(layout);
        return {};
    }
    Status prepare(const DeviceCapabilities&, DeviceCapabilities& d) override {
        ++prepared;
        d = layout;
        if (changed)
            d.identity.instance = "other";
        return {};
    }
    Status cooperate() override { return denied ? Status{Code::denied, "fake"} : Status{}; }
    HRESULT acquire() override {
        ++acquires;
        reads = 0;
        return acquireHr;
    }
    HRESULT attached() override { return attachedHr; }
    Status pump() override { return {}; }
    HRESULT poll() override { return pollHr; }
    HRESULT state(DIJOYSTATE2& data) override {
        ++reads;
        if (guided) {
            value.lY = value.lRz = value.rglSlider[0] = 65535;
            value.lX = 32768;
            // First centre attempt moves continuously, then repeat with a stable pose.
            switch (acquires) {
            case 1: value.lX = 10000 + static_cast<LONG>(reads) * 500; break;
            case 3: value.lX = 1000; break;
            case 4: value.lX = 64000; break;
            case 6: value.lRz = 0; break;
            case 8: value.lY = 0; break;
            case 10: value.rglSlider[0] = 0; break;
            }
        }
        data = value;
        return stateHr;
    }
    HRESULT unacquire() noexcept override { ++releases; return releaseHr; }
    Status dispose() noexcept override { ++disposals; return {}; }
};
struct Rig {
    Script* io = new Script;
    std::unique_ptr<IHardwareBackend> session = di::makeBackend(std::unique_ptr<Script>(io));
    Status open() {
        Devices list;
        CHECK(session->enumerate(list) && list.size() == 1);
        return session->open("script");
    }
};
void adapter() {
    Rig r;
    CHECK(r.open());
    auto& b = *r.session;
    auto& io = *r.io;
    auto pending = b.read();
    CHECK(!valid(pending) && pending.status.code == Code::pending && pending.fields == Fields{});
    io.value.lY = 65535;
    auto first = b.read();
    CHECK(valid(first) && first.sequence == 1 && first.fields.axes[1] == 65535);
    io.midpoint();
    for (unsigned i = 0; i < 600; ++i) {
        auto same = b.read();
        CHECK(valid(same) && same.fields.axes[0] == 32767);
    }
    io.pollHr = DIERR_INPUTLOST;
    io.acquireHr = S_FALSE;
    auto lost = b.read();
    CHECK(lost.primary && lost.primary->hr == DIERR_INPUTLOST && lost.recovery &&
          lost.recovery->hr == S_FALSE && lost.fields == Fields{} && io.acquires == 2);
    io.pollHr = S_OK;
    CHECK(b.read().status.code == Code::pending);
    io.value.rgbButtons[0] = 0x80;
    CHECK(valid(b.read()));
    io.stateHr = DIERR_INPUTLOST;
    io.acquireHr = static_cast<HRESULT>(DIERR_UNPLUGGED);
    auto failure = b.read();
    CHECK(failure.primary && failure.primary->hr == DIERR_INPUTLOST && failure.recovery &&
          failure.recovery->hr == io.acquireHr && failure.connection == State::disconnected &&
          failure.fields == Fields{} && !failure.timestamp && !failure.sequence);
    Row row;
    row.raw = failure;
    std::ostringstream log;
    report(log,io.layout,{row},{},{},nullptr);
    CHECK(log.str().find("\"primary\":{\"code\":\"input_lost\",\"operation\":\"GetDeviceState\"") != std::string::npos);
    CHECK(log.str().find("\"recovery\":{\"code\":\"disconnected\",\"operation\":\"Acquire\"") != std::string::npos);
    CHECK(b.close() && b.close() && io.disposals == 1 && io.releases == 1);
    io.stateHr = io.acquireHr = S_OK;
    io.midpoint();
    CHECK(r.open());
    for (int i = 0; i < 500; ++i)
        CHECK(b.read().status.code == Code::pending);
    auto timeout = b.read();
    CHECK(timeout.status.code == Code::initializationTimeout && b.state() == State::fault &&
          timeout.fields == Fields{} && io.reads == 501 && !valid(b.read()));
    CHECK(b.close() && r.open());
    io.value.lX = 70000;
    CHECK(b.read().status.code == Code::invalidSample);
    CHECK(b.close() && r.open());
    io.pollHr = DIERR_INPUTLOST;
    io.attachedHr = DI_NOTATTACHED;
    auto unplug = b.read();
    CHECK(unplug.status.code == Code::disconnected && !unplug.recovery && unplug.primary->hr == DIERR_INPUTLOST);
    io.releaseHr = E_FAIL;
    CHECK(b.close().hr == E_FAIL && io.disposals == 4);
    for (int i = 0; i < 4; ++i) {
        Rig f;
        if (i == 0) f.io->changed = true;
        if (i == 1) f.io->denied = true;
        if (i == 2) f.io->acquireHr = DIERR_OTHERAPPHASPRIO;
        if (i == 3) f.io->layout.objects.front().minimum.reset();
        CHECK(!f.open() && f.session->close() && f.io->releases == 0 && f.io->disposals == 1);
    }
    Rig stall;
    stall.io->stateHr = E_PENDING;
    CHECK(stall.open());
    for (int i = 0; i < 501; ++i)
        CHECK(!valid(stall.session->read()));
    CHECK(stall.session->state() == State::fault);
}
void poses() {
    std::vector<std::optional<int>> v(25,32768);
    Range r{0,65535};
    v[0] = 64000;
    v[1].reset();
    v[2] = 32769;
    auto p = reduce(v,r,20);
    CHECK(p.status && p.outliers == 1 && p.accepted == 23 && p.median == 32768 && p.missing == 1);
    CHECK(p.fraction == 0.92 && p.spreadFraction > 0);
    CHECK(!reduce(v,r,24).status && !reduce(v,{},5).status);
    v[0] = 65536;
    CHECK(!reduce(v,r,5).status);
    for (int i = 0; i < 25; ++i)
        v[i] = i * 200;
    CHECK(!reduce(v,r,20).status);
    v.assign(25,65535);
    for (int i = 0; i < 6; ++i)
        v[i] = 0;
    CHECK(!reduce(v,r,5).status);
    MockHardwareBackend b;
    Devices ds;
    CHECK(b.enumerate(ds));
    auto d = ds[0];
    auto fixture = fixtureProfile(d);
    for (auto axis : {&CalibrationProfile::steering,&CalibrationProfile::accelerator,
                      &CalibrationProfile::brake,&CalibrationProfile::clutch}) {
        auto q = fixture;
        (q.*axis).low -= 1;
        CHECK(!validate(q,&d));
        q = fixture;
        (q.*axis).high = (q.*axis).low + 5;
        CHECK(!validate(q,&d));
    }
    auto q = fixture;
    q.centre = 181;
    CHECK(!validate(q,&d));
    q.centre = -180;
    CHECK(validate(q,&d));
    CHECK(migrate(q,d) && q.version == 2 && q.provenance == "migrated-v1" && q.quality == Quality{});
    CHECK(q.brake == fixture.brake && q.clutch == fixture.clutch);
    q.ranges[0].maximum = 1001;
    CHECK(!validate(q,&d));
    d.objects.front().minimum.reset();
    CHECK(!validate(fixture,&d));
}
void guided() {
    namespace fs = std::filesystem;
    auto dir = fs::path("guided-" + std::to_string(now()));
    CHECK(fs::create_directory(dir));
    auto path = dir / "test.rdp2";
    auto simulate = [&](std::string answers, const fs::path& dest) {
        Rig rig;
        rig.io->guided = true;
        std::vector<std::string> params{"probe","--calibrate","--supervised","--device","script",
            "--profile",dest.string(),"--steer","0","--gas","5","--brake","1","--clutch","6",
            "--left","0","--right","1","--window-ms","100","--degrees","1080"};
        std::vector<char*> args;
        for (auto& arg : params)
            args.push_back(arg.data());
        std::istringstream input(answers);
        auto old = std::cin.rdbuf(input.rdbuf());
        try {
            const auto result = testProbe(static_cast<int>(args.size()), args.data(), std::move(rig.session));
            std::cin.rdbuf(old);
            return result == 0;
        } catch (const std::runtime_error& e) {
            std::cin.rdbuf(old);
            if (std::string_view(e.what()) == "cancelled")
                return false;
            throw;
        }
    };
    CHECK(simulate(std::string(11, '\n'),path));
    CalibrationProfile p, check;
    Script device;
    CHECK(loadProfile(path,p) && validate(p,&device.layout));
    CHECK(p.quality.poses == 9 && p.quality.minAccepted >= 20 && p.centre == 32768 &&
          p.steering.low == 1000 && p.steering.high == 64000 && p.clutch.invert &&
          p.brake.invert && p.accelerator.invert && p.deadzone == 0 && p.left == 0 && p.right == 1);
    auto pending = dir / "cancelled.rdp2";
    CHECK(!simulate("\nq\n",pending) && !fs::exists(pending) && loadProfile(path,check) && check == p);
    CHECK(!simulate(std::string(10,'\n')+"q\n",pending) && !fs::exists(pending));
    CHECK(!saveProfile(path,p,&device.layout) && loadProfile(path,check) && check == p);
    auto candidate = p;
    candidate.accelerator.high = 50;
    CHECK(!saveProfile(pending,candidate,&device.layout) && !fs::exists(pending) && loadProfile(path,check) && check == p);
    std::atomic_bool cancelled = true;
    CHECK(!saveProfile(pending,p,&device.layout,&cancelled) && !fs::exists(pending) && !fs::exists(path.string()+".bak"));
    candidate = p;
    candidate.quality.minFraction = 0.1;
    CHECK(!validate(candidate,&device.layout));
    CHECK(fs::remove(path) && fs::remove(dir));
}
void events() {
    MockHardwareBackend backend;
    Devices ds;
    CHECK(backend.enumerate(ds) && backend.open("fixture-1"));
    auto s = backend.read();
    EventStream events(1,2,5000000);
    s.fields.buttons[1] = true;
    auto e = events.observe(s);
    CHECK(e.baseline && e.buttons.none() && e.pov.none());
    auto advance = [&] {
        ++s.sequence;
        s.timestamp += 1000000;
        return events.observe(s);
    };
    for (int i = 0; i < 20; ++i) {
        s.fields.buttons[1] = (i % 2 != 0);
        s.fields.buttons[2] = (i % 2 == 0);
        s.fields.buttons[0] = (i % 2 == 0);
        s.fields.axes[0] = i;
        e = advance();
        CHECK(e.buttons[1] && e.buttons[2] && !e.buttons[0] && e.first == 1u + 2u * unsigned(i));
        CHECK(events.observe(s).buttons.none());
    }
    s.fields.buttons[0] = true;
    for (int i = 0; i < 5; ++i)
        CHECK(advance().buttons.none());
    s.fields.pov[0] = 4500u;
    e = advance();
    CHECK(e.buttons[0] && e.pov[0] && e.first == 41);
    s.fields.pov[0] = 9000u;
    CHECK(advance().pov[0]);
    s.fields.pov[0] = UINT32_MAX;
    CHECK(advance().pov[0]);
    auto invalid = s;
    invalid.connection = State::disconnected;
    CHECK(events.observe(invalid).buttons.none());
    s.fields.buttons[0] = false;
    s.fields.buttons[1] = false;
    e = advance();
    CHECK(e.baseline && e.buttons.none());
    s.fields.buttons[1] = true;
    CHECK(advance().first == 45);
    events.invalidate();
    CHECK(advance().baseline);
}
void scheduler() {
    for (auto hz : {250u,500u,1000u}) {
        const Tick period = 1000000000LL/hz, epoch = 500;
        Schedule grid(epoch,hz,1000);
        CHECK(grid.remaining() == hz && !grid.claim(epoch - 1));
        auto slot = grid.claim(epoch + 2 * period + 30);
        CHECK(slot && slot->skipped == 2 && slot->target == epoch && slot->due == epoch + 2 * period);
        CHECK(!Schedule::missed(*slot,slot->deadline));
        CHECK(Schedule::missed(*slot,slot->deadline + 1));
        CHECK(grid.next() == epoch + 3 * period && grid.remaining() == hz - 3);
        CHECK(!grid.claim(grid.end()) && grid.remaining() == hz - 3);
    }
    Schedule partial(0,250,5);
    CHECK(partial.remaining() == 2);
    CHECK(partial.claim(0) && partial.claim(4000000) && partial.remaining() == 0);
    CHECK(!partial.claim(5000000));
    Schedule tail(0,250,5);
    CHECK(tail.claim(0) && !tail.claim(5000000) && tail.remaining() == 1);
    RunStats stats;
    stats.reason = "interrupted";
    stats.remaining = 9;
    stats.interrupted = true;
    Row row;
    row.slot = Slot{0,20,30,2};
    row.pollStart = row.readBegin = 22;
    row.deadlineMiss = true;
    std::ostringstream out;
    report(out,{}, {row},{},stats,nullptr);
    CHECK(out.str().find("\"missed_deadlines\":1,\"skipped_slots\":2,\"unpolled_tail\":9") != std::string::npos);
    CHECK(out.str().find("\"termination\":\"interrupted\"") != std::string::npos);
    CHECK(out.str().find("\"late_ns\":22") != std::string::npos);
}
} // namespace
int main(int argc, char** argv) try {
    if (argc != 2)
        return 2;
    std::string_view group = argv[1];
    if (group == "adapter") adapter();
    if (group == "poses") poses();
    if (group == "guided") guided();
    if (group == "events") events();
    if (group == "scheduler") scheduler();
    std::cout << group << " passed " << checks << " checks\n";
    return checks ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
