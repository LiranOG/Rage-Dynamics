#include "core/safety/supervisor.hpp"
#include <cmath>
#include <tuple>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <string>
using namespace rd::safety;
namespace {
int checks{};
#define CHECK(x) do { ++checks; if (!(x)) throw std::runtime_error(std::string(#x) + " at " + \
    std::to_string(__LINE__)); } while (false)
constexpr Ns ms = 1000000;
struct ManualClock final : Clock {
    Ns t = 100 * ms;
    Ns timeNs() const noexcept override { return t; }
};
struct Rig {
    ManualClock clock;
    Supervisor sup{clock};
    std::uint64_t seq{};
    Signals good() const { return {clock.t, true, true, true, true, true, false, false}; }
    TorqueCommand cmd(double nm = 1.) { return {1, ++seq, clock.t, 25 * ms, nm, true}; }
    double value() const { return sup.output().value(); }
    void active() {
        CHECK(sup.arm(good()));
        clock.t += 10 * ms;
        CHECK(sup.submit(cmd(), good()) && value() == 1.);
    }
    void latched(Fault expected) {
        CHECK(sup.mode() == Mode::fault && sup.fault() == expected && value() == 0);
        CHECK(!sup.tick(good()) && !sup.submit(cmd(),good()) && !sup.arm(good()) && value() == 0);
    }
};
void limits() {
    Rig r;
    CHECK(r.value() == 0 && r.sup.mode() == Mode::idle && !r.sup.submit(r.cmd(), r.good()));
    CHECK(r.sup.arm(r.good()) && !r.sup.arm(r.good()));
    CHECK(r.sup.submit(r.cmd(100.),r.good()) && r.value() == 0);
    for (auto [delay, target, expected] : {
        std::tuple{5,9.,.5}, {10,9.,1.}, {1,-9.,.9}, {19,-9.,-1.}, {10,-9.,-1.}, {1,9.,-.9}}) {
        r.clock.t += Ns(delay)*ms;
        CHECK(r.sup.submit(r.cmd(target),r.good()) && std::abs(r.value()-expected) < 1e-12);
        std::cout << "t_ns=" << r.clock.t << " requested_Nm=" << target << " mock_Nm=" << r.value() << '\n';
    }
    r.sup.shutdown();
    CHECK(r.value() == 0 && r.sup.mode() == Mode::shutdown);
    CHECK(!r.sup.submit(r.cmd(),r.good()) && !r.sup.arm(r.good()) && !r.sup.rearm(r.good()));
    r.sup.emergencyStop();
    CHECK(r.sup.mode() == Mode::shutdown);
}
void faults() {
    for (auto why : {Fault::emergency, Fault::disconnected, Fault::paused, Fault::focus, Fault::ownership,
                     Fault::input, Fault::telemetry, Fault::backend}) {
        Rig r;
        r.active();
        auto s = r.good();
        switch (why) {
        case Fault::emergency: s.emergency = true; s.connected = false; break;
        case Fault::disconnected: s.connected = false; break;
        case Fault::paused: s.paused = true; break;
        case Fault::focus: s.focused = false; break;
        case Fault::ownership: s.owner = false; break;
        case Fault::input: s.inputValid = false; break;
        case Fault::telemetry: s.telemetryValid = false; break;
        case Fault::backend: r.sup.simulateFailure(true); break;
        default: throw std::runtime_error("unexpected case");
        }
        CHECK(!r.sup.submit(r.cmd(-1),s));
        CHECK(!r.sup.rearm(s));
        r.latched(why);
        r.sup.simulateFailure(false);
        CHECK(r.sup.rearm(r.good()) && r.value() == 0);
        r.clock.t += ms;
        CHECK(r.sup.submit(r.cmd(-1),r.good()) && r.value() < 0);
        r.sup.emergencyStop();
        r.latched(Fault::emergency);
        std::cout << "fault " << int(why) << " zero, latched, explicit re-arm verified\n";
    }
    for (double value : {std::numeric_limits<double>::infinity(),-std::numeric_limits<double>::infinity(),
                         std::numeric_limits<double>::quiet_NaN()}) {
        Rig r;
        r.active();
        CHECK(!r.sup.submit(r.cmd(value),r.good()));
        r.latched(Fault::invalidCommand);
    }
    Rig r;
    CHECK(!r.sup.arm({}));
    r.latched(Fault::disconnected);
}
void lifetime() {
    for (int i = 0; i < 9; ++i) {
        Rig r;
        r.active();
        auto c = r.cmd();
        switch (i) {
        case 0: c.valid = false; break;
        case 1: c.version = 2; break;
        case 2: --c.sequence; break;
        case 3: ++c.issued; break;
        case 4: c.issued -= 50*ms; break;
        case 5: c.lifetime = 0; break;
        case 6: ++c.lifetime; break;
        case 7: c.lifetime = ms; r.clock.t += ms; break;
        case 8: c.issued = UINT64_MAX; break;
        }
        CHECK(!r.sup.submit(c,r.good()));
        r.latched(Fault::invalidCommand);
    }
    for (bool refresh : {false,true}) {
        Rig r;
        r.active();
        auto shortLived = r.cmd();
        shortLived.lifetime = 2 * ms;
        CHECK(r.sup.submit(shortLived, r.good()));
        r.clock.t += 2*ms - 1;
        CHECK(r.sup.tick(r.good()) && r.value() == 1.);
        ++r.clock.t;
        CHECK(!(refresh ? r.sup.submit(r.cmd(),r.good()) : r.sup.tick(r.good())));
        r.latched(Fault::expired);
        Rig w;
        w.active();
        w.clock.t += Supervisor::watchdogNs;
        CHECK(!(refresh ? w.sup.submit(w.cmd(),w.good()) : w.sup.tick(w.good())));
        w.latched(Fault::watchdog);
    }
    Rig stale;
    stale.active();
    auto s = stale.good();
    stale.clock.t += 15*ms;
    CHECK(stale.sup.submit(stale.cmd(),s));
    stale.clock.t += 15*ms;
    CHECK(!stale.sup.tick(s));
    stale.latched(Fault::telemetry);
    Rig future;
    future.active();
    s = future.good();
    ++s.telemetryTime;
    CHECK(!future.sup.tick(s));
    future.latched(Fault::telemetry);
    Rig backward;
    backward.active();
    --backward.clock.t;
    CHECK(!backward.sup.tick(backward.good()));
    backward.latched(Fault::clock);
    Rig idle;
    CHECK(idle.sup.arm(idle.good()));
    idle.clock.t += 20*ms;
    CHECK(!idle.sup.tick(idle.good()));
    idle.latched(Fault::watchdog);
}
void stress() {
    Rig r;
    CHECK(r.sup.arm(r.good()));
    unsigned seed = 1729;
    for (int i = 1; i <= 100000; ++i) {
        seed = seed * 1664525u + 1013904223u;
        const Ns dt = 1 + seed % (19*ms);
        const auto previous = r.value();
        r.clock.t += dt;
        CHECK(r.sup.submit(r.cmd(double(seed%10000)/100.-50.),r.good()));
        CHECK(std::abs(r.value()-previous) <= 100.*double(dt)/1e9 + 1e-12 && std::abs(r.value()) <= 1);
        if (i%100 == 0) {
            r.sup.emergencyStop();
            CHECK(r.value() == 0 && r.sup.rearm(r.good()));
        }
    }
    r.sup.shutdown();
    CHECK(r.value() == 0);
}
} // namespace
int main(int argc, char** argv) try {
    if (argc != 2)
        return 2;
    std::string_view group = argv[1];
    if (group == "limits") limits();
    if (group == "faults") faults();
    if (group == "lifetime") lifetime();
    if (group == "stress") stress();
    std::cout << group << " passed " << checks << " checks\n";
    return checks ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
