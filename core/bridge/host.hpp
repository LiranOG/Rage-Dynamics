// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "core/bridge/deadline.hpp"
#include "core/bridge/wire.hpp"
#include "core/ffb/eligibility.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace rd::bridge::int02 {

constexpr std::size_t inputQueueCapacity = 32;
constexpr std::size_t telemetryQueueCapacity = 16;
constexpr std::size_t sinkQueueCapacity = 8;
constexpr std::size_t sinkLogCapacity = 256;
constexpr std::size_t stepLogCapacity = 256;
constexpr std::size_t actionLogCapacity = 256;
constexpr std::size_t inputDrainLimitPerStep = 8;
constexpr std::size_t telemetryDrainLimitPerStep = 4;
constexpr std::size_t sinkDrainLimitPerService = 8;
constexpr ffb::Ns maxGrantWindowNs = 30ULL * ffb::second;
constexpr ffb::Id acceptedClockDomain = 1;

class VirtualClock final {
    ffb::Ns now_{100'000'000ULL};

  public:
    explicit constexpr VirtualClock(ffb::Ns initialNs = 100'000'000ULL) noexcept : now_(initialNs) {}
    constexpr ffb::Ns now() const noexcept { return now_; }
    constexpr bool advance(ffb::Ns deltaNs) noexcept {
        if (now_ > UINT64_MAX - deltaNs)
            return false;
        now_ += deltaNs;
        return true;
    }
    constexpr void setRawForFaultTest(ffb::Ns rawNs) noexcept { now_ = rawNs; }
};

struct ClaimedSlot {
    ffb::Id tickIndex{};
    ffb::Ns targetNs{}, dueNs{}, deadlineNs{};
    std::size_t skippedSlots{};
};

class MultiRateSchedule final {
    ffb::Ns nextNs_{}, endNs_{}, periodNs_{};
    ffb::Id claimed_{};
    std::size_t totalSkipped_{};
    MultiRateSchedule(ffb::Ns originNs, ffb::Ns endNs, ffb::Ns periodNs) noexcept
        : nextNs_(originNs), endNs_(endNs), periodNs_(periodNs) {}

  public:
    static std::optional<MultiRateSchedule> create(ffb::Ns originNs, unsigned computeHz,
                                                   ffb::Ns durationNs) noexcept;
    ffb::Ns nextDueNs() const noexcept { return nextNs_; }
    ffb::Ns endNs() const noexcept { return endNs_; }
    ffb::Ns periodNs() const noexcept { return periodNs_; }
    std::size_t totalSkipped() const noexcept { return totalSkipped_; }
    bool finished(ffb::Ns wakeNs) const noexcept { return wakeNs >= endNs_ || nextNs_ >= endNs_; }
    std::optional<ClaimedSlot> claim(ffb::Ns wakeNs) noexcept;
};

struct SessionGrant {
    ffb::Id grantGeneration{};
    ffb::Id epoch{};
    ffb::Ns issuedNs{};
    ffb::Ns expiresNs{};
    Binding binding{};
    ffb::offline::ModelV1 rates{};
};

enum class HostPhase : unsigned { idle, awaitingBaseline, active, faulted, stopped };

enum class HostStatus : unsigned {
    ok,
    allocationFailed,
    hostStopped,
    invalidPhase,
    invalidGrant,
    staleGrantOrEpoch,
    grantExpired,
    clockDomainMismatch,
    clockRegression,
    clockOverflow,
    ineligibleModel,
    unsupportedDomainOrTier,
    queueBusy,
    queueOverflow,
    awaitingInitialPair,
    inputWireRejected,
    telemetryWireRejected,
    telemetryDenied,
    actionsStreamLost,
    monitorTripped,
    coherenceRejected,
    sequenceOrderRejected,
    leaseExpired,
    solverRejected,
    sessionRejected,
    effectiveCheckRejected,
    sinkQueueRefused,
    externalInvalidation,
    inputBacklog
};

enum class SinkDecision : unsigned { none, applied, rejected };

enum class SinkStatus : unsigned {
    applied,
    rejectedClockRegression,
    rejectedAfterStop,
    rejectedInvalidatedEpoch,
    rejectedLeaseExpired,
    rejectedOrderOrTime,
    rejectedDomainRange,
    rejectedSinkOverflow,
    rejectedInputBacklog
};

