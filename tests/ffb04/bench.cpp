// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 LiranOG
#include "core/hardware/bench.hpp"
#include "core/ffb/output.hpp"
#include "apps/ffb_bench/route.hpp"
// INT-01A-R2-FIX (AUD-INH-02): RD_PRIVATE_BENCH_JOURNAL=1, the default and the CMake option default, also compiles the
// private diagnostic file journal and its durable-file assertions. A public projection without
// apps/ffb_bench/journal.hpp builds with 0, and ffb04_journal then reports file-journal=0.
#ifndef RD_PRIVATE_BENCH_JOURNAL
#define RD_PRIVATE_BENCH_JOURNAL 1
#endif
#if RD_PRIVATE_BENCH_JOURNAL
#include "apps/ffb_bench/journal.hpp"
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif
#endif
#include <algorithm>
#include <barrier>
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
using namespace rd::bench;
using rd::Code;
using rd::Tick;
using namespace rd::ffb::offline;
using rd::ffb::Ns;
using rd::ffb::second;
unsigned checks{};
#define REQUIRE(x) do { ++checks; if (!(x)) throw std::runtime_error(#x); } while (false)
constexpr Identity expected{{1}, {2}, {3}, 0x00010002u};
constexpr Grant permit{expected, 7, Scope::ownership, 10, 200};
constexpr Descriptor info{{5}, 0x201, 0x341, 0x101};
Snapshot fixture() {
    Snapshot s;
    s.flags = 0x101;
    s.device = expected;
    s.sampleUs = 123;
    s.resolutionUs = 10;
    s.axes = s.reportedAxes = 1;
    s.axis[0] = {2, 1, 3, 4};
    s.effects = 1;
    s.effect[0] = info;
    return s;
}
void decode() {
    const char* args[] = {"bench", "--dry-run"};
    REQUIRE(route(1, nullptr) == Route::help && route(2, args) == Route::dry);
    args[1] = "--t0";
    REQUIRE(route(2, args) == Route::checkpoint && route(3, args) == Route::deny);
    args[1] = "--t1";
    REQUIRE(route(2, args) == Route::deny && route(0, nullptr) == Route::deny);
    args[1] = "--help";
    REQUIRE(route(2, args) == Route::help);
    auto s = fixture();
    REQUIRE(s.inspect() == Evidence::declared && s.timing() == Evidence::declared);
    REQUIRE(info.family() == 1 && !info.unknownParameters() && s.axis[0].actuator());
    s.flags |= 0x80000000;
    s.effect[0].dynamic |= 0x40000000;
    s.resolutionUs = 0;
    REQUIRE(s.timing() == Evidence::unknown && s.unknownFlags() == 0x80000000);
    REQUIRE(s.effect[0].unknownParameters() == 0x40000000 && s.inspect() == Evidence::declared);
    s.effect[1] = s.effect[0];
    ++s.effects;
    REQUIRE(s.inspect() == Evidence::error);
    s.effects = 0;
    REQUIRE(!append(s, info, info, false) && !append(s, info, {}, true));
    REQUIRE(append(s, info, info, true) && !append(s, info, info, true));
    REQUIRE(!append(s, {}, {}, true));
    s.effects = 65;
    REQUIRE(!append(s, info, info, true) && s.inspect() == Evidence::error);
    s = fixture();
    s.flags = 1;
    REQUIRE(s.inspect() == Evidence::error);
    s.effects = s.axis[0].flags = 0;
    REQUIRE(s.inspect() == Evidence::unsupported);
    s.flags |= 0x100;
    REQUIRE(s.inspect() == Evidence::unknown);
    // T0-R1: bit 0x4 was removed from this list. The vendor documents it as "data comes from a user-mode device
    // interface such as HID", an information bit. The three exclusions that remain are unchanged.
    for (Word bad : {0x10000u, 0x20000u, 0x40000u}) {
        s = fixture();
        s.flags |= bad;
        REQUIRE(s.inspect() == Evidence::error);
    }
    s = fixture();
    s.flags |= 4u;
    REQUIRE(s.inspect() == Evidence::declared && s.userModePath() && !s.rejections());
    s = fixture();
    s.axes = s.reportedAxes = 2;
    s.axis[1] = s.axis[0];
    REQUIRE(s.inspect() == Evidence::error);
    s.axes = 33;
    REQUIRE(s.inspect() == Evidence::error);
    s = fixture();
    s.version = 0;
    REQUIRE(s.inspect() == Evidence::error);
    auto partial = expected;
    partial.driver = partial.product = {};
    REQUIRE(partial.selects(expected) && !partial.valid());
    auto wrong = expected;
    ++wrong.vidPid;
    REQUIRE(!partial.selects(wrong));
    Selection pick;
    auto other = expected;
    other.instance[1] = 1;
    REQUIRE(!pick.unique() && pick.visit(expected, other, true) && !pick.unique());
    REQUIRE(pick.visit(expected, expected, true) && pick.unique());
    REQUIRE(!pick.visit(expected, expected, true) && !pick.unique());
    pick = {};
    other = expected;
    other.product[2] = 9;
    REQUIRE(!pick.visit(expected, other, true));
    pick = {};
    REQUIRE(!pick.visit(expected, expected, false));
    pick = {};
    for (unsigned i = 0; i < 64; ++i) REQUIRE(pick.visit(expected, {}, true));
    REQUIRE(!pick.visit(expected, expected, true));
}

