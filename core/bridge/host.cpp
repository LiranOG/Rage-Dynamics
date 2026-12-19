// SPDX-License-Identifier: GPL-3.0-only
#include "core/bridge/host.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <locale>
#include <mutex>
#include <new>
#include <sstream>
#include <thread>

namespace rd::bridge::int02 {

namespace {

template <class Item, std::size_t Capacity> class BoundedRing final {
    static_assert(Capacity > 0 && Capacity <= 256);
    std::mutex mutex_;
    std::array<Item, Capacity> slots_{};
    std::size_t head_{}, count_{};
    bool overflowed_{};

  public:
    BoundedRing() = default;
    BoundedRing(const BoundedRing&) = delete;
    BoundedRing& operator=(const BoundedRing&) = delete;

    void reset() noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        head_ = 0;
        count_ = 0;
        overflowed_ = false;
    }

    Result pushCopy(const Item& item, std::size_t& depthOut) noexcept {
        std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
        if (!lock.owns_lock())
            return Result::busy;
        if (overflowed_ || count_ == Capacity) {
            overflowed_ = true;
            return Result::lost;
        }
        slots_[(head_ + count_) % Capacity] = item;
        ++count_;
        depthOut = count_;
        return Result::ok;
    }

    Result pushBytes(View bytes, std::size_t& depthOut) noexcept {
        std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
        if (!lock.owns_lock())
            return Result::busy;
        if (bytes.size() != sizeof(Item))
            return Result::lost;
        if (overflowed_ || count_ == Capacity) {
            overflowed_ = true;
            return Result::lost;
        }
        auto& dst = slots_[(head_ + count_) % Capacity];
        std::memcpy(dst.data(), bytes.data(), sizeof(Item));
        ++count_;
        depthOut = count_;
        return Result::ok;
    }

    Result pop(Item& out, bool discardOverflow = false) noexcept {
        std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
        if (!lock.owns_lock())
            return Result::busy;
        if (overflowed_ && !discardOverflow)
            return Result::lost;
        if (count_ == 0)
            return Result::empty;
        out = slots_[head_];
        head_ = (head_ + 1) % Capacity;
        --count_;
        return Result::ok;
    }

    std::size_t size() noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return count_;
    }

    void clearOverflowAfterDrain() noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        if (count_ == 0)
            overflowed_ = false;
    }

    bool overflowed() noexcept {
        std::lock_guard<std::mutex> lock(mutex_);
        return overflowed_;
    }
};

template <class Record, std::size_t Capacity> class AuditRing final {
    std::array<Record, Capacity> rows_{};
    std::size_t head_{}, count_{};

  public:
    void clear() noexcept { head_ = count_ = 0; }
    void append(const Record& r) noexcept {
        if (count_ < Capacity) {
            rows_[(head_ + count_) % Capacity] = r;
            ++count_;
        } else {
            rows_[head_] = r;
            head_ = (head_ + 1) % Capacity;
        }
    }
    std::optional<Record> latest() const noexcept {
        if (count_ == 0)
            return std::nullopt;
        return rows_[(head_ + count_ - 1) % Capacity];
    }
    std::size_t copyRecent(std::span<Record> dst) const noexcept {
        const std::size_t n = std::min(count_, dst.size());
        const std::size_t offset = count_ - n;
        for (std::size_t i = 0; i < n; ++i)
            dst[i] = rows_[(head_ + offset + i) % Capacity];
        return n;
    }
};

void setTelemetryField(ffb::TelemetryFrame& t, unsigned n, ffb::Payload v, unsigned lane = 0) noexcept {
    t.present |= ffb::tel(n);
    t.valid |= ffb::tel(n);
    if (ffb::registry[n - 1].wheel) {
        t.wheelPresent[lane] |= ffb::tel(n);
        t.wheelValid[lane] |= ffb::tel(n);
    }
    t.fields[n - 1][lane] = {v, t.header.sampled, ffb::Quality::verified, ffb::Provenance::SYNTHETIC, n};
}

} // namespace

std::optional<MultiRateSchedule> MultiRateSchedule::create(ffb::Ns originNs, unsigned computeHz,
                                                           ffb::Ns durationNs) noexcept {
    if (!originNs || (computeHz != 250 && computeHz != 500 && computeHz != 1000) || !durationNs ||
        durationNs > maxGrantWindowNs || originNs > UINT64_MAX - durationNs - ffb::second)
        return std::nullopt;
    return MultiRateSchedule(originNs, originNs + durationNs, ffb::second / computeHz);
}

std::optional<ClaimedSlot> MultiRateSchedule::claim(ffb::Ns wakeNs) noexcept {
    if (wakeNs < nextNs_ || wakeNs >= endNs_ || nextNs_ >= endNs_)
        return std::nullopt;
    const auto skipped = static_cast<std::size_t>((wakeNs - nextNs_) / periodNs_);
    const ffb::Ns due = nextNs_ + ffb::Ns(skipped) * periodNs_;
    if (due >= endNs_) {
        nextNs_ = endNs_;
        return std::nullopt;
    }
    const ffb::Ns deadline = due + periodNs_;
    ClaimedSlot slot{++claimed_, nextNs_, due, deadline, skipped};
    totalSkipped_ += skipped;
    nextNs_ = deadline;
    return slot;
}

const char* phaseName(HostPhase p) noexcept {
    switch (p) {
    case HostPhase::idle:
        return "idle";
    case HostPhase::awaitingBaseline:
        return "awaitingBaseline";
    case HostPhase::active:
        return "active";
    case HostPhase::faulted:
        return "faulted";
    case HostPhase::stopped:
        return "stopped";
    }
    return "unknown";
}

const char* statusName(HostStatus s) noexcept {
    switch (s) {
    case HostStatus::ok:
        return "ok";
    case HostStatus::allocationFailed:
        return "allocationFailed";
    case HostStatus::hostStopped:
        return "hostStopped";
    case HostStatus::invalidPhase:
        return "invalidPhase";
    case HostStatus::invalidGrant:
        return "invalidGrant";
    case HostStatus::staleGrantOrEpoch:
        return "staleGrantOrEpoch";
    case HostStatus::grantExpired:
        return "grantExpired";
    case HostStatus::clockDomainMismatch:
        return "clockDomainMismatch";
    case HostStatus::clockRegression:
        return "clockRegression";
    case HostStatus::clockOverflow:
        return "clockOverflow";
    case HostStatus::ineligibleModel:
        return "ineligibleModel";
    case HostStatus::unsupportedDomainOrTier:
        return "unsupportedDomainOrTier";
    case HostStatus::queueBusy:
        return "queueBusy";
    case HostStatus::queueOverflow:
        return "queueOverflow";
    case HostStatus::awaitingInitialPair:
        return "awaitingInitialPair";
    case HostStatus::inputWireRejected:
        return "inputWireRejected";
    case HostStatus::telemetryWireRejected:
        return "telemetryWireRejected";
    case HostStatus::telemetryDenied:
        return "telemetryDenied";
    case HostStatus::actionsStreamLost:
        return "actionsStreamLost";
    case HostStatus::monitorTripped:
        return "monitorTripped";
    case HostStatus::coherenceRejected:
        return "coherenceRejected";
    case HostStatus::sequenceOrderRejected:
        return "sequenceOrderRejected";
    case HostStatus::leaseExpired:
        return "leaseExpired";
    case HostStatus::solverRejected:
        return "solverRejected";
    case HostStatus::sessionRejected:
        return "sessionRejected";
    case HostStatus::effectiveCheckRejected:
        return "effectiveCheckRejected";
    case HostStatus::sinkQueueRefused:
        return "sinkQueueRefused";
    case HostStatus::externalInvalidation:
        return "externalInvalidation";
    case HostStatus::inputBacklog:
        return "inputBacklog";
    }
    return "unknown";
}

const char* faultName(ffb::Fault f) noexcept {
    switch (f) {
    case ffb::Fault::none:
        return "none";
    case ffb::Fault::emergency:
        return "emergency";
    case ffb::Fault::disconnect:
        return "disconnect";
    case ffb::Fault::focus:
        return "focus";
    case ffb::Fault::pause:
        return "pause";
    case ffb::Fault::ownership:
        return "ownership";
    case ffb::Fault::version:
        return "version";
    case ffb::Fault::source:
        return "source";
    case ffb::Fault::epoch:
        return "epoch";
    case ffb::Fault::clock:
        return "clock";
    case ffb::Fault::time:
        return "time";
    case ffb::Fault::order:
        return "order";
    case ffb::Fault::revision:
        return "revision";
    case ffb::Fault::coordinate:
        return "coordinate";
    case ffb::Fault::capabilities:
        return "capabilities";
    case ffb::Fault::layout:
        return "layout";
    case ffb::Fault::mask:
        return "mask";
    case ffb::Fault::payload:
        return "payload";
    case ffb::Fault::number:
        return "number";
    case ffb::Fault::staleInput:
        return "staleInput";
    case ffb::Fault::staleTelemetry:
        return "staleTelemetry";
    case ffb::Fault::dependency:
        return "dependency";
    case ffb::Fault::domain:
        return "domain";
    case ffb::Fault::component:
        return "component";
    case ffb::Fault::overlap:
        return "overlap";
    case ffb::Fault::reference:
        return "reference";
    case ffb::Fault::lease:
        return "lease";
    case ffb::Fault::expired:
        return "expired";
    case ffb::Fault::configuration:
        return "configuration";
    case ffb::Fault::acknowledgement:
        return "acknowledgement";
    case ffb::Fault::invalidState:
        return "invalidState";
    case ffb::Fault::service:
        return "service";
    case ffb::Fault::oscillation:
        return "oscillation";
    }
    return "unknown";
}

const char* sinkDecisionName(SinkDecision d) noexcept {
    switch (d) {
    case SinkDecision::none:
        return "none";
    case SinkDecision::applied:
        return "applied";
    case SinkDecision::rejected:
        return "rejected";
    }
    return "unknown";
}

