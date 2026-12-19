// SPDX-License-Identifier: GPL-3.0-only
// INT-02 thin standalone offline integration host CLI and measured host-only diagnostics runner.
// Synthetic sources and inert record-only sink only. No device, process-discovery, network, or game path.
#include "core/bridge/host.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <ctime>
#endif

using namespace rd::bridge;
using namespace rd::bridge::int02;
namespace ffb = rd::ffb;

namespace {

using SteadyClock = std::chrono::steady_clock;

#ifdef _WIN32
struct HighResWaiter {
    HANDLE handle = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                           TIMER_MODIFY_STATE | SYNCHRONIZE);
    HighResWaiter() = default;
    HighResWaiter(const HighResWaiter&) = delete;
    HighResWaiter& operator=(const HighResWaiter&) = delete;
    ~HighResWaiter() {
        if (handle)
            CloseHandle(handle);
    }
    bool available() const noexcept { return handle != nullptr; }
    void waitUntil(SteadyClock::time_point target) const noexcept {
        if (handle) {
            for (;;) {
                const auto left =
                    std::chrono::duration_cast<std::chrono::nanoseconds>(target - SteadyClock::now()).count();
                if (left <= 0)
                    return;
                LARGE_INTEGER due{};
                due.QuadPart = -std::max<long long>(1, (left + 99) / 100);
                const DWORD bound = DWORD(std::min<long long>(left / 1'000'000 + 1000, 5000));
                if (!SetWaitableTimer(handle, &due, 0, nullptr, nullptr, FALSE) ||
                    WaitForSingleObject(handle, bound) != WAIT_OBJECT_0)
                    break;
            }
        }
        std::this_thread::sleep_until(target);
    }
};

std::uint64_t readProcessCpuNs() noexcept {
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        return 0;
    const auto toNs = [](FILETIME ft) {
        return ((std::uint64_t(ft.dwHighDateTime) << 32) | std::uint64_t(ft.dwLowDateTime)) * 100ULL;
    };
    return toNs(kernel) + toNs(user);
}
#else
struct HighResWaiter {
    bool available() const noexcept { return true; }
    void waitUntil(SteadyClock::time_point target) const noexcept { std::this_thread::sleep_until(target); }
};

std::uint64_t readProcessCpuNs() noexcept {
    timespec ts{};
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) != 0)
        return 0;
    return std::uint64_t(ts.tv_sec) * 1'000'000'000ULL + std::uint64_t(ts.tv_nsec);
}
#endif

std::optional<unsigned> parseUint(std::string_view s) noexcept {
    unsigned v{};
    auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (r.ec != std::errc{} || r.ptr != s.data() + s.size())
        return std::nullopt;
    return v;
}

std::optional<std::string> loadTextFile(const std::string& path) {
    std::ifstream f(path);
    if (!f)
        return std::nullopt;
    return std::string{std::istreambuf_iterator<char>(f), {}};
}

bool saveTextFile(const std::string& path, std::string_view content) {
    std::ofstream fp(path, std::ios::binary | std::ios::trunc);
    if (!fp)
        return false;
    fp.write(content.data(), static_cast<std::streamsize>(content.size()));
    fp.flush();
    return bool(fp);
}

struct Percentiles {
    double minUs{}, p50Us{}, p95Us{}, p99Us{}, maxUs{}, meanUs{};
};

Percentiles summarizeNsToUs(std::vector<std::uint64_t> samples) {
    Percentiles p{};
    if (samples.empty())
        return p;
    std::sort(samples.begin(), samples.end());
    const auto at = [&](double q) {
        const std::size_t idx = std::min(samples.size() - 1,
                                         static_cast<std::size_t>(std::ceil(q * double(samples.size()))) -
                                             (samples.size() > 0 ? 1 : 0));
        return double(samples[idx]) / 1000.0;
    };
    double sum = 0.0;
    for (auto v : samples)
        sum += double(v);
    p.minUs = double(samples.front()) / 1000.0;
    p.p50Us = at(0.50);
    p.p95Us = at(0.95);
    p.p99Us = at(0.99);
    p.maxUs = double(samples.back()) / 1000.0;
    p.meanUs = (sum / double(samples.size())) / 1000.0;
    return p;
}

