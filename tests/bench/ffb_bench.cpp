// FFB-02 host processing benchmark (M-07). Wall-clock time of in-process calls on this machine only:
// never end-to-end, device, USB or mechanical latency. Global allocation hook counts heap allocations
// after warm-up. Usage: rd_ffb_bench FIXTURES [--quick] [CSV_PATH]
#include "core/ffb/detector.hpp"
#include "core/ffb/solver.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <new>
#include <sstream>
#include <string>
#include <vector>

namespace {
std::atomic<unsigned long long> allocations{0};
}
void* operator new(std::size_t n) {
    allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n ? n : 1))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n ? n : 1))
        return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace rd::ffb;
namespace {
using Clock = std::chrono::steady_clock;
constexpr Ns ms = 1'000'000, origin = 100'000'000;
const char* build() {
#if defined(__SANITIZE_ADDRESS__)
    return "asan";
#elif defined(_DEBUG)
    return "debug";
#elif defined(NDEBUG)
    return "release";
#else
    return "unoptimized";
#endif
}
std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream o;
    o << f.rdbuf();
    std::string s = o.str(), out;
    for (std::size_t i = 0; i < s.size(); ++i)
        if (!(s[i] == '\r' && i + 1 < s.size() && s[i + 1] == '\n'))
            out += s[i];
    return out;
}
Header stamp(Source s, Id seq, Ns t, Session id) {
    return {schema, s, id.epoch, seq, t, t, id.clock, id.config, 0, Frame::vehicle, Sign::left};
}
struct Stats {
    std::string metric;
    std::size_t samples{};
    long long p50{}, p95{}, p99{}, max{};
    double mean{};
    unsigned long long allocations{};
};
Stats summarize(const char* metric, std::vector<long long>& d, unsigned long long allocs) {
    std::sort(d.begin(), d.end());
    Stats s{metric, d.size()};
    const auto at = [&](double q) { return d[std::min(d.size() - 1, std::size_t(q * double(d.size())))]; };
    s.p50 = at(.5);
    s.p95 = at(.95);
    s.p99 = at(.99);
    s.max = d.back();
    double sum = 0;
    for (auto v : d)
        sum += double(v);
    s.mean = sum / double(d.size());
    s.allocations = allocs;
    return s;
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 2)
        return 2;
    const std::string folder = argv[1];
    const bool quick = argc > 2 && std::string(argv[2]) == "--quick";
    const std::string csvPath = argc > 3 ? argv[3] : (argc == 3 && !quick ? argv[2] : "");
    const std::size_t n = quick ? 20'000 : 200'000, warm = quick ? 2'000 : 20'000;
    ConfigError e;
    const auto config = ConfigSnapshot::load(slurp(folder + "/ffb02/session.cfg"), e);
    const auto solverConfig = SolverConfig::load(slurp(folder + "/ffb02/solver.cfg"), e);
    if (!config || !solverConfig)
        return 3;
    auto solver = TierASolver::create(*solverConfig, config->get(), e);
    const auto detectorConfig = DetectorConfig::load(
        "detector_schema=1\nrevision=1\nband_rad_s=0.2\namplitude_rad_s=1\nratio=0.9\nhalf_cycles=6\n"
        "window_ns=800000000\nmax_gap_ns=50000000\n",
        e);
    if (!solver || !detectorConfig)
        return 3;
    MockSession session(*config);
    const Session id{1, 33, config->get().revision};
    AdapterCapabilities caps{};
    caps.version = schema;
    caps.revision = config->get().capabilityRevision;
    caps.adapter = 9;
    caps.build = 77;
    caps.provenance = Provenance::SYNTHETIC;
    caps.layout = Layout::fourFrontSteer;
    caps.frame = Frame::vehicle;
    caps.sign = Sign::left;
    caps.supported = bench;
    caps.valid = true;
    for (unsigned i = 0; i < fieldCount; ++i)
        if (bench & tel(i + 1)) {
            caps.units[i] = registry[i].unit;
            caps.semantics[i] = i + 1;
        }
    const Signals ok{true, true, true, false, false, true};
    Id inputSeq = 0, telemetrySeq = 0;
    InputFrame in{};
    TelemetryFrame t{};
    const auto angleAt = [](Ns at) {
        const double x = double(at % 4'000'000'000ull) / 1e9;
        return 2.8 * (x < 2 ? x / 2 : (4 - x) / 2) - 1.4;
    };
    const auto produceInput = [&](Ns at) {
        const double a = angleAt(at);
        in = {stamp(Source::input, ++inputSeq, at, id), a / 3, a, 1.4, 0, .5, 0, std::nullopt, true};
    };
    const auto produceTelemetry = [&](Ns at) {
        t = {};
        t.header = stamp(Source::telemetry, ++telemetrySeq, at, id);
        t.capabilityRevision = caps.revision;
        t.adapter = 9;
        t.build = 77;
        t.physicsSeq = telemetrySeq;
        t.layout = Layout::fourFrontSteer;
        t.stepSeconds = .008;
        t.nativePeriod = 8 * ms;
        t.present = t.valid = bench;
        const auto sample = [](Payload v, Ns s) { return Sample{v, s, Quality::verified, Provenance::SYNTHETIC, 31}; };
        t.fields[0][0] = sample(in.rimRad, in.header.sampled);
        t.fields[1][0] = sample(in.velocity, in.header.sampled);
        t.fields[2][0] = sample(6.0, at);
        t.fields[41][0] = sample(Id{at}, at);
        t.fields[44][0] = sample(true, at);
    };
    Ns now = origin;
    produceInput(now);
    produceTelemetry(now);
    if (!session.arm(now, ok, id, caps, {Tier::A, Context::benchMock}, in, t))
        return 4;
    Id acceptedIn = in.header.seq, acceptedTel = t.header.seq;
    OscillationDetector detector(*detectorConfig);
    std::vector<long long> evaluate_(n), candidate_(n), submit_(n), step_(n), tick_(n), detect_(n), empty_(n);
    std::vector<Stats> results;
    bool healthy = true;
    // One solver step per 1 ms of virtual time; input every 2 ms, telemetry every 8 ms.
    const auto iteration = [&](std::size_t i, bool measure) {
        now += ms;
        if (now % (2 * ms) == 0)
            produceInput(now);
        if (now % (8 * ms) == 0)
            produceTelemetry(now);
        const bool freshIn = in.header.seq != acceptedIn, freshTel = t.header.seq != acceptedTel;
        auto a = Clock::now();
        const auto pure = evaluate(solver->config(), {in.rimRad, in.velocity, 3});
        auto b = Clock::now();
        const auto c = solver->candidate(now, id, in, t);
        auto d = Clock::now();
        const bool accepted = freshIn && freshTel ? session.submit(now, ok, in, t, c.command, c.list())
                                                  : session.submit(now, ok, Hold{!freshIn, !freshTel}, in, t, c.command,
                                                                   c.list());
        const Ns lease = session.validUntil();
        auto f = Clock::now();
        const bool serviced = session.tick(now, ok);
        auto g = Clock::now();
        detector.observe(in.header.sampled, in.velocity);
        auto h = Clock::now();
        auto x = Clock::now();
        auto y = Clock::now();
        healthy = healthy && pure.fault == Fault::none && c.fault == Fault::none && accepted && serviced && lease > now;
        acceptedIn = in.header.seq;
        acceptedTel = t.header.seq;
        if (measure) {
            const auto ns = [](auto u, auto v) {
                return (long long)std::chrono::duration_cast<std::chrono::nanoseconds>(v - u).count();
            };
            evaluate_[i] = ns(a, b);
            candidate_[i] = ns(b, d);
            submit_[i] = ns(d, f);
            step_[i] = ns(b, f);
            tick_[i] = ns(f, g);
            detect_[i] = ns(g, h);
            empty_[i] = ns(x, y);
        }
    };
    for (std::size_t i = 0; i < warm; ++i)
        iteration(i, false);
    const auto before = allocations.load();
    const auto wall0 = Clock::now();
    for (std::size_t i = 0; i < n; ++i)
        iteration(i, true);
    const auto wall1 = Clock::now();
    const auto allocs = allocations.load() - before;
    results.push_back(summarize("tier_a_evaluate", evaluate_, allocs));
    results.push_back(summarize("solver_candidate", candidate_, allocs));
    results.push_back(summarize("session_submit_and_lease", submit_, allocs));
    results.push_back(summarize("solver_step_candidate_submit", step_, allocs));
    results.push_back(summarize("watchdog_tick", tick_, allocs));
    results.push_back(summarize("detector_observe", detect_, allocs));
    results.push_back(summarize("timer_overhead_empty", empty_, allocs));
    const double wallSeconds = std::chrono::duration<double>(wall1 - wall0).count();
    std::string csv = "metric,build,samples,warmup,p50_ns,p95_ns,p99_ns,max_ns,mean_ns,allocations_after_warmup,"
                      "loop_wall_s,virtual_s,notes\n";
    for (const auto& r : results) {
        char line[384];
        std::snprintf(line, sizeof line, "%s,%s,%zu,%zu,%lld,%lld,%lld,%lld,%.1f,%llu,%.3f,%.3f,%s\n", r.metric.c_str(),
                      build(), r.samples, warm, r.p50, r.p95, r.p99, r.max, r.mean, r.allocations, wallSeconds,
                      double(n) / 1000.0, "host processing only; includes steady_clock overhead");
        csv += line;
    }
    std::fputs(csv.c_str(), stdout);
    if (!csvPath.empty())
        std::ofstream(csvPath, std::ios::binary) << csv;
    std::printf("healthy=%d allocations_after_warmup=%llu\n", int(healthy), allocs);
    return healthy && allocs == 0 ? 0 : 1;
}
