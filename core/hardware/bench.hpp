// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 LiranOG
#pragma once
#include "backend.hpp"
#include <atomic>
#include <string>
#include <string_view>
#include <thread>

namespace rd::bench {
using Word = std::uint32_t;
using Epoch = std::uint64_t;
using Key = std::array<std::uint8_t, 16>; // GUID bytes, Windows memory order, no formatting or truncation
// Capability-word bits. survey.cpp proves each value equal to the SDK constant at compile time.
namespace caps {
constexpr Word attached = 0x1, polledDevice = 0x2, userModePath = 0x4, polledFormat = 0x8,
               forceFeedback = 0x100, alias = 0x10000, phantom = 0x20000, hidden = 0x40000,
               excluded = alias | phantom | hidden;
} // namespace caps
// Force-feedback state word bits. ownership.cpp proves the documented values at compile time.
// Undefined vendor or future bits (~known) are diagnostic information and ignored by predicates.
namespace ffs {
constexpr Word empty = 0x1, stopped = 0x2, paused = 0x4,
               actuatorsOn = 0x10, actuatorsOff = 0x20,
               powerOn = 0x40, powerOff = 0x80,
               safetyOn = 0x100, safetyOff = 0x200,
               userOn = 0x400, userOff = 0x800,
               deviceLost = 0x80000000u,
               known = 0x80000ff7u;
constexpr Word unknownBits(Word v) noexcept { return v & ~known; }
constexpr bool actuatorsEnabled(Word v) noexcept { return (v & actuatorsOn) != 0; }
constexpr bool cleanIdle(Word v) noexcept {
    if (!(v & empty)) return false;
    if (v & (paused | deviceLost)) return false;
    if ((v & (actuatorsOn | actuatorsOff)) == (actuatorsOn | actuatorsOff)) return false;
    if ((v & (powerOn | powerOff)) == (powerOn | powerOff)) return false;
    if ((v & (safetyOn | safetyOff)) == (safetyOn | safetyOff)) return false;
    if ((v & (userOn | userOff)) == (userOn | userOff)) return false;
    return true;
}
} // namespace ffs
// Predicates that make a capability record unusable. Bit set means the predicate failed.
namespace reject {
constexpr Word version = 1, identity = 2, detached = 4, excluded = 8, axisCount = 16, effectCount = 32,
               axisMismatch = 64, axisObject = 128, axisDuplicate = 256, effectInvalid = 512,
               effectDuplicate = 1024, ffInconsistent = 2048;
} // namespace reject
// Incomplete but not contradictory records. Informational. They keep the result from being "declared".
namespace gap {
constexpr Word noForceFeedback = 1, noEffects = 2, noActuator = 4;
} // namespace gap
struct Identity {
    Key instance{}, product{}, driver{};
    Word vidPid{};
    bool operator==(const Identity&) const = default;
    bool valid() const noexcept;
    bool queryKey() const noexcept;
    bool selects(const Identity&) const noexcept;
};
struct Axis {
    Word object{}, flags{}, resolution{}, maxForce{};
    bool actuator() const noexcept { return (flags & 1u) != 0; }
    bool operator==(const Axis&) const = default;
};
struct Descriptor {
    Key id{};
    Word type{}, fixed{}, dynamic{};
    Word family() const noexcept { return type & 255u; }
    Word unknownParameters() const noexcept { return (fixed | dynamic) & ~0x3ffu; }
    bool operator==(const Descriptor&) const = default;
};
enum class Evidence { unknown, unsupported, declared, error };
struct Snapshot {
    Word version{1};
    Identity device{};
    Word flags{}, sampleUs{}, resolutionUs{}, firmware{}, hardware{}, driverVersion{};
    Word reportedAxes{}, buttons{}, hats{}, axes{}, effects{};
    std::array<Axis, 32> axis{};
    std::array<Descriptor, 64> effect{};
    Word unknownFlags() const noexcept { return flags & ~0x7ff0fu; }
    // True when the platform reports a user-mode data path (for example HID). Information only. It is neither a
    // virtual-device indication nor a safety predicate.
    bool userModePath() const noexcept { return (flags & caps::userModePath) != 0; }
    Word rejections() const noexcept;
    Word gaps() const noexcept;
    Evidence timing() const noexcept;
    Evidence inspect() const noexcept;
    bool operator==(const Snapshot&) const = default;
};
struct Selection {
    unsigned visited{}, matches{};
    bool malformed{};
    bool visit(const Identity& expected, const Identity& observed, bool sizeOk) noexcept;
    bool unique() const noexcept { return !malformed && matches == 1; }
};
bool append(Snapshot&, Descriptor listed, Descriptor detail, bool validSizes) noexcept;
enum class Step {
    init, enumerate, select, open, identity, caps, objects, descriptors, detail, attached,
    window, format, cooperate, acquire, gain, center, before, stop, after, relinquish,
    dispose, destroy, permission, clock, state, thread, overflow
};
struct Call {
    Step step{};
    Code code{Code::ok};
    std::optional<std::int32_t> hr{};
    Tick began{}, ended{};
    // Counts returned by IUnknown::Release at disposal. Diagnostic only, never a pass or fail criterion.
    std::optional<std::uint32_t> deviceRefs{}, factoryRefs{};
};
// Optional durable observer. Called synchronously and in order from the thread that owns the cycle.
struct Sink {
    virtual ~Sink() = default;
    virtual void call(unsigned sequence, const Call&) noexcept = 0;
    virtual void note(const char* key, std::uint64_t value) noexcept = 0;
};
struct Journal {
    std::array<Call, 96> entries{};
    unsigned count{};
    bool dropped{};
    Sink* sink{};
    bool add(Call c) noexcept;
};
struct Reading {
    Word value{};
    Epoch epoch{};
    Tick observed{};
};
struct Reader {
    virtual ~Reader() = default;
    virtual Tick now() const noexcept = 0;
    virtual Code survey(const Identity&, Snapshot&, Journal&) noexcept = 0;
    virtual Code attached(const Identity&, Journal&) noexcept = 0;
    virtual Code dispose(Journal&) noexcept = 0;
};
// No actuator or effect methods. The single cleanup command has no caller-selectable payload.
struct Ownership : Reader {
    virtual Code acquireOnce(Journal&) noexcept = 0;
    virtual Code read(Step, Epoch, Reading&, Journal&) noexcept = 0;
    virtual Code stopAll(Journal&) noexcept = 0;
    virtual Code relinquish(Journal&) noexcept = 0;
};
// Human entry window for the one-time console challenge. Expiry is decided before any device access.
// This is not an operational lease. The query lease is granted separately, after acceptance.
enum class Entry { accepted, early, late, wrong, reused, invalid };
class ChallengeGate final {
    Epoch epoch_;
    Tick issued_, window_;
    bool used_{};
public:
    ChallengeGate(Epoch epoch, Tick issued, Tick window) noexcept : epoch_(epoch), issued_(issued), window_(window) {}
    static std::string text(Epoch epoch);
    // One attempt only. Any second call is refused as reused, whatever the first outcome was.
    Entry submit(std::string_view typed, Tick now) noexcept;
};
const char* name(Entry) noexcept;
enum class Phase { idle, querying, selected, authorized, owned, stopping, released, faulted };
enum class Scope { none, query, ownership };
struct Grant {
    Identity bound{};
    Epoch epoch{};
    Scope scope{};
    Tick issued{}, until{};
};
struct Outcome {
    Snapshot snapshot{};
    Journal log{};
    Evidence support{Evidence::unknown};
    std::array<Reading, 4> readings{}; // gain, autocenter, state before and after stop
    std::optional<Step> firstFault{};
    bool stopRequested{}, stopAccepted{}, unacquired{}, disposed{};
};
// Single-use. Construct, operate, inspect results and destroy on one thread. Only cancel() is
// an asynchronous signal. Callers must finish before destruction. No asynchronous I/O or retries.
class Cycle final {
    const std::thread::id owner_{std::this_thread::get_id()};
    const Epoch epoch_;
    std::atomic<bool> used_{}, cancelled_{};
    Phase phase_{Phase::idle};
    Outcome out_{};
    Tick last_{};
    bool fail(Step) noexcept;
    void note(const char* key, std::uint64_t value) noexcept { if (out_.log.sink) out_.log.sink->note(key, value); }
    bool run(Reader&, Ownership*, const Grant&, const Snapshot*) noexcept;
public:
    explicit Cycle(Epoch e) noexcept : epoch_(e) {}
    bool query(Reader& io, const Grant& g) noexcept { return run(io, nullptr, g, nullptr); }
    bool own(Ownership& io, const Grant& g, const Snapshot& prior) noexcept { return run(io, &io, g, &prior); }
    void cancel() noexcept { cancelled_.store(true); }
    void observe(Sink* sink) noexcept { if (!used_.load()) out_.log.sink = sink; }
    Phase phase() const noexcept { return cancelled_.load() ? Phase::faulted : phase_; }
    const Outcome& result() const noexcept { return out_; }
};
} // namespace rd::bench
