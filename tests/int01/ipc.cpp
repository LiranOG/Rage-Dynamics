// SPDX-License-Identifier: GPL-3.0-only
#include "apps/offline/synthetic.hpp"
#include "adapters/transport/section.hpp"
#include <atomic>
#include <charconv>
#include <chrono>
#include <iostream>
#include <memory>
#include <thread>
using namespace rd::bridge;
using namespace rd::bridge::win;
using namespace rd::bridge::fixture;
namespace {
Id number(std::string_view text) {
    Id v{};
    auto result = std::from_chars(text.data(), text.data() + text.size(), v);
    check(result.ec == std::errc{} && result.ptr == text.data() + text.size());
    return v;
}
HANDLE inherited(const char* s) {
    HANDLE h = reinterpret_cast<HANDLE>(uintptr_t(number(s)));
    DWORD flags{};
    check(GetHandleInformation(h, &flags) && (flags & HANDLE_FLAG_INHERIT));
    return h;
}
int writer(char** args) {
    auto mode = number(args[2]), count = number(args[3]);
    check(mode < unsigned(Test::last) && count && count <= 100000);
    Test test = Test(mode);
    Endpoints h{inherited(args[4]), inherited(args[5]), inherited(args[6]), inherited(args[7])};
    Mapping view(h.map, FILE_MAP_WRITE);
    if (!view.ptr)
        return 15;
    if (test == Test::noWrite)
        return 42;
    if (test == Test::hang) {
        for (unsigned k = 0; k < 600; k++)
            Sleep(100); // bounded at 60 s should every cleanup path fail
        return 43;
    }
    for (Id n = 1; n <= count; n++) {
        auto* p = static_cast<Byte*>(view.ptr);
        int rc =
            test == Test::telemetry
                ? publish(h, test, require(encode(samples(n, origin + n, origin + n), binding())), n, p)
                : publish(h, test, require(encode(axes(n, origin + n))), n, p);
        if (rc)
            return rc;
    }
    return 0;
}
void faults() {
    Mapping missing(nullptr, FILE_MAP_READ);
    check(!missing.ptr);
    Handle tiny(CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, 1, nullptr));
    check(tiny.h != nullptr);
    Mapping shortMap(tiny.h, FILE_MAP_READ);
    check(!shortMap.ptr);
    for (auto test :
         {Test::died, Test::odd, Test::wrongSize, Test::badVersion, Test::stalled, Test::noWrite,
          Test::replay, Test::corrupt, Test::expired, Test::full, Test::telemetry, Test::normal}) {
        Channel pipe;
        unsigned count = (test == Test::normal || test == Test::telemetry) ? 16 : 1;
        pipe.launch(test, count);
        std::cout << "case=" << unsigned(test) << " parent=" << GetCurrentProcessId()
                  << " child=" << GetProcessId(pipe.child.h) << std::endl;
        check(GetCurrentProcessId() != GetProcessId(pipe.child.h));
        if (test == Test::full) {
            check(pipe.join() == 14);
            InputBytes late{};
            Id sent{}, arrival{};
            check(pipe.receive(late, sent, arrival) == State::exited && !pipe.accept());
            continue;
        }
        Actions events;
        for (unsigned i = 1; i <= count; i++) {
            Id sent{}, arrival{};
            InputBytes r{};
            TelemetryBytes t{};
            auto dst = test == Test::telemetry ? std::span<Byte>(t) : std::span<Byte>(r);
            auto result = pipe.receive(dst, sent, arrival, test == Test::stalled ? 2 : waitMs);
            auto expected = test == Test::stalled   ? State::timeout
                            : test == Test::noWrite ? State::exited
                            : test == Test::died    ? State::abandoned
                            : (test == Test::odd || test == Test::wrongSize || test == Test::badVersion ||
                               test == Test::replay)
                                ? State::invalid
                                : State::ok;
            check(result == expected);
            if (result != State::ok) {
                check(!pipe.accept() && pipe.receive(dst, sent, arrival) == State::failed);
                // Test cleanup only. This channel will never be reused.
                SetEvent(pipe.ack.h);
                break;
            }
            if (test == Test::telemetry)
                check(telemetry(t, binding(), origin + i) == samples(i, origin + i, origin + i));
            else {
                auto row =
                    input(r, binding(), test == Test::expired ? origin + i + limits.input : origin + i);
                if (test == Test::expired || test == Test::corrupt) {
                    check(!row);
                    SetEvent(pipe.ack.h);
                    break;
                }
                check(row == axes(i, origin + i) && events.accept(*row).has_value());
            }
            check(pipe.accept());
        }
        auto code = pipe.join();
        check(code == (test == Test::died ? 41u : test == Test::noWrite ? 42u : 0u));
    }
    std::cout << "IPC PASS\n";
}
// INT-01A-R1 AUD-01: one deadline per receive, cancellation and bounded cleanup of test-owned children.
// Logical outcomes are asserted exactly. Wall time is printed; it is bounded only loosely, far below the
// historical 3000 ms constant, because Windows gives no hard wake-up bound.
unsigned checks{};
#define EXPECT(x)                                                                                          \
    do {                                                                                                   \
        ++checks;                                                                                          \
        if (!(x))                                                                                          \
            throw std::runtime_error("channel check " + std::to_string(__LINE__) + " " #x);               \
    } while (false)
using Clock = std::chrono::steady_clock;
double since(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }
struct Timed {
    State state;
    double ms;
};
Timed timed(Channel& c, std::span<Byte> dst, Deadline::Budget budget) {
    Id sent{}, arrival{};
    auto t = Clock::now();
    auto s = c.receive(dst, sent, arrival, budget);
    return {s, since(t)};
}
// Our own observer handle to the child we created, for checks after the channel is gone.
HANDLE observe(const Channel& c) {
    HANDLE h{};
    check(DuplicateHandle(GetCurrentProcess(), c.child.h, GetCurrentProcess(), &h,
                          SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, 0) != 0);
    return h;
}
bool gone(HANDLE h) { return WaitForSingleObject(h, 0) == WAIT_OBJECT_0; }
DWORD exitOf(HANDLE h) {
    DWORD code{};
    check(GetExitCodeProcess(h, &code) != 0);
    return code;
}
bool zero(std::span<const Byte> b) {
    return std::all_of(b.begin(), b.end(), [](Byte x) { return x == 0; });
}
DWORD handleCount() {
    DWORD n{};
    check(GetProcessHandleCount(GetCurrentProcess(), &n) != 0);
    return n;
}
void report(const char* name, const Timed& t) {
    std::cout << "case=" << name << " state=" << unsigned(t.state) << " observed_ms=" << t.ms << '\n';
}
void budgets() {
    using namespace std::chrono;
    // Argument errors leave the channel untouched; a later valid call still succeeds.
    Channel c;
    c.launch(Test::normal, 1);
    InputBytes dst{};
    Id sent{}, arrival{};
    EXPECT(c.receive(dst, sent, arrival, nanoseconds(-1)) == State::failed && !c.closed);
    EXPECT(c.receive(dst, sent, arrival, Deadline::maximum + nanoseconds(1)) == State::failed && !c.closed);
    EXPECT(c.receive(dst, sent, arrival, DWORD(INFINITE)) == State::failed && !c.closed);
    std::vector<Byte> wrong(inputBytes + 1);
    EXPECT(c.receive(wrong, sent, arrival, milliseconds(100)) == State::failed && !c.closed);
    // The largest valid budget, with a prompt writer.
    auto ok = timed(c, dst, Deadline::maximum);
    report("maximum_budget", ok);
    EXPECT(ok.state == State::ok && input(dst, binding(), origin + 1) == axes(1, origin + 1));
    EXPECT(c.accept() && !c.accept() && c.join() == 0);
    // A zero or sub-tick budget is already expired: timeout without waiting or consuming the row.
    for (auto budget : {nanoseconds(0), nanoseconds(1), nanoseconds(99)}) {
        Channel z;
        z.launch(Test::normal, 1);
        InputBytes row{1};
        auto r = timed(z, row, budget);
        EXPECT(r.state == State::timeout && zero(row) && r.ms < 1000);
        EXPECT(!z.accept() && z.receive(row, sent, arrival) == State::failed);
    }
}
void deadlines() {
    using namespace std::chrono;
    InputBytes dst{};
    Id sent{}, arrival{};
    {
        // AUD-01 reproducer: the writer waits 250 ms before readiness. A 5 ms request must time out.
        Channel c;
        c.launch(Test::presignalStall, 1);
        dst.fill(7);
        auto r = timed(c, dst, milliseconds(5));
        report("presignal_stall_5ms", r);
        EXPECT(r.state == State::timeout && zero(dst) && r.ms < 1000);
        EXPECT(!c.accept() && c.receive(dst, sent, arrival) == State::failed);
        HANDLE w = observe(c);
        auto t = c.close();
        EXPECT(t.owned && t.confirmed && gone(w) && exitOf(w) == terminatedCode);
        CloseHandle(w);
    }
    {
        // A writer that never signals. The historical constant would block 3000 ms.
        Channel c;
        c.launch(Test::hang, 1);
        auto r = timed(c, dst, milliseconds(5));
        report("hang_5ms", r);
        EXPECT(r.state == State::timeout && r.ms < 1000);
        HANDLE w = observe(c);
        EXPECT(!gone(w));
        auto t0 = Clock::now();
        auto t = c.close();
        double ms = since(t0);
        std::cout << "case=hang_cleanup terminated=" << t.terminated << " confirmed=" << t.confirmed
                  << " exit=" << t.exitCode << " observed_ms=" << ms << '\n';
        EXPECT(t.owned && t.running && t.terminated && t.confirmed && t.exitCode == terminatedCode);
        EXPECT(gone(w) && exitOf(w) == terminatedCode && ms < closeMs + 1000);
        auto again = c.close();
        EXPECT(again.owned == t.owned && again.confirmed == t.confirmed && again.exitCode == t.exitCode);
        EXPECT(c.receive(dst, sent, arrival) == State::failed && !c.accept());
        bool threw = false;
        try {
            c.launch(Test::normal, 1);
        } catch (const std::runtime_error&) {
            threw = true;
        }
        EXPECT(threw);
        CloseHandle(w);
    }
    {
        // Readiness arrives in time but the writer keeps the lock past the deadline.
        Channel c;
        c.launch(Test::stalled, 1);
        auto r = timed(c, dst, milliseconds(20));
        report("lock_held_20ms", r);
        EXPECT(r.state == State::timeout && zero(dst) && r.ms < 1000);
        SetEvent(c.ack.h);
        EXPECT(c.join() == 0);
    }
    {
        // The lock stage uses what is left of the same budget. Holding the lock for 2500 ms must not
        // extend a 20 ms receive. Teardown then stops the child while it still holds the lock.
        Channel c;
        c.launch(Test::stalledLong, 1);
        auto r = timed(c, dst, milliseconds(20));
        report("lock_held_long_20ms", r);
        EXPECT(r.state == State::timeout && zero(dst) && r.ms < 1000);
        EXPECT(!c.accept() && c.close().confirmed);
    }
    {
        // Prompt writer within the budget, then a sub-millisecond budget on the next row.
        Channel c;
        c.launch(Test::normal, 2);
        auto r = timed(c, dst, milliseconds(2000));
        EXPECT(r.state == State::ok && input(dst, binding(), origin + 1) == axes(1, origin + 1) && c.accept());
        r = timed(c, dst, microseconds(100));
        report("next_row_100us", r);
        EXPECT((r.state == State::ok || r.state == State::timeout) && r.ms < 1000);
        if (r.state == State::ok)
            EXPECT(input(dst, binding(), origin + 2) == axes(2, origin + 2) && c.accept() && c.join() == 0);
        else
            EXPECT(zero(dst) && !c.accept());
    }
}
// INT-01A-R2 (DR-03). Deterministic late observations. A scripted reader counter adds a fixed jump to chosen
// calls of one receive(); the writer and its stamps keep the real counter. Call order for a prompt writer:
// 1 deadline, 2 pre-wait check, 3 readiness wait, 4 readiness re-check, 5 lock wait, 6 late-lock check,
// 7 arrival. The readiness wait blocks until the writer signals, so the order does not depend on timing.
namespace scripted {
unsigned calls{}, from{}, to{};
Id jump{};
Id counter() {
    const Id now = ticks();
    ++calls;
    return from && calls >= from && calls <= to ? now + jump : now;
}
} // namespace scripted
bool lockAvailable(HANDLE m) {
    bool available = false;
    std::thread other([&] {
        const DWORD r = WaitForSingleObject(m, 0);
        available = r == WAIT_OBJECT_0;
        if (r == WAIT_OBJECT_0 || r == WAIT_ABANDONED)
            ReleaseMutex(m);
    });
    other.join();
    return available;
}
void lateLock() {
    using namespace std::chrono;
    struct Case {
        const char* name;
        unsigned from, to, calls;
        State expect;
    };
    constexpr unsigned every = ~0u;
    const Case cases[]{
        {"late_none", 0, 0, 7, State::ok},
        {"late_lock_transient", 6, 6, 7, State::timeout}, // only the late-lock check sees the jump
        {"late_lock", 6, every, 7, State::timeout},
        {"late_arrival", 7, every, 7, State::timeout}, // copy done, arrival after the deadline
        {"late_readiness", 4, every, 4, State::timeout},
        {"late_lock_wait", 5, every, 7, State::timeout}, // zero remaining wait acquires, then refuses
    };
    for (const auto& k : cases)
        for (unsigned r = 0; r < 3; r++) {
            Channel c;
            c.launch(Test::normal, 1);
            c.counter = scripted::counter;
            scripted::calls = 0;
            scripted::from = k.from;
            scripted::to = k.to;
            scripted::jump = 10 * c.hz;
            InputBytes dst{};
            dst.fill(7);
            Id stamp = 7, arrival = 7;
            const State s = c.receive(dst, stamp, arrival, seconds(5));
            const unsigned n = scripted::calls;
            scripted::from = 0;
            EXPECT(s == k.expect && n == k.calls && lockAvailable(c.mutex.h));
            if (k.expect == State::ok) {
                EXPECT(input(dst, binding(), origin + 1) == axes(1, origin + 1) && stamp && arrival >= stamp);
                EXPECT(c.accept() && c.join() == 0);
            } else {
                EXPECT(zero(dst) && !stamp && !arrival && !c.accept());
                EXPECT(c.receive(dst, stamp, arrival) == State::failed);
                const auto t = c.close();
                EXPECT(t.owned && t.confirmed);
            }
            if (!r)
                std::cout << "case=" << k.name << " state=" << unsigned(s) << " counter_calls=" << n << '\n';
        }
    // A null counter is an argument error: failed, no state change.
    Channel c;
    c.launch(Test::normal, 1);
    c.counter = nullptr;
    InputBytes dst{};
    Id stamp{}, arrival{};
    EXPECT(c.receive(dst, stamp, arrival, seconds(5)) == State::failed && !c.closed);
    c.counter = ticks;
    EXPECT(c.receive(dst, stamp, arrival, seconds(5)) == State::ok && c.accept() && c.join() == 0);
}
void writers() {
    InputBytes dst{};
    Id sent{}, arrival{};
    {
        // Death holding the lock before readiness: exited, and the kernel reports the lock abandoned.
        Channel c;
        c.launch(Test::silentDeath, 1);
        EXPECT(c.receive(dst, sent, arrival) == State::exited && zero(dst) && !c.accept());
        EXPECT(c.join() == 44);
        EXPECT(WaitForSingleObject(c.mutex.h, 0) == WAIT_ABANDONED && ReleaseMutex(c.mutex.h));
    }
    {
        // Death after readiness while holding the lock: abandoned, row never read, channel closed.
        Channel c;
        c.launch(Test::died, 1);
        EXPECT(c.receive(dst, sent, arrival) == State::abandoned && zero(dst) && !c.accept());
        EXPECT(c.receive(dst, sent, arrival) == State::failed && c.join() == 41);
    }
    {
        // A complete row from a writer that has already died is not accepted.
        Channel c;
        c.launch(Test::lateDeath, 1);
        EXPECT(WaitForSingleObject(c.child.h, closeMs) == WAIT_OBJECT_0);
        EXPECT(c.receive(dst, sent, arrival) == State::exited && zero(dst) && !c.accept());
        EXPECT(c.join() == 45);
    }
    {
        // Spurious second readiness for an acknowledged row: stale generation, invalid.
        Channel c;
        c.launch(Test::duplicate, 1);
        EXPECT(c.receive(dst, sent, arrival) == State::ok && c.accept());
        EXPECT(c.receive(dst, sent, arrival) == State::invalid && zero(dst) && !c.accept());
        SetEvent(c.ack.h);
        EXPECT(c.join() == 0);
    }
}
void cancellation() {
    using namespace std::chrono;
    InputBytes dst{};
    Id sent{}, arrival{};
    {
        Channel c;
        c.launch(Test::hang, 1);
        std::jthread other([&] {
            Sleep(30);
            c.cancel();
        });
        auto r = timed(c, dst, seconds(10));
        report("cancel_blocked_receive", r);
        EXPECT(r.state == State::cancelled && zero(dst) && r.ms < 5000);
        other.join();
        EXPECT(!c.accept() && c.receive(dst, sent, arrival) == State::failed);
        EXPECT(c.close().confirmed);
    }
    {
        // Cancelled after a good row but before acceptance: the channel never re-arms.
        Channel c;
        c.launch(Test::normal, 2);
        EXPECT(c.receive(dst, sent, arrival) == State::ok);
        c.cancel();
        EXPECT(!c.accept() && c.receive(dst, sent, arrival) == State::failed);
        EXPECT(c.close().confirmed);
    }
    {
        Channel c;
        c.launch(Test::normal, 1);
        c.cancel();
        EXPECT(c.receive(dst, sent, arrival) == State::cancelled && zero(dst));
        EXPECT(c.close().confirmed);
    }
}
void ownership() {
    // A handle to a process this channel did not create is never terminated by it.
    auto a = std::make_unique<Channel>();
    a->launch(Test::hang, 1);
    HANDLE w = observe(*a);
    {
        Channel b;
        check(DuplicateHandle(GetCurrentProcess(), a->child.h, GetCurrentProcess(), &b.child.h,
                              SYNCHRONIZE | PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, 0) != 0);
        auto t = b.close();
        EXPECT(!t.owned && !t.terminated && !gone(w));
    }
    EXPECT(!gone(w));
    // A stuck owned child is stopped by the destructor alone, within the bound.
    auto t0 = Clock::now();
    a.reset();
    double ms = since(t0);
    std::cout << "case=destructor_cleanup observed_ms=" << ms << '\n';
    EXPECT(gone(w) && exitOf(w) == terminatedCode && ms < closeMs + 1000);
    CloseHandle(w);
}
void failures() {
    // Launch failure after the channel exists: exception, no child, nothing to clean up.
    Channel c;
    bool threw = false;
    try {
        c.launch(Test::normal, 1, L"C:\\rd-int01-r1-missing\\absent.exe");
    } catch (const std::runtime_error&) {
        threw = true;
    }
    EXPECT(threw && !c.child.h && !c.owned);
    threw = false;
    try {
        c.launch(Test::normal, 0);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    EXPECT(threw && !c.child.h);
    InputBytes dst{};
    Id sent{}, arrival{};
    EXPECT(c.receive(dst, sent, arrival) == State::failed);
    auto t = c.close();
    EXPECT(!t.owned && !t.running);
}
void leaks() {
    auto cycle = [] {
        InputBytes dst{};
        Id sent{}, arrival{};
        {
            Channel c;
            c.launch(Test::normal, 1);
            EXPECT(c.receive(dst, sent, arrival) == State::ok && c.accept() && c.join() == 0);
        }
        {
            Channel c;
            c.launch(Test::hang, 1);
            EXPECT(c.receive(dst, sent, arrival, 5) == State::timeout && c.close().confirmed);
        }
        {
            Channel c;
            try {
                c.launch(Test::normal, 1, L"C:\\rd-int01-r1-missing\\absent.exe");
            } catch (const std::runtime_error&) {
            }
        }
    };
    cycle();
    const DWORD before = handleCount();
    for (unsigned k = 0; k < 5; k++)
        cycle();
    const DWORD after = handleCount();
    std::cout << "case=handles before=" << before << " after=" << after << " rounds=5\n";
    EXPECT(after <= before + 4); // one leaked round would add at least eight handles
}
void channel() {
    budgets();
    deadlines();
    lateLock();
    writers();
    cancellation();
    ownership();
    failures();
    leaks();
    std::cout << "channel PASS checks=" << checks << '\n';
}
// Observation only, never an acceptance test: logical outcome and observed wall time per trial.
void deadlineBenchmark(unsigned trials) {
    using namespace std::chrono;
    std::cout << "scenario,trial,budget_ns,state,observed_ns\n";
    for (auto which : {Test::presignalStall, Test::hang}) {
        for (unsigned k = 1; k <= trials; k++) {
            Channel c;
            c.launch(which, 1);
            InputBytes dst{};
            Id sent{}, arrival{};
            const Id hz = c.hz;
            const Id t0 = ticks();
            auto s = c.receive(dst, sent, arrival, milliseconds(5));
            const Id t1 = ticks();
            std::cout << (which == Test::hang ? "hang" : "presignalStall") << ',' << k << ",5000000,"
                      << unsigned(s) << ',' << (t1 - t0) * second / hz << '\n';
            check(c.close().confirmed);
        }
    }
}
constexpr unsigned warm = 300, total = 3300;
struct Distribution {
    const char* stage;
    size_t bytes;
    std::vector<Id> ns;
    Id hz{}, begin{}, elapsed{}, dropped{}, invalid{};
    Distribution(const char* name, size_t size) : stage(name), bytes(size) {
        LARGE_INTEGER freq{};
        check(QueryPerformanceFrequency(&freq) != 0);
        hz = Id(freq.QuadPart);
        ns.reserve(total - warm);
    }
    void add(unsigned k, Id t, Id u) {
        check(u >= t);
        if (k == warm)
            begin = u;
        if (k > warm) {
            ns.push_back((u - t) * second / hz);
            elapsed = u - begin;
        }
    }
    void report(unsigned load, unsigned rep) {
        check(ns.size() == total - warm);
        std::sort(ns.begin(), ns.end());
        auto quant = [&](size_t p) { return ns.at((ns.size() * p + 99) / 100 - 1); };
        std::cout << load << ',' << rep << ',' << stage << ',' << bytes << ',' << ns.size() << ','
                  << quant(50) << ',' << quant(95) << ',' << quant(99) << ',' << ns.back() << ','
                  << ns.size() * hz / std::max<Id>(1, elapsed) << ',' << dropped << ',' << invalid << ','
                  << hz << std::endl;
    }
};
struct Stamped {
    InputBytes row;
    Id stamp;
};
void handoff(bool child, unsigned load, unsigned rep) {
    Distribution stats(child ? "process" : "thread", inputBytes);
    Channel ipc;
    Fifo<Stamped, 1> q;
    std::jthread peer;
    std::atomic<bool> failed{};
    if (child)
        ipc.launch(Test::normal, total);
    else
        peer = std::jthread([&] {
            for (unsigned n = 1; n <= total; n++) {
                auto data = require(encode(axes(n, origin + n)));
                if (q.push({data, ticks()}) != Result::ok || !SetEvent(ipc.ready.h) ||
                    WaitForSingleObject(ipc.ack.h, waitMs) != WAIT_OBJECT_0) {
                    failed = true;
                    return;
                }
            }
        });
    Actions actions;
    for (unsigned k = 1; k <= total; k++) {
        Stamped s{};
        Id arrival{};
        if (child)
            check(ipc.receive(s.row, s.stamp, arrival) == State::ok);
        else {
            check(WaitForSingleObject(ipc.ready.h, waitMs) == WAIT_OBJECT_0 && q.pop(s) == Result::ok);
            arrival = ticks();
        }
        stats.add(k, s.stamp, arrival);
        auto row = input(s.row, binding(), origin + k);
        check(row && row->frame.header.seq == k && actions.accept(*row));
        check(child ? ipc.accept() : SetEvent(ipc.ack.h) != 0);
    }
    stats.report(load, rep);
    if (child)
        check(ipc.join() == 0);
    else {
        peer.join();
        check(!failed);
    }
}
void measure(unsigned load, unsigned rep) {
    Setup setup;
    auto replay = setup.make();
    check(replay.begin(origin, {}, require(encode(axes())), require(encode(samples(), setup.b))));
    auto r = axes();
    auto t = samples();
    auto data = require(encode(r));
    auto telData = require(encode(t, setup.b));
    Fifo<InputBytes, 1> queue;
    auto stage = [&](const char* name, size_t size, auto operation) {
        Distribution stats(name, size);
        for (unsigned k = 1; k <= total; k++) {
            Id before = ticks();
            operation(k);
            Id after = ticks();
            stats.add(k, before, after);
        }
        stats.report(load, rep);
    };
    stage("clock", 0, [](unsigned) {});
    stage("encodeInput", inputBytes, [&](unsigned) { data = require(encode(r)); });
    stage("decodeInput", inputBytes, [&](unsigned) { r = require(input(data, setup.b, origin)); });
    stage("encodeTelemetry", telemetryBytes, [&](unsigned) { telData = require(encode(t, setup.b)); });
    stage("decodeTelemetry", telemetryBytes,
          [&](unsigned) { t = require(telemetry(telData, setup.b, origin)); });
    stage("localPair", inputBytes,
          [&](unsigned) { check(queue.push(data) == Result::ok && queue.pop(data) == Result::ok); });
    Distribution overload("overflow", inputBytes);
    for (unsigned k = 1; k <= total; k++) {
        Fifo<InputBytes, 1> burst;
        check(burst.push(data) == Result::ok);
        auto a = ticks();
        check(burst.push(data) == Result::lost);
        overload.add(k, a, ticks());
        if (k > warm)
            ++overload.dropped;
    }
    overload.report(load, rep);
    Distribution fresh("cycleFresh", inputBytes + telemetryBytes), held("cycleHold", inputBytes);
    unsigned nf = 0, nh = 0;
    for (unsigned k = 1; nf < total; k++) {
        const auto frame = k * 120 / 500;
        const bool update = frame != (k - 1) * 120 / 500;
        const auto begin = ticks();
        const Ns now = origin + k * 2'000'000ULL;
        auto i = require(encode(axes(k + 1, now)));
        if (update) {
            auto z = require(encode(samples(frame + 1, now, now), setup.b));
            check(replay.step(now, i, z).has_value());
            fresh.add(++nf, begin, ticks());
        } else {
            check(replay.step(now, i, {}).has_value());
            if (nh < total)
                held.add(++nh, begin, ticks());
        }
    }
    fresh.report(load, rep);
    held.report(load, rep);
    handoff(false, load, rep);
    handoff(true, load, rep);
    Distribution wake("wakeLate", 0);
    for (unsigned k = 1; k <= total; k++) {
        auto target = ticks() + wake.hz / 1000;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        wake.add(k, target, std::max(target, ticks()));
    }
    wake.report(load, rep);
}
void benchmark() {
    std::cout
        << "worker,trial,stage,bytes,n,p50_ns,p95_ns,p99_ns,max_ns,operations_per_s,drops,invalid,qpc_hz\n";
    for (unsigned load : {0u, 1u}) {
        std::jthread worker;
        if (load)
            worker = std::jthread([](std::stop_token stop) {
                std::atomic<unsigned> v{};
                while (!stop.stop_requested()) {
                    for (unsigned i = 0; i < 2000; i++)
                        v.fetch_add(i, std::memory_order_relaxed);
                    std::this_thread::yield();
                }
            });
        for (unsigned rep = 1; rep <= 3; rep++)
            measure(load, rep);
    }
}
} // namespace
int main(int argc, char** argv) try {
    if (argc == 8 && std::string_view(argv[1]) == "--producer")
        return writer(argv);
    if (argc == 2 && std::string_view(argv[1]) == "--faults") {
        faults();
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--benchmark") {
        benchmark();
        return 0;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--channel") {
        channel();
        return 0;
    }
    if (argc == 3 && std::string_view(argv[1]) == "--deadline-benchmark") {
        deadlineBenchmark(unsigned(number(argv[2])));
        return 0;
    }
    return argc == 1 ? 0 : 2;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
