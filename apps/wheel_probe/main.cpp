#include "report.hpp"
#include "adapters/hardware/directinput/directinput.hpp"
#include "adapters/hardware/mock/mock.hpp"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iostream>
#include <map>
#include <numbers>
#include <set>
#include <stdexcept>
#include <thread>

namespace rd {
namespace {
constexpr auto help = R"(wheel_probe | Windows x64 input only
  --help
  --list --supervised                              attached controller inventory (JSON)
  --capabilities --supervised --device INSTANCE    one advertised layout (JSON)
  --mock [--record] [--out FILE]      128 deterministic frames (JSON Lines)
  --record --device INSTANCE --supervised [--ms 5000] [--profile FILE.rdp1|FILE.rdp2] [--out FILE]
      [--hz 250|500|1000] [--timer highres|sleep] [--debounce-ms 0..100]
  --mock --hz RATE [--still] [--ms 5000] [--timer highres|sleep]   paced simulation
  --migrate-to NEW.rdp2 --profile OLD.rdp1 (--mock or --device INSTANCE --supervised)
  --calibrate --device INSTANCE --supervised --profile FILE.rdp2
      [--window-ms 100] [--min-samples 20]
      --steer SLOT --gas SLOT --brake SLOT [--clutch SLOT] [--left BUTTON] [--right BUTTON]
      [--degrees LOCK_TO_LOCK] [--deadzone FRACTION]
  --mock also works with --list, --capabilities and --calibrate --profile FILE.rdp1
  --mock --disconnect demonstrates a terminal read failure (expected exit 3).
Use exact instance and zero-based slot values from inventory. Maximum recording 30000 ms.
--supervised confirms owner present, secure mount, startup finished, no unexpected
movement, no competing app and audited input-only build. Ctrl+C stops recording.
)";
std::atomic_bool stopped = false;
BOOL WINAPI interrupt(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) {
        stopped = true;
        return TRUE;
    }
    return FALSE;
}
struct Options {
    std::map<std::string, std::string> values;
    bool has(const std::string& opt) const { return values.contains(opt); }
    std::string get(const std::string& opt) const {
        if (!has(opt))
            throw std::runtime_error("required " + opt);
        return values.at(opt);
    }
    template <class T> T number(const std::string& opt, T low, T high) const {
        auto value = get(opt);
        T n{};
        auto end = value.data() + value.size();
        auto parsed = std::from_chars(value.data(), end, n);
        if (parsed.ec != std::errc{} || parsed.ptr != end || !(n >= low && n <= high))
            throw std::runtime_error("invalid " + opt);
        return n;
    }
    explicit Options(int argc, char** argv) {
        const std::set<std::string> flags{"--mock",       "--list",      "--capabilities", "--record",
                                          "--disconnect", "--calibrate", "--supervised", "--still"};
        const std::set<std::string> params{"--device", "--ms",    "--profile", "--out",
                                           "--steer",  "--gas",   "--brake",   "--clutch",
                                           "--left",   "--right", "--degrees", "--deadzone", "--window-ms",
                                           "--min-samples", "--migrate-to", "--hz", "--timer", "--debounce-ms"};
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (has(arg))
                throw std::runtime_error("duplicate " + arg);
            if (flags.contains(arg))
                values[arg] = "";
            else if (params.contains(arg) && ++i < argc && !std::string_view(argv[i]).starts_with("--"))
                values[arg] = argv[i];
            else
                throw std::runtime_error("invalid option " + arg);
        }
        const int modes = has("--list") + has("--capabilities") + has("--record") + has("--calibrate") +
                          has("--migrate-to");
        if (modes > 1 || (!has("--mock") && !modes))
            throw std::runtime_error("select one mode");
        if (!modes)
            values["--record"] = "";
        if (!has("--mock") && !has("--list") && (!has("--device") || get("--device").empty()))
            throw std::runtime_error("explicit --device required");
        if (!has("--mock") && !has("--supervised"))
            throw std::runtime_error("owner confirmation --supervised required");
        if ((has("--calibrate") || has("--migrate-to")) && !has("--profile"))
            throw std::runtime_error("provide --profile");
        if ((has("--disconnect") && (!has("--mock") || !has("--record"))) ||
            ((has("--ms") || has("--timer")) && has("--mock") && !has("--hz")) ||
            (has("--timer") && get("--timer") != "highres" && get("--timer") != "sleep") ||
            (has("--still") && (!has("--mock") || !has("--hz"))) ||
            ((has("--ms") || has("--timer") || has("--out") || has("--hz") || has("--debounce-ms")) &&
             !has("--record")) ||
            (has("--profile") && !(has("--record") || has("--calibrate") || has("--migrate-to"))) ||
            (has("--list") && has("--device")))
            throw std::runtime_error("incompatible options");
        for (const auto& arg : params)
            if (has(arg) && arg != "--profile" && arg != "--device" && arg != "--out" && arg != "--ms" &&
                arg != "--migrate-to" && arg != "--timer" && arg != "--hz" && arg != "--debounce-ms" &&
                (!has("--calibrate") || has("--mock")))
                throw std::runtime_error("manual calibration only");
    }
};
void require(Status s) {
    if (!s) {
        diagnostic(std::cerr, s);
        throw std::runtime_error(" operation failed");
    }
}
// Pending states carry no payload. This limit also covers a backend that never makes progress.
RawDeviceSample firstUsable(IHardwareBackend& backend, std::size_t& reads) {
    reads = 0;
    for (;;) {
        auto s = backend.read();
        if (s.status.code != Code::pending || stopped)
            return s;
        if (++reads >= 501) {
            s.status = {Code::initializationTimeout, "initial pending limit", s.status.hr};
            return s;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}
void requireRead(const RawDeviceSample& s) {
    if (s.primary)
        diagnostic(std::cerr, *s.primary);
    if (s.recovery)
        diagnostic(std::cerr, *s.recovery);
    require(s.status);
}
void confirm(const std::string& prompt) {
    std::cerr << prompt << ". Enter to continue, q to cancel.\n";
    std::string text;
    if (!std::getline(std::cin, text) || !text.empty() || stopped)
        throw std::runtime_error("cancelled");
}
CalibrationProfile capture(IHardwareBackend& backend, const DeviceCapabilities& d, const Options& opt) {
    CalibrationProfile p;
    p.device = d.identity;
    p.provenance = "median-v2";
    p.version = 2;
    const unsigned window = opt.has("--window-ms") ? opt.number("--window-ms", 40u, 2000u) : 100u;
    const auto count = (window + 3) / 4;
    const unsigned minimum = opt.has("--min-samples") ? opt.number("--min-samples", 5u, count)
                                                      : (count * 4 + 4) / 5;
    auto slot = [&](const char* arg) {
        int i = opt.number(arg, 0, 7);
        auto r = advertised(d, i);
        if (!r || p.ranges[i] != Range{})
            throw std::runtime_error("axis unavailable, duplicate or range unknown");
        p.ranges[i] = *r;
        return i;
    };
    p.steering.slot = slot("--steer");
    p.accelerator.slot = slot("--gas");
    p.brake.slot = slot("--brake");
    if (opt.has("--clutch"))
        p.clutch.slot = slot("--clutch");
    if (opt.has("--left"))
        p.left = opt.number("--left", 0, 127);
    if (opt.has("--right"))
        p.right = opt.number("--right", 0, 127);
    if ((p.left >= 0 && (!d.has(Kind::button, p.left) || p.left == p.right)) ||
        (p.right >= 0 && !d.has(Kind::button, p.right)))
        throw std::runtime_error("invalid paddle mapping");
    if (opt.has("--degrees"))
        p.rotationRad = opt.number("--degrees", 0.001, 36000.) * std::numbers::pi / 180;
    if (opt.has("--deadzone"))
        p.deadzone = opt.number("--deadzone", 0., 0.999999);
    Waiter wait(true);
    auto pose = [&](int axis, const std::string& description) {
        for (;;) {
            confirm(description + ". Hold still during capture");
            Devices inventoryNow;
            require(backend.enumerate(inventoryNow));
            if (std::ranges::none_of(inventoryNow, [&](const auto& c) { return c.identity == d.identity; }))
                throw std::runtime_error("layout changed");
            std::vector<std::optional<int>> readings(count);
            require(backend.open(d.identity.instance));
            std::size_t pending{};
            auto sample = firstUsable(backend, pending);
            if (sample.status) {
                Schedule grid(now(), 250, window);
                while (!stopped && grid.remaining()) {
                    wait.until(grid.next());
                    auto slotTime = grid.claim(now());
                    if (!slotTime)
                        break;
                    sample = backend.read();
                    if (!sample.status)
                        break;
                    readings[count - grid.remaining() - 1] = sample.fields.axes[axis];
                }
            }
            auto closed = backend.close();
            requireRead(sample);
            require(closed);
            if (stopped)
                throw std::runtime_error("cancelled");
            const auto v = reduce(readings, p.ranges[axis], minimum);
            std::cerr << "slot " << axis << " accepted " << v.accepted << "/" << count
                      << " outliers " << v.outliers << " missing " << v.missing
                      << " spread fraction " << v.spreadFraction << " pending " << pending << '\n';
            if (!v.status) {
                std::cerr << "Rejected: " << v.status.operation << ". Retry this pose.\n";
                continue;
            }
            std::cerr << "median " << v.median << '\n';
            auto& q = p.quality;
            ++q.poses;
            q.minAccepted = std::min(q.minAccepted, v.accepted);
            q.minFraction = std::min(q.minFraction, v.fraction);
            q.maxSpreadFraction = std::max(q.maxSpreadFraction, v.spreadFraction);
            return v.median;
        }
    };
    auto endpoints = [&](Mapping& m, std::string a, std::string b) {
        auto low = pose(m.slot, a);
        auto high = pose(m.slot, b);
        m = {m.slot, std::min(low, high), std::max(low, high), low > high};
    };
    for (;;) {
        p.quality = {window, 0, count, 1., 0.};
        p.centre = pose(p.steering.slot, "Centre wheel");
        endpoints(p.steering, "Left endpoint", "Right endpoint");
        endpoints(p.accelerator, "Accelerator released", "Accelerator pressed");
        endpoints(p.brake, "Brake released", "Brake pressed");
        if (p.clutch.slot >= 0)
            endpoints(p.clutch, "Clutch released", "Clutch pressed");
        p.validated = true;
        auto check = validate(p, &d);
        if (check) {
            confirm("Profile accepted. Save calibration");
            return p;
        }
        std::cerr << "Rejected: " << check.operation << ". Repeat calibration or cancel.\n";
    }
}
int record(IHardwareBackend& backend, const DeviceCapabilities& d, const Options& opt) {
    const bool mock = opt.has("--mock");
    const bool paced = !mock || opt.has("--hz");
    std::optional<CalibrationProfile> profile;
    if (opt.has("--profile")) {
        profile.emplace();
        require(loadProfile(opt.get("--profile"), *profile));
        require(migrate(*profile, d));
    } else if (mock)
        profile = fixtureProfile(d);
    RunStats run;
    run.ms = opt.has("--ms") ? opt.number("--ms", 1u, 30000u) : 5000u;
    const unsigned hz = opt.has("--hz") ? opt.number("--hz", 250u, 1000u) : 250u;
    const auto limit = paced ? Schedule(0, hz, run.ms).remaining() : 128u;
    std::string timer = opt.has("--timer") ? opt.get("--timer") : "highres";
    Waiter wait(paced && timer == "highres");
    if (paced) {
        run.hz = hz;
        run.timer = timer.c_str();
    }
    run.debounceMs = opt.has("--debounce-ms") ? opt.number("--debounce-ms", 0u, 100u) : 0u;
    if (run.debounceMs && (!profile || profile->left < 0 || profile->right < 0))
        throw std::runtime_error("debounce requires mapped paddles");
    EventStream stream(profile ? profile->left : -1, profile ? profile->right : -1,
                       run.debounceMs * 1000000LL);
    std::ofstream file;
    if (opt.has("--out")) {
        auto path = std::filesystem::path(opt.get("--out"));
        if (path.extension() != ".jsonl" || std::filesystem::exists(path))
            throw std::runtime_error("use a new .jsonl file");
        file.open(path, std::ios::binary);
        if (!file)
            throw std::runtime_error("log open failed");
    }
    auto& out = opt.has("--out") ? static_cast<std::ostream&>(file) : std::cout;
    std::vector<Row> rows;
    rows.reserve(limit);
    require(backend.open(d.identity.instance));
    if (!mock) {
        const auto warmBegin = now();
        auto initial = firstUsable(backend, run.warmup);
        run.warmupNs = now() - warmBegin;
        if (!initial.status) {
            run.initializationError = initial;
            run.reason = "initialization_error";
        }
    }
    bool failed = run.initializationError.has_value();
    const auto cpu = processCpuNs();
    const auto cycles = processCycles();
    const auto begin = now();
    Schedule grid(begin, hz, run.ms);
    while (rows.size() < limit && !stopped && !run.initializationError) {
        Row row;
        if (paced) {
            if (!grid.remaining())
                break;
            wait.until(grid.next());
            if (stopped)
                break;
            row.pollStart = now();
            row.slot = grid.claim(row.pollStart);
            if (!row.slot) {
                run.reason = "window_end";
                break;
            }
        } else
            row.pollStart = now();
        const auto beforeRead = now();
        row.raw = backend.read();
        const auto after = now();
        row.read = after - beforeRead;
        row.readBegin = beforeRead;
        if (row.raw.status && profile) {
            row.input = normalize(row.raw, *profile);
            row.normalization = now() - after;
            if (!row.input->status)
                failed = true;
        }
        row.edges = stream.observe(row.raw);
        if (!row.raw.status)
            failed = true;
        const auto beforeBuffer = now();
        row.processing = beforeBuffer - row.pollStart;
        rows.push_back(row);
        const auto finished = now();
        rows.back().recording = finished - beforeBuffer;
        if (row.slot)
            rows.back().deadlineMiss = Schedule::missed(*row.slot, finished);
        if (row.raw.connection != State::active && row.raw.connection != State::opening) {
            run.reason = row.raw.connection == State::disconnected ? "disconnect" : "read_fault";
            break;
        }
    }
    if (paced && !stopped && !run.initializationError && !grid.remaining())
        wait.until(grid.end());
    run.elapsed = now() - begin;
    run.cycles = processCycles() - cycles;
    run.cpu = processCpuNs() - cpu;
    run.remaining = paced ? grid.remaining() : 0;
    run.interrupted = stopped;
    if (run.interrupted)
        run.reason = "interrupted";
    else if (run.initializationError) {
        run.elapsed = run.cpu = 0;
        run.cycles = 0;
    }
    auto closed = backend.close();
    report(out, d, rows, closed, run, profile ? &*profile : nullptr);
    if (!out)
        throw std::runtime_error("log write failed");
    if (file.is_open()) {
        file.close();
        if (!file)
            throw std::runtime_error("log close failed");
    }
    return !closed || failed || rows.empty() || stopped ? 3 : 0;
}
int run(const Options& opt, std::unique_ptr<IHardwareBackend> backend = {}) {
    if (!backend && opt.has("--mock")) {
        auto frames = trace();
        if (opt.has("--hz")) {
            const auto hz = opt.number("--hz", 250u, 1000u);
            const auto ms = opt.has("--ms") ? opt.number("--ms", 1u, 30000u) : 5000u;
            const auto n = Schedule(0, hz, ms).remaining();
            const auto fixture = frames;
            frames.clear();
            for (std::size_t i = 0; i < n; ++i)
                frames.push_back(fixture[opt.has("--still") ? 0 : i % fixture.size()]);
        }
        if (opt.has("--disconnect"))
            frames.at(std::min<std::size_t>(5, frames.size() - 1)).error = Code::disconnected;
        auto fixture = std::make_unique<MockHardwareBackend>(std::move(frames));
        fixture->hostClock = opt.has("--hz");
        backend = std::move(fixture);
    } else if (!backend)
        backend = makeDirectInput();
    Devices devices;
    require(backend->enumerate(devices));
    if (opt.has("--list")) {
        inventory(std::cout, devices);
        return 0;
    }
    const auto instance = opt.has("--device") ? opt.get("--device") : "fixture-1";
    auto selected = [&](const auto& item) { return item.identity.instance == instance; };
    if (std::ranges::count_if(devices, selected) != 1)
        throw std::runtime_error("instance missing or ambiguous");
    const auto& d = *std::ranges::find_if(devices, selected);
    if (opt.has("--capabilities")) {
        inventory(std::cout, {d});
        return d.objectsValid ? 0 : 3;
    }
    if (!SetConsoleCtrlHandler(interrupt, TRUE))
        throw std::runtime_error("console handler");
    if (opt.has("--migrate-to")) {
        CalibrationProfile p;
        require(loadProfile(opt.get("--profile"), p));
        if (p.version != 1 || std::filesystem::exists(opt.get("--migrate-to")))
            throw std::runtime_error("migration requires v1 source and unused destination");
        require(migrate(p, d));
        require(saveProfile(opt.get("--migrate-to"), p, &d, &stopped));
        std::cout << "{\"v\":1,\"migrated\":true}\n";
        return 0;
    }
    if (opt.has("--calibrate")) {
        const auto destination = std::filesystem::path(opt.get("--profile"));
        if (!opt.has("--mock") && (destination.extension() != L".rdp2" || std::filesystem::exists(destination)))
            throw std::runtime_error("use a new .rdp2 profile");
        auto p = opt.has("--mock") ? fixtureProfile(d) : capture(*backend, d, opt);
        require(validate(p, &d));
        require(saveProfile(opt.get("--profile"), p, &d, &stopped));
        std::cout << "{\"v\":1,\"saved\":true}\n";
        return 0;
    }
    return record(*backend, d, opt);
}
} // namespace
#ifdef RD_PROBE_TEST
int testProbe(int argc, char** argv, std::unique_ptr<IHardwareBackend> injected) {
    if (!injected)
        throw std::invalid_argument("injected backend required");
    return run(Options(argc, argv), std::move(injected));
}
#endif
} // namespace rd
#ifndef RD_PROBE_TEST
int main(int argc, char** argv) try {
    if (argc == 1 || (argc == 2 && std::string_view(argv[1]) == "--help")) {
        std::cout << rd::help << std::flush;
        return std::cout ? 0 : 2;
    }
    const int exitCode = rd::run(rd::Options(argc, argv));
    // Check redirected output before runtime teardown, including short inventory and profile responses.
    std::cout.flush();
    if (!std::cout)
        throw std::runtime_error("stdout flush failed");
    return exitCode;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 2;
}
#endif