const char* sinkStatusName(SinkStatus s) noexcept {
    switch (s) {
    case SinkStatus::applied:
        return "applied";
    case SinkStatus::rejectedClockRegression:
        return "rejectedClockRegression";
    case SinkStatus::rejectedAfterStop:
        return "rejectedAfterStop";
    case SinkStatus::rejectedInvalidatedEpoch:
        return "rejectedInvalidatedEpoch";
    case SinkStatus::rejectedLeaseExpired:
        return "rejectedLeaseExpired";
    case SinkStatus::rejectedOrderOrTime:
        return "rejectedOrderOrTime";
    case SinkStatus::rejectedDomainRange:
        return "rejectedDomainRange";
    case SinkStatus::rejectedSinkOverflow:
        return "rejectedSinkOverflow";
    case SinkStatus::rejectedInputBacklog:
        return "rejectedInputBacklog";
    }
    return "unknown";
}

struct Host::Storage {
#ifndef NDEBUG
    const std::thread::id ownerThread{std::this_thread::get_id()};
#endif
    ffb::ConfigSnapshot sessionCfg;
    ffb::SolverConfig solverCfg;

    BoundedRing<InputBytes, inputQueueCapacity> inQueue{};
    BoundedRing<TelemetryBytes, telemetryQueueCapacity> telQueue{};
    BoundedRing<QueuedCommand, sinkQueueCapacity> sinkQueue{};

    AuditRing<SinkRecord, sinkLogCapacity> sinkLog{};
    AuditRing<Change, actionLogCapacity> actionLog{};

    InputBytes scratchInBytes{};
    TelemetryBytes scratchTelBytes{};

    std::optional<ffb::MockSession> session{};
    std::optional<ffb::TierASolver> solverProto{};
    std::optional<ffb::TierASolver> solver{};
    ffb::offline::Monitor monitor{};
    Actions actions{};

    Input latestIn{};
    Telemetry latestTel{};
    std::array<ffb::RimObservation, ffb::rimHistory> fullRims{};
    std::size_t fullRimCount{};

    SessionGrant activeGrant{};
    ffb::Id highestSeenGrantGen{};
    ffb::Id highestAuthorizedEpoch{};
    ffb::Ns lastObservedNs{};
    ffb::Ns lastStepNs{};
    ffb::Ns lastInvalidatedNs{};
    ffb::Ns effectiveUntilNs{};

    ffb::Ns lastBackloggedStepNs{};
    ffb::Id lastAppliedEpoch{};
    ffb::Id lastAppliedCommandSeq{};
    ffb::Ns currentAppliedFromNs{};
    ffb::Ns currentAppliedUntilNs{};
    double currentAppliedNormalized{};

    HostPhase phase{HostPhase::idle};
    HostStatus lastStatus{HostStatus::ok};
    ffb::Fault lastFault{ffb::Fault::none};
    bool hasInputYet{};
    bool hasTelemetryYet{};
    bool hasBaseline{};
    bool monitorArmed{};

    HostCounters counters{};
    ffb::FfbFrame fallbackFrame{};

    Storage(ffb::ConfigSnapshot sc, ffb::SolverConfig slv) : sessionCfg(sc), solverCfg(slv) {
        ffb::ConfigError err{};
        solverProto = ffb::TierASolver::create(solverCfg, sessionCfg.get(), err);
        fallbackFrame.mode = ffb::Mode::fault;
        fallbackFrame.fault = ffb::Fault::invalidState;
    }

    void clearApplied() noexcept {
        currentAppliedNormalized = 0.0;
        currentAppliedUntilNs = 0;
    }

    void latchFault(ffb::Ns now, HostStatus why, ffb::Fault fault) noexcept {
        if (phase == HostPhase::stopped)
            return;
        lastObservedNs = std::max(lastObservedNs, now);
        lastInvalidatedNs = lastObservedNs;
        if (phase == HostPhase::faulted)
            return;
        phase = HostPhase::faulted;
        lastStatus = why;
        lastFault = fault == ffb::Fault::none ? ffb::Fault::invalidState : fault;
        effectiveUntilNs = 0;
        clearApplied();
        if (session && lastObservedNs > 0) {
            constexpr ffb::Signals kHealthy{true, true, true, false, false, true};
            session->inhibit(lastObservedNs, kHealthy, lastFault);
        }
    }

    StepOutcome trip(ffb::Ns now, HostStatus why, ffb::Fault fault, Wire wire = Wire::ok) noexcept {
        ++counters.deniedSteps;
        latchFault(now, why, fault);
        return StepOutcome{why, lastFault, wire, phase, false, false, activeGrant.epoch, 0, 0, 0, now, 0, 0.0, 0};
    }
};

Host::Host(ffb::ConfigSnapshot sessionCfg, ffb::SolverConfig solverCfg, Admit admit) noexcept {
    if (admit) {
        if (!admit(sizeof(Storage)) || !admit(sizeof(InputBytes) * inputQueueCapacity) ||
            !admit(sizeof(TelemetryBytes) * telemetryQueueCapacity)) {
            return;
        }
    }
    storage_.reset(new (std::nothrow) Storage(sessionCfg, solverCfg));
}

Host::~Host() noexcept { (void)storageForOwner(); }

Host::Storage* Host::storageForOwner() const noexcept {
    assert(!storage_ || storage_->ownerThread == std::this_thread::get_id());
    return storage_.get();
}

bool Host::validStorage() const noexcept {
    auto* const storage = storageForOwner();
    return storage != nullptr;
}

HostStatus Host::authorizeEpoch(ffb::Ns now, const SessionGrant& grant) noexcept {
    auto* const storage = storageForOwner();
    if (!storage)
        return HostStatus::allocationFailed;
    auto& s = *storage;
    const auto reject = [&](HostStatus why) noexcept {
        ++s.counters.grantsRejected;
        if (s.phase != HostPhase::faulted)
            s.lastStatus = why;
        return why;
    };

    if (s.phase == HostPhase::stopped)
        return reject(HostStatus::hostStopped);
    if (s.phase == HostPhase::awaitingBaseline || s.phase == HostPhase::active)
        return reject(HostStatus::invalidPhase);
    if (!now || !ffb::sequence(grant.grantGeneration) || !ffb::sequence(grant.epoch) || !grant.issuedNs ||
        grant.expiresNs <= grant.issuedNs)
        return reject(HostStatus::invalidGrant);
    if (s.lastObservedNs > 0 && now < s.lastObservedNs)
        return reject(HostStatus::clockRegression);
    if (grant.grantGeneration <= s.highestSeenGrantGen)
        return reject(HostStatus::staleGrantOrEpoch);
    // Consume generation on first attempt, regardless of subsequent checks.
    s.highestSeenGrantGen = grant.grantGeneration;

    if (grant.epoch <= s.highestAuthorizedEpoch)
        return reject(HostStatus::staleGrantOrEpoch);
    if (now > UINT64_MAX - 70'000'000ULL || grant.expiresNs == UINT64_MAX)
        return reject(HostStatus::clockOverflow);
    if (grant.expiresNs - grant.issuedNs > maxGrantWindowNs)
        return reject(HostStatus::invalidGrant);
    if (now < grant.issuedNs || now >= grant.expiresNs)
        return reject(HostStatus::grantExpired);
    if (s.lastInvalidatedNs > 0 && grant.issuedNs < s.lastInvalidatedNs)
        return reject(HostStatus::staleGrantOrEpoch);
    if (grant.binding.session.clock != acceptedClockDomain)
        return reject(HostStatus::clockDomainMismatch);
    if (grant.binding.domain != ffb::Domain::NORMALIZED || grant.binding.policy.tier != ffb::Tier::A)
        return reject(HostStatus::unsupportedDomainOrTier);
    if (grant.binding.session.epoch != grant.epoch ||
        grant.binding.session.config != s.sessionCfg.get().revision ||
        ffb::validate(grant.binding.caps) != ffb::Fault::none)
        return reject(HostStatus::invalidGrant);
    if (!ffb::offline::eligible(s.solverCfg.get(), s.sessionCfg.get(), grant.rates))
        return reject(HostStatus::ineligibleModel);
    if (!s.solverProto)
        return reject(HostStatus::ineligibleModel);

    if (s.sinkQueue.overflowed())
        return reject(HostStatus::sinkQueueRefused);

    s.highestAuthorizedEpoch = grant.epoch;
    s.activeGrant = grant;
    s.inQueue.reset();
    s.telQueue.reset();
    // Do NOT silently discard pending commands in s.sinkQueue; serviceSink() must explicitly reject stale items.
    s.session.emplace(s.sessionCfg);
    s.solver = s.solverProto;
    s.monitor = ffb::offline::Monitor{};
    s.actions = Actions{};
    s.latestIn = Input{};
    s.latestTel = Telemetry{};
    s.fullRimCount = 0;
    s.hasInputYet = false;
    s.hasTelemetryYet = false;
    s.hasBaseline = false;
    s.monitorArmed = false;
    s.effectiveUntilNs = 0;
    s.lastStepNs = 0;
    s.lastBackloggedStepNs = 0;
    s.lastObservedNs = now;
    s.currentAppliedNormalized = 0.0;
    s.currentAppliedUntilNs = 0;
    s.phase = HostPhase::awaitingBaseline;
    s.lastStatus = HostStatus::ok;
    s.lastFault = ffb::Fault::none;
    ++s.counters.grantsAccepted;
    return HostStatus::ok;
}

void Host::invalidateEpoch(ffb::Ns now, HostStatus why, ffb::Fault fault) noexcept {
    auto* const storage = storageForOwner();
    if (storage)
        storage->latchFault(now, why, fault);
}

void Host::shutdown(ffb::Ns now) noexcept {
    auto* const storage = storageForOwner();
    if (!storage)
        return;
    auto& s = *storage;
    if (now > s.lastObservedNs)
        s.lastObservedNs = now;
    if (now > s.lastInvalidatedNs)
        s.lastInvalidatedNs = now;
    s.phase = HostPhase::stopped;
    s.lastStatus = HostStatus::hostStopped;
    s.effectiveUntilNs = 0;
    s.currentAppliedNormalized = 0.0;
    s.currentAppliedUntilNs = 0;
    if (s.session)
        s.session->shutdown(true);
}