enum class DiagnosticsReplay { none, uniform, jitter, legacyJitter, overrun };

int runMeasuredDiagnostics(const ffb::ConfigSnapshot& sessionCfg, const ffb::SolverConfig& solverCfg,
                           unsigned computeHz, unsigned durationMs, const std::string& jsonOutPath,
                           DiagnosticsReplay replay) {
    const ffb::Ns durationNs = ffb::Ns(durationMs) * 1'000'000ULL;
    constexpr ffb::Ns logicalOrigin = 100'000'000ULL;
    auto schedOpt = MultiRateSchedule::create(logicalOrigin, computeHz, durationNs);
    if (!schedOpt)
        return 2;
    auto sched = *schedOpt;
    const auto requestedTicks = (durationNs + sched.periodNs() - 1) / sched.periodNs();
    const bool measured = replay == DiagnosticsReplay::none;

    Host host(sessionCfg, solverCfg);
    const SessionGrant grant{1, 1, logicalOrigin, logicalOrigin + durationNs + ffb::second,
                             makeAcceptedBinding(1), {.08, 2.0, 0, computeHz, 500, 120}};

    std::optional<HighResWaiter> waiter;
    if (measured)
        waiter.emplace();
    std::vector<std::uint64_t> stepDurationNs, wakeLateNs;
    stepDurationNs.reserve(static_cast<std::size_t>(requestedTicks));
    wakeLateNs.reserve(static_cast<std::size_t>(requestedTicks));

    ffb::Ns virtualNow = logicalOrigin + 30'000;
    const auto wallOrigin = SteadyClock::now();
    const std::uint64_t cpuBefore = measured ? readProcessCpuNs() : 0;
    const auto logicalNow = [&]() -> ffb::Ns {
        if (!measured)
            return virtualNow;
        const auto elapsed =
            std::chrono::duration_cast<std::chrono::nanoseconds>(SteadyClock::now() - wallOrigin).count();
        return logicalOrigin + static_cast<ffb::Ns>(std::max<std::int64_t>(0, elapsed));
    };
    const auto waitUntil = [&](ffb::Ns target) {
        if (measured) {
            waiter->waitUntil(wallOrigin + std::chrono::nanoseconds(target - logicalOrigin));
        } else {
            virtualNow = target + 30'000;
            if (target == logicalOrigin + sched.periodNs()) {
                if (replay == DiagnosticsReplay::jitter || replay == DiagnosticsReplay::legacyJitter)
                    virtualNow = target + 500'000;
                else if (replay == DiagnosticsReplay::overrun)
                    virtualNow = target + 32'000'000;
            }
        }
    };

    const char* failureStage = "none";
    const char* failureReason = "none";
    auto firstStatus = HostStatus::ok;
    auto firstFault = ffb::Fault::none;
    std::size_t failedTick = 0;
    std::size_t completedTicks = 0, deadlineMisses = 0;
    const auto fail = [&](const char* stage, const char* reason, HostStatus status, ffb::Fault fault,
                          std::size_t tick = 0) {
        failureStage = stage;
        failureReason = reason;
        firstStatus = status;
        firstFault = fault;
        failedTick = tick;
    };
    const auto failed = [&]() { return std::string_view(failureStage) != "none"; };

    const auto authorized = host.authorizeEpoch(logicalOrigin, grant);
    if (authorized != HostStatus::ok)
        fail("setup", statusName(authorized), authorized, host.lastFault());

    const auto enqueue = [&](const auto& packet, auto push, const char* stage) {
        const auto result = packet ? (host.*push)(*packet) : HostStatus::invalidPhase;
        if (result == HostStatus::ok)
            return true;
        fail(stage, packet ? statusName(result) : "syntheticPacketBuildFailed", result, host.lastFault());
        return false;
    };
    if (!failed() &&
        enqueue(buildSyntheticInputPacket(grant.binding, 1, logicalOrigin, 0.0, 0.0),
                &Host::enqueueInput, "setupInput") &&
        enqueue(buildSyntheticTelemetryPacket(grant.binding, 1, logicalOrigin, logicalOrigin, 0.0, 0.0),
                &Host::enqueueTelemetry, "setupTelemetry")) {
        const auto baseline = host.step(logicalOrigin);
        if (baseline.status != HostStatus::ok || !baseline.armedThisStep)
            fail("baseline", statusName(baseline.status), baseline.status, baseline.fault);
    }

    constexpr ffb::Ns inputPeriodNs = ffb::second / 500, telPeriodNs = ffb::second / 120;
    ffb::Id nextInputSeq = 2, nextTelSeq = 2;
    ffb::Ns lastInputSampled = logicalOrigin;
    double lastCanonicalRim = 0.0, lastCanonicalVel = 0.0;

    while (!failed() && !sched.finished(logicalNow())) {
        const ffb::Ns target = sched.nextDueNs();
        if (target > logicalOrigin)
            waitUntil(target);
        ffb::Ns wake = logicalNow();
        if (wake == logicalOrigin) {
            // Baseline already used the origin. Observe a strictly later time from the same clock.
            waitUntil(logicalOrigin + 1);
            wake = logicalNow();
        }
        const auto claimed = sched.claim(wake);
        if (!claimed)
            break;

        unsigned emittedIn = 0;
        while (logicalOrigin + (nextInputSeq - 1) * inputPeriodNs <= wake && emittedIn < inputDrainLimitPerStep) {
            const ffb::Ns sampleTs = logicalOrigin + (nextInputSeq - 1) * inputPeriodNs;
            // A differentiable trajectory starts at the seeded zero position and zero velocity.
            const double phase = 2.0 * double(sampleTs - logicalOrigin) / double(ffb::second);
            double steer = -(.05 / 3.0) * (1.0 - std::cos(phase));
            double velocity = -.10 * std::sin(phase);
            if (replay == DiagnosticsReplay::legacyJitter) {
                // Independent INT-02-Q regression stimulus. The discontinuity must still be rejected.
                steer = -.10 * std::sin(double(nextInputSeq) * .02);
                velocity = -.30 * std::cos(double(nextInputSeq) * .02);
            }
            if (!enqueue(buildSyntheticInputPacket(grant.binding, nextInputSeq, sampleTs, steer, velocity),
                         &Host::enqueueInput, "input"))
                break;
            ++nextInputSeq;
            ++emittedIn;
            lastCanonicalRim = -(steer * 3.0);
            lastCanonicalVel = -velocity;
            lastInputSampled = sampleTs;
        }
        if (failed())
            break;
        unsigned emittedTel = 0;
        while (logicalOrigin + (nextTelSeq - 1) * telPeriodNs <= wake && emittedTel < telemetryDrainLimitPerStep) {
            const ffb::Ns telTs = std::max(lastInputSampled, logicalOrigin + (nextTelSeq - 1) * telPeriodNs);
            if (!enqueue(buildSyntheticTelemetryPacket(grant.binding, nextTelSeq, telTs, lastInputSampled,
                                                       lastCanonicalRim, lastCanonicalVel),
                         &Host::enqueueTelemetry, "telemetry"))
                break;
            ++nextTelSeq;
            ++emittedTel;
        }
        if (failed())
            break;

        wakeLateNs.push_back(wake - claimed->dueNs);
        const auto computeStart = logicalNow();
        const auto outcome = host.step(wake);
        if (outcome.status != HostStatus::ok || !outcome.commandQueued)
            fail("step", statusName(outcome.status), outcome.status, outcome.fault, stepDurationNs.size() + 1);
        const auto serviced = host.serviceSink(logicalNow());
        const auto computeEnd = logicalNow();
        stepDurationNs.push_back(computeEnd - computeStart);
        if (computeEnd > claimed->deadlineNs)
            ++deadlineMisses;
        if (!failed()) {
            const auto record = host.lastSinkRecord();
            if (serviced != 1 || !record || record->decision != SinkDecision::applied) {
                fail("sink", record ? sinkStatusName(record->reason) : "missingSinkRecord", host.lastStatus(),
                     host.lastFault(), stepDurationNs.size());
            } else {
                ++completedTicks;
            }
        }
        if (!failed() && (logicalOrigin + (nextInputSeq - 1) * inputPeriodNs <= wake ||
                          logicalOrigin + (nextTelSeq - 1) * telPeriodNs <= wake))
            fail("producer", "syntheticBacklog", HostStatus::queueOverflow, ffb::Fault::service);
    }

    if (!failed() && logicalNow() < sched.endNs())
        waitUntil(sched.endNs());
    const auto wallElapsedNs = logicalNow() - logicalOrigin;
    const auto cpuAfter = measured ? readProcessCpuNs() : 0;
    const auto cpuDeltaNs = cpuAfter >= cpuBefore ? cpuAfter - cpuBefore : 0;
    const auto remainingTicks = requestedTicks - stepDurationNs.size() - sched.totalSkipped();
    if (!failed() && (completedTicks != requestedTicks || wallElapsedNs < durationNs))
        fail("schedule", "incompleteSchedule", HostStatus::ok, ffb::Fault::none);

    const auto beforeShutdown = host.lastStatus();
    host.shutdown(logicalNow());
    const auto shutdownDrained = host.serviceSink(logicalNow());
    const bool shutdownClean = host.phase() == HostPhase::stopped && host.pendingSinkCommands() == 0 &&
                               host.currentMockNormalizedAt(logicalNow()) == 0.0;
    if (!failed() && !shutdownClean)
        fail("shutdown", "shutdownIncomplete", host.lastStatus(), host.lastFault());
    const bool complete = !failed();

    const auto stepStats = summarizeNsToUs(stepDurationNs);
    const auto wakeStats = summarizeNsToUs(wakeLateNs);
    const auto& c = host.counters();
    const double observedHz = (double(stepDurationNs.size()) * 1e9) / double(std::max<ffb::Ns>(1, wallElapsedNs));
    const double cpuPct = (double(cpuDeltaNs) * 100.0) / double(std::max<ffb::Ns>(1, wallElapsedNs));

    std::ostringstream js;
    js.imbue(std::locale::classic());
    js << std::fixed << std::setprecision(3);
    js << "{\n"
       << "  \"mode\": \"measured_host_diagnostics\",\n"
       << "  \"disclaimer\": \"host_availability_only_no_hardware_no_hard_realtime_claim\",\n"
       << "  \"host_availability_only\": true,\n"
       << "  \"physical_force_claimed\": false,\n"
       << "  \"hard_realtime_claimed\": false,\n"
       << "  \"clock\": \"" << (measured ? "steady" : "virtual") << "\",\n"
       << "  \"precise_wait_available\": " << (waiter && waiter->available() ? "true" : "false") << ",\n"
       << "  \"outcome\": \"" << (complete ? "complete" : "aborted") << "\",\n"
       << "  \"complete\": " << (complete ? "true" : "false") << ",\n"
       << "  \"requested_compute_hz\": " << computeHz << ",\n"
       << "  \"requested_duration_ms\": " << durationMs << ",\n"
       << "  \"requested_compute_ticks\": " << requestedTicks << ",\n"
       << "  \"observed_window_ns\": " << wallElapsedNs << ",\n"
       << "  \"observed_wall_ms\": " << (double(wallElapsedNs) / 1e6) << ",\n"
       << "  \"observed_compute_ticks\": " << stepDurationNs.size() << ",\n"
       << "  \"completed_compute_ticks\": " << completedTicks << ",\n"
       << "  \"unobserved_schedule_slots\": " << remainingTicks << ",\n"
       << "  \"failure\": {\"stage\": \"" << failureStage << "\", \"reason\": \"" << failureReason
       << "\", \"status\": \"" << statusName(firstStatus) << "\", \"fault\": \"" << faultName(firstFault)
       << "\", \"tick\": " << failedTick << "},\n"
       << "  \"pre_shutdown_status\": \"" << statusName(beforeShutdown) << "\",\n"
       << "  \"shutdown\": {\"clean\": " << (shutdownClean ? "true" : "false")
       << ", \"pending_sink_commands\": " << host.pendingSinkCommands() << ", \"drained_sink_commands\": "
       << shutdownDrained << "},\n"
       << "  \"observed_compute_hz\": " << observedHz << ",\n"
       << "  \"skipped_schedule_slots\": " << sched.totalSkipped() << ",\n"
       << "  \"slot_deadline_misses\": " << deadlineMisses << ",\n"
       << "  \"process_cpu_ms\": " << (double(cpuDeltaNs) / 1e6) << ",\n"
       << "  \"process_cpu_pct_single_core\": " << cpuPct << ",\n"
       << "  \"step_compute_us\": {\"min\": " << stepStats.minUs << ", \"p50\": " << stepStats.p50Us
       << ", \"p95\": " << stepStats.p95Us << ", \"p99\": " << stepStats.p99Us << ", \"max\": " << stepStats.maxUs
       << ", \"mean\": " << stepStats.meanUs << "},\n"
       << "  \"wake_lateness_us\": {\"min\": " << wakeStats.minUs << ", \"p50\": " << wakeStats.p50Us
       << ", \"p95\": " << wakeStats.p95Us << ", \"p99\": " << wakeStats.p99Us << ", \"max\": " << wakeStats.maxUs
       << ", \"mean\": " << wakeStats.meanUs << "},\n"
       << "  \"queues\": {\"max_input_depth\": " << c.peakInputQueueDepth
       << ", \"max_telemetry_depth\": " << c.peakTelemetryQueueDepth
       << ", \"max_sink_depth\": " << c.peakSinkQueueDepth
       << ", \"input_refused\": " << c.inputQueueRefused
       << ", \"telemetry_refused\": " << c.telemetryQueueRefused
       << ", \"sink_refused\": " << c.sinkQueueRefusals << "},\n"
       << "  \"counters\": {\"inputs_accepted\": " << c.inputsAccepted
       << ", \"telemetry_accepted\": " << c.telemetryAccepted
       << ", \"solver_evaluations\": " << c.solverEvaluations
       << ", \"sink_applied\": " << c.sinkApplied
       << ", \"sink_nonzero_applied\": " << c.sinkNonzeroApplied
       << ", \"sink_rejected\": " << c.sinkRejected << "},\n"
       << "  \"final_status\": \"" << statusName(host.lastStatus()) << "\"\n"
       << "}\n";

    const std::string out = js.str();
    std::cout << out;
    if (!jsonOutPath.empty() && !saveTextFile(jsonOutPath, out)) {
        std::cerr << "failed writing json output: " << jsonOutPath << '\n';
        return 5;
    }
    return complete ? 0 : 6;
}

} // namespace

