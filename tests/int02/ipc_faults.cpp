// SPDX-License-Identifier: GPL-3.0-only
// INT-02 out-of-process IPC and process-fault qualification using only the audited inert transport fixture
// (adapters/transport/section.hpp) connected end-to-end into rd::bridge::int02::Host.
// Preserves trusted-local threat model (G2-TRUST) and single logical clock 1 (G3-CLOCK).
#include "adapters/transport/section.hpp"
#include "apps/offline/synthetic.hpp"
#include "core/bridge/host.hpp"
#include <atomic>
#include <charconv>
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

using namespace rd::bridge;
using namespace rd::bridge::win;
using namespace rd::bridge::int02;
namespace ffb = rd::ffb;

namespace {
unsigned gChecks{};
#define CHECK(expr)                                                                                         \
    do {                                                                                                    \
        ++gChecks;                                                                                          \
        if (!(expr))                                                                                        \
            throw std::runtime_error(std::string("ipc check failed line ") + std::to_string(__LINE__) +     \
                                     ": " + #expr);                                                         \
    } while (false)

ffb::Id parseNumber(std::string_view text) {
    ffb::Id v{};
    auto res = std::from_chars(text.data(), text.data() + text.size(), v);
    check(res.ec == std::errc{} && res.ptr == text.data() + text.size());
    return v;
}

HANDLE parseInheritedHandle(const char* s) {
    HANDLE h = reinterpret_cast<HANDLE>(uintptr_t(parseNumber(s)));
    DWORD flags{};
    check(GetHandleInformation(h, &flags) && (flags & HANDLE_FLAG_INHERIT));
    return h;
}

constexpr ffb::Ns kOrigin = 100'000'000ULL;

// Audited inert child producer entry (--producer <mode> <count> <map> <mutex> <ready> <ack>).
// Matches Channel::launch() command-line protocol in adapters/transport/section.hpp without alteration.
int runChildProducer(char** args) {
    const auto mode = parseNumber(args[2]);
    const auto count = parseNumber(args[3]);
    check(mode < unsigned(Test::last) && count && count <= 100000);
    const Test test = Test(mode);
    Endpoints ep{parseInheritedHandle(args[4]), parseInheritedHandle(args[5]),
                 parseInheritedHandle(args[6]), parseInheritedHandle(args[7])};
    Mapping view(ep.map, FILE_MAP_WRITE);
    if (!view.ptr)
        return 15;
    if (test == Test::noWrite)
        return 42;
    if (test == Test::hang) {
        for (unsigned k = 0; k < 600; ++k)
            Sleep(100);
        return 43;
    }
    const Binding b = makeAcceptedBinding(1);
    for (ffb::Id n = 1; n <= count; ++n) {
        auto* page = static_cast<Byte*>(view.ptr);
        const ffb::Ns ts = kOrigin + (n - 1) * 2'000'000ULL;
        const double wp03Steer = -0.01 * double(n <= 12 ? n - 1 : 12);
        const double canonicalRim = -wp03Steer * 3.0;
        const double wp03Vel = (n > 1 && n <= 12) ? -0.30 : 0.0;
        const double canonicalVel = -wp03Vel;
        int rc = 0;
        if (test == Test::telemetry) {
            auto pkt = fixture::require(
                buildSyntheticTelemetryPacket(b, n, ts, ts, canonicalRim, canonicalVel));
            rc = publish(ep, test, pkt, n, page);
        } else {
            auto pkt = fixture::require(
                buildSyntheticInputPacket(b, n, ts, wp03Steer, wp03Vel));
            rc = publish(ep, test, pkt, n, page);
        }
        if (rc != 0)
            return rc;
    }
    return 0;
}

HANDLE duplicateProcessObserver(const Channel& ch) {
    HANDLE h{};
    check(DuplicateHandle(GetCurrentProcess(), ch.child.h, GetCurrentProcess(), &h,
                          SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, 0) != 0);
    return h;
}

bool confirmedExited(HANDLE proc, DWORD waitLimitMs = 2000) {
    return WaitForSingleObject(proc, waitLimitMs) == WAIT_OBJECT_0;
}

DWORD currentHandleCount() {
    DWORD n{};
    check(GetProcessHandleCount(GetCurrentProcess(), &n) != 0);
    return n;
}

SessionGrant makeIpcGrant(ffb::Id gen, ffb::Id epoch, ffb::Ns issuedNs) {
    SessionGrant g{};
    g.grantGeneration = gen;
    g.epoch = epoch;
    g.issuedNs = issuedNs;
    g.expiresNs = issuedNs + 5ULL * ffb::second;
    g.binding = makeAcceptedBinding(epoch);
    g.rates = {.08, 2.0, 0, 500, 500, 120};
    return g;
}

void runIpcSuite() {
    ffb::ConfigError err{};
    const auto sessionCfg =
        fixture::require(ffb::ConfigSnapshot::load(fixture::read("tests/fixtures/ffb02/session.cfg"), err));
    const auto solverCfg =
        fixture::require(ffb::SolverConfig::load(fixture::read("tests/fixtures/ffb02/solver.cfg"), err));

    const DWORD handlesBefore = currentHandleCount();

    // 1. Nominal dual-channel out-of-process RDB1 input + telemetry into Host -> nontrivial applied mock output.
    {
        Host host(sessionCfg, solverCfg);
        CHECK(host.authorizeEpoch(kOrigin, makeIpcGrant(1, 1, kOrigin)) == HostStatus::ok);

        Channel inCh, telCh;
        inCh.launch(Test::normal, 12);
        telCh.launch(Test::telemetry, 12);
        Handle inObs(duplicateProcessObserver(inCh)), telObs(duplicateProcessObserver(telCh));

        for (ffb::Id n = 1; n <= 12; ++n) {
            InputBytes inBuf{};
            TelemetryBytes telBuf{};
            ffb::Id sentI{}, arrI{}, sentT{}, arrT{};
            CHECK(inCh.receive(inBuf, sentI, arrI, std::chrono::milliseconds(1500)) == State::ok);
            CHECK(telCh.receive(telBuf, sentT, arrT, std::chrono::milliseconds(1500)) == State::ok);
            CHECK(host.enqueueInput(inBuf) == HostStatus::ok);
            CHECK(host.enqueueTelemetry(telBuf) == HostStatus::ok);
            CHECK(inCh.accept() && telCh.accept());

            const ffb::Ns ts = kOrigin + (n - 1) * 2'000'000ULL;
            const auto out = host.step(ts);
            CHECK(out.status == HostStatus::ok);
            if (n == 1)
                CHECK(out.armedThisStep);
            else {
                CHECK(out.commandQueued);
                CHECK(host.serviceSink(ts) == 1);
                CHECK(host.lastSinkRecord()->decision == SinkDecision::applied);
            }
        }
        CHECK(host.counters().sinkNonzeroApplied >= 10);
        CHECK(inCh.join() == 0 && telCh.join() == 0);
        CHECK(confirmedExited(inObs.h, 0) && confirmedExited(telObs.h, 0));
    }

    // 2. Fault matrix against active Host with an already-queued command: malformed, bad version/size/odd/replay,
    // stale/expired, peer crash (noWrite, lateDeath), abandoned mutex (died, silentDeath), stalled peer, backpressure.
    const Test faultModes[]{
        Test::corrupt,   Test::wrongSize, Test::badVersion, Test::odd,        Test::replay,
        Test::expired,   Test::noWrite,   Test::lateDeath,  Test::died,       Test::silentDeath,
        Test::stalled,   Test::duplicate, Test::full};

    ffb::Id gen = 10;
    for (Test mode : faultModes) {
        Host host(sessionCfg, solverCfg);
        // Arm epoch 1 (matching child fixture epoch 1) and queue one nontrivial command before the IPC fault occurs!
        CHECK(host.authorizeEpoch(kOrigin, makeIpcGrant(1, 1, kOrigin)) == HostStatus::ok);
        const auto b1 = makeAcceptedBinding(1);
        CHECK(host.enqueueInput(fixture::require(buildSyntheticInputPacket(b1, 1, kOrigin, -0.08, -0.25))) ==
              HostStatus::ok);
        CHECK(host.enqueueTelemetry(
                  fixture::require(buildSyntheticTelemetryPacket(b1, 1, kOrigin, kOrigin, -(-0.08 * 3.0), 0.25))) ==
              HostStatus::ok);
        CHECK(host.step(kOrigin).status == HostStatus::ok);
        const ffb::Ns tQueued = kOrigin + 2'000'000ULL;
        CHECK(host.enqueueInput(fixture::require(buildSyntheticInputPacket(b1, 2, tQueued, -0.10, -0.25))) ==
              HostStatus::ok);
        CHECK(host.step(tQueued).commandQueued && host.pendingSinkCommands() == 1);
        const auto nonzeroBefore = host.counters().sinkNonzeroApplied;

        Channel ch;
        ch.launch(mode, mode == Test::full ? 2 : 1);
        Handle obs(duplicateProcessObserver(ch));

        if (mode == Test::full) {
            // Reader is stalled/backpressured (never consumes/acks) -> child times out on ack after 100 ms (rc=14).
            InputBytes buf{};
            ffb::Id sent{}, arr{};
            CHECK(ch.join(2500) == 14);
            CHECK(ch.receive(buf, sent, arr, std::chrono::milliseconds(200)) == State::exited && !ch.accept());
            CHECK(ch.receive(buf, sent, arr, std::chrono::milliseconds(200)) == State::failed);
            host.invalidateEpoch(tQueued + 500'000ULL, HostStatus::externalInvalidation, ffb::Fault::disconnect);
        } else if (mode == Test::duplicate) {
            InputBytes buf{};
            ffb::Id sent{}, arr{};
            CHECK(ch.receive(buf, sent, arr, std::chrono::milliseconds(1500)) == State::ok && ch.accept());
            CHECK(ch.receive(buf, sent, arr, std::chrono::milliseconds(1500)) == State::invalid);
            SetEvent(ch.ack.h);
            host.invalidateEpoch(tQueued + 500'000ULL, HostStatus::sequenceOrderRejected, ffb::Fault::order);
        } else {
            if (mode == Test::lateDeath)
                CHECK(WaitForSingleObject(ch.child.h, closeMs) == WAIT_OBJECT_0);
            InputBytes buf{};
            ffb::Id sent{}, arr{};
            const auto budget = (mode == Test::stalled) ? std::chrono::milliseconds(40)
                                                        : std::chrono::milliseconds(1500);
            const State st = ch.receive(buf, sent, arr, budget);
            if (mode == Test::corrupt || mode == Test::expired) {
                CHECK(st == State::ok);
                // Feed into Host at appropriate virtual time (for expired, past the 50 ms input lease).
                const ffb::Ns evalNs =
                    (mode == Test::expired) ? (kOrigin + limits.input + 2'000'000ULL) : (tQueued + 2'000'000ULL);
                CHECK(host.enqueueInput(buf) == HostStatus::ok);
                const auto stepOut = host.step(evalNs);
                CHECK(stepOut.status != HostStatus::ok && host.phase() == HostPhase::faulted);
            } else {
                const State expected =
                    (mode == Test::stalled)                              ? State::timeout
                    : (mode == Test::noWrite || mode == Test::lateDeath ||
                       mode == Test::silentDeath)                        ? State::exited
                    : (mode == Test::died)                               ? State::abandoned
                                                                         : State::invalid;
                CHECK(st == expected);
                if (mode == Test::silentDeath)
                    CHECK(WaitForSingleObject(ch.mutex.h, 0) == WAIT_ABANDONED && ReleaseMutex(ch.mutex.h));
                host.invalidateEpoch(tQueued + 500'000ULL, HostStatus::externalInvalidation, ffb::Fault::disconnect);
            }
        }

        // Verify the pre-queued command is REJECTED (not applied!), and zero new nonzero output occurred.
        const ffb::Ns tPostFault =
            (mode == Test::expired) ? (kOrigin + limits.input + 3'000'000ULL) : (tQueued + 600'000ULL);
        CHECK(host.serviceSink(tPostFault) == 1);
        CHECK(host.lastSinkRecord()->decision == SinkDecision::rejected);
        CHECK(host.counters().sinkNonzeroApplied == nonzeroBefore);

        const auto td = ch.close();
        CHECK(td.owned && td.confirmed);
        CHECK(confirmedExited(obs.h, 2000));

        // Verify reconnect on same Host instance CANNOT auto-enable or reuse epoch 1; requires explicit epoch 2!
        const ffb::Ns tRetry = tPostFault + 4'000'000ULL;
        CHECK(host.authorizeEpoch(tRetry, makeIpcGrant(2, 1, tRetry)) == HostStatus::staleGrantOrEpoch);
        const ffb::Ns tReopen = tRetry + 6'000'000ULL;
        const auto g2 = makeIpcGrant(++gen, 2, tReopen);
        CHECK(host.authorizeEpoch(tReopen, g2) == HostStatus::ok && host.phase() == HostPhase::awaitingBaseline);
    }

    // 3. Concurrent shutdown race against a hung child peer while a command sits in the inert sink queue.
    {
        Host host(sessionCfg, solverCfg);
        const auto g = makeIpcGrant(1, 1, kOrigin);
        CHECK(host.authorizeEpoch(kOrigin, g) == HostStatus::ok);
        CHECK(host.enqueueInput(fixture::require(buildSyntheticInputPacket(g.binding, 1, kOrigin, -0.09, -0.30))) ==
              HostStatus::ok);
        CHECK(host.enqueueTelemetry(
                  fixture::require(buildSyntheticTelemetryPacket(g.binding, 1, kOrigin, kOrigin, -(-0.09 * 3.0), 0.30))) ==
              HostStatus::ok);
        CHECK(host.step(kOrigin).status == HostStatus::ok);
        const ffb::Ns t1 = kOrigin + 2'000'000ULL;
        CHECK(host.enqueueInput(fixture::require(buildSyntheticInputPacket(g.binding, 2, t1, -0.09, -0.30))) ==
              HostStatus::ok);
        CHECK(host.step(t1).commandQueued && host.pendingSinkCommands() == 1);

        Channel hung;
        hung.launch(Test::hang, 1);
        Handle obs(duplicateProcessObserver(hung));

        std::atomic<State> rxState{State::ok};
        std::jthread receiver([&] {
            InputBytes dst{};
            ffb::Id sent{}, arr{};
            rxState.store(hung.receive(dst, sent, arr, std::chrono::milliseconds(5000)), std::memory_order_release);
        });
        Sleep(35);
        // The receiver operates only on the channel. The owner thread shuts down Host.
        hung.cancel();
        host.shutdown(t1 + 500'000ULL);
        receiver.join();

        CHECK(rxState.load(std::memory_order_acquire) == State::cancelled);
        CHECK(host.phase() == HostPhase::stopped);
        CHECK(host.serviceSink(t1 + 600'000ULL) == 1);
        CHECK(host.lastSinkRecord()->decision == SinkDecision::rejected);
        CHECK(host.lastSinkRecord()->reason == SinkStatus::rejectedAfterStop);
        CHECK(host.counters().sinkNonzeroApplied == 0);

        const auto td = hung.close();
        CHECK(td.owned && td.terminated && td.confirmed);
        CHECK(confirmedExited(obs.h, 2000));
    }

    const DWORD handlesAfter = currentHandleCount();
    // Whole-suite process handle delta. The historical observed delta was 2; the assertion allows 24.
    CHECK(handlesAfter <= handlesBefore + 24);
    std::cout << "int02_ipc PASS checks=" << gChecks << " handles_before=" << handlesBefore
              << " handles_after=" << handlesAfter << '\n';
}

} // namespace

int main(int argc, char** argv) try {
    if (argc == 8 && std::string_view(argv[1]) == "--producer")
        return runChildProducer(argv);
    if (argc == 2 && std::string_view(argv[1]) == "--suite") {
        runIpcSuite();
        return 0;
    }
    std::cerr << "usage: rd_int02_ipc --suite\n";
    return 2;
} catch (const std::exception& e) {
    std::cerr << "FAIL ipc check#" << gChecks << ": " << e.what() << '\n';
    return 1;
}