HostStatus Host::enqueueInput(View rdb1InputPacket) noexcept {
    auto* const storage = storageForOwner();
    if (!storage)
        return HostStatus::allocationFailed;
    auto& s = *storage;
    if (s.phase == HostPhase::stopped) {
        ++s.counters.inputQueueRefused;
        return HostStatus::hostStopped;
    }
    if (rdb1InputPacket.size() != inputBytes) {
        ++s.counters.inputsRejected;
        return HostStatus::inputWireRejected;
    }
    std::size_t depth = 0;
    const Result r = s.inQueue.pushBytes(rdb1InputPacket, depth);
    if (r == Result::busy) {
        ++s.counters.inputQueueRefused;
        return HostStatus::queueBusy;
    }
    if (r != Result::ok) {
        ++s.counters.inputQueueRefused;
        invalidateEpoch(s.lastObservedNs, HostStatus::queueOverflow, ffb::Fault::order);
        return HostStatus::queueOverflow;
    }
    ++s.counters.inputsEnqueued;
    if (depth > s.counters.peakInputQueueDepth)
        s.counters.peakInputQueueDepth = depth;
    return HostStatus::ok;
}

HostStatus Host::enqueueTelemetry(View rdb1TelemetryPacket) noexcept {
    auto* const storage = storageForOwner();
    if (!storage)
        return HostStatus::allocationFailed;
    auto& s = *storage;
    if (s.phase == HostPhase::stopped) {
        ++s.counters.telemetryQueueRefused;
        return HostStatus::hostStopped;
    }
    if (rdb1TelemetryPacket.size() != telemetryBytes) {
        ++s.counters.telemetryRejected;
        return HostStatus::telemetryWireRejected;
    }
    std::size_t depth = 0;
    const Result r = s.telQueue.pushBytes(rdb1TelemetryPacket, depth);
    if (r == Result::busy) {
        ++s.counters.telemetryQueueRefused;
        return HostStatus::queueBusy;
    }
    if (r != Result::ok) {
        ++s.counters.telemetryQueueRefused;
        invalidateEpoch(s.lastObservedNs, HostStatus::queueOverflow, ffb::Fault::order);
        return HostStatus::queueOverflow;
    }
    ++s.counters.telemetryEnqueued;
    if (depth > s.counters.peakTelemetryQueueDepth)
        s.counters.peakTelemetryQueueDepth = depth;
    return HostStatus::ok;
}

StepOutcome Host::step(ffb::Ns now, ffb::Signals signals) noexcept {
    auto* const storage = storageForOwner();
    if (!storage)
        return {HostStatus::allocationFailed, ffb::Fault::invalidState};
    auto& s = *storage;
    ++s.counters.stepCalls;

    if (s.phase == HostPhase::stopped) {
        ++s.counters.deniedSteps;
        return {HostStatus::hostStopped, s.lastFault, Wire::ok, s.phase};
    }
    if (s.phase != HostPhase::awaitingBaseline && s.phase != HostPhase::active) {
        ++s.counters.deniedSteps;
        return {HostStatus::invalidPhase, s.lastFault, Wire::ok, s.phase};
    }
    if (!now || now < s.lastObservedNs || now <= s.lastStepNs)
        return s.trip(now, HostStatus::clockRegression, ffb::Fault::clock);
    if (now > UINT64_MAX - 70'000'000ULL)
        return s.trip(now, HostStatus::clockOverflow, ffb::Fault::clock);
    s.lastObservedNs = now;

    if (now < s.activeGrant.issuedNs || now >= s.activeGrant.expiresNs)
        return s.trip(now, HostStatus::grantExpired, ffb::Fault::lease);
    if (s.hasBaseline && now >= s.effectiveUntilNs)
        return s.trip(now, HostStatus::leaseExpired, ffb::Fault::expired);

    if (s.inQueue.overflowed() || s.telQueue.overflowed())
        return s.trip(now, HostStatus::queueOverflow, ffb::Fault::order);

    unsigned freshInCount = 0;
    unsigned actionsThisStep = 0;
    for (std::size_t k = 0; k < inputDrainLimitPerStep; ++k) {
        const Result popRes = s.inQueue.pop(s.scratchInBytes);
        if (popRes == Result::empty)
            break;
        if (popRes == Result::busy)
            return s.trip(now, HostStatus::queueBusy, ffb::Fault::service);
        if (popRes == Result::lost)
            return s.trip(now, HostStatus::queueOverflow, ffb::Fault::order);

        ++s.counters.inputsDecoded;
        auto decoded = rd::bridge::input(s.scratchInBytes, s.activeGrant.binding, now);
        if (!decoded) {
            ++s.counters.inputsRejected;
            return s.trip(now, HostStatus::inputWireRejected, ffb::Fault::payload);
        }
        if (decoded->frame.header.sampled < s.activeGrant.issuedNs ||
            (s.lastInvalidatedNs > 0 && decoded->frame.header.sampled <= s.lastInvalidatedNs)) {
            ++s.counters.inputsRejected;
            return s.trip(now, HostStatus::sequenceOrderRejected, ffb::Fault::time);
        }
        auto batch = s.actions.accept(*decoded);
        if (!batch || !decoded->frame.valid || decoded->status != rd::Code::ok) {
            ++s.counters.inputsRejected;
            return s.trip(now, HostStatus::actionsStreamLost, ffb::Fault::order);
        }
        ++s.counters.actionBatches;
        s.counters.actionTransitions += batch->count;
        actionsThisStep += batch->count;
        for (unsigned j = 0; j < batch->count; ++j)
            s.actionLog.append(batch->events[j]);

        if (!s.monitorArmed) {
            if (!s.monitor.begin(s.activeGrant.epoch)) {
                ++s.counters.inputsRejected;
                return s.trip(now, HostStatus::monitorTripped, ffb::Fault::oscillation);
            }
            s.monitorArmed = true;
        }
        if (s.monitor.observe(s.activeGrant.epoch, decoded->frame.header.sampled, decoded->frame.velocity) !=
            ffb::offline::Trip::clear) {
            ++s.counters.inputsRejected;
            return s.trip(now, HostStatus::monitorTripped, ffb::Fault::oscillation);
        }
        s.fullRims[s.fullRimCount++ % ffb::rimHistory] = {decoded->frame.header.sampled, decoded->frame.rimRad,
                                                          decoded->frame.velocity};
        s.latestIn = *decoded;
        s.hasInputYet = true;
        ++freshInCount;
        ++s.counters.inputsAccepted;
    }

    if (s.inQueue.size() != 0) {
        // Keep valid actions in FIFO order across bounded steps. Suppress output while catching up.
        // Servicing the prior mock session checks signals and expiry without renewing its lease.
        if (!s.session->tick(now, signals) && s.session->frame().fault != ffb::Fault::none)
            return s.trip(now, HostStatus::sessionRejected, s.session->frame().fault);
        s.lastBackloggedStepNs = now;
        s.lastStepNs = now;
        s.clearApplied();
        s.lastStatus = HostStatus::inputBacklog;
        ++s.counters.inputBacklogDeferrals;
        return {HostStatus::inputBacklog, ffb::Fault::none, Wire::ok, s.phase,
                false, false, s.activeGrant.epoch, 0, 0, 0, now, s.effectiveUntilNs, 0.0, actionsThisStep};
    }

    unsigned freshTelCount = 0;
    for (std::size_t k = 0; k < telemetryDrainLimitPerStep; ++k) {
        const Result popRes = s.telQueue.pop(s.scratchTelBytes);
        if (popRes == Result::empty)
            break;
        if (popRes == Result::busy)
            return s.trip(now, HostStatus::queueBusy, ffb::Fault::service);
        if (popRes == Result::lost)
            return s.trip(now, HostStatus::queueOverflow, ffb::Fault::order);

        ++s.counters.telemetryDecoded;
        Reason why{};
        auto decoded = rd::bridge::telemetry(s.scratchTelBytes, s.activeGrant.binding, now, &why);
        if (!decoded) {
            ++s.counters.telemetryRejected;
            const ffb::Fault flt = why.fault != ffb::Fault::none
                                       ? why.fault
                                       : (why.wire == Wire::lease ? ffb::Fault::lease : ffb::Fault::payload);
            return s.trip(now, HostStatus::telemetryWireRejected, flt, why.wire);
        }
        if (decoded->frame.header.sampled < s.activeGrant.issuedNs ||
            (s.lastInvalidatedNs > 0 && decoded->frame.header.sampled <= s.lastInvalidatedNs)) {
            ++s.counters.telemetryRejected;
            return s.trip(now, HostStatus::sequenceOrderRejected, ffb::Fault::time);
        }
        if (const auto deny = lifecycleDenial(decoded->frame); deny != ffb::Fault::none) {
            ++s.counters.telemetryDenied;
            return s.trip(now, HostStatus::telemetryDenied, deny);
        }
        if (const auto elig = eligibility(*decoded, s.activeGrant.binding, now); elig != ffb::Fault::none) {
            ++s.counters.telemetryDenied;
            return s.trip(now, HostStatus::telemetryDenied, elig);
        }
        if (decoded->frame.nativePeriod != ffb::second / s.activeGrant.rates.telemetryHz) {
            ++s.counters.telemetryRejected;
            return s.trip(now, HostStatus::ineligibleModel, ffb::Fault::time);
        }
        if (!s.hasTelemetryYet) {
            if (decoded->frame.header.seq != 1 || decoded->frame.physicsSeq != 1) {
                ++s.counters.telemetryRejected;
                return s.trip(now, HostStatus::sequenceOrderRejected, ffb::Fault::order);
            }
            s.hasTelemetryYet = true;
        } else {
            if (decoded->frame.header.seq != s.latestTel.frame.header.seq + 1 ||
                decoded->frame.physicsSeq != s.latestTel.frame.physicsSeq + 1) {
                ++s.counters.telemetryRejected;
                return s.trip(now, HostStatus::sequenceOrderRejected, ffb::Fault::order);
            }
        }
        s.latestTel = *decoded;
        ++freshTelCount;
        ++s.counters.telemetryAccepted;
    }

    const std::span<const ffb::RimObservation> rimView{s.fullRims.data(),
                                                       std::min(s.fullRimCount, ffb::rimHistory)};

    if (!s.hasBaseline) {
        if (!s.hasInputYet || !s.hasTelemetryYet) {
            s.lastStatus = HostStatus::awaitingInitialPair;
            return {HostStatus::awaitingInitialPair, ffb::Fault::none, Wire::ok, s.phase,
                    false, false, s.activeGrant.epoch, 0, 0, 0, now, 0, 0.0, actionsThisStep};
        }
        if (const auto coh = ffb::coherent(s.latestIn.frame, s.latestTel.frame, rimView);
            coh != ffb::Fault::none)
            return s.trip(now, HostStatus::coherenceRejected, coh);

        if (!s.session->arm(now, signals, s.activeGrant.binding.session, s.activeGrant.binding.caps,
                            s.activeGrant.binding.policy, s.latestIn.frame, s.latestTel.frame)) {
            ++s.counters.sessionInhibits;
            return s.trip(now, HostStatus::sessionRejected, s.session->frame().fault);
        }
        s.effectiveUntilNs =
            std::min({s.activeGrant.expiresNs, s.latestIn.until, s.latestTel.until, s.session->validUntil()});
        if (s.effectiveUntilNs <= now)
            return s.trip(now, HostStatus::leaseExpired, ffb::Fault::lease);

        s.hasBaseline = true;
        s.lastStepNs = now;
        s.phase = HostPhase::active;
        s.lastStatus = HostStatus::ok;
        ++s.counters.baselineArms;
        return {HostStatus::ok,
                ffb::Fault::none,
                Wire::ok,
                s.phase,
                true,
                false,
                s.activeGrant.epoch,
                0,
                s.latestIn.frame.header.seq,
                s.latestTel.frame.header.seq,
                now,
                s.effectiveUntilNs,
                0.0,
                actionsThisStep};
    }

    const bool inputHeld = (freshInCount == 0);
    const bool telHeld = (freshTelCount == 0);
    if (inputHeld)
        ++s.counters.inputHeldSteps;
    else
        ++s.counters.inputFreshSteps;
    if (telHeld)
        ++s.counters.telemetryHeldSteps;
    else
        ++s.counters.telemetryFreshSteps;

    if (const auto coh = ffb::coherent(s.latestIn.frame, s.latestTel.frame, rimView); coh != ffb::Fault::none)
        return s.trip(now, HostStatus::coherenceRejected, coh);

    ++s.counters.solverEvaluations;
    const auto cand =
        s.solver->candidate(now, s.activeGrant.binding.session, s.latestIn.frame, s.latestTel.frame);
    if (cand.fault != ffb::Fault::none) {
        ++s.counters.solverFaults;
        return s.trip(now, HostStatus::solverRejected, cand.fault);
    }

    ++s.counters.sessionSubmissions;
    if (!s.session->submit(now, signals, ffb::Hold{inputHeld, telHeld}, s.latestIn.frame, s.latestTel.frame,
                           cand.command, cand.list())) {
        ++s.counters.sessionInhibits;
        return s.trip(now, HostStatus::sessionRejected, s.session->frame().fault);
    }
    const auto& frame = s.session->frame();
    if (!frame.observations.demand || !ffb::offline::effective(cand, frame))
        return s.trip(now, HostStatus::effectiveCheckRejected, ffb::Fault::configuration);

    const auto limitedOpt = frame.limited.read(ffb::Domain::NORMALIZED);
    if (!limitedOpt)
        return s.trip(now, HostStatus::effectiveCheckRejected, ffb::Fault::domain);

    s.effectiveUntilNs =
        std::min({s.activeGrant.expiresNs, s.latestIn.until, s.latestTel.until, s.session->validUntil()});
    if (s.effectiveUntilNs <= now)
        return s.trip(now, HostStatus::leaseExpired, ffb::Fault::expired);

    QueuedCommand qcmd{};
    qcmd.epoch = s.activeGrant.epoch;
    qcmd.grantGeneration = s.activeGrant.grantGeneration;
    qcmd.commandSeq = cand.command.header.seq;
    qcmd.inputSeq = s.latestIn.frame.header.seq;
    qcmd.telemetrySeq = s.latestTel.frame.header.seq;
    qcmd.inputSampledNs = s.latestIn.frame.header.sampled;
    qcmd.telemetrySampledNs = s.latestTel.frame.header.sampled;
    qcmd.issuedNs = now;
    qcmd.effectiveUntilNs = s.effectiveUntilNs;
    qcmd.normalizedDemand = *limitedOpt;
    for (std::size_t i = 0; i < ffb::termCount; ++i)
        qcmd.terms[i] = cand.evaluation.terms[i].limited;

    std::size_t sinkDepth = 0;
    if (s.sinkQueue.pushCopy(qcmd, sinkDepth) != Result::ok) {
        ++s.counters.sinkQueueRefusals;
        return s.trip(now, HostStatus::sinkQueueRefused, ffb::Fault::acknowledgement);
    }
    ++s.counters.commandsQueued;
    if (sinkDepth > s.counters.peakSinkQueueDepth)
        s.counters.peakSinkQueueDepth = sinkDepth;

    s.lastStepNs = now;
    s.lastStatus = HostStatus::ok;
    ++s.counters.activeSteps;
    return {HostStatus::ok,
            ffb::Fault::none,
            Wire::ok,
            s.phase,
            false,
            true,
            qcmd.epoch,
            qcmd.commandSeq,
            qcmd.inputSeq,
            qcmd.telemetrySeq,
            now,
            qcmd.effectiveUntilNs,
            qcmd.normalizedDemand,
            actionsThisStep};
}

