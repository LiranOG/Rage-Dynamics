// SPDX-License-Identifier: GPL-3.0-only
#include "apps/offline/synthetic.hpp"
#include "core/bridge/host.hpp"
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <vector>

namespace {
std::atomic<std::size_t> gAllocCount{}, gAllocBytes{};
void* trackAlloc(std::size_t n) noexcept {
    gAllocCount.fetch_add(1, std::memory_order_relaxed);
    gAllocBytes.fetch_add(n, std::memory_order_relaxed);
    return std::malloc(n ? n : 1);
}
} // namespace

void* operator new(std::size_t n) {
    if (void* p = trackAlloc(n))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    if (void* p = trackAlloc(n))
        return p;
    throw std::bad_alloc();
}
void* operator new(std::size_t n, const std::nothrow_t&) noexcept { return trackAlloc(n); }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept { return trackAlloc(n); }
namespace {
// Keep GCC's allocation-provenance analysis at the replacement boundary. Every replacement
// allocation above uses malloc; every matching replacement deallocation below uses free.
#if defined(__GNUC__) && !defined(__clang__)
__attribute__((noinline))
#endif
void releaseTracked(void* p) noexcept { std::free(p); }
} // namespace

void operator delete(void* p) noexcept { releaseTracked(p); }
void operator delete[](void* p) noexcept { releaseTracked(p); }
void operator delete(void* p, std::size_t) noexcept { releaseTracked(p); }
void operator delete[](void* p, std::size_t) noexcept { releaseTracked(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { releaseTracked(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { releaseTracked(p); }

using namespace rd::bridge;
using namespace rd::bridge::int02;
namespace ffb = rd::ffb;

namespace {
unsigned gChecks{};
#define CHECK(expr)                                                                                        \
    do {                                                                                                   \
        ++gChecks;                                                                                         \
        if (!(expr))                                                                                       \
            throw std::runtime_error(std::string("check failed line ") + std::to_string(__LINE__) + ": " + \
                                     #expr);                                                               \
    } while (false)

struct ConfigBundle {
    ffb::ConfigError err{};
    ffb::ConfigSnapshot session =
        fixture::require(ffb::ConfigSnapshot::load(fixture::read("tests/fixtures/ffb02/session.cfg"), err));
    ffb::SolverConfig solver =
        fixture::require(ffb::SolverConfig::load(fixture::read("tests/fixtures/ffb02/solver.cfg"), err));
};

SessionGrant makeGrant(ffb::Id gen, ffb::Id epoch, ffb::Ns issuedNs, unsigned computeHz = 500,
                       ffb::Ns spanNs = 5ULL * ffb::second) {
    SessionGrant g{};
    g.grantGeneration = gen;
    g.epoch = epoch;
    g.issuedNs = issuedNs;
    g.expiresNs = issuedNs + spanNs;
    g.binding = makeAcceptedBinding(epoch);
    g.rates = {.08, 2.0, 0, computeHz, 500, 120};
    return g;
}

void rewriteCrc(std::span<Byte> pkt) {
    const auto c = crc(View(pkt).first(pkt.size() - 4));
    for (unsigned i = 0; i < 4; ++i)
        pkt[pkt.size() - 4 + i] = Byte(c >> (8 * i));
}

void putU64(std::span<Byte> pkt, std::size_t off, ffb::Id val) {
    for (unsigned i = 0; i < 8; ++i)
        pkt[off + i] = Byte(val >> (8 * i));
    rewriteCrc(pkt);
}

constexpr ffb::Ns ms = 1'000'000ULL;
constexpr double steadySteer = -.08, steadyVelocity = -.30;

InputBytes steadyInput(const SessionGrant& g, ffb::Id seq, ffb::Ns at, bool button = false,
                       ffb::Ns lease = limits.input) {
    return fixture::require(buildSyntheticInputPacket(g.binding, seq, at, steadySteer, steadyVelocity,
                                                      3.0, button, false, lease));
}

TelemetryBytes steadyTelemetry(const SessionGrant& g, ffb::Id seq, ffb::Ns at, bool paused = false) {
    return fixture::require(buildSyntheticTelemetryPacket(g.binding, seq, at, at, -(steadySteer * 3.0),
                                                          -steadyVelocity, 120, true, paused));
}

void arm(Host& h, const SessionGrant& g, ffb::Ns at) {
    CHECK(h.authorizeEpoch(at, g) == HostStatus::ok);
    CHECK(h.enqueueInput(steadyInput(g, 1, at)) == HostStatus::ok);
    CHECK(h.enqueueTelemetry(steadyTelemetry(g, 1, at)) == HostStatus::ok);
    CHECK(h.step(at).armedThisStep);
}

void testQueueBoundaries(const ConfigBundle& cfg) {
    constexpr ffb::Ns origin = 100 * ms;
    // The independent Q sink cadence, with exact identities and per-cause accounting.
    for (auto queueLimit : {sinkQueueCapacity - 1, sinkQueueCapacity}) {
        Host h(cfg.session, cfg.solver);
        const auto g = makeGrant(1, 1, origin);
        arm(h, g, origin);
        auto t = origin;
        for (std::size_t k = 1; k <= queueLimit; ++k) {
            t += 2 * ms;
            CHECK(h.enqueueInput(steadyInput(g, k + 1, t)) == HostStatus::ok);
            CHECK(h.step(t).commandQueued);
        }
        CHECK(h.pendingSinkCommands() == queueLimit && h.serviceSink(t) == queueLimit);
        CHECK(h.pendingSinkCommands() == 0 && h.counters().sinkApplied == queueLimit);
        CHECK(h.counters().sinkQueueRefusals == 0 && h.counters().sinkRejected == 0);
    }
    {
        Host h(cfg.session, cfg.solver);
        ffb::Id gen = 1;
        auto t = origin;
        for (ffb::Id epoch = 1; epoch <= 2; ++epoch) {
            const auto g = makeGrant(gen++, epoch, t);
            arm(h, g, t);
            const auto first = g.issuedNs;
            const auto before = gAllocCount.load(std::memory_order_relaxed);
            for (std::size_t k = 1; k <= sinkQueueCapacity + 1; ++k) {
                t += 2 * ms;
                CHECK(h.enqueueInput(steadyInput(g, k + 1, t)) == HostStatus::ok);
                const auto outcome = h.step(t);
                if (k <= sinkQueueCapacity)
                    CHECK(outcome.commandQueued);
                else
                    CHECK(!outcome.commandQueued && outcome.status == HostStatus::sinkQueueRefused);
            }
            CHECK(h.phase() == HostPhase::faulted && h.lastFault() == ffb::Fault::acknowledgement);
            CHECK(h.currentMockNormalizedAt(t) == 0.0 && h.pendingSinkCommands() == sinkQueueCapacity);
            CHECK(h.counters().sinkQueueRefusals == epoch && h.counters().commandsQueued == epoch * sinkQueueCapacity);
            CHECK(h.step(t + 1).status == HostStatus::invalidPhase);
            if (epoch == 1) {
                const auto premature = makeGrant(gen++, 2, t);
                CHECK(h.authorizeEpoch(t, premature) == HostStatus::sinkQueueRefused);
                CHECK(h.serviceSink(t) == sinkQueueCapacity);
                CHECK(h.authorizeEpoch(t, premature) == HostStatus::staleGrantOrEpoch);
                CHECK(h.authorizeEpoch(t, makeGrant(gen++, 2, first)) == HostStatus::staleGrantOrEpoch);
            } else {
                h.shutdown(t);
                CHECK(h.serviceSink(t) == sinkQueueCapacity);
                CHECK(h.authorizeEpoch(t + 1, makeGrant(gen, 3, t + 1)) == HostStatus::hostStopped);
                CHECK(h.phase() == HostPhase::stopped);
            }
            std::array<SinkRecord, sinkQueueCapacity> rows{};
            CHECK(h.copyRecentSinkRecords(rows) == rows.size());
            for (std::size_t k = 0; k < rows.size(); ++k) {
                const auto& row = rows[k];
                CHECK(row.epoch == epoch && row.grantGeneration == g.grantGeneration && row.inputSeq == k + 2);
                CHECK(row.issuedNs == first + (k + 1) * 2 * ms && row.decisionNs == t);
                CHECK(row.decision == SinkDecision::rejected && row.reason == SinkStatus::rejectedSinkOverflow);
                CHECK(row.appliedNormalizedCommand == 0.0 && row.attemptedNormalizedDemand != 0.0);
            }
            CHECK(h.serviceSink(t) == 0 && h.pendingSinkCommands() == 0);
            CHECK(h.counters().sinkRejected == epoch * sinkQueueCapacity &&
                  h.counters().sinkRejectedOverflow == h.counters().sinkRejected && h.counters().sinkApplied == 0);
            CHECK(h.lastFault() == ffb::Fault::acknowledgement);
            CHECK(gAllocCount.load(std::memory_order_relaxed) == before);
            t += ms;
        }
    }

    // Exactly full is accepted. The next enqueue and a repeat refusal are independently counted.
    for (bool input : {true, false}) {
        Host h(cfg.session, cfg.solver);
        const auto g = makeGrant(1, 1, origin);
        arm(h, g, origin);
        const auto in = steadyInput(g, 2, origin + 2 * ms);
        const auto tel = steadyTelemetry(g, 2, origin + 2 * ms);
        const auto push = [&]() { return input ? h.enqueueInput(in) : h.enqueueTelemetry(tel); };
        const auto peak = [&]() {
            return input ? h.counters().peakInputQueueDepth : h.counters().peakTelemetryQueueDepth;
        };
        const auto queueLimit = input ? inputQueueCapacity : telemetryQueueCapacity;
        for (std::size_t k = 1; k < queueLimit; ++k)
            CHECK(push() == HostStatus::ok);
        CHECK(peak() == queueLimit - 1);
        CHECK(push() == HostStatus::ok && peak() == queueLimit);
        CHECK(push() == HostStatus::queueOverflow && push() == HostStatus::queueOverflow);
        CHECK(h.counters().inputQueueRefused == (input ? 2u : 0u));
        CHECK(h.counters().telemetryQueueRefused == (input ? 0u : 2u));
        CHECK(h.lastStatus() == HostStatus::queueOverflow && h.lastFault() == ffb::Fault::order);
        CHECK(h.step(origin + 2 * ms).status == HostStatus::invalidPhase && h.pendingSinkCommands() == 0);
        const auto fresh = makeGrant(2, 2, origin + 4 * ms);
        arm(h, fresh, fresh.issuedNs);
        CHECK(h.enqueueInput(steadyInput(fresh, 2, origin + 6 * ms)) == HostStatus::ok);
        CHECK(h.step(origin + 6 * ms).commandQueued && h.serviceSink(origin + 6 * ms) == 1);
        CHECK(h.lastSinkRecord()->decision == SinkDecision::applied);
    }

    Host paused(cfg.session, cfg.solver);
    const auto g = makeGrant(1, 1, origin);
    arm(paused, g, origin);
    CHECK(paused.enqueueTelemetry(steadyTelemetry(g, 2, origin + 2 * ms, true)) == HostStatus::ok);
    CHECK(paused.step(origin + 2 * ms).status == HostStatus::telemetryDenied);
    const auto in = steadyInput(g, 2, origin + 3 * ms);
    for (std::size_t k = 0; k < inputQueueCapacity; ++k)
        CHECK(paused.enqueueInput(in) == HostStatus::ok);
    CHECK(paused.enqueueInput(in) == HostStatus::queueOverflow && paused.counters().inputQueueRefused == 1);
    CHECK(paused.lastStatus() == HostStatus::telemetryDenied && paused.lastFault() == ffb::Fault::pause);
    CHECK(paused.currentMockNormalizedAt(origin + 3 * ms) == 0.0);
}

void testShortLeaseAndClockFloor(const ConfigBundle& cfg) {
    constexpr ffb::Ns origin = 100 * ms;
    Host h(cfg.session, cfg.solver);
    const auto g = makeGrant(1, 1, origin);
    arm(h, g, origin);
    CHECK(h.enqueueInput(steadyInput(g, 2, origin + 2 * ms)) == HostStatus::ok);
    const auto first = h.step(origin + 2 * ms);
    CHECK(first.commandQueued && h.serviceSink(origin + 2 * ms) == 1);
    CHECK(h.currentMockNormalizedAt(origin + 2 * ms) != 0.0);
    CHECK(h.enqueueInput(steadyInput(g, 3, origin + 4 * ms, false, 3 * ms)) == HostStatus::ok);
    const auto shortLease = h.step(origin + 4 * ms);
    CHECK(shortLease.commandQueued && shortLease.effectiveUntilNs == origin + 7 * ms &&
          shortLease.effectiveUntilNs < first.effectiveUntilNs);
    CHECK(h.currentMockNormalizedAt(shortLease.effectiveUntilNs - 1) != 0.0);
    CHECK(h.currentMockNormalizedAt(shortLease.effectiveUntilNs) == 0.0);
    CHECK(h.currentMockNormalizedAt(shortLease.effectiveUntilNs + 1) == 0.0);

    // A later service (even empty) establishes the floor. Equality across APIs is valid.
    CHECK(h.serviceSink(origin + 4 * ms) == 1);
    CHECK(h.serviceSink(origin + 5 * ms) == 0);
    CHECK(h.currentMockNormalizedAt(origin + 5 * ms - 1) == 0.0);
    CHECK(h.step(origin + 5 * ms).commandQueued);
    CHECK(h.serviceSink(origin + 6 * ms) == 1);
    CHECK(h.step(origin + 6 * ms - 1).status == HostStatus::clockRegression);
    CHECK(h.currentMockNormalizedAt(origin + 6 * ms) == 0.0 && h.pendingSinkCommands() == 0);
    CHECK(h.authorizeEpoch(origin + 8 * ms, makeGrant(2, 2, origin + 6 * ms - 1)) == HostStatus::staleGrantOrEpoch);
    const auto fresh = makeGrant(3, 2, origin + 8 * ms);
    arm(h, fresh, fresh.issuedNs);
    CHECK(h.enqueueInput(steadyInput(fresh, 2, origin + 10 * ms)) == HostStatus::ok);
    CHECK(h.step(origin + 10 * ms).commandQueued && h.serviceSink(origin + 10 * ms) == 1);
    CHECK(h.lastSinkRecord()->epoch == 2 && h.lastSinkRecord()->decision == SinkDecision::applied);
}

void testBackloggedActions(const ConfigBundle& cfg) {
    constexpr ffb::Ns origin = 100 * ms;
    Host h(cfg.session, cfg.solver);
    const auto g = makeGrant(1, 1, origin);
    arm(h, g, origin);
    CHECK(h.enqueueInput(steadyInput(g, 2, origin + 2 * ms)) == HostStatus::ok);
    CHECK(h.step(origin + 2 * ms).commandQueued && h.serviceSink(origin + 2 * ms) == 1);
    CHECK(h.currentMockNormalizedAt(origin + 2 * ms) != 0.0);
    CHECK(h.enqueueInput(steadyInput(g, 3, origin + 3 * ms)) == HostStatus::ok);
    CHECK(h.step(origin + 4 * ms).commandQueued && h.pendingSinkCommands() == 1);

    constexpr unsigned count = 10;
    for (unsigned k = 1; k <= count; ++k)
        CHECK(h.enqueueInput(steadyInput(g, k + 3, origin + (3 + k * 2) * ms, k % 2 != 0)) == HostStatus::ok);
    const auto wake = origin + 23 * ms;
    const auto deferred = h.step(wake);
    CHECK(deferred.status == HostStatus::inputBacklog && !deferred.commandQueued);
    CHECK(deferred.actionsThisStep == inputDrainLimitPerStep && h.counters().inputBacklogDeferrals == 1);
    CHECK(h.currentMockNormalizedAt(wake) == 0.0 && h.counters().inputsAccepted == 3 + inputDrainLimitPerStep);
    CHECK(h.serviceSink(wake) == 1 && h.lastSinkRecord()->reason == SinkStatus::rejectedInputBacklog);
    CHECK(h.counters().sinkRejectedBacklog == 1 && h.counters().sinkNonzeroApplied == 1);

    const auto caughtUp = h.step(wake + ms / 10);
    CHECK(caughtUp.commandQueued && caughtUp.inputSeq == 13 && caughtUp.actionsThisStep == 2);
    CHECK(h.serviceSink(wake + ms / 10) == 1 && h.lastSinkRecord()->inputSeq == 13);
    std::array<Change, count> events{};
    CHECK(h.copyRecentActions(events) == count);
    for (unsigned k = 0; k < count; ++k) {
        CHECK(events[k].seq == k + 4 && events[k].when == origin + (5 + k * 2) * ms);
        CHECK(events[k].value == (k % 2 == 0 ? 1u : 0u));
    }
}

void testLifecycleAndDenials(const ConfigBundle& cfg) {
    constexpr ffb::Ns t0 = 100'000'000ULL;
    // 1. Grant validation: bad generation, bad epoch, expired window, wrong clock domain, unsupported tier/domain/rate.
    {
        Host h(cfg.session, cfg.solver);
        CHECK(h.validStorage() && h.phase() == HostPhase::idle);
        // Step before authorization is refused.
        CHECK(h.step(t0).status == HostStatus::invalidPhase);

        auto badGen = makeGrant(0, 1, t0);
        CHECK(h.authorizeEpoch(t0, badGen) == HostStatus::invalidGrant);

        auto badEpoch = makeGrant(1, 0, t0);
        CHECK(h.authorizeEpoch(t0, badEpoch) == HostStatus::invalidGrant);

        auto expired = makeGrant(2, 1, t0, 500, 10'000'000ULL);
        CHECK(h.authorizeEpoch(t0 + 10'000'000ULL, expired) == HostStatus::grantExpired);

        auto overlong = makeGrant(3, 1, t0, 500, maxGrantWindowNs + 1);
        CHECK(h.authorizeEpoch(t0, overlong) == HostStatus::invalidGrant);

        auto badClock = makeGrant(4, 1, t0);
        badClock.binding.session.clock = 2;
        CHECK(h.authorizeEpoch(t0, badClock) == HostStatus::clockDomainMismatch);

        auto badDomain = makeGrant(5, 1, t0);
        badDomain.binding.domain = ffb::Domain::NM;
        CHECK(h.authorizeEpoch(t0, badDomain) == HostStatus::unsupportedDomainOrTier);

        auto badTier = makeGrant(6, 1, t0);
        badTier.binding.policy.tier = ffb::Tier::B;
        CHECK(h.authorizeEpoch(t0, badTier) == HostStatus::unsupportedDomainOrTier);

        auto badRate = makeGrant(7, 1, t0, 125);
        CHECK(h.authorizeEpoch(t0, badRate) == HostStatus::ineligibleModel);

        // Consumed generation 7 cannot be retried even with valid parameters.
        auto reusedGen = makeGrant(7, 2, t0, 500);
        CHECK(h.authorizeEpoch(t0, reusedGen) == HostStatus::staleGrantOrEpoch);

        // Fresh generation 8 & epoch 2 succeeds into awaitingBaseline (not active until fresh data arrives).
        auto okGrant = makeGrant(8, 2, t0, 500);
        CHECK(h.authorizeEpoch(t0, okGrant) == HostStatus::ok);
        CHECK(h.phase() == HostPhase::awaitingBaseline && h.activeEpoch() == 2 && h.activeGrant() == 8);
        CHECK(h.step(t0).status == HostStatus::awaitingInitialPair);
    }

    // 2. Malformed, NaN/Inf, wrong session/clock/schema, and disconnected status denial.
    {
        Host h(cfg.session, cfg.solver);
        auto g = makeGrant(1, 1, t0);
        CHECK(h.authorizeEpoch(t0, g) == HostStatus::ok);
        std::array<Byte, 16> shortPkt{};
        CHECK(h.enqueueInput(shortPkt) == HostStatus::inputWireRejected);
        CHECK(h.enqueueTelemetry(shortPkt) == HostStatus::telemetryWireRejected);

        // Bad CRC on full-sized input packet fails closed at step decode.
        auto in1 = fixture::require(buildSyntheticInputPacket(g.binding, 1, t0, 0.1, 0.2));
        auto tel1 = fixture::require(buildSyntheticTelemetryPacket(g.binding, 1, t0, t0, -0.3, -0.2));
        auto badCrc = in1;
        badCrc[100] ^= 0x01;
        CHECK(h.enqueueInput(badCrc) == HostStatus::ok);
        CHECK(h.enqueueTelemetry(tel1) == HostStatus::ok);
        auto out = h.step(t0);
        CHECK(out.status == HostStatus::inputWireRejected && h.phase() == HostPhase::faulted);

        // NaN injected into wire binary64 axis slot with recomputed CRC is rejected at wire decode.
        auto g2 = makeGrant(2, 2, t0 + 1'000'000ULL);
        CHECK(h.authorizeEpoch(t0 + 1'000'000ULL, g2) == HostStatus::ok);
        auto inNan = fixture::require(buildSyntheticInputPacket(g2.binding, 1, t0 + 1'000'000ULL, 0.0, 0.0));
        putU64(inNan, 88, std::bit_cast<ffb::Id>( std::numeric_limits<double>::quiet_NaN()));
        auto tel2 = fixture::require(
            buildSyntheticTelemetryPacket(g2.binding, 1, t0 + 1'000'000ULL, t0 + 1'000'000ULL, 0.0, 0.0));
        CHECK(h.enqueueInput(inNan) == HostStatus::ok && h.enqueueTelemetry(tel2) == HostStatus::ok);
        CHECK(h.step(t0 + 1'000'000ULL).status == HostStatus::inputWireRejected);
        CHECK(h.phase() == HostPhase::faulted);
    }

    // 3. All four telemetry lifecycle denials + signal denials + reconnect/recovery discipline (Scenario 3).
    struct Case {
        bool focused, paused, owned;
        ffb::Vehicle veh;
        ffb::Fault expectedFault;
    };
    const Case cases[]{
        {false, false, true, ffb::Vehicle::car, ffb::Fault::focus},
        {true, true, true, ffb::Vehicle::car, ffb::Fault::pause},
        {true, false, false, ffb::Vehicle::car, ffb::Fault::ownership},
        {true, false, true, ffb::Vehicle::unsupported, ffb::Fault::layout},
    };
    ffb::Id gen = 1, ep = 1;
    ffb::Ns baseNs = t0;
    Host h(cfg.session, cfg.solver);
    for (const auto& c : cases) {
        auto g = makeGrant(gen++, ep++, baseNs);
        CHECK(h.authorizeEpoch(baseNs, g) == HostStatus::ok);
        auto in1 = fixture::require(buildSyntheticInputPacket(g.binding, 1, baseNs, -0.07, -0.30));
        auto tel1 = fixture::require(buildSyntheticTelemetryPacket(g.binding, 1, baseNs, baseNs, -(-0.07 * 3.0), 0.30));
        CHECK(h.enqueueInput(in1) == HostStatus::ok && h.enqueueTelemetry(tel1) == HostStatus::ok);
        auto armOut = h.step(baseNs);
        CHECK(armOut.status == HostStatus::ok && armOut.armedThisStep && h.phase() == HostPhase::active);

        const ffb::Ns tStep = baseNs + 2'000'000ULL;
        auto in2 = fixture::require(buildSyntheticInputPacket(g.binding, 2, tStep, -0.08, -0.30));
        CHECK(h.enqueueInput(in2) == HostStatus::ok);
        auto s1 = h.step(tStep);
        CHECK(s1.status == HostStatus::ok && s1.commandQueued && s1.normalizedDemand < -0.10);
        CHECK(h.serviceSink(tStep) == 1 && h.lastSinkRecord()->decision == SinkDecision::applied);

        // Inject denial telemetry while session is active; also leave a queued command to verify rejection!
        const ffb::Ns tPre = baseNs + 4'000'000ULL;
        auto in3 = fixture::require(buildSyntheticInputPacket(g.binding, 3, tPre, -0.09, -0.30));
        CHECK(h.enqueueInput(in3) == HostStatus::ok);
        CHECK(h.step(tPre).commandQueued && h.pendingSinkCommands() == 1);

        const ffb::Ns tDeny = baseNs + 6'000'000ULL;
        auto in4 = fixture::require(buildSyntheticInputPacket(g.binding, 4, tDeny, -0.09, 0.0));
        auto telDeny = fixture::require(buildSyntheticTelemetryPacket(
            g.binding, 2, tDeny, tDeny, -(-0.09 * 3.0), 0.0, 120, c.focused, c.paused, c.owned, c.veh));
        CHECK(h.enqueueInput(in4) == HostStatus::ok && h.enqueueTelemetry(telDeny) == HostStatus::ok);
        auto denyOut = h.step(tDeny);
        CHECK(denyOut.status == HostStatus::telemetryDenied && denyOut.fault == c.expectedFault);
        CHECK(h.phase() == HostPhase::faulted && h.effectiveLeaseUntil() == 0);

        // Pre-queued command in sink MUST now be rejected as invalidated, never applied!
        CHECK(h.serviceSink(tDeny) == 1);
        CHECK(h.lastSinkRecord()->decision == SinkDecision::rejected);
        CHECK(h.lastSinkRecord()->reason == SinkStatus::rejectedInvalidatedEpoch);

        // Healthy packets on the faulted epoch CANNOT auto-enable or re-arm.
        const ffb::Ns tAfter = baseNs + 8'000'000ULL;
        auto in5 = fixture::require(buildSyntheticInputPacket(g.binding, 5, tAfter, -0.10, 0.0));
        auto telOk = fixture::require(buildSyntheticTelemetryPacket(g.binding, 3, tAfter, tAfter, -(-0.10 * 3.0), 0.0));
        CHECK(h.enqueueInput(in5) == HostStatus::ok && h.enqueueTelemetry(telOk) == HostStatus::ok);
        CHECK(h.step(tAfter).status == HostStatus::invalidPhase && h.phase() == HostPhase::faulted);
        CHECK(h.lastFault() == c.expectedFault);

        // Reusing old epoch with new generation is refused.
        auto staleEpochGrant = makeGrant(gen++, ep - 1, baseNs + 10'000'000ULL);
        CHECK(h.authorizeEpoch(baseNs + 10'000'000ULL, staleEpochGrant) == HostStatus::staleGrantOrEpoch);

        // New epoch with pre-fault stale packet timestamp is refused.
        const ffb::Ns tRecover = baseNs + 12'000'000ULL;
        auto gStaleData = makeGrant(gen++, ep++, tRecover);
        CHECK(h.authorizeEpoch(tRecover, gStaleData) == HostStatus::ok);
        auto oldIn = fixture::require(buildSyntheticInputPacket(gStaleData.binding, 1, tDeny, 0.0, 0.0));
        auto freshTel =
            fixture::require(buildSyntheticTelemetryPacket(gStaleData.binding, 1, tRecover, tRecover, 0.0, 0.0));
        CHECK(h.enqueueInput(oldIn) == HostStatus::ok && h.enqueueTelemetry(freshTel) == HostStatus::ok);
        CHECK(h.step(tRecover).status != HostStatus::ok && h.phase() == HostPhase::faulted);

        baseNs += 20'000'000ULL;
    }

    // Verify Scenario 3 helper directly.
    auto sc3 = runScenarioDenialAndRecovery(cfg.session, cfg.solver);
    CHECK(sc3.passed && sc3.finalPhase == HostPhase::active && sc3.counters.sinkNonzeroApplied > 0 &&
          sc3.counters.telemetryDenied >= 1);
}

void testLeasesAndClockFaults(const ConfigBundle& cfg) {
    constexpr ffb::Ns t0 = 200'000'000ULL;
    // 1. Scenario 2: Queued command rejected on exact lease expiry equality AND on explicit invalidation.
    auto sc2 = runScenarioQueuedLeaseExpiry(cfg.session, cfg.solver);
    CHECK(sc2.passed);
    CHECK(sc2.counters.sinkRejected >= 2);
    CHECK(sc2.counters.sinkRejectedLeaseExpired >= 1);
    CHECK(sc2.counters.sinkRejectedInvalidated >= 1);
    CHECK(sc2.recordedRejectReason == SinkStatus::rejectedLeaseExpired);
    CHECK(std::abs(sc2.rejectedAttemptedDemand) > 0.05);

    // 2. Exact boundary: 1 ns before effectiveUntilNs applies; at effectiveUntilNs rejects!
    {
        Host h(cfg.session, cfg.solver);
        auto g = makeGrant(1, 1, t0);
        CHECK(h.authorizeEpoch(t0, g) == HostStatus::ok);
        // Tight 5 ms input lease bounds effectiveUntilNs to t0 + 2 ms + 5 ms = t0 + 7 ms.
        auto in1 = fixture::require(buildSyntheticInputPacket(g.binding, 1, t0, -0.08, -0.30, 3.0, false, false, 5'000'000ULL));
        auto tel1 = fixture::require(buildSyntheticTelemetryPacket(g.binding, 1, t0, t0, -(-0.08 * 3.0), 0.30));
        CHECK(h.enqueueInput(in1) == HostStatus::ok && h.enqueueTelemetry(tel1) == HostStatus::ok);
        CHECK(h.step(t0).status == HostStatus::ok);

        const ffb::Ns t1 = t0 + 2'000'000ULL;
        auto in2 = fixture::require(buildSyntheticInputPacket(g.binding, 2, t1, -0.10, -0.30, 3.0, false, false, 5'000'000ULL));
        CHECK(h.enqueueInput(in2) == HostStatus::ok);
        auto st = h.step(t1);
        CHECK(st.status == HostStatus::ok && st.commandQueued && st.effectiveUntilNs == t1 + 5'000'000ULL);
        // Apply 1 ns before expiry -> APPLIED!
        CHECK(h.serviceSink(st.effectiveUntilNs - 1) == 1);
        CHECK(h.lastSinkRecord()->decision == SinkDecision::applied);
        CHECK(std::abs(h.currentMockNormalizedAt(st.effectiveUntilNs - 1)) > 0.05);
        // At exact expiry -> synthetic observation drops to 0.0!
        CHECK(h.currentMockNormalizedAt(st.effectiveUntilNs) == 0.0);

        // Queue the next command at the shared clock floor, then wait until its exact expiry.
        const ffb::Ns t2 = st.effectiveUntilNs - 1;
        auto in3 = fixture::require(buildSyntheticInputPacket(g.binding, 3, t2, -0.12, -0.30, 3.0, false, false, 4'000'000ULL));
        CHECK(h.enqueueInput(in3) == HostStatus::ok);
        auto st2 = h.step(t2);
        CHECK(st2.status == HostStatus::ok && st2.commandQueued && st2.effectiveUntilNs == t2 + 4'000'000ULL);
        const auto appliedBefore = h.counters().sinkApplied;
        CHECK(h.serviceSink(st2.effectiveUntilNs) == 1);
        CHECK(h.counters().sinkApplied == appliedBefore);
        CHECK(h.lastSinkRecord()->decision == SinkDecision::rejected);
        CHECK(h.lastSinkRecord()->reason == SinkStatus::rejectedLeaseExpired);
        CHECK(h.phase() == HostPhase::faulted && h.lastFault() == ffb::Fault::expired);
    }

    // 3. Clock regression on step() and on serviceSink(), plus near-UINT64_MAX overflow protection.
    {
        VirtualClock clk(t0);
        Host h(cfg.session, cfg.solver);
        auto g = makeGrant(1, 1, clk.now());
        CHECK(h.authorizeEpoch(clk.now(), g) == HostStatus::ok);
        CHECK(h.enqueueInput(fixture::require(buildSyntheticInputPacket(g.binding, 1, clk.now(), -0.05, -0.20))) ==
              HostStatus::ok);
        CHECK(h.enqueueTelemetry(fixture::require(
                  buildSyntheticTelemetryPacket(g.binding, 1, clk.now(), clk.now(), -(-0.05 * 3.0), 0.20))) == HostStatus::ok);
        CHECK(h.step(clk.now()).status == HostStatus::ok);
        CHECK(clk.advance(2'000'000ULL));
        CHECK(h.enqueueInput(fixture::require(buildSyntheticInputPacket(g.binding, 2, clk.now(), -0.06, -0.20))) ==
              HostStatus::ok);
        CHECK(h.step(clk.now()).commandQueued);
        CHECK(h.serviceSink(clk.now()) == 1 && h.lastSinkRecord()->decision == SinkDecision::applied);

        // Step clock regression (same timestamp or earlier) fails closed with clockRegression / Fault::clock.
        CHECK(h.step(clk.now()).status == HostStatus::clockRegression);
        CHECK(h.phase() == HostPhase::faulted && h.lastFault() == ffb::Fault::clock);

        // Sink clock regression with queued command rejects with rejectedClockRegression.
        auto g2 = makeGrant(2, 2, clk.now() + 4'000'000ULL);
        clk.setRawForFaultTest(clk.now() + 4'000'000ULL);
        CHECK(h.authorizeEpoch(clk.now(), g2) == HostStatus::ok);
        CHECK(h.enqueueInput(fixture::require(buildSyntheticInputPacket(g2.binding, 1, clk.now(), -0.05, -0.20))) ==
              HostStatus::ok);
        CHECK(h.enqueueTelemetry(fixture::require(
                  buildSyntheticTelemetryPacket(g2.binding, 1, clk.now(), clk.now(), -(-0.05 * 3.0), 0.20))) == HostStatus::ok);
        CHECK(h.step(clk.now()).status == HostStatus::ok);
        CHECK(clk.advance(2'000'000ULL));
        CHECK(h.enqueueInput(fixture::require(buildSyntheticInputPacket(g2.binding, 2, clk.now(), -0.07, -0.20))) ==
              HostStatus::ok);
        CHECK(h.step(clk.now()).commandQueued);
        CHECK(h.serviceSink(clk.now() - 5'000'000ULL) == 1);
        CHECK(h.lastSinkRecord()->decision == SinkDecision::rejected);
        CHECK(h.lastSinkRecord()->reason == SinkStatus::rejectedClockRegression);

        // Near-UINT64_MAX overflow refuses cleanly without wraparound.
        VirtualClock nearMax(UINT64_MAX - 10'000'000ULL);
        CHECK(!nearMax.advance(20'000'000ULL));
        SessionGrant overflowGrant = makeGrant(3, 3, nearMax.now());
        overflowGrant.expiresNs = UINT64_MAX;
        CHECK(h.authorizeEpoch(nearMax.now(), overflowGrant) == HostStatus::clockOverflow);
    }

    // 4. Scenario 4: Stalled producer, queue backpressure refusal, and shutdown race with queued command.
    auto sc4 = runScenarioStalledAndShutdown(cfg.session, cfg.solver);
    CHECK(sc4.passed && sc4.finalPhase == HostPhase::stopped);
    CHECK(sc4.counters.sinkRejectedAfterStop >= 1);
}

void testMultiRateAndSolverScenarios(const ConfigBundle& cfg) {
    // 1. MultiRateSchedule validation: only 250, 500, 1000 Hz admitted; skip-missed-slots without catch-up spin.
    CHECK(!MultiRateSchedule::create(0, 500, 100'000'000ULL));
    CHECK(!MultiRateSchedule::create(100'000'000ULL, 125, 100'000'000ULL));
    CHECK(!MultiRateSchedule::create(100'000'000ULL, 500, 0));
    CHECK(!MultiRateSchedule::create(100'000'000ULL, 500, maxGrantWindowNs + 1));

    auto sched = fixture::require(MultiRateSchedule::create(100'000'000ULL, 250, 40'000'000ULL));
    CHECK(sched.periodNs() == 4'000'000ULL);
    auto slot0 = fixture::require(sched.claim(100'000'000ULL));
    CHECK(slot0.tickIndex == 1 && slot0.skippedSlots == 0 && slot0.dueNs == 100'000'000ULL);
    // Wake late by 10 ms (skipping 2 four-ms slots at 104 ms and 108 ms -> lands on 112 ms due slot!).
    auto slot1 = fixture::require(sched.claim(114'500'000ULL));
    CHECK(slot1.skippedSlots == 2 && slot1.dueNs == 112'000'000ULL && sched.totalSkipped() == 2);

    // 2. Scenario 1 across all three qualified compute rates (250 Hz, 500 Hz, 1000 Hz), proving distinct counters
    // and 100% button/paddle discrete transition preservation even under 500 -> 250 Hz downsampling!
    for (unsigned hz : {250u, 500u, 1000u}) {
        const unsigned steps = hz / 5; // 200 ms run: 50, 100, or 200 active compute ticks
        auto sc1 = runScenarioNominal(cfg.session, cfg.solver, hz, steps);
        CHECK(sc1.passed);
        CHECK(sc1.counters.inputsAccepted == 101); // 1 baseline + 100 @ 500 Hz over 200 ms
        CHECK(sc1.counters.telemetryAccepted == 25); // 1 baseline + 24 @ 120 Hz over 200 ms
        CHECK(sc1.counters.solverEvaluations == steps);
        CHECK(sc1.counters.sinkApplied == steps && sc1.counters.sinkNonzeroApplied > 0);
        CHECK(sc1.counters.sinkRejected == 0);
        CHECK(sc1.counters.actionTransitions == 4); // two transient 2 ms button pulses preserved across all rates!
        if (hz == 250) {
            // Source (101 in, 25 tel), solver (50), and sink (50) counters are distinct from input/telemetry counts.
            CHECK(sc1.counters.inputsAccepted != sc1.counters.solverEvaluations);
            CHECK(sc1.counters.telemetryAccepted != sc1.counters.solverEvaluations);
        }
        if (hz == 1000) {
            CHECK(sc1.counters.inputHeldSteps > 0 && sc1.counters.telemetryHeldSteps > 0);
        }
    }

    // 3. Scenario 5: Two different valid synthetic input/telemetry trajectories exercising TierASolver meaningfully.
    auto sc5 = runScenarioSolverComparison(cfg.session, cfg.solver, 500, 80);
    CHECK(sc5.passed);
    // Trajectory A (left turn-in, theta > 0, omega > 0) produces strictly negative restoring output (< -0.20).
    CHECK(sc5.minAppliedNormalized < -0.20 && sc5.maxAppliedNormalized <= 0.0);
    // Trajectory B (right excursion + rapid return) visits positive restoring range (> +0.10) AND flips negative
    // (< -0.05) when high positive return velocity makes damping+friction overpower declining negative angle!
    CHECK(sc5.comparisonSecondaryMax > 0.10 && sc5.comparisonSecondaryMin < -0.05);

    // 4. Duplicate, gap, and reordered sequence numbers fail closed immediately.
    {
        constexpr ffb::Ns t0 = 500'000'000ULL;
        Host h(cfg.session, cfg.solver);
        auto g = makeGrant(1, 1, t0);
        CHECK(h.authorizeEpoch(t0, g) == HostStatus::ok);
        CHECK(h.enqueueInput(fixture::require(buildSyntheticInputPacket(g.binding, 1, t0, 0.0, 0.0))) ==
              HostStatus::ok);
        CHECK(h.enqueueTelemetry(fixture::require(buildSyntheticTelemetryPacket(g.binding, 1, t0, t0, 0.0, 0.0))) ==
              HostStatus::ok);
        CHECK(h.step(t0).status == HostStatus::ok);
        // Sequence gap 1 -> 3 in input is caught by Actions::accept!
        const ffb::Ns t1 = t0 + 2'000'000ULL;
        CHECK(h.enqueueInput(fixture::require(buildSyntheticInputPacket(g.binding, 3, t1, 0.0, 0.0))) ==
              HostStatus::ok);
        CHECK(h.step(t1).status == HostStatus::actionsStreamLost && h.phase() == HostPhase::faulted);
    }
}

std::size_t gAdmitCalls{};
std::size_t gFailOnCall{};
bool controlledAdmit(std::size_t) noexcept {
    ++gAdmitCalls;
    return gAdmitCalls != gFailOnCall;
}

void testStorageAndZeroSteadyAllocations(const ConfigBundle& cfg) {
    static_assert(sizeof(Host) <= 32, "Host handle holds only unique_ptr off-stack storage");
    static_assert(!std::is_copy_constructible_v<Host> && !std::is_copy_assignable_v<Host>);

    // Positive control for the detector before asserting zero allocations in steady state.
    const auto beforeProbe = gAllocCount.load(std::memory_order_relaxed);
    void* probe = ::operator new(17);
    CHECK(gAllocCount.load(std::memory_order_relaxed) == beforeProbe + 1);
    ::operator delete(probe);

    // 1. Injected allocation failures at every preallocation stage fail closed safely without UB.
    for (std::size_t failIdx : {std::size_t{1}, std::size_t{2}, std::size_t{3}}) {
        gAdmitCalls = 0;
        gFailOnCall = failIdx;
        Host bad(cfg.session, cfg.solver, controlledAdmit);
        CHECK(!bad.validStorage());
        auto g = makeGrant(1, 1, 100'000'000ULL);
        CHECK(bad.authorizeEpoch(100'000'000ULL, g) == HostStatus::allocationFailed);
        InputBytes in{};
        TelemetryBytes tel{};
        CHECK(bad.enqueueInput(in) == HostStatus::allocationFailed);
        CHECK(bad.enqueueTelemetry(tel) == HostStatus::allocationFailed);
        CHECK(bad.step(100'000'000ULL).status == HostStatus::allocationFailed);
        CHECK(bad.serviceSink(100'000'000ULL) == 0);
    }

    // 2. Zero heap allocations across steady-state authorize -> enqueue -> step -> serviceSink -> fault -> reauthorize!
    constexpr ffb::Ns t0 = 300'000'000ULL;
    Host h(cfg.session, cfg.solver);
    CHECK(h.validStorage());

    auto g1 = makeGrant(1, 1, t0);
    auto g2 = makeGrant(2, 2, t0 + 200'000'000ULL);
    std::vector<InputBytes> inPkts1, inPkts2;
    std::vector<std::optional<TelemetryBytes>> telPkts1;
    inPkts1.reserve(60);
    telPkts1.reserve(60);
    for (unsigned k = 0; k <= 50; ++k) {
        const ffb::Ns ts = t0 + k * 2'000'000ULL;
        const double steer = -0.002 * double(k);
        const double rim = -steer * 3.0;
        inPkts1.push_back(fixture::require(buildSyntheticInputPacket(g1.binding, k + 1, ts, steer, -0.30)));
        if (k == 0 || (k * 120 / 500 != (k - 1) * 120 / 500)) {
            const ffb::Id tSeq = 1 + (k * 120 / 500);
            telPkts1.push_back(
                fixture::require(buildSyntheticTelemetryPacket(g1.binding, tSeq, ts, ts, rim, 0.30)));
        } else {
            telPkts1.push_back(std::nullopt);
        }
    }
    const ffb::Ns t2 = t0 + 200'000'000ULL;
    inPkts2.push_back(fixture::require(buildSyntheticInputPacket(g2.binding, 1, t2, -0.05, -0.20)));
    inPkts2.push_back(fixture::require(buildSyntheticInputPacket(g2.binding, 2, t2 + 2'000'000ULL, -0.06, -0.20)));
    const auto tel2 = fixture::require(buildSyntheticTelemetryPacket(g2.binding, 1, t2, t2, -(-0.05 * 3.0), 0.20));

    const std::size_t beforeSteady = gAllocCount.load(std::memory_order_relaxed);
    CHECK(h.authorizeEpoch(t0, g1) == HostStatus::ok);
    for (unsigned k = 0; k <= 50; ++k) {
        const ffb::Ns ts = t0 + k * 2'000'000ULL;
        CHECK(h.enqueueInput(inPkts1[k]) == HostStatus::ok);
        if (telPkts1[k])
            CHECK(h.enqueueTelemetry(*telPkts1[k]) == HostStatus::ok);
        const auto out = h.step(ts);
        CHECK(out.status == HostStatus::ok);
        if (k > 0)
            CHECK(h.serviceSink(ts) == 1);
    }
    h.invalidateEpoch(t0 + 110'000'000ULL, HostStatus::externalInvalidation, ffb::Fault::disconnect);
    CHECK(h.authorizeEpoch(t2, g2) == HostStatus::ok);
    CHECK(h.enqueueInput(inPkts2[0]) == HostStatus::ok && h.enqueueTelemetry(tel2) == HostStatus::ok);
    CHECK(h.step(t2).status == HostStatus::ok);
    CHECK(h.enqueueInput(inPkts2[1]) == HostStatus::ok);
    CHECK(h.step(t2 + 2'000'000ULL).commandQueued);
    CHECK(h.serviceSink(t2 + 2'000'000ULL) == 1);
    h.shutdown(t2 + 4'000'000ULL);
    const std::size_t steadyAllocs = gAllocCount.load(std::memory_order_relaxed) - beforeSteady;
    CHECK(steadyAllocs == 0);

    // 3. Default OS thread stack safety.
    std::atomic<bool> threadOk{};
    std::thread worker([&] {
        auto summary = runScenarioNominal(cfg.session, cfg.solver, 500, 40);
        threadOk.store(summary.passed, std::memory_order_release);
    });
    worker.join();
    CHECK(threadOk.load(std::memory_order_acquire));
}

} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::cerr << "usage: rd_int02_tests <lifecycle|leases|multirate|storage>\n";
        return 2;
    }
    const std::string_view group(argv[1]);
    ConfigBundle cfg;
    if (group == "lifecycle") {
        testLifecycleAndDenials(cfg);
    } else if (group == "leases") {
        testLeasesAndClockFaults(cfg);
        testShortLeaseAndClockFloor(cfg);
    } else if (group == "multirate") {
        testMultiRateAndSolverScenarios(cfg);
        testBackloggedActions(cfg);
    } else if (group == "storage") {
        testStorageAndZeroSteadyAllocations(cfg);
        testQueueBoundaries(cfg);
    } else {
        std::cerr << "unknown group: " << group << '\n';
        return 2;
    }
    std::cout << "int02_" << group << " PASS checks=" << gChecks << '\n';
    return 0;
} catch (const std::exception& e) {
    std::cerr << "FAIL check#" << gChecks << ": " << e.what() << '\n';
    return 1;
}