struct Fake final : Ownership {
    Snapshot snapshot = fixture();
    Tick t{10};
    std::optional<Step> error{}, late{};
    bool stale{}, foreign{}, contended{}, restoreFailed{}, backwards{}, dropped{}, disconnect{};
    Word stateBits{3}, gain{100}, center{1}, leftover{};
    bool negativeHr{}, future{};
    Cycle* cancellation{};
    unsigned attaches{};
    Tick now() const noexcept override { return t; }
    Code emit(Step s, Journal& j) noexcept {
        const Tick prior = t++;
        if (late == s) t = permit.until;
        if (backwards && s == Step::gain) t = prior - 1;
        Code code = s == error ? Code::api : Code::ok;
        if (s == Step::acquire && contended) code = Code::denied;
        if (s == Step::attached && ++attaches == 2 && disconnect) code = Code::disconnected;
        if (s == Step::dispose && restoreFailed) code = Code::api;
        if (s == Step::gain && cancellation) cancellation->cancel();
        Call call{s, code, code == Code::ok && !(s == Step::gain && negativeHr) ? 0 : -17, prior, t};
        if (s == Step::dispose && leftover) call.deviceRefs = call.factoryRefs = leftover;
        if (!j.add(call)) return Code::api;
        return code;
    }
    Code survey(const Identity&, Snapshot& s, Journal& j) noexcept override {
        for (auto step : {Step::init, Step::enumerate, Step::open, Step::identity, Step::caps,
                          Step::objects, Step::descriptors, Step::detail})
            if (emit(step, j) != Code::ok) return Code::api;
        s = snapshot;
        if (dropped) j.dropped = true;
        return emit(Step::select, j);
    }
    Code attached(const Identity&, Journal& j) noexcept override { return emit(Step::attached, j); }
    Code acquireOnce(Journal& j) noexcept override {
        for (auto step : {Step::window, Step::format, Step::cooperate})
            if (emit(step, j) != Code::ok) return Code::api;
        return emit(Step::acquire, j);
    }
    Code read(Step s, Epoch e, Reading& v, Journal& j) noexcept override {
        v = {s == Step::gain ? gain : s == Step::center ? center : stateBits,
             e + foreign, stale ? 1 : future ? t+2 : t};
        return emit(s, j);
    }
    Code stopAll(Journal& j) noexcept override { return emit(Step::stop, j); }
    Code relinquish(Journal& j) noexcept override { return emit(Step::relinquish, j); }
    Code dispose(Journal& j) noexcept override { return emit(Step::dispose, j); }
};
unsigned hits(const Journal& j, Step s) {
    return static_cast<unsigned>(std::count_if(j.entries.begin(), j.entries.begin()+j.count,
        [s](const Call& c){ return c.step == s; }));
}
void lifecycle() {
    const auto prior = fixture();
    constexpr std::array order{Step::init, Step::enumerate, Step::open, Step::identity, Step::caps,
        Step::objects, Step::descriptors, Step::detail, Step::select, Step::attached, Step::window,
        Step::format, Step::cooperate, Step::acquire, Step::gain, Step::center, Step::before,
        Step::attached, Step::stop, Step::after, Step::relinquish, Step::dispose};
    for (bool query : {false, true}) {
        Fake io;
        Cycle run(7);
        REQUIRE(run.phase() == rd::bench::Phase::idle);
        auto g = permit;
        if (query) {
            g.scope = Scope::query;
            g.bound.product = g.bound.driver = {};
        }
        REQUIRE(query ? run.query(io, g) : run.own(io, g, prior));
        const auto& r = run.result();
        REQUIRE(run.phase() == rd::bench::Phase::released && r.disposed && !r.firstFault);
        REQUIRE(r.stopAccepted == !query && r.stopRequested == !query && r.unacquired == !query);
        REQUIRE(r.log.count == (query ? 11u : order.size()));
        for (unsigned i = 0; i < r.log.count; ++i)
            REQUIRE(r.log.entries[i].step == (query && i == 10 ? Step::dispose : order[i]));
        REQUIRE(!run.own(io, permit, prior) && run.phase() == rd::bench::Phase::faulted);
        REQUIRE(hits(r.log, Step::dispose) == 1 && hits(r.log, Step::acquire) == unsigned(!query));
    }
    for (auto step : order) {
        Fake io;
        io.error = step;
        Cycle run(7);
        REQUIRE(!run.own(io, permit, prior));
        const auto& r = run.result();
        REQUIRE(run.phase() == rd::bench::Phase::faulted && r.firstFault == step);
        REQUIRE(hits(r.log, Step::dispose) == 1 && r.disposed == (step != Step::dispose));
        REQUIRE(hits(r.log, Step::relinquish) == unsigned(r.stopRequested));
        REQUIRE(hits(r.log, Step::acquire) <= 1 && hits(r.log, Step::stop) <= 1);
        REQUIRE(!run.own(io, permit, prior));
        REQUIRE(std::any_of(r.log.entries.begin(), r.log.entries.end(),
                            [step](const Call& c){ return c.step == step && c.hr == -17; }));
        if (step == Step::stop) REQUIRE(!r.stopAccepted && r.unacquired);
        if (step == Step::relinquish) REQUIRE(r.stopAccepted && !r.unacquired);
    }
    for (unsigned i = 0; i < 27; ++i) {
        Cycle run(7);
        Fake io;
        auto g = permit;
        switch (i) {
        case 0: g.scope = Scope::none; break;
        case 1: g.epoch = 0; break;
        case 2: g.epoch = 6; break;
        case 3: g.until = io.t; break;
        case 4: g.bound.instance = {}; break;
        case 5: run.cancel(); break;
        case 6: g.scope = Scope::query; break;
        case 7: io.snapshot.device.vidPid++; break;
        case 8: io.snapshot.effect[0].fixed++; break;
        case 9: io.stale = true; break;
        case 10: io.foreign = true; break;
        case 11: io.contended = true; break;
        case 12: io.disconnect = true; break;
        case 13: io.restoreFailed = true; break;
        case 14: io.late = Step::acquire; break;
        case 15: io.backwards = true; break;
        case 16: io.stateBits = 0x80000000; break;
        case 17: io.stateBits = 0x10; break;
        case 18: io.dropped = true; break;
        case 19: io.late = Step::stop; break;
        case 20: io.stateBits = 0; break;
        case 21: io.stateBits = 0xc1; break;
        case 22: io.gain = 10001; break;
        case 23: io.center = 2; break;
        case 24: io.negativeHr = true; break;
        case 25: io.future = true; break;
        default: io.cancellation = &run; break;
        }
        REQUIRE(!run.own(io, g, prior) && run.phase() == rd::bench::Phase::faulted);
        const auto& r = run.result();
        if (i < 7) REQUIRE(r.log.count == 0);
        if (i == 14) REQUIRE(r.unacquired && r.stopAccepted && hits(r.log, Step::gain) == 0);
        if (i >= 22) REQUIRE(r.unacquired && r.stopRequested && !hits(r.log, Step::center == r.firstFault ? Step::before : Step::after));
        if (i == 11) REQUIRE(!r.stopRequested && r.disposed);
        if (i == 13) REQUIRE(!r.disposed);
        if (i == 12) REQUIRE(r.firstFault == Step::attached && r.unacquired);
        if (i == 18) REQUIRE(r.firstFault == Step::overflow);
        REQUIRE(!run.own(io, permit, prior));
    }
    Fake io;
    Cycle run(7);
    for (unsigned k = 0; k < 2; ++k) {
        auto unknown = prior;
        if (k) unknown.flags |= 0x80000000;
        else unknown.sampleUs = 0;
        Cycle refusal(7);
        REQUIRE(!refusal.own(io, permit, unknown) && !refusal.result().log.count);
    }
    Cycle combined(7);
    io.error = Step::stop;
    io.restoreFailed = true;
    REQUIRE(!combined.own(io, permit, prior) && combined.result().firstFault == Step::stop);
    REQUIRE(combined.result().unacquired && !combined.result().disposed);
    bool denied = false;
    std::jthread outsider([&]{ denied = !run.own(io, permit, prior); });
    outsider.join();
    REQUIRE(denied && !run.own(io, permit, prior) && !run.result().log.count);
    std::cout << "query=11 ownership=22 failure-injections=" << order.size() << " adverse=27\n";
}