std::size_t Host::serviceSink(ffb::Ns applyNow) noexcept {
    auto* const storage = storageForOwner();
    if (!storage)
        return 0;
    auto& s = *storage;
    ++s.counters.sinkServiceCalls;

    const bool clockRegressed = !applyNow || applyNow < s.lastObservedNs;
    if (clockRegressed) {
        invalidateEpoch(s.lastObservedNs, HostStatus::clockRegression, ffb::Fault::clock);
    } else {
        s.lastObservedNs = applyNow;
    }
    const bool overflowed = s.sinkQueue.overflowed();

    std::size_t processed = 0;
    for (std::size_t k = 0; k < sinkDrainLimitPerService; ++k) {
        QueuedCommand cmd{};
        if (s.sinkQueue.pop(cmd, overflowed) != Result::ok)
            break;
        ++processed;

        auto rejectWith = [&](SinkStatus reason, HostStatus hostWhy, ffb::Fault flt, bool tripIfActive) {
            SinkRecord rec{};
            rec.decision = SinkDecision::rejected;
            rec.reason = reason;
            rec.epoch = cmd.epoch;
            rec.grantGeneration = cmd.grantGeneration;
            rec.commandSeq = cmd.commandSeq;
            rec.inputSeq = cmd.inputSeq;
            rec.telemetrySeq = cmd.telemetrySeq;
            rec.issuedNs = cmd.issuedNs;
            rec.effectiveUntilNs = cmd.effectiveUntilNs;
            rec.decisionNs = s.lastObservedNs;
            rec.attemptedNormalizedDemand = cmd.normalizedDemand;
            rec.appliedNormalizedCommand = 0.0;
            s.sinkLog.append(rec);
            ++s.counters.sinkRejected;
            s.clearApplied();
            if (tripIfActive && (s.phase == HostPhase::active || s.phase == HostPhase::awaitingBaseline))
                invalidateEpoch(applyNow, hostWhy, flt);
        };

        if (overflowed) {
            ++s.counters.sinkRejectedOverflow;
            rejectWith(SinkStatus::rejectedSinkOverflow, HostStatus::sinkQueueRefused,
                       ffb::Fault::acknowledgement, false);
            continue;
        }
        if (clockRegressed) {
            ++s.counters.sinkRejectedClockOrOrder;
            rejectWith(SinkStatus::rejectedClockRegression, HostStatus::clockRegression, ffb::Fault::clock, true);
            continue;
        }
        if (s.phase == HostPhase::stopped) {
            ++s.counters.sinkRejectedAfterStop;
            rejectWith(SinkStatus::rejectedAfterStop, HostStatus::hostStopped, ffb::Fault::none, false);
            continue;
        }
        if (s.phase != HostPhase::active || cmd.epoch != s.activeGrant.epoch ||
            cmd.grantGeneration != s.activeGrant.grantGeneration) {
            ++s.counters.sinkRejectedInvalidated;
            rejectWith(SinkStatus::rejectedInvalidatedEpoch, HostStatus::externalInvalidation, s.lastFault, false);
            continue;
        }
        if (cmd.issuedNs <= s.lastBackloggedStepNs) {
            ++s.counters.sinkRejectedBacklog;
            rejectWith(SinkStatus::rejectedInputBacklog, HostStatus::inputBacklog, ffb::Fault::none, false);
            continue;
        }
        if (applyNow >= cmd.effectiveUntilNs || applyNow >= s.effectiveUntilNs) {
            ++s.counters.sinkRejectedLeaseExpired;
            rejectWith(SinkStatus::rejectedLeaseExpired, HostStatus::leaseExpired, ffb::Fault::expired, true);
            continue;
        }
        if (applyNow < cmd.issuedNs ||
            (s.lastAppliedEpoch == cmd.epoch && cmd.commandSeq <= s.lastAppliedCommandSeq)) {
            ++s.counters.sinkRejectedClockOrOrder;
            rejectWith(SinkStatus::rejectedOrderOrTime, HostStatus::sequenceOrderRejected, ffb::Fault::order, true);
            continue;
        }
        if (!std::isfinite(cmd.normalizedDemand) || std::abs(cmd.normalizedDemand) > 1.0) {
            ++s.counters.sinkRejectedClockOrOrder;
            rejectWith(SinkStatus::rejectedDomainRange, HostStatus::effectiveCheckRejected, ffb::Fault::domain,
                       true);
            continue;
        }

        SinkRecord rec{};
        rec.decision = SinkDecision::applied;
        rec.reason = SinkStatus::applied;
        rec.epoch = cmd.epoch;
        rec.grantGeneration = cmd.grantGeneration;
        rec.commandSeq = cmd.commandSeq;
        rec.inputSeq = cmd.inputSeq;
        rec.telemetrySeq = cmd.telemetrySeq;
        rec.issuedNs = cmd.issuedNs;
        rec.effectiveUntilNs = cmd.effectiveUntilNs;
        rec.decisionNs = applyNow;
        rec.attemptedNormalizedDemand = cmd.normalizedDemand;
        rec.appliedNormalizedCommand = cmd.normalizedDemand;
        s.sinkLog.append(rec);

        ++s.counters.sinkApplied;
        if (cmd.normalizedDemand != 0.0)
            ++s.counters.sinkNonzeroApplied;
        s.lastAppliedEpoch = cmd.epoch;
        s.lastAppliedCommandSeq = cmd.commandSeq;
        s.currentAppliedFromNs = applyNow;
        s.currentAppliedUntilNs = cmd.effectiveUntilNs;
        s.currentAppliedNormalized = cmd.normalizedDemand;
    }
    if (overflowed)
        s.sinkQueue.clearOverflowAfterDrain();
    return processed;
}