int main(int argc, char** argv) try {
    std::string fixturesDir = "tests/fixtures/ffb02";
    std::string scenario = "all";
    std::string jsonOutPath;
    unsigned computeHz = 250;
    unsigned steps = 50;
    unsigned durationMs = 200;
    bool dryRun = false;
    bool measured = false;
    auto replay = DiagnosticsReplay::none;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--demo") {
            scenario = "all";
        } else if (arg == "--dry-run") {
            dryRun = true;
        } else if (arg == "--measured") {
            measured = true;
        } else if (arg == "--diagnostics-replay" && i + 1 < argc) {
            const std::string_view pattern(argv[++i]);
            if (pattern == "uniform")
                replay = DiagnosticsReplay::uniform;
            else if (pattern == "jitter")
                replay = DiagnosticsReplay::jitter;
            else if (pattern == "legacy-jitter")
                replay = DiagnosticsReplay::legacyJitter;
            else if (pattern == "overrun")
                replay = DiagnosticsReplay::overrun;
            else {
                std::cerr << "unknown diagnostics replay pattern\n";
                return 2;
            }
        } else if (arg == "--scenario" && i + 1 < argc) {
            scenario = argv[++i];
        } else if (arg == "--fixtures" && i + 1 < argc) {
            fixturesDir = argv[++i];
        } else if (arg == "--json" && i + 1 < argc) {
            jsonOutPath = argv[++i];
        } else if (arg == "--compute-hz" && i + 1 < argc) {
            auto v = parseUint(argv[++i]);
            if (!v || (*v != 250 && *v != 500 && *v != 1000)) {
                std::cerr << "invalid --compute-hz (expected 250, 500, or 1000)\n";
                return 2;
            }
            computeHz = *v;
        } else if (arg == "--steps" && i + 1 < argc) {
            auto v = parseUint(argv[++i]);
            if (!v || *v == 0 || *v > 5000) {
                std::cerr << "invalid --steps (expected 1..5000)\n";
                return 2;
            }
            steps = *v;
        } else if (arg == "--duration-ms" && i + 1 < argc) {
            auto v = parseUint(argv[++i]);
            if (!v || *v < 20 || *v > 2000) {
                std::cerr << "invalid --duration-ms (expected 20..2000)\n";
                return 2;
            }
            durationMs = *v;
        } else {
            std::cerr << "refused unknown or unsupported flag: " << arg << '\n';
            return 2;
        }
    }

    if (replay != DiagnosticsReplay::none && (dryRun || measured)) {
        std::cerr << "diagnostics replay requires a separate invocation\n";
        return 2;
    }

    const auto sessionText = loadTextFile(fixturesDir + "/session.cfg");
    const auto solverText = loadTextFile(fixturesDir + "/solver.cfg");
    if (!sessionText || !solverText) {
        std::cerr << "missing session.cfg or solver.cfg under " << fixturesDir << '\n';
        return 3;
    }
    ffb::ConfigError cfgErr{};
    const auto sessionCfg = ffb::ConfigSnapshot::load(*sessionText, cfgErr);
    if (!sessionCfg) {
        std::cerr << "invalid session.cfg: " << cfgErr.path << '\n';
        return 3;
    }
    const auto solverCfg = ffb::SolverConfig::load(*solverText, cfgErr);
    if (!solverCfg) {
        std::cerr << "invalid solver.cfg: " << cfgErr.path << '\n';
        return 3;
    }

    if (dryRun) {
        const ffb::offline::ModelV1 model{.08, 2.0, 0, computeHz, 500, 120};
        const bool ok = ffb::offline::eligible(solverCfg->get(), sessionCfg->get(), model);
        std::cout << "{\"mode\":\"dry_run\",\"offline_only\":true,\"physical_force_claimed\":false,"
                  << "\"compute_hz\":" << computeHz << ",\"eligible\":" << (ok ? "true" : "false") << "}\n";
        return ok ? 0 : 4;
    }

    if (measured || replay != DiagnosticsReplay::none)
        return runMeasuredDiagnostics(*sessionCfg, *solverCfg, computeHz, durationMs, jsonOutPath, replay);

    std::vector<ScenarioSummary> results;
    if (scenario == "all" || scenario == "nominal")
        results.push_back(runScenarioNominal(*sessionCfg, *solverCfg, computeHz, steps));
    if (scenario == "all" || scenario == "lease-expiry")
        results.push_back(runScenarioQueuedLeaseExpiry(*sessionCfg, *solverCfg));
    if (scenario == "all" || scenario == "denial-recovery")
        results.push_back(runScenarioDenialAndRecovery(*sessionCfg, *solverCfg));
    if (scenario == "all" || scenario == "stalled-shutdown")
        results.push_back(runScenarioStalledAndShutdown(*sessionCfg, *solverCfg));
    if (scenario == "all" || scenario == "solver-comparison")
        results.push_back(runScenarioSolverComparison(*sessionCfg, *solverCfg,
                                                      computeHz == 250 ? 500 : computeHz, 80));

    if (results.empty()) {
        std::cerr << "unknown --scenario: " << scenario << '\n';
        return 2;
    }

    bool allPassed = true;
    for (const auto& r : results)
        allPassed = allPassed && r.passed;

    const std::string jsonText = formatScenariosJson(results, allPassed);
    std::cout << jsonText;
    if (!jsonOutPath.empty() && !saveTextFile(jsonOutPath, jsonText)) {
        std::cerr << "failed writing json trace: " << jsonOutPath << '\n';
        return 5;
    }
    return allPassed ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << "rd_int02_host exception: " << e.what() << '\n';
    return 7;
}