// Session #2 capability record with every identifier removed. Axis object types and flags, effect types and
// parameter words are the values the driver declared. Effect ids are synthetic and unique.
Snapshot captured() {
    Snapshot s;
    s.device = expected;
    s.flags = 0xBF05;
    s.sampleUs = s.resolutionUs = 1000;
    s.reportedAxes = s.axes = 4;
    s.buttons = 13;
    s.hats = 1;
    s.axis[0] = {0x1000002, 33025, 256, 10};
    s.axis[1] = {258, 33024, 0, 0};
    s.axis[2] = {1282, 33024, 0, 0};
    s.axis[3] = {514, 256, 0, 0};
    const Word types[16] = {48641, 48642, 48643, 48643, 48643, 48643, 48643, 48644,
                            48644, 48644, 48644, 48645, 48895, 48895, 48895, 48895};
    for (Word i = 0; i < 16; ++i) {
        Descriptor d{{static_cast<std::uint8_t>(i + 1)}, types[i], 869, 357};
        REQUIRE(append(s, d, d, true));
    }
    return s;
}
// The rule that rejected the record on hardware: every bit of 0x70004 was an error.
Evidence legacy(const Snapshot& s) { return (s.flags & 0x70004u) ? Evidence::error : s.inspect(); }
void policy() {
    const auto s = captured();
    REQUIRE(s.flags == 48901 && s.effects == 16 && s.axes == 4 && s.userModePath());
    REQUIRE(legacy(s) == Evidence::error);                       // the reported exit 3
    REQUIRE((s.flags & 0x70004u) == 4u);                         // the data-path bit is the only bit that matched
    REQUIRE(s.rejections() == 0 && s.gaps() == 0 && s.inspect() == Evidence::declared);
    REQUIRE(s.timing() == Evidence::declared);
    auto without = s;
    without.flags &= ~4u;
    REQUIRE(without.inspect() == Evidence::declared && !without.userModePath());   // raw flags only differ by the info bit
    REQUIRE(without.flags == 0xBF01 && s.flags == 0xBF05);
    // Every other condition still fails closed on the accepted record.
    struct Case { const char* what; Word reject; Evidence expect; void (*mutate)(Snapshot&); };
    const Case cases[] = {
        {"wrong version", reject::version, Evidence::error, [](Snapshot& x) { x.version = 2; }},
        {"identity missing", reject::identity, Evidence::error, [](Snapshot& x) { x.device = {}; }},
        {"detached", reject::detached, Evidence::error, [](Snapshot& x) { x.flags &= ~caps::attached; }},
        {"alias", reject::excluded, Evidence::error, [](Snapshot& x) { x.flags |= caps::alias; }},
        {"phantom", reject::excluded, Evidence::error, [](Snapshot& x) { x.flags |= caps::phantom; }},
        {"hidden", reject::excluded, Evidence::error, [](Snapshot& x) { x.flags |= caps::hidden; }},
        {"axis count too large", reject::axisCount | reject::axisMismatch, Evidence::error, [](Snapshot& x) { x.axes = 33; }},
        {"reported axes disagree", reject::axisMismatch, Evidence::error, [](Snapshot& x) { x.reportedAxes = 3; }},
        {"axis is not an axis object", reject::axisObject, Evidence::error, [](Snapshot& x) { x.axis[1].object = 256; }},
        {"duplicate axis", reject::axisDuplicate, Evidence::error, [](Snapshot& x) { x.axis[2].object = x.axis[1].object; }},
        {"effect without family", reject::effectInvalid, Evidence::error, [](Snapshot& x) { x.effect[3].type = 0x100; }},
        {"effect without id", reject::effectInvalid, Evidence::error, [](Snapshot& x) { x.effect[3].id = {}; }},
        {"duplicate effect", reject::effectDuplicate, Evidence::error, [](Snapshot& x) { x.effect[5].id = x.effect[4].id; }},
        {"effect count too large", reject::effectCount, Evidence::error, [](Snapshot& x) { x.effects = 65; }},
        {"force feedback absent but effects listed", reject::ffInconsistent, Evidence::error,
         [](Snapshot& x) { x.flags &= ~caps::forceFeedback; }},
    };
    for (const auto& c : cases) {
        auto m = s;
        c.mutate(m);
        REQUIRE((m.rejections() & c.reject) == c.reject);
        REQUIRE(m.inspect() == c.expect);
    }
    auto none = s;                       // no actuator axis: declared capability is incomplete, not accepted
    for (Word i = 0; i < none.axes; ++i) none.axis[i].flags &= ~1u;
    REQUIRE(none.rejections() == 0 && none.gaps() == gap::noActuator && none.inspect() == Evidence::unknown);
    auto bare = s;                       // no effects
    bare.effects = 0;
    REQUIRE(bare.gaps() == gap::noEffects && bare.inspect() == Evidence::unknown);
    auto plain = s;                      // no force feedback at all, nothing listed
    plain.flags &= ~caps::forceFeedback;
    plain.effects = 0;
    for (Word i = 0; i < plain.axes; ++i) plain.axis[i].flags &= ~1u;
    REQUIRE(plain.gaps() == gap::noForceFeedback && plain.inspect() == Evidence::unsupported);
    // Unknown flag bits are information for the query scope. They never turn a clean record into an error.
    auto odd = s;
    odd.flags |= 0x80000000;
    REQUIRE(odd.unknownFlags() == 0x80000000 && odd.inspect() == Evidence::declared);
    // Identity is never inferred from flags, name or ids: an unrelated identity does not select the record.
    auto other = expected;
    ++other.vidPid;
    REQUIRE(!expected.selects(other) && !expected.selects(Identity{}));
    // The query result is the same when run through the cycle with the captured record.
    Fake io;
    io.snapshot = s;
    Cycle run(7);
    auto g = permit;
    g.scope = Scope::query;
    g.bound.product = g.bound.driver = {};
    REQUIRE(run.query(io, g) && run.result().support == Evidence::declared && !run.result().firstFault);
    Fake legacyIo;
    legacyIo.snapshot = s;
    legacyIo.snapshot.flags |= 0x70000u;      // an excluded device is still refused
    Cycle refused(7);
    REQUIRE(!refused.query(legacyIo, g) && refused.result().firstFault == Step::caps && refused.result().disposed);

    // AUD-CONTRACT-01: force-feedback state bitmask policy (all 2^12 low-bit masks x {0, deviceLost} +Cycle::own).
    for (Word low = 0; low < 4096u; ++low) {
        for (Word hi : {0u, ffs::deviceLost, 0x40000000u}) {
            const Word w = low | hi;
            const bool hasEmpty = (w & ffs::empty) != 0;
            const bool hasPausedOrLost = (w & (ffs::paused | ffs::deviceLost)) != 0;
            const bool clashAct = (w & (ffs::actuatorsOn | ffs::actuatorsOff)) == (ffs::actuatorsOn | ffs::actuatorsOff);
            const bool clashPow = (w & (ffs::powerOn | ffs::powerOff)) == (ffs::powerOn | ffs::powerOff);
            const bool clashSaf = (w & (ffs::safetyOn | ffs::safetyOff)) == (ffs::safetyOn | ffs::safetyOff);
            const bool clashUsr = (w & (ffs::userOn | ffs::userOff)) == (ffs::userOn | ffs::userOff);
            const bool want = hasEmpty && !hasPausedOrLost && !clashAct && !clashPow && !clashSaf && !clashUsr;
            REQUIRE(ffs::cleanIdle(w) == want);
        }
    }
    const auto prior = fixture();
    for (Word acceptedBits : {ffs::empty,
                              ffs::empty | ffs::stopped,
                              ffs::empty | ffs::actuatorsOn,
                              ffs::empty | ffs::stopped | ffs::actuatorsOn,
                              ffs::empty | ffs::stopped | ffs::actuatorsOff,
                              ffs::empty | ffs::stopped | ffs::actuatorsOn | ffs::powerOn | ffs::safetyOn | ffs::userOn,
                              ffs::empty | ffs::stopped | ffs::actuatorsOn | 0x00000008u,
                              ffs::empty | ffs::stopped | ffs::actuatorsOn | 0x7ffff008u}) {
        Fake okIo;
        okIo.stateBits = acceptedBits;
        Cycle okRun(7);
        REQUIRE(okRun.own(okIo, permit, prior) && okRun.phase() == rd::bench::Phase::released);
        REQUIRE(!okRun.result().firstFault && okRun.result().unacquired && okRun.result().disposed);
    }
    for (Word rejectedBits : {0u,
                              ffs::stopped,
                              ffs::actuatorsOn,
                              ffs::stopped | ffs::actuatorsOn,
                              ffs::empty | ffs::paused,
                              ffs::empty | ffs::stopped | ffs::paused,
                              ffs::deviceLost,
                              ffs::empty | ffs::deviceLost,
                              ffs::empty | ffs::stopped | ffs::actuatorsOn | ffs::deviceLost,
                              ffs::empty | ffs::actuatorsOn | ffs::actuatorsOff,
                              ffs::empty | ffs::powerOn | ffs::powerOff,
                              ffs::empty | ffs::safetyOn | ffs::safetyOff,
                              ffs::empty | ffs::userOn | ffs::userOff}) {
        Fake badIo;
        badIo.stateBits = rejectedBits;
        Cycle badRun(7);
        REQUIRE(!badRun.own(badIo, permit, prior) && badRun.phase() == rd::bench::Phase::faulted);
        REQUIRE(badRun.result().firstFault == Step::before && badRun.result().unacquired && badRun.result().disposed);
    }
}
void gate() {
    constexpr Tick window = 90'000'000'000LL, base = 1'000'000'000LL;
    REQUIRE(ChallengeGate::text(42) == "T0 READY 42");
    auto fresh = [&](Epoch e = 42) { return ChallengeGate(e, base, window); };
    REQUIRE(fresh().submit("T0 READY 42", base + 1) == Entry::accepted);
    REQUIRE(fresh().submit("T0 READY 42", base) == Entry::accepted);
    REQUIRE(fresh().submit("T0 READY 42", base + window - 1) == Entry::accepted);   // 89.999999999 s
    REQUIRE(fresh().submit("T0 READY 42", base + window) == Entry::late);            // exactly 90 s
    REQUIRE(fresh().submit("T0 READY 42", base + 3 * window) == Entry::late);
    REQUIRE(fresh().submit("T0 READY 42", base - 1) == Entry::early);                 // clock before issue
    for (const char* bad : {"", "T0 READY 43", "t0 ready 42", "T0 READY 42 ", " T0 READY 42", "T0 READY 042", "T0 READY"})
        REQUIRE(fresh().submit(bad, base + 1) == Entry::wrong);
    REQUIRE(fresh().submit("T0 READY 42", base + window + 1) == Entry::late);        // late beats wrong text order check
    REQUIRE(fresh().submit("wrong", base + window + 1) == Entry::late);
    auto once = fresh();
    REQUIRE(once.submit("wrong", base + 1) == Entry::wrong);
    REQUIRE(once.submit("T0 READY 42", base + 2) == Entry::reused);                   // one attempt, whatever happened
    auto used = fresh();
    REQUIRE(used.submit("T0 READY 42", base + 1) == Entry::accepted);
    REQUIRE(used.submit("T0 READY 42", base + 1) == Entry::reused);
    REQUIRE(ChallengeGate(0, base, window).submit("T0 READY 0", base + 1) == Entry::invalid);
    REQUIRE(ChallengeGate(UINT64_MAX, base, window).submit("x", base + 1) == Entry::invalid);
    REQUIRE(ChallengeGate(42, 0, window).submit("T0 READY 42", 1) == Entry::invalid);
    REQUIRE(ChallengeGate(42, base, 0).submit("T0 READY 42", base) == Entry::invalid);
    REQUIRE(ChallengeGate(42, INT64_MAX - 5, window).submit("T0 READY 42", INT64_MAX - 4) == Entry::invalid);
    // No device is touched unless the gate accepts. Entry window and operational lease are separate quantities.
    constexpr Tick lease = 30'000'000'000LL;
    for (Tick at : std::array<Tick, 5>{base + 1, base + 60'000'000'000, base + window - 1, base + window, base - 1}) {
        Fake io;
        auto g = fresh();
        const auto verdict = g.submit("T0 READY 42", at);
        Cycle run(42);
        if (verdict == Entry::accepted) {
            Grant grant{expected, 42, Scope::query, at, at + lease};
            grant.bound.product = grant.bound.driver = {};
            io.t = at;
            REQUIRE(run.query(io, grant) && grant.until - grant.issued == lease);
        }
        else REQUIRE(!io.attaches && !run.result().log.count && run.phase() == rd::bench::Phase::idle);
    }
    // A lease counted from acceptance still expires on its own. A late accepted run is refused by the cycle.
    Fake slow;
    Cycle expired(42);
    Grant grant{expected, 42, Scope::query, base + 89'000'000'000LL, base + 89'000'000'000LL + lease};
    grant.bound.product = grant.bound.driver = {};
    slow.t = grant.until;
    REQUIRE(!expired.query(slow, grant) && expired.result().firstFault == Step::clock && !expired.result().log.count);
}
struct Capture final : Sink {
    std::vector<Call> calls;
    std::vector<std::pair<std::string, std::uint64_t>> notes;
    bool ordered{true};
    void call(unsigned sequence, const Call& c) noexcept override {
        ordered = ordered && sequence == calls.size() + 1;
        calls.push_back(c);
    }
    void note(const char* key, std::uint64_t value) noexcept override { notes.emplace_back(key, value); }
    bool has(const char* key, std::uint64_t value) const {
        return std::any_of(notes.begin(), notes.end(), [&](const auto& n) { return n.first == key && n.second == value; });
    }
};
#if RD_PRIVATE_BENCH_JOURNAL
// INT-01A-R2-FIX (R2-F1): test-owned scratch directory with C runtime calls only. <filesystem> linked further raw
// file and device entry points into this image, which the image audit refuses. The directory is created exclusively
// under TMP or TEMP (TMPDIR or /tmp elsewhere) and an existing one is never reused. Cleanup deletes only the leaf
// files the test names and then the empty directory: nothing is deleted recursively, and a leaf that is empty, "."
// or "..", or that contains a separator or a drive colon, is refused before any path is formed.
class ScratchDir {
    NativeText dir_;
    bool removed_{};
    static NativeText base() {
#ifdef _WIN32
        for (const wchar_t* name : {L"TMP", L"TEMP"}) {
            wchar_t* value = nullptr;
            std::size_t size = 0;
            if (_wdupenv_s(&value, &size, name) == 0 && value && value[0]) {
                NativeText text(value);
                std::free(value);
                return text;
            }
            std::free(value);
        }
        throw std::runtime_error("scratch: TMP and TEMP are not set");
#else
        const char* value = std::getenv("TMPDIR");
        return value && value[0] ? NativeText(value) : NativeText("/tmp");
#endif
    }
public:
    struct Path {
        NativeText text;
        const NativeText& native() const noexcept { return text; }
        Path operator/(std::string_view leaf) const {
            if (leaf.empty() || leaf == "." || leaf == ".." ||
                leaf.find_first_of("/\\:") != std::string_view::npos)
                throw std::invalid_argument("scratch: leaf name refused");
            NativeText path = text;
            path.push_back(separator);
            path.append(leaf.begin(), leaf.end());
            return {path};
        }
    };
    explicit ScratchDir(std::string_view prefix) {
        NativeText root = base();
        if (root.back() != separator) root.push_back(separator);
        const auto stamp = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        for (int attempt = 0; attempt < 16; ++attempt) {
            const std::string leaf = std::string(prefix) + stamp + "-" + std::to_string(attempt);
            NativeText path = root;
            path.append(leaf.begin(), leaf.end());
#ifdef _WIN32
            const int made = _wmkdir(path.c_str());
#else
            const int made = mkdir(path.c_str(), 0700);
#endif
            if (made == 0) { dir_ = path; return; }
            if (errno != EEXIST) break;
        }
        throw std::runtime_error("scratch: no new directory");
    }
    ScratchDir(const ScratchDir&) = delete;
    ScratchDir& operator=(const ScratchDir&) = delete;
    // Only an empty directory is removed here. Files left by a failed assertion stay for inspection.
    ~ScratchDir() {
        if (removed_) return;
#ifdef _WIN32
        (void)_wrmdir(dir_.c_str());
#else
        (void)rmdir(dir_.c_str());
#endif
    }
    Path path() const { return {dir_}; }
    // Deletes exactly the named leaf files, then the directory. Any failure, including an unexpected extra file
    // that keeps the directory from being removed, throws.
    void remove(std::initializer_list<std::string_view> leaves) {
        for (const auto leaf : leaves) {
            const auto file = path() / leaf;
#ifdef _WIN32
            const int gone = _wremove(file.native().c_str());
#else
            const int gone = std::remove(file.native().c_str());
#endif
            if (gone != 0) throw std::runtime_error("scratch: leaf not deleted");
        }
#ifdef _WIN32
        const int gone = _wrmdir(dir_.c_str());
#else
        const int gone = rmdir(dir_.c_str());
#endif
        if (gone != 0) throw std::runtime_error("scratch: directory not removed");
        removed_ = true;
    }
};
std::string slurp(const ScratchDir::Path& p) {
    std::string out;
#ifdef _WIN32
    std::FILE* in = _wfsopen(p.native().c_str(), L"rb", _SH_DENYNO);   // the journal keeps reading allowed
#else
    std::FILE* in = std::fopen(p.native().c_str(), "rb");
#endif
    if (!in) return out;
    char buffer[4096];
    for (std::size_t n; (n = std::fread(buffer, 1, sizeof buffer, in)) > 0;) out.append(buffer, n);
    std::fclose(in);
    return out;
}
#endif
void journal() {
    auto g = permit;
    g.scope = Scope::query;
    g.bound.product = g.bound.driver = {};
    // Success with leftover reference counts: diagnostic only, never a failure.
    {
        Fake io;
        io.snapshot = captured();
        io.leftover = 3;
        Capture cap;
        Cycle run(7);
        run.observe(&cap);
        REQUIRE(run.query(io, g) && run.result().disposed && !run.result().firstFault);
        REQUIRE(cap.ordered && cap.calls.size() == run.result().log.count && cap.calls.size() == 11);
        REQUIRE(cap.calls.back().step == Step::dispose && cap.calls.back().deviceRefs == 3u && cap.calls.back().factoryRefs == 3u);
        REQUIRE(cap.has("flags", 0xBF05) && cap.has("user_mode_path", 1) && cap.has("rejections", 0) &&
                cap.has("gaps", 0) && cap.has("support", static_cast<std::uint64_t>(Evidence::declared)));
        REQUIRE(!std::any_of(cap.notes.begin(), cap.notes.end(), [](const auto& n) { return n.first == "fault_step"; }));
    }
    // Injected failure at each survey step: the journal shows the fault, the raw call records and the cleanup.
    for (auto step : {Step::init, Step::enumerate, Step::open, Step::identity, Step::caps, Step::objects,
                      Step::descriptors, Step::detail, Step::select, Step::attached}) {
        Fake io;
        io.snapshot = captured();
        io.error = step;
        Capture cap;
        Cycle run(7);
        run.observe(&cap);
        REQUIRE(!run.query(io, g) && run.result().firstFault == step);
        REQUIRE(cap.has("fault_step", static_cast<std::uint64_t>(step)));
        REQUIRE(cap.calls.back().step == Step::dispose && cap.calls.back().code == Code::ok);
        REQUIRE(std::any_of(cap.calls.begin(), cap.calls.end(),
                            [step](const Call& c) { return c.step == step && c.code == Code::api && c.hr == -17; }));
    }
    // A failed disposal is still reported as a failure, with its own record.
    {
        Fake io;
        io.snapshot = captured();
        io.restoreFailed = true;
        Capture cap;
        Cycle run(7);
        run.observe(&cap);
        REQUIRE(!run.query(io, g) && !run.result().disposed && cap.has("fault_step", static_cast<std::uint64_t>(Step::dispose)));
    }
    // Capability rejection is journaled with the predicate mask and the raw flags.
    {
        Fake io;
        io.snapshot = captured();
        io.snapshot.flags |= caps::phantom;
        Capture cap;
        Cycle run(7);
        run.observe(&cap);
        REQUIRE(!run.query(io, g) && cap.has("flags", 0xBF05 | caps::phantom) && cap.has("rejections", reject::excluded) &&
                cap.has("fault_step", static_cast<std::uint64_t>(Step::caps)));
    }
    // The observer cannot be swapped once the cycle has run.
    {
        Fake io;
        io.snapshot = captured();
        Capture before, after;
        Cycle run(7);
        run.observe(&before);
        REQUIRE(run.query(io, g));
        run.observe(&after);
        REQUIRE(after.calls.empty() && after.notes.empty());
    }
    // Durable file journal: records are readable while the process is still running, exclusive creation, honest end.
#if RD_PRIVATE_BENCH_JOURNAL
    ScratchDir scratch("rd-journal-test-");
    const auto dir = scratch.path();
    for (const char* refused : {"", ".", "..", "a/b", "a\\b", "c:x"}) {           // no path outside the scratch dir
        bool thrown = false;
        try { (void)(dir / refused); } catch (const std::invalid_argument&) { thrown = true; }
        REQUIRE(thrown);
    }
    {
        FileJournal file;
        REQUIRE(!file.open((dir / "missing").native(), "s1"));
        REQUIRE(!file.open(dir.native(), "") && file.open(dir.native(), "s1"));
        FileJournal clash;
        REQUIRE(!clash.open(dir.native(), "s1"));                                          // never overwrites a session file
        Fake io;
        io.snapshot = captured();
        io.error = Step::caps;
        Cycle run(7);
        run.observe(&file);
        file.line("begin", "test");
        REQUIRE(!run.query(io, g));
        const auto path = dir / "t0-s1.journal.txt";
        const auto live = slurp(path);                                            // process still alive, file still open
        REQUIRE(live.find("J1 1 0 begin test") != std::string::npos);
        REQUIRE(live.find("note fault_step=") != std::string::npos);
        REQUIRE(live.find("call seq=11") == std::string::npos);                   // injected failure ends the survey early
        REQUIRE(live.find("call seq=") != std::string::npos);
        REQUIRE(live.find(" end ") == std::string::npos && !file.complete());     // not closed: incomplete
        file.end(3);
        file.line("late", "ignored");
        const auto done = slurp(path);
        REQUIRE(done.find(" end exit=3 journal_ok=1") != std::string::npos && file.complete() && file.good());
        REQUIRE(done.find("ignored") == std::string::npos);                       // nothing is appended after the end record
    }
    {
        FileJournal again;                                                        // exclusive creation, not only a sharing refusal
        REQUIRE(!again.open(dir.native(), "s1"));
    }
    scratch.remove({"t0-s1.journal.txt"});
#endif
    // AUD-CONTRACT-01: diagnostic journaling of force-feedback state word, actuators-on bit, and undefined bits.
    {
        Fake diagIo;
        diagIo.stateBits = ffs::empty | ffs::stopped | ffs::actuatorsOn | 0x00001008u;
        Capture cap;
        Cycle diagRun(7);
        diagRun.observe(&cap);
        REQUIRE(diagRun.own(diagIo, permit, fixture()));
        REQUIRE(cap.has("before_ffs_raw", diagIo.stateBits) && cap.has("before_actuators_on", 1) &&
                cap.has("before_ffs_unknown", 0x00001008u));
        REQUIRE(cap.has("after_ffs_raw", diagIo.stateBits) && cap.has("after_actuators_on", 1) &&
                cap.has("after_ffs_unknown", 0x00001008u));
    }
    std::cout << "journal injections=10 file-journal=" << RD_PRIVATE_BENCH_JOURNAL << '\n';
}

// Memory-only future descriptor. The actuator, arbitration, duration and ack come from FFB-03.
struct MemoryEffect {
    struct Request { Packet packet; std::array<int, 1> direction; };
    Request owned{};
    Gate gate;
    Actuator sink;
    explicit MemoryEffect(bool stuck = false) : sink(7, stuck) {}
    bool dispatch(Request copy, Ns t) {
        if (copy.direction[0] != 1 && copy.direction[0] != -1) { gate.stop(); return false; }
        copy.packet.value *= copy.direction[0];
        if (!sink.apply(copy.packet, t, gate)) return false;
        owned = copy;
        return true;
    }
    Observation end(Ns t) { return sink.stop(t, gate, false); }
};
MemoryEffect::Request command(Ns t) { return {{7, 1, 1, 1, t, t, t, t+20*ms, .25}, {-1}}; }
void lease() {
    const Ns t = second;
    auto a = command(t);
    MemoryEffect m;
    REQUIRE(m.dispatch(a, t));
    a.direction[0] = 0;
    REQUIRE(m.owned.direction[0] == -1 && m.sink.value(t) == -.25);
    const auto limit = m.sink.expiry();
    REQUIRE(limit == a.packet.until-guard && m.sink.value(limit-1) == -.25);
    REQUIRE(m.sink.value(limit) == 0 && m.sink.value(limit+second) == 0);
    auto ack = m.end(limit);
    REQUIRE(ack.matches(7,1,limit) && !ack.matches(8,1,limit) && !ack.matches(7,2,limit));
    REQUIRE(!ack.matches(7,1,limit+1));
    m.sink.release(false);
    REQUIRE(m.sink.state() == Life::released && !m.dispatch(command(limit),limit));
    REQUIRE(!MemoryEffect{}.dispatch(a,t));
    MemoryEffect updates;
    REQUIRE(updates.dispatch(command(t), t));
    auto next = command(t+ms);
    next.packet.id = next.packet.input = next.packet.telemetry = 2;
    next.direction[0] = 1;
    REQUIRE(updates.dispatch(next,t+ms) && updates.sink.value(t+ms) == .25);
    REQUIRE(updates.end(t+ms).matches(7,2,t+ms));
    updates.sink.release(false);
    updates.sink.release(true);
    REQUIRE(updates.sink.state() == Life::released);
    MemoryEffect stuck(true);
    REQUIRE(stuck.dispatch(command(t), t) && stuck.sink.value(limit+second) != 0);
    REQUIRE(!stuck.end(limit+second).at && stuck.gate.stopped());
    for (int i = 0; i < 6; ++i) {
        auto bad = command(t);
        MemoryEffect target;
        if (i == 0) bad.packet.id = 0;
        if (i == 1) bad.packet.id = terminal;
        if (i == 2) bad.packet.until = t;
        if (i == 3) bad.packet.epoch = 6;
        if (i == 4) bad.packet.value = std::nan("");
        if (i == 5) bad.packet.issued = UINT64_MAX-1;
        REQUIRE(!target.dispatch(bad, i == 5 ? UINT64_MAX-1 : t) && target.gate.stopped());
    }
    MemoryEffect rewind, replay;
    REQUIRE(rewind.dispatch(command(t), t) && !rewind.sink.service(t-1, rewind.gate));
    REQUIRE(replay.dispatch(command(t), t) && !replay.dispatch(command(t), t+1));
}
void races() {
    Slot q;
    Event e{};
    for (unsigned n = 1; n <= 8; ++n) { e.p.id = n; REQUIRE(q.push(e)); }
    REQUIRE(!q.push(e));
    for (unsigned n = 1; n <= 8; ++n) REQUIRE(q.pop(e) && e.p.id == n);
    Journal log;
    for (unsigned n = 0; n < log.entries.size(); ++n) REQUIRE(log.add({}));
    REQUIRE(!log.add({}) && log.dropped && log.count == log.entries.size());
    unsigned wins = 0;
    for (int i = 0; i < 256; ++i) {
        MemoryEffect m;
        std::barrier sync(2);
        std::jthread stop([&]{ sync.arrive_and_wait(); m.gate.stop(); });
        sync.arrive_and_wait();
        const bool applied = m.dispatch(command(second), second);
        stop.join();
        wins += applied;
        REQUIRE(m.gate.word.load() == (terminal | unsigned(applied)));
        auto newer = command(second+ms);
        newer.packet.id = newer.packet.input = newer.packet.telemetry = 2;
        REQUIRE(!m.dispatch(newer, second+ms));
        REQUIRE(m.end(second+ms).matches(7, unsigned(applied), second+ms));
    }
    std::cout << "races=256 committed-before-close=" << wins << " closed-first=" << 256-wins << '\n';
}
} // namespace
int main(int argc, char** argv) try {
    REQUIRE(argc == 2);
    const std::string_view group(argv[1]);
    if (group == "decode") decode();
    else if (group == "lifecycle") lifecycle();
    else if (group == "policy") policy();
    else if (group == "gate") gate();
    else if (group == "journal") journal();
    else if (group == "lease") lease();
    else if (group == "races") races();
    else return 2;
    std::cout << group << " passed " << checks << " checks\n";
    return 0;
} catch (const std::exception& err) {
    std::cerr << err.what() << '\n';
    return 1;
}