HostPhase Host::phase() const noexcept {
    auto* const storage = storageForOwner();
    return storage ? storage->phase : HostPhase::idle;
}
HostStatus Host::lastStatus() const noexcept {
    auto* const storage = storageForOwner();
    return storage ? storage->lastStatus : HostStatus::allocationFailed;
}
ffb::Fault Host::lastFault() const noexcept {
    auto* const storage = storageForOwner();
    return storage ? storage->lastFault : ffb::Fault::invalidState;
}
ffb::Id Host::activeEpoch() const noexcept {
    auto* const storage = storageForOwner();
    return storage ? storage->activeGrant.epoch : 0;
}
ffb::Id Host::activeGrant() const noexcept {
    auto* const storage = storageForOwner();
    return storage ? storage->activeGrant.grantGeneration : 0;
}
ffb::Ns Host::effectiveLeaseUntil() const noexcept {
    auto* const storage = storageForOwner();
    return (storage && storage->phase == HostPhase::active) ? storage->effectiveUntilNs : 0;
}
std::size_t Host::pendingSinkCommands() const noexcept {
    auto* const storage = storageForOwner();
    return storage ? storage->sinkQueue.size() : 0;
}
double Host::currentMockNormalizedAt(ffb::Ns observeNow) const noexcept {
    auto* const storage = storageForOwner();
    if (!storage)
        return 0.0;
    const auto& s = *storage;
    if (s.phase != HostPhase::active || observeNow < s.lastObservedNs || observeNow < s.currentAppliedFromNs ||
        observeNow >= s.currentAppliedUntilNs || observeNow >= s.effectiveUntilNs)
        return 0.0;
    return s.currentAppliedNormalized;
}
const HostCounters& Host::counters() const noexcept {
    auto* const storage = storageForOwner();
    static const HostCounters kEmpty{};
    return storage ? storage->counters : kEmpty;
}
std::optional<SinkRecord> Host::lastSinkRecord() const noexcept {
    auto* const storage = storageForOwner();
    return storage ? storage->sinkLog.latest() : std::nullopt;
}
std::size_t Host::copyRecentSinkRecords(std::span<SinkRecord> out) const noexcept {
    auto* const storage = storageForOwner();
    return storage ? storage->sinkLog.copyRecent(out) : 0;
}
std::size_t Host::copyRecentActions(std::span<Change> out) const noexcept {
    auto* const storage = storageForOwner();
    return storage ? storage->actionLog.copyRecent(out) : 0;
}
const ffb::FfbFrame& Host::sessionFrame() const noexcept {
    auto* const storage = storageForOwner();
    static const ffb::FfbFrame kRefused = [] {
        ffb::FfbFrame f{};
        f.mode = ffb::Mode::fault;
        f.fault = ffb::Fault::invalidState;
        return f;
    }();
    if (!storage)
        return kRefused;
    return storage->session ? storage->session->frame() : storage->fallbackFrame;
}

Binding makeAcceptedBinding(ffb::Id epoch, ffb::Mask mask) noexcept {
    Binding b{ffb::Session{epoch, acceptedClockDomain, 21},
              11,
              12,
              {},
              ffb::Policy{ffb::Tier::A, ffb::Context::benchMock},
              ffb::Domain::NORMALIZED};
    auto& a = b.caps;
    a.version = ffb::schema;
    a.revision = 5;
    a.adapter = 2;
    a.build = 3;
    a.provenance = ffb::Provenance::SYNTHETIC;
    a.layout = ffb::Layout::fourFrontSteer;
    a.frame = ffb::Frame::vehicle;
    a.sign = ffb::Sign::left;
    a.supported = mask;
    a.unsupported = ffb::allFields ^ mask;
    a.valid = true;
    for (unsigned n = 1; n <= ffb::fieldCount; ++n) {
        if (mask & ffb::tel(n)) {
            a.units[n - 1] = ffb::registry[n - 1].unit;
            a.semantics[n - 1] = n;
        }
    }
    return b;
}

std::optional<InputBytes> buildSyntheticInputPacket(const Binding& binding, ffb::Id seq, ffb::Ns sampledNs,
                                                    double wp03SteeringRatio, double wp03VelocityRadPerSec,
                                                    double halfRangeRad, bool button1, bool button2,
                                                    ffb::Ns leaseSpanNs) noexcept {
    if (!sampledNs || !leaseSpanNs || leaseSpanNs > limits.input || sampledNs > UINT64_MAX - leaseSpanNs)
        return std::nullopt;
    rd::InputState st{};
    st.status = {};
    st.sequence = seq;
    st.timestamp = rd::Tick(sampledNs);
    st.steering = wp03SteeringRatio;
    st.steeringRad = wp03SteeringRatio * halfRangeRad;
    st.accelerator = 0.25;
    st.brake = 0.0;
    st.clutch = 0.0;
    const auto canon =
        ffb::canonical({1, ffb::Frame::wp03, ffb::Sign::right, st, wp03VelocityRadPerSec, 0.0},
                       binding.session, sampledNs);
    if (!canon)
        return std::nullopt;
    Input in{};
    in.frame = *canon;
    in.device = binding.device;
    in.until = sampledNs + leaseSpanNs;
    in.valid = in.present = in.supported = 127;
    in.left = 1;
    in.right = 2;
    in.buttons[1] = button1;
    in.buttons[2] = button2;
    in.hats[0] = 0xffffffffU;
    return encode(in);
}

std::optional<TelemetryBytes> buildSyntheticTelemetryPacket(
    const Binding& binding, ffb::Id seq, ffb::Ns sampledNs, ffb::Ns echoSampledNs, double canonicalRimRad,
    double canonicalVelocityRadPerSec, unsigned telemetryHz, bool focused, bool paused, bool playerOwned,
    ffb::Vehicle vehicleClass, ffb::Ns leaseSpanNs) noexcept {
    if (!sampledNs || !echoSampledNs || echoSampledNs > sampledNs || !telemetryHz || !leaseSpanNs ||
        leaseSpanNs > limits.telemetry || sampledNs > UINT64_MAX - leaseSpanNs)
        return std::nullopt;
    Telemetry tel{};
    auto& t = tel.frame;
    t.header = {ffb::schema,
                ffb::Source::telemetry,
                binding.session.epoch,
                seq,
                sampledNs,
                sampledNs,
                binding.session.clock,
                binding.session.config,
                0,
                ffb::Frame::vehicle,
                ffb::Sign::left};
    t.capabilityRevision = binding.caps.revision;
    t.adapter = binding.caps.adapter;
    t.build = binding.caps.build;
    t.physicsSeq = seq;
    t.layout = ffb::Layout::fourFrontSteer;
    t.stepSeconds = 1.0 / double(telemetryHz);
    t.nativePeriod = ffb::second / telemetryHz;

    setTelemetryField(t, 1, canonicalRimRad);
    setTelemetryField(t, 2, canonicalVelocityRadPerSec);
    setTelemetryField(t, 3, 6.0);
    setTelemetryField(t, 42, sampledNs);
    setTelemetryField(t, 45, focused);
    t.fields[0][0].sampled = echoSampledNs;
    t.fields[1][0].sampled = echoSampledNs;

    if (binding.caps.supported & ffb::tel(43))
        setTelemetryField(t, 43, ffb::Ownership{7, playerOwned});
    if (binding.caps.supported & ffb::tel(44))
        setTelemetryField(t, 44, paused);
    if (binding.caps.supported & ffb::tel(48))
        setTelemetryField(t, 48, vehicleClass);

    tel.stream = binding.stream;
    tel.until = sampledNs + leaseSpanNs;
    return encode(tel, binding);
}