const char* phaseName(HostPhase) noexcept;
const char* statusName(HostStatus) noexcept;
const char* faultName(ffb::Fault) noexcept;
const char* sinkDecisionName(SinkDecision) noexcept;
const char* sinkStatusName(SinkStatus) noexcept;

struct QueuedCommand {
    ffb::Id epoch{}, grantGeneration{}, commandSeq{}, inputSeq{}, telemetrySeq{};
    ffb::Ns inputSampledNs{}, telemetrySampledNs{}, issuedNs{}, effectiveUntilNs{};
    double normalizedDemand{};
    std::array<double, ffb::termCount> terms{};
};

struct SinkRecord {
    SinkDecision decision{SinkDecision::none};
    SinkStatus reason{SinkStatus::applied};
    ffb::Id epoch{}, grantGeneration{}, commandSeq{}, inputSeq{}, telemetrySeq{};
    ffb::Ns issuedNs{}, effectiveUntilNs{}, decisionNs{};
    double attemptedNormalizedDemand{};
    double appliedNormalizedCommand{};
};

struct StepOutcome {
    HostStatus status{HostStatus::ok};
    ffb::Fault fault{ffb::Fault::none};
    Wire telemetryWire{Wire::ok};
    HostPhase phase{HostPhase::idle};
    bool armedThisStep{}, commandQueued{};
    ffb::Id epoch{}, commandSeq{}, inputSeq{}, telemetrySeq{};
    ffb::Ns stepNs{}, effectiveUntilNs{};
    double normalizedDemand{};
    unsigned actionsThisStep{};
};

struct HostCounters {
    ffb::Id grantsAccepted{}, grantsRejected{};
    ffb::Id inputsEnqueued{}, inputQueueRefused{}, inputsDecoded{}, inputsAccepted{}, inputsRejected{};
    ffb::Id actionBatches{}, actionTransitions{};
    ffb::Id telemetryEnqueued{}, telemetryQueueRefused{}, telemetryDecoded{}, telemetryAccepted{};
    ffb::Id telemetryDenied{}, telemetryRejected{};
    ffb::Id stepCalls{}, baselineArms{}, activeSteps{}, deniedSteps{};
    ffb::Id inputFreshSteps{}, inputHeldSteps{}, telemetryFreshSteps{}, telemetryHeldSteps{};
    ffb::Id solverEvaluations{}, solverFaults{}, sessionSubmissions{}, sessionInhibits{};
    ffb::Id commandsQueued{}, sinkQueueRefusals{};
    ffb::Id sinkServiceCalls{}, sinkApplied{}, sinkNonzeroApplied{}, sinkRejected{};
    ffb::Id sinkRejectedLeaseExpired{}, sinkRejectedInvalidated{}, sinkRejectedAfterStop{};
    ffb::Id sinkRejectedClockOrOrder{}, sinkRejectedOverflow{}, sinkRejectedBacklog{};
    ffb::Id inputBacklogDeferrals{};
    std::size_t peakInputQueueDepth{}, peakTelemetryQueueDepth{}, peakSinkQueueDepth{};
};

// One owner thread from construction through destruction, including all enqueues, servicing and reads.
// Views/references are owner-thread only. Producers hand frames to the owner outside Host.
class Host final {
  public:
    using Admit = bool (*)(std::size_t bytes) noexcept;

    Host(ffb::ConfigSnapshot sessionCfg, ffb::SolverConfig solverCfg, Admit admit = nullptr) noexcept;
    ~Host() noexcept;
    Host(const Host&) = delete;
    Host& operator=(const Host&) = delete;

    bool validStorage() const noexcept;

    HostStatus authorizeEpoch(ffb::Ns now, const SessionGrant& grant) noexcept;
    void invalidateEpoch(ffb::Ns now, HostStatus why, ffb::Fault fault = ffb::Fault::invalidState) noexcept;
    void shutdown(ffb::Ns now) noexcept;

    HostStatus enqueueInput(View rdb1InputPacket) noexcept;
    HostStatus enqueueTelemetry(View rdb1TelemetryPacket) noexcept;

