// SPDX-License-Identifier: GPL-3.0-only
// INT-01A-R1 AUD-05. Bounded queue storage off the call stack. Own executable, because it replaces the
// global allocation functions to count every allocation in this process.
#include "apps/offline/synthetic.hpp"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <new>
#include <thread>
#include <type_traits>
#include <vector>
namespace {
std::atomic<std::size_t> allocations{}, allocatedBytes{};
void* take(std::size_t n) noexcept {
    allocations.fetch_add(1, std::memory_order_relaxed);
    allocatedBytes.fetch_add(n, std::memory_order_relaxed);
    return std::malloc(n ? n : 1);
}
} // namespace
void* operator new(std::size_t n) {
    if (void* p = take(n))
        return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    if (void* p = take(n))
        return p;
    throw std::bad_alloc();
}
void* operator new(std::size_t n, const std::nothrow_t&) noexcept { return take(n); }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept { return take(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }

using namespace rd::bridge;
using namespace rd::bridge::fixture;
namespace {
unsigned checks{};
#define CHECK(x)                                                                                           \
    do {                                                                                                   \
        ++checks;                                                                                          \
        if (!(x))                                                                                          \
            throw std::runtime_error(std::to_string(__LINE__) + " " #x);                                   \
    } while (false)
using Large = Fifo<TelemetryBytes, 256>;
static_assert(!std::is_copy_constructible_v<Large> && !std::is_copy_assignable_v<Large>);
static_assert(!std::is_move_constructible_v<Large> && !std::is_move_assignable_v<Large>);
static_assert(Large::capacity == 256 && Large::storageBytes == 256 * telemetryBytes);
static_assert(sizeof(Large) < 1024, "queue object holds no packet storage");
std::size_t requested{};
bool refuse(std::size_t bytes) noexcept {
    requested = bytes;
    return false;
}
bool admit(std::size_t bytes) noexcept {
    requested = bytes;
    return true;
}
TelemetryBytes marked(unsigned k) {
    TelemetryBytes row{};
    for (unsigned i = 0; i < 4; i++)
        row[i] = Byte(k >> (8 * i));
    row[telemetryBytes - 1] = Byte(~k);
    return row;
}
unsigned mark(const TelemetryBytes& row) {
    unsigned k = 0;
    for (unsigned i = 0; i < 4; i++)
        k |= unsigned(row[i]) << (8 * i);
    return row[telemetryBytes - 1] == Byte(~k) ? k : ~0u;
}
// Maximum capacity, order, empty, full and the loss latch, all in one queue.
void capacity(Large& q) {
    TelemetryBytes row{};
    CHECK(q.valid() && q.pop(row) == Result::empty);
    for (unsigned k = 0; k < 256; k++)
        CHECK(q.push(marked(k)) == Result::ok);
    for (unsigned k = 0; k < 256; k++)
        CHECK(q.pop(row) == Result::ok && mark(row) == k);
    CHECK(q.pop(row) == Result::empty);
    for (unsigned pass = 0; pass < 3; pass++) { // wrap-around at every offset
        for (unsigned k = 0; k < 200; k++)
            CHECK(q.push(marked(pass * 1000 + k)) == Result::ok);
        for (unsigned k = 0; k < 200; k++)
            CHECK(q.pop(row) == Result::ok && mark(row) == pass * 1000 + k);
    }
    for (unsigned k = 0; k < 256; k++)
        CHECK(q.push(marked(k)) == Result::ok);
    CHECK(q.push(marked(999)) == Result::lost && q.pop(row) == Result::lost && q.push(marked(1)) == Result::lost);
}
void allocation() {
    // Exactly one block of the declared size, at construction.
    const auto n0 = allocations.load(), b0 = allocatedBytes.load();
    {
        Large q;
        CHECK(allocations.load() == n0 + 1 && allocatedBytes.load() == b0 + Large::storageBytes);
        // Steady state: push and pop never allocate.
        TelemetryBytes row{};
        const auto n1 = allocations.load();
        for (unsigned k = 0; k < 100000; k++)
            CHECK(q.push(marked(k)) == Result::ok && q.pop(row) == Result::ok && mark(row) == k);
        Fifo<InputBytes, 16> small;
        InputBytes in{};
        const auto n2 = allocations.load();
        for (unsigned k = 0; k < 100000; k++)
            CHECK(small.push(in) == Result::ok && small.pop(in) == Result::ok);
        CHECK(n2 == n1 + 1 && allocations.load() == n2);
    }
    // Injected failure: refused before any allocation, permanently lost, never dereferenced.
    const auto n3 = allocations.load();
    Large refused(refuse);
    TelemetryBytes row{};
    CHECK(requested == Large::storageBytes && allocations.load() == n3);
    CHECK(!refused.valid() && refused.pop(row) == Result::lost && refused.push(row) == Result::lost);
    CHECK(refused.pop(row) == Result::lost);
    Large admitted(admit);
    CHECK(admitted.valid() && allocations.load() == n3 + 1);
    capacity(admitted);
    Fifo<InputBytes, 1> none([](std::size_t) noexcept { return false; });
    InputBytes in{};
    CHECK(!none.valid() && none.push(in) == Result::lost && none.pop(in) == Result::lost);
}
// Replay state is one off-stack block. Its refusal fails closed; its steady state does not allocate.
void replayStorage() {
    static_assert(sizeof(Replay) < 256, "replay object holds no session state");
    static_assert(!std::is_copy_constructible_v<Replay> && !std::is_move_constructible_v<Replay>);
    Setup setup;
    const auto t = require(encode(samples(), setup.b));
    const auto a = require(encode(axes()));
    requested = 0;
    const auto n0 = allocations.load();
    Replay refusedReplay(setup.b, setup.cfg, setup.solver, refuse);
    CHECK(requested > 30000 && allocations.load() == n0);
    CHECK(!refusedReplay.begin(origin, {}, a, t) && !refusedReplay.deadline());
    CHECK(refusedReplay.fault() == rd::ffb::Fault::invalidState && refusedReplay.frame().mode == rd::ffb::Mode::fault);
    CHECK(!refusedReplay.step(origin + 1, {}, {}) && !refusedReplay.frame().observations.demand);
    const auto n1 = allocations.load();
    Replay replay(setup.b, setup.cfg, setup.solver, admit);
    CHECK(allocations.load() == n1 + 1 && requested > 30000);
    CHECK(replay.begin(origin, {}, a, t));
    // Prepare every packet first, then count allocations across 100 steps only.
    std::vector<InputBytes> inputs;
    std::vector<std::optional<TelemetryBytes>> frames;
    for (unsigned k = 1; k <= 100; k++) {
        Ns now = origin + k * 2'000'000ULL;
        const unsigned frame = k * 120 / 500;
        inputs.push_back(require(encode(axes(k + 1, now))));
        frames.push_back(frame != (k - 1) * 120 / 500
                             ? std::optional<TelemetryBytes>(require(encode(samples(1 + frame, now, now), setup.b)))
                             : std::nullopt);
    }
    const auto n2 = allocations.load();
    for (unsigned k = 1; k <= 100; k++) {
        const auto& f = frames[k - 1];
        CHECK(replay.step(origin + k * 2'000'000ULL, inputs[k - 1], f ? std::optional<View>(*f) : std::nullopt));
    }
    const auto stepAllocations = allocations.load() - n2;
    std::cout << "replay state_bytes=" << requested << " step_allocations_100=" << stepAllocations << '\n';
    CHECK(stepAllocations == 0);
}
// Default-stack thread: the historical inline array overflowed it from 107 telemetry rows.
void stack() {
    std::atomic<bool> done{};
    std::thread worker([&] {
        Large q;
        capacity(q);
        Fifo<TelemetryBytes, 128> half;
        TelemetryBytes row{};
        for (unsigned k = 0; k < 128; k++)
            CHECK(half.push(marked(k)) == Result::ok);
        CHECK(half.pop(row) == Result::ok && mark(row) == 0);
        // The standard replay also runs on a default stack.
        Setup setup;
        auto sink = setup.make();
        auto t = require(encode(samples(), setup.b));
        CHECK(sink.begin(origin, {}, require(encode(axes())), t));
        for (unsigned k = 1; k <= 100; k++) {
            Ns now = origin + k * 2'000'000ULL;
            const unsigned frame = k * 120 / 500;
            bool fresh = frame != (k - 1) * 120 / 500;
            if (fresh)
                t = require(encode(samples(1 + frame, now, now), setup.b));
            CHECK(sink.step(now, require(encode(axes(k + 1, now))), fresh ? std::optional<View>(t) : std::nullopt));
        }
        done = true;
    });
    worker.join();
    CHECK(done);
}
// One producer, one consumer, try-lock contention, strict order, then teardown after use.
void concurrent() {
    auto q = std::make_unique<Large>();
    constexpr unsigned total = 20000;
    std::atomic<bool> fail{};
    std::atomic<unsigned> busy{}, consumed{};
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    std::thread producer([&] {
        for (unsigned k = 0; k < total && !fail;) {
            // Stay below capacity: an overrun would latch loss by design, which is tested elsewhere.
            if (k - consumed.load(std::memory_order_acquire) >= 200) {
                std::this_thread::yield();
            } else {
                auto r = q->push(marked(k));
                if (r == Result::ok)
                    k++;
                else if (r == Result::busy)
                    busy.fetch_add(1, std::memory_order_relaxed);
                else
                    fail = true;
            }
            if (std::chrono::steady_clock::now() > deadline)
                fail = true;
        }
    });
    unsigned got = 0;
    TelemetryBytes row{};
    while (got < total && !fail) {
        auto r = q->pop(row);
        if (r == Result::ok) {
            if (mark(row) != got)
                fail = true;
            consumed.store(++got, std::memory_order_release);
        } else if (r == Result::busy || r == Result::empty) {
            if (r == Result::busy)
                busy.fetch_add(1, std::memory_order_relaxed);
            std::this_thread::yield();
        } else
            fail = true;
        if (std::chrono::steady_clock::now() > deadline)
            fail = true;
    }
    producer.join();
    CHECK(!fail && got == total);
    q.reset();
    std::cout << "concurrent rows=" << total << " busy_or_retry=" << busy.load() << '\n';
}
} // namespace
int main(int argc, char** argv) try {
    if (argc == 2 && std::string_view(argv[1]) == "storage") {
        allocation();
        replayStorage();
        stack();
        concurrent();
        std::cout << "storage PASS checks=" << checks << " queue_object_bytes=" << sizeof(Large)
                  << " storage_bytes=" << Large::storageBytes << '\n';
        return 0;
    }
    return argc == 1 ? 0 : 2;
} catch (const std::exception& e) {
    std::cerr << "check " << checks << " failed " << e.what() << '\n';
    return 1;
}