ScenarioSummary runScenarioNominal(const ffb::ConfigSnapshot& sessionCfg, const ffb::SolverConfig& solverCfg,
                                   unsigned computeHz, unsigned steps) noexcept {
    ScenarioSummary rep{"nominal", false, computeHz};
    if ((computeHz != 250 && computeHz != 500 && computeHz != 1000) || !steps || steps > 5000) {
        rep.detail = "invalid_rate_or_steps";
        return rep;
    }
    Host host(sessionCfg, solverCfg);
    if (!host.validStorage()) {
        rep.detail = "allocation_failed";
        return rep;
    }
    constexpr ffb::Ns t0 = 100'000'000ULL;
    const ffb::Ns computePeriodMs = 1000 / computeHz; // 4, 2, or 1 ms
    const ffb::Ns totalMs = ffb::Ns(steps) * computePeriodMs;

    SessionGrant grant{};
    grant.grantGeneration = 1;
    grant.epoch = 1;
    grant.issuedNs = t0;
    grant.expiresNs = t0 + totalMs * 1'000'000ULL + ffb::second;
    grant.binding = makeAcceptedBinding(1);
    grant.rates = {.08, 2.0, 0, computeHz, 500, 120};
    if (host.authorizeEpoch(t0, grant) != HostStatus::ok) {
        rep.detail = "grant_rejected";
        return rep;
    }

    auto in0 = buildSyntheticInputPacket(grant.binding, 1, t0, 0.0, 0.0);
    auto tel0 = buildSyntheticTelemetryPacket(grant.binding, 1, t0, t0, 0.0, 0.0);
    if (!in0 || !tel0 || host.enqueueInput(*in0) != HostStatus::ok ||
        host.enqueueTelemetry(*tel0) != HostStatus::ok || host.step(t0).status != HostStatus::ok) {
        rep.detail = "baseline_arm_failed";
        return rep;
    }

    ffb::Id inSeq = 1;
    ffb::Id telSeq = 1;
    ffb::Ns lastInSampled = t0;
    double canonicalRim = 0.0;
    double canonicalVel = 0.0;
    double minApplied = 0.0;
    double maxApplied = 0.0;
    double finalApplied = 0.0;
    bool ok = true;

    for (ffb::Ns m = 1; m <= totalMs && ok; ++m) {
        const ffb::Ns now = t0 + m * 1'000'000ULL;
        if (m % 2 == 0) {
            ++inSeq;
            // Smooth ramp of angular velocity up to +1.50 rad/s, capping angle <= +0.36 rad (within 0.60 limit).
            const ffb::Id rampIdx = inSeq - 1;
            if (canonicalRim < 0.30) {
                canonicalVel = std::min(1.50, 0.30 * double(rampIdx));
                canonicalRim = std::min(0.36, canonicalRim + canonicalVel * 0.002);
            } else {
                canonicalVel = std::max(0.0, canonicalVel - 0.30);
                canonicalRim = std::min(0.36, canonicalRim + canonicalVel * 0.002);
            }
            const double wp03Steer = -canonicalRim / 3.0;
            const double exactEchoRim = -(wp03Steer * 3.0);
            const double wp03Vel = -canonicalVel;
            const bool btn1 = (inSeq == 10);
            const bool btn2 = (inSeq == 25);
            auto pkt = buildSyntheticInputPacket(grant.binding, inSeq, now, wp03Steer, wp03Vel, 3.0, btn1, btn2);
            if (!pkt || host.enqueueInput(*pkt) != HostStatus::ok) {
                ok = false;
                break;
            }
            canonicalRim = exactEchoRim;
            lastInSampled = now;
        }
        if ((m * 120) / 1000 != ((m - 1) * 120) / 1000) {
            ++telSeq;
            auto pkt = buildSyntheticTelemetryPacket(grant.binding, telSeq, now, lastInSampled, canonicalRim,
                                                     canonicalVel);
            if (!pkt || host.enqueueTelemetry(*pkt) != HostStatus::ok) {
                ok = false;
                break;
            }
        }
        if (m % computePeriodMs == 0) {
            const auto out = host.step(now);
            if (out.status != HostStatus::ok || !out.commandQueued) {
                ok = false;
                break;
            }
            if (host.serviceSink(now) != 1 || !host.lastSinkRecord() ||
                host.lastSinkRecord()->decision != SinkDecision::applied) {
                ok = false;
                break;
            }
            const double applied = host.lastSinkRecord()->appliedNormalizedCommand;
            minApplied = std::min(minApplied, applied);
            maxApplied = std::max(maxApplied, applied);
            finalApplied = applied;
        }
    }

    rep.finalPhase = host.phase();
    rep.finalStatus = host.lastStatus();
    rep.finalFault = host.lastFault();
    rep.counters = host.counters();
    rep.minAppliedNormalized = minApplied;
    rep.maxAppliedNormalized = maxApplied;
    rep.finalAppliedNormalized = finalApplied;
    rep.passed = ok && rep.finalPhase == HostPhase::active && rep.counters.solverEvaluations == steps &&
                 rep.counters.sinkApplied == steps && rep.counters.sinkNonzeroApplied > 0 &&
                 rep.counters.sinkRejected == 0 && minApplied < -0.10;
    rep.detail = rep.passed ? "nominal_multirate_active_verified" : "nominal_run_failed";
    return rep;
}