    StepOutcome step(ffb::Ns now,
                     ffb::Signals signals = {true, true, true, false, false, true}) noexcept;
    std::size_t serviceSink(ffb::Ns applyNow) noexcept;

    HostPhase phase() const noexcept;
    HostStatus lastStatus() const noexcept;
    ffb::Fault lastFault() const noexcept;
    ffb::Id activeEpoch() const noexcept;
    ffb::Id activeGrant() const noexcept;
    ffb::Ns effectiveLeaseUntil() const noexcept;
    std::size_t pendingSinkCommands() const noexcept;
    // Projects the currently held inert value at observeNow without advancing the host clock.
    double currentMockNormalizedAt(ffb::Ns observeNow) const noexcept;

    const HostCounters& counters() const noexcept;
    std::optional<SinkRecord> lastSinkRecord() const noexcept;
    std::size_t copyRecentSinkRecords(std::span<SinkRecord> out) const noexcept;
    std::size_t copyRecentActions(std::span<Change> out) const noexcept;
    const ffb::FfbFrame& sessionFrame() const noexcept;

  private:
    struct Storage;
    std::unique_ptr<Storage> storage_;
    Storage* storageForOwner() const noexcept;
};

// Contract-derived synthetic packet builders (WP03 right-positive -> canonical() once -> RDB1 bytes).
Binding makeAcceptedBinding(ffb::Id epoch, ffb::Mask mask = ffb::bench | ffb::tel(43) | ffb::tel(44) | ffb::tel(48)) noexcept;
std::optional<InputBytes> buildSyntheticInputPacket(const Binding& binding, ffb::Id seq, ffb::Ns sampledNs,
                                                    double wp03SteeringRatio, double wp03VelocityRadPerSec,
                                                    double halfRangeRad = 3.0, bool button1 = false,
                                                    bool button2 = false, ffb::Ns leaseSpanNs = limits.input) noexcept;
std::optional<TelemetryBytes> buildSyntheticTelemetryPacket(
    const Binding& binding, ffb::Id seq, ffb::Ns sampledNs, ffb::Ns echoSampledNs,
    double canonicalRimRad, double canonicalVelocityRadPerSec, unsigned telemetryHz = 120,
    bool focused = true, bool paused = false, bool playerOwned = true,
    ffb::Vehicle vehicleClass = ffb::Vehicle::car, ffb::Ns leaseSpanNs = limits.telemetry) noexcept;

struct ScenarioSummary {
    const char* name{};
    bool passed{};
    unsigned computeHz{500};
    HostPhase finalPhase{HostPhase::idle};
    HostStatus finalStatus{HostStatus::ok};
    ffb::Fault finalFault{ffb::Fault::none};
    HostCounters counters{};
    double minAppliedNormalized{};
    double maxAppliedNormalized{};
    double finalAppliedNormalized{};
    double comparisonSecondaryMin{};
    double comparisonSecondaryMax{};
    SinkStatus recordedRejectReason{SinkStatus::applied};
    double rejectedAttemptedDemand{};
    const char* detail{};
};

ScenarioSummary runScenarioNominal(const ffb::ConfigSnapshot& sessionCfg, const ffb::SolverConfig& solverCfg,
                                   unsigned computeHz = 250, unsigned steps = 50) noexcept;
ScenarioSummary runScenarioQueuedLeaseExpiry(const ffb::ConfigSnapshot& sessionCfg,
                                             const ffb::SolverConfig& solverCfg) noexcept;
ScenarioSummary runScenarioDenialAndRecovery(const ffb::ConfigSnapshot& sessionCfg,
                                             const ffb::SolverConfig& solverCfg) noexcept;
ScenarioSummary runScenarioStalledAndShutdown(const ffb::ConfigSnapshot& sessionCfg,
                                              const ffb::SolverConfig& solverCfg) noexcept;
ScenarioSummary runScenarioSolverComparison(const ffb::ConfigSnapshot& sessionCfg,
                                            const ffb::SolverConfig& solverCfg,
                                            unsigned computeHz = 500, unsigned steps = 80) noexcept;

std::string formatScenariosJson(std::span<const ScenarioSummary> scenarios, bool allPassed);

} // namespace rd::bridge::int02