ScenarioSummary runScenarioQueuedLeaseExpiry(const ffb::ConfigSnapshot& sessionCfg,
                                             const ffb::SolverConfig& solverCfg) noexcept {
    ScenarioSummary rep{"lease-expiry", false, 500};
    Host host(sessionCfg, solverCfg);
    if (!host.validStorage())
        return rep;

    constexpr ffb::Ns t0 = 200'000'000ULL;
    // Sub-case A: command queued while valid, then virtual clock reaches exact effectiveUntilNs before sink runs.
    SessionGrant g1{1, 1, t0, t0 + ffb::second, makeAcceptedBinding(1), {.08, 2.0, 0, 500, 500, 120}};
    if (host.authorizeEpoch(t0, g1) != HostStatus::ok)
        return rep;
    auto in1 = buildSyntheticInputPacket(g1.binding, 1, t0, -0.05, -0.30, 3.0, false, false, 6'000'000ULL);
    auto tel1 = buildSyntheticTelemetryPacket(g1.binding, 1, t0, t0, -(-0.05 * 3.0), 0.30);
    if (!in1 || !tel1 || host.enqueueInput(*in1) != HostStatus::ok ||
        host.enqueueTelemetry(*tel1) != HostStatus::ok || host.step(t0).status != HostStatus::ok)
        return rep;

    const ffb::Ns t1 = t0 + 2'000'000ULL;
    auto in2 = buildSyntheticInputPacket(g1.binding, 2, t1, -0.08, -0.40, 3.0, false, false, 6'000'000ULL);
    if (!in2 || host.enqueueInput(*in2) != HostStatus::ok)
        return rep;
    const auto stA = host.step(t1);
    if (stA.status != HostStatus::ok || !stA.commandQueued || host.pendingSinkCommands() != 1)
        return rep;

    // Advance virtual clock to exact lease expiry (t1 + 6 ms) BEFORE servicing the sink.
    if (host.serviceSink(stA.effectiveUntilNs) != 1 || !host.lastSinkRecord())
        return rep;
    const SinkRecord recA = *host.lastSinkRecord();
    if (recA.decision != SinkDecision::rejected || recA.reason != SinkStatus::rejectedLeaseExpired ||
        host.phase() != HostPhase::faulted || host.lastFault() != ffb::Fault::expired)
        return rep;

    // Sub-case B: fresh epoch queues a valid command, then explicit invalidation occurs mid-lease before sink runs.
    const ffb::Ns tB = stA.effectiveUntilNs + 10'000'000ULL;
    SessionGrant g2{2, 2, tB, tB + ffb::second, makeAcceptedBinding(2), {.08, 2.0, 0, 500, 500, 120}};
    if (host.authorizeEpoch(tB, g2) != HostStatus::ok)
        return rep;
    auto inB1 = buildSyntheticInputPacket(g2.binding, 1, tB, -0.06, -0.30);
    auto telB1 = buildSyntheticTelemetryPacket(g2.binding, 1, tB, tB, -(-0.06 * 3.0), 0.30);
    if (!inB1 || !telB1 || host.enqueueInput(*inB1) != HostStatus::ok ||
        host.enqueueTelemetry(*telB1) != HostStatus::ok || host.step(tB).status != HostStatus::ok)
        return rep;

    const ffb::Ns tB1 = tB + 2'000'000ULL;
    auto inB2 = buildSyntheticInputPacket(g2.binding, 2, tB1, -0.09, -0.40);
    if (!inB2 || host.enqueueInput(*inB2) != HostStatus::ok)
        return rep;
    const auto stB = host.step(tB1);
    if (stB.status != HostStatus::ok || !stB.commandQueued)
        return rep;
    host.invalidateEpoch(tB1 + 200'000ULL, HostStatus::externalInvalidation, ffb::Fault::disconnect);
    if (host.serviceSink(tB1 + 300'000ULL) != 1 || !host.lastSinkRecord())
        return rep;
    const SinkRecord recB = *host.lastSinkRecord();
    if (recB.decision != SinkDecision::rejected || recB.reason != SinkStatus::rejectedInvalidatedEpoch)
        return rep;

    rep.finalPhase = host.phase();
    rep.finalStatus = host.lastStatus();
    rep.finalFault = host.lastFault();
    rep.counters = host.counters();
    rep.recordedRejectReason = recA.reason;
    rep.rejectedAttemptedDemand = recA.attemptedNormalizedDemand;
    rep.passed = (rep.counters.sinkApplied == 0 && rep.counters.sinkRejected == 2 &&
                  rep.counters.sinkRejectedLeaseExpired == 1 && rep.counters.sinkRejectedInvalidated == 1 &&
                  std::abs(rep.rejectedAttemptedDemand) > 0.05);
    rep.detail = rep.passed ? "queued_expiry_and_invalidation_rejected_with_reason" : "lease_check_failed";
    return rep;
}

ScenarioSummary runScenarioDenialAndRecovery(const ffb::ConfigSnapshot& sessionCfg,
                                             const ffb::SolverConfig& solverCfg) noexcept {
    ScenarioSummary rep{"denial-recovery", false, 500};
    Host host(sessionCfg, solverCfg);
    if (!host.validStorage())
        return rep;

    constexpr ffb::Ns t0 = 300'000'000ULL;
    SessionGrant g1{1, 1, t0, t0 + ffb::second, makeAcceptedBinding(1), {.08, 2.0, 0, 500, 500, 120}};
    if (host.authorizeEpoch(t0, g1) != HostStatus::ok)
        return rep;
    auto in1 = buildSyntheticInputPacket(g1.binding, 1, t0, -0.06, -0.30);
    auto tel1 = buildSyntheticTelemetryPacket(g1.binding, 1, t0, t0, -(-0.06 * 3.0), 0.30);
    if (!in1 || !tel1 || host.enqueueInput(*in1) != HostStatus::ok ||
        host.enqueueTelemetry(*tel1) != HostStatus::ok || host.step(t0).status != HostStatus::ok)
        return rep;

    const ffb::Ns t1 = t0 + 2'000'000ULL;
    auto in2 = buildSyntheticInputPacket(g1.binding, 2, t1, -0.08, -0.30);
    if (!in2 || host.enqueueInput(*in2) != HostStatus::ok || !host.step(t1).commandQueued ||
        host.serviceSink(t1) != 1)
        return rep;

    // Pause denial telemetry arrives at t2 = t0 + 4 ms.
    const ffb::Ns t2 = t0 + 4'000'000ULL;
    auto in3 = buildSyntheticInputPacket(g1.binding, 3, t2, -0.08, 0.0);
    auto telPaused =
        buildSyntheticTelemetryPacket(g1.binding, 2, t2, t2, -(-0.08 * 3.0), 0.0, 120, true, true, true);
    if (!in3 || !telPaused || host.enqueueInput(*in3) != HostStatus::ok ||
        host.enqueueTelemetry(*telPaused) != HostStatus::ok)
        return rep;
    const auto denyOut = host.step(t2);
    if (denyOut.status != HostStatus::telemetryDenied || denyOut.fault != ffb::Fault::pause ||
        host.phase() != HostPhase::faulted)
        return rep;

    // Healthy packet on faulted session cannot auto-recover.
    const ffb::Ns t3 = t0 + 6'000'000ULL;
    auto in4 = buildSyntheticInputPacket(g1.binding, 4, t3, -0.08, 0.0);
    auto telHealthy = buildSyntheticTelemetryPacket(g1.binding, 3, t3, t3, -(-0.08 * 3.0), 0.0);
    if (!in4 || !telHealthy || host.enqueueInput(*in4) != HostStatus::ok ||
        host.enqueueTelemetry(*telHealthy) != HostStatus::ok)
        return rep;
    if (host.step(t3).status != HostStatus::invalidPhase)
        return rep;

    // Reusing previous epoch 1 is refused.
    SessionGrant badReuse{2, 1, t0 + 10'000'000ULL, t0 + ffb::second, makeAcceptedBinding(1),
                          {.08, 2.0, 0, 500, 500, 120}};
    if (host.authorizeEpoch(t0 + 10'000'000ULL, badReuse) != HostStatus::staleGrantOrEpoch)
        return rep;

    // Explicit fresh grant (gen=3, epoch=2) + fresh validated baseline recovers cleanly.
    const ffb::Ns tRec = t0 + 12'000'000ULL;
    SessionGrant g2{3, 2, tRec, tRec + ffb::second, makeAcceptedBinding(2), {.08, 2.0, 0, 500, 500, 120}};
    if (host.authorizeEpoch(tRec, g2) != HostStatus::ok)
        return rep;
    auto rIn1 = buildSyntheticInputPacket(g2.binding, 1, tRec, -0.05, -0.25);
    auto rTel1 = buildSyntheticTelemetryPacket(g2.binding, 1, tRec, tRec, -(-0.05 * 3.0), 0.25);
    if (!rIn1 || !rTel1 || host.enqueueInput(*rIn1) != HostStatus::ok ||
        host.enqueueTelemetry(*rTel1) != HostStatus::ok || host.step(tRec).status != HostStatus::ok)
        return rep;

    const ffb::Ns tRec1 = tRec + 2'000'000ULL;
    auto rIn2 = buildSyntheticInputPacket(g2.binding, 2, tRec1, -0.07, -0.35);
    if (!rIn2 || host.enqueueInput(*rIn2) != HostStatus::ok || !host.step(tRec1).commandQueued ||
        host.serviceSink(tRec1) != 1 || host.lastSinkRecord()->decision != SinkDecision::applied)
        return rep;

    rep.finalPhase = host.phase();
    rep.finalStatus = host.lastStatus();
    rep.finalFault = host.lastFault();
    rep.counters = host.counters();
    rep.finalAppliedNormalized = host.lastSinkRecord()->appliedNormalizedCommand;
    rep.minAppliedNormalized = rep.finalAppliedNormalized;
    rep.passed = (rep.finalPhase == HostPhase::active && rep.counters.telemetryDenied == 1 &&
                  rep.counters.grantsRejected == 1 && rep.counters.grantsAccepted == 2 &&
                  rep.counters.sinkNonzeroApplied == 2 && rep.finalAppliedNormalized < -0.05);
    rep.detail = rep.passed ? "denial_latched_and_fresh_epoch_recovered" : "denial_recovery_failed";
    return rep;
}

ScenarioSummary runScenarioStalledAndShutdown(const ffb::ConfigSnapshot& sessionCfg,
                                              const ffb::SolverConfig& solverCfg) noexcept {
    ScenarioSummary rep{"stalled-shutdown", false, 500};
    Host host(sessionCfg, solverCfg);
    if (!host.validStorage())
        return rep;

    constexpr ffb::Ns t0 = 400'000'000ULL;
    SessionGrant g1{1, 1, t0, t0 + ffb::second, makeAcceptedBinding(1), {.08, 2.0, 0, 500, 500, 120}};
    if (host.authorizeEpoch(t0, g1) != HostStatus::ok)
        return rep;
    auto in1 = buildSyntheticInputPacket(g1.binding, 1, t0, -0.05, -0.30);
    auto tel1 = buildSyntheticTelemetryPacket(g1.binding, 1, t0, t0, -(-0.05 * 3.0), 0.30);
    if (!in1 || !tel1 || host.enqueueInput(*in1) != HostStatus::ok ||
        host.enqueueTelemetry(*tel1) != HostStatus::ok || host.step(t0).status != HostStatus::ok)
        return rep;

    // Telemetry producer stalls at seq=1 (t0); required TEL-03/42/45 expire after 3 * nativePeriod = 24,999,999 ns.
    // Input keeps arriving every 2 ms up to k=12 (24 ms, valid), then at k=13 (26 ms >= 24,999,999 ns) host trips!
    for (unsigned k = 1; k <= 12; ++k) {
        const ffb::Ns ts = t0 + k * 2'000'000ULL;
        auto inK = buildSyntheticInputPacket(g1.binding, k + 1, ts, -0.05, 0.0);
        if (!inK || host.enqueueInput(*inK) != HostStatus::ok || !host.step(ts).commandQueued ||
            host.serviceSink(ts) != 1)
            return rep;
    }
    const ffb::Ns tStale = t0 + 26'000'000ULL;
    auto in14 = buildSyntheticInputPacket(g1.binding, 14, tStale, -0.05, 0.0);
    if (!in14 || host.enqueueInput(*in14) != HostStatus::ok)
        return rep;
    const auto staleOut = host.step(tStale);
    if (staleOut.status != HostStatus::leaseExpired || host.phase() != HostPhase::faulted)
        return rep;

    // Reauthorize epoch 2 and verify ordered shutdown with a queued command and a later refused input.
    const ffb::Ns t2 = t0 + 40'000'000ULL;
    SessionGrant g2{2, 2, t2, t2 + ffb::second, makeAcceptedBinding(2), {.08, 2.0, 0, 500, 500, 120}};
    if (host.authorizeEpoch(t2, g2) != HostStatus::ok)
        return rep;
    auto b2In1 = buildSyntheticInputPacket(g2.binding, 1, t2, -0.06, -0.30);
    auto b2Tel1 = buildSyntheticTelemetryPacket(g2.binding, 1, t2, t2, -(-0.06 * 3.0), 0.30);
    if (!b2In1 || !b2Tel1 || host.enqueueInput(*b2In1) != HostStatus::ok ||
        host.enqueueTelemetry(*b2Tel1) != HostStatus::ok || host.step(t2).status != HostStatus::ok)
        return rep;

    // Queue one nontrivial command at t2 + 2 ms, then shut down before servicing the sink.
    const ffb::Ns tRace = t2 + 2'000'000ULL;
    auto b2In2 = buildSyntheticInputPacket(g2.binding, 2, tRace, -0.08, -0.35);
    if (!b2In2 || host.enqueueInput(*b2In2) != HostStatus::ok || !host.step(tRace).commandQueued)
        return rep;
    const auto nonzeroBeforeStop = host.counters().sinkNonzeroApplied;

    host.shutdown(tRace + 100'000ULL);
    // Further producer pushes after shutdown are boundedly refused.
    if (host.enqueueInput(*b2In2) != HostStatus::hostStopped)
        return rep;
    // Queued command is rejected as rejectedAfterStop; zero new nonzero applications after stop.
    if (host.serviceSink(tRace + 200'000ULL) != 1 || !host.lastSinkRecord() ||
        host.lastSinkRecord()->decision != SinkDecision::rejected ||
        host.lastSinkRecord()->reason != SinkStatus::rejectedAfterStop)
        return rep;

    rep.finalPhase = host.phase();
    rep.finalStatus = host.lastStatus();
    rep.finalFault = host.lastFault();
    rep.counters = host.counters();
    rep.recordedRejectReason = host.lastSinkRecord()->reason;
    rep.rejectedAttemptedDemand = host.lastSinkRecord()->attemptedNormalizedDemand;
    rep.passed = (rep.finalPhase == HostPhase::stopped && rep.counters.sinkNonzeroApplied == nonzeroBeforeStop &&
                  rep.counters.sinkRejectedAfterStop == 1 && rep.counters.inputQueueRefused >= 1 &&
                  host.currentMockNormalizedAt(tRace + 200'000ULL) == 0.0);
    rep.detail = rep.passed ? "stalled_peer_and_shutdown_race_bounded" : "stalled_shutdown_failed";
    return rep;
}

ScenarioSummary runScenarioSolverComparison(const ffb::ConfigSnapshot& sessionCfg,
                                            const ffb::SolverConfig& solverCfg, unsigned computeHz,
                                            unsigned steps) noexcept {
    ScenarioSummary rep{"solver-comparison", false, computeHz};
    if ((computeHz != 500 && computeHz != 1000) || steps < 60 || steps > 2000)
        return rep;

    auto runTrajectory = [&](bool opposingReturn, double& outMin, double& outMax, double& outFinal,
                             HostCounters& outCounters) -> bool {
        Host host(sessionCfg, solverCfg);
        if (!host.validStorage())
            return false;
        constexpr ffb::Ns t0 = 500'000'000ULL;
        const ffb::Ns dtNs = ffb::second / computeHz;
        const double dtSec = 1.0 / double(computeHz);
        SessionGrant g{1, 1, t0, t0 + 5ULL * ffb::second, makeAcceptedBinding(1), {.08, 2.0, 0, computeHz, 500, 120}};
        if (host.authorizeEpoch(t0, g) != HostStatus::ok)
            return false;

        auto in0 = buildSyntheticInputPacket(g.binding, 1, t0, 0.0, 0.0);
        auto tel0 = buildSyntheticTelemetryPacket(g.binding, 1, t0, t0, 0.0, 0.0);
        if (!in0 || !tel0 || host.enqueueInput(*in0) != HostStatus::ok ||
            host.enqueueTelemetry(*tel0) != HostStatus::ok || host.step(t0).status != HostStatus::ok)
            return false;

        ffb::Id inSeq = 1, telSeq = 1;
        ffb::Ns lastInSampled = t0;
        double rim = 0.0, vel = 0.0;
        outMin = 0.0;
        outMax = 0.0;
        outFinal = 0.0;

        const unsigned stepFactor = computeHz / 500; // 1 for 500 Hz, 2 for 1000 Hz
        for (unsigned k = 1; k <= steps; ++k) {
            const ffb::Ns now = t0 + ffb::Ns(k) * dtNs;
            if (k % stepFactor == 0) {
                const unsigned inTick = k / stepFactor;
                ++inSeq;
                if (!opposingReturn) {
                    // Trajectory A: smooth left turn-in (rim > 0, vel > 0 -> centring, damping, friction reinforce < 0).
                    if (inTick <= 5)
                        vel = 0.40 * double(inTick);
                    else if (inTick <= 50 && rim < 0.24)
                        vel = 2.00;
                    else
                        vel = std::max(0.0, vel - 0.40);
                    rim = std::clamp(rim + vel * 0.002, -0.55, 0.55);
                } else {
                    // Trajectory B: smooth right excursion (rim < 0, vel < 0 -> net > +0.30), then rapid return
                    // toward center while still on right side (rim < 0, vel > 0 -> damping opposes centring, net < -0.10).
                    if (inTick <= 5)
                        vel = -0.30 * double(inTick);
                    else if (inTick <= 24)
                        vel = -1.50;
                    else if (inTick <= 30)
                        vel = std::min(0.0, vel + 0.30);
                    else if (inTick <= 35)
                        vel = 0.36 * double(inTick - 30);
                    else if (inTick <= 75 && rim < -0.04)
                        vel = 1.80;
                    else
                        vel = std::max(0.0, vel - 0.36);
                    rim = std::clamp(rim + vel * 0.002, -0.55, -0.01);
                }
                (void)dtSec;
                const double wp03Steer = -rim / 3.0;
                rim = -(wp03Steer * 3.0);
                auto pkt = buildSyntheticInputPacket(g.binding, inSeq, now, wp03Steer, -vel);
                if (!pkt || host.enqueueInput(*pkt) != HostStatus::ok)
                    return false;
                lastInSampled = now;
            }
            if ((k * 120) / computeHz != ((k - 1) * 120) / computeHz) {
                ++telSeq;
                auto pkt = buildSyntheticTelemetryPacket(g.binding, telSeq, now, lastInSampled, rim, vel);
                if (!pkt || host.enqueueTelemetry(*pkt) != HostStatus::ok)
                    return false;
            }
            const auto out = host.step(now);
            if (out.status != HostStatus::ok || !out.commandQueued || host.serviceSink(now) != 1 ||
                !host.lastSinkRecord() || host.lastSinkRecord()->decision != SinkDecision::applied)
                return false;
            const double applied = host.lastSinkRecord()->appliedNormalizedCommand;
            if (k == 1)
                outMin = outMax = applied;
            else {
                outMin = std::min(outMin, applied);
                outMax = std::max(outMax, applied);
            }
            outFinal = applied;
        }
        outCounters = host.counters();
        return host.phase() == HostPhase::active;
    };

    double minA = 0.0, maxA = 0.0, finalA = 0.0;
    double minB = 0.0, maxB = 0.0, finalB = 0.0;
    HostCounters cA{}, cB{};
    const bool okA = runTrajectory(false, minA, maxA, finalA, cA);
    const bool okB = runTrajectory(true, minB, maxB, finalB, cB);

    rep.finalPhase = (okA && okB) ? HostPhase::active : HostPhase::faulted;
    rep.finalStatus = (okA && okB) ? HostStatus::ok : HostStatus::solverRejected;
    rep.counters = cA;
    rep.minAppliedNormalized = minA;
    rep.maxAppliedNormalized = maxA;
    rep.finalAppliedNormalized = finalA;
    rep.comparisonSecondaryMin = minB;
    rep.comparisonSecondaryMax = maxB;
    rep.passed = okA && okB && minA < -0.20 && maxA <= 0.0 && maxB > 0.10 && minB < -0.05;
    rep.detail = rep.passed ? "reinforcing_vs_opposing_tier_a_solver_verified" : "solver_comparison_failed";
    return rep;
}

std::string formatScenariosJson(std::span<const ScenarioSummary> scenarios, bool allPassed) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::fixed << std::setprecision(6);
    out << "{\n"
        << "  \"package\": \"INT-02\",\n"
        << "  \"offline_only\": true,\n"
        << "  \"domain\": \"NORMALIZED_SYNTHETIC\",\n"
        << "  \"physical_force_claimed\": false,\n"
        << "  \"device_zero_claimed\": false,\n"
        << "  \"all_passed\": " << (allPassed ? "true" : "false") << ",\n"
        << "  \"scenarios\": [\n";
    for (std::size_t i = 0; i < scenarios.size(); ++i) {
        const auto& s = scenarios[i];
        const auto& c = s.counters;
        out << "    {\n"
            << "      \"name\": \"" << (s.name ? s.name : "") << "\",\n"
            << "      \"passed\": " << (s.passed ? "true" : "false") << ",\n"
            << "      \"compute_hz\": " << s.computeHz << ",\n"
            << "      \"final_phase\": \"" << phaseName(s.finalPhase) << "\",\n"
            << "      \"final_status\": \"" << statusName(s.finalStatus) << "\",\n"
            << "      \"final_fault\": \"" << faultName(s.finalFault) << "\",\n"
            << "      \"min_applied_normalized\": " << s.minAppliedNormalized << ",\n"
            << "      \"max_applied_normalized\": " << s.maxAppliedNormalized << ",\n"
            << "      \"final_applied_normalized\": " << s.finalAppliedNormalized << ",\n"
            << "      \"comparison_secondary_min\": " << s.comparisonSecondaryMin << ",\n"
            << "      \"comparison_secondary_max\": " << s.comparisonSecondaryMax << ",\n"
            << "      \"recorded_reject_reason\": \"" << sinkStatusName(s.recordedRejectReason) << "\",\n"
            << "      \"rejected_attempted_demand\": " << s.rejectedAttemptedDemand << ",\n"
            << "      \"detail\": \"" << (s.detail ? s.detail : "") << "\",\n"
            << "      \"counters\": {\n"
            << "        \"grants_accepted\": " << c.grantsAccepted << ",\n"
            << "        \"grants_rejected\": " << c.grantsRejected << ",\n"
            << "        \"inputs_enqueued\": " << c.inputsEnqueued << ",\n"
            << "        \"input_queue_refused\": " << c.inputQueueRefused << ",\n"
            << "        \"inputs_decoded\": " << c.inputsDecoded << ",\n"
            << "        \"inputs_accepted\": " << c.inputsAccepted << ",\n"
            << "        \"inputs_rejected\": " << c.inputsRejected << ",\n"
            << "        \"action_batches\": " << c.actionBatches << ",\n"
            << "        \"action_transitions\": " << c.actionTransitions << ",\n"
            << "        \"telemetry_enqueued\": " << c.telemetryEnqueued << ",\n"
            << "        \"telemetry_queue_refused\": " << c.telemetryQueueRefused << ",\n"
            << "        \"telemetry_decoded\": " << c.telemetryDecoded << ",\n"
            << "        \"telemetry_accepted\": " << c.telemetryAccepted << ",\n"
            << "        \"telemetry_denied\": " << c.telemetryDenied << ",\n"
            << "        \"telemetry_rejected\": " << c.telemetryRejected << ",\n"
            << "        \"step_calls\": " << c.stepCalls << ",\n"
            << "        \"baseline_arms\": " << c.baselineArms << ",\n"
            << "        \"active_steps\": " << c.activeSteps << ",\n"
            << "        \"denied_steps\": " << c.deniedSteps << ",\n"
            << "        \"input_fresh_steps\": " << c.inputFreshSteps << ",\n"
            << "        \"input_held_steps\": " << c.inputHeldSteps << ",\n"
            << "        \"telemetry_fresh_steps\": " << c.telemetryFreshSteps << ",\n"
            << "        \"telemetry_held_steps\": " << c.telemetryHeldSteps << ",\n"
            << "        \"solver_evaluations\": " << c.solverEvaluations << ",\n"
            << "        \"solver_faults\": " << c.solverFaults << ",\n"
            << "        \"session_submissions\": " << c.sessionSubmissions << ",\n"
            << "        \"session_inhibits\": " << c.sessionInhibits << ",\n"
            << "        \"commands_queued\": " << c.commandsQueued << ",\n"
            << "        \"sink_queue_refusals\": " << c.sinkQueueRefusals << ",\n"
            << "        \"sink_service_calls\": " << c.sinkServiceCalls << ",\n"
            << "        \"sink_applied\": " << c.sinkApplied << ",\n"
            << "        \"sink_nonzero_applied\": " << c.sinkNonzeroApplied << ",\n"
            << "        \"sink_rejected\": " << c.sinkRejected << ",\n"
            << "        \"sink_rejected_lease_expired\": " << c.sinkRejectedLeaseExpired << ",\n"
            << "        \"sink_rejected_invalidated\": " << c.sinkRejectedInvalidated << ",\n"
            << "        \"sink_rejected_after_stop\": " << c.sinkRejectedAfterStop << ",\n"
            << "        \"sink_rejected_clock_or_order\": " << c.sinkRejectedClockOrOrder << "\n"
            << "      }\n"
            << "    }" << (i + 1 < scenarios.size() ? "," : "") << "\n";
    }
    out << "  ]\n}\n";
    return out.str();
}

} // namespace rd::bridge::int02
