// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "core/ffb/telemetry.hpp"
#include <memory>
#include <mutex>
#include <new>
#include <type_traits>

namespace rd::bridge {
using namespace ffb;
using Byte = std::uint8_t;
using View = std::span<const Byte>;
constexpr Freshness limits{50'000'000, 70'000'000, 70'000'000};
constexpr size_t inputBytes = 292, telemetryBytes = 9628;
using InputBytes = std::array<Byte, inputBytes>;
using TelemetryBytes = std::array<Byte, telemetryBytes>;
struct Binding {
    ffb::Session session;
    Id device, stream;
    AdapterCapabilities caps;
    Policy policy;
    Domain domain;
};
// Support, presence, and validity are independent. Only usable records reach the mock.
struct Input {
    InputFrame frame{};
    Id device{}, until{};
    Code status{};
    Byte supported{}, present{}, valid{};
    bool saturated{};
    Byte left{255}, right{255};
    Buttons buttons{};
    std::array<std::optional<std::uint32_t>, 4> hats{};
    bool operator==(const Input&) const = default;
};
struct Telemetry {
    TelemetryFrame frame{};
    Id stream{}, until{};
    bool operator==(const Telemetry&) const = default;
};
std::uint32_t crc(View);
std::optional<InputBytes> encode(const Input&);
std::optional<Input> input(View, const Binding&, Ns now);
// INT-01A-R1 AUD-03. Why a telemetry record is not representable. Wire validity only: format (size, magic,
// version, kind, flags, reserved bytes, tags, enum domains, CRC), binding (stream, domain, provenance),
// lease (now at or past the record lease end) and structure (FFB-01 structure() fault, kept exactly).
enum class Wire : unsigned { ok, format, binding, lease, structure };
struct Reason {
    Wire wire{};
    Fault fault{};
    bool operator==(const Reason&) const = default;
};
// Structural codec. Represents every documented valid state, including valid denial states such as
// TEL-45 focused false, TEL-44 paused true, TEL-43 player false and TEL-48 unsupported, and present invalid
// or unverified lanes. A decoded record carries no permission. Use eligibility() before any participation.
std::optional<TelemetryBytes> encode(const Telemetry&, const Binding&, Reason* why = nullptr);
std::optional<Telemetry> telemetry(View, const Binding&, Ns now, Reason* why = nullptr);
// Context-independent denials carried by present lifecycle lanes, in the FFB-01 order: TEL-45 false is
// focus, TEL-44 true is pause, TEL-43 player false is ownership, TEL-48 unsupported is layout. A present
// lane denies whatever its valid bit says. Absence is not a denial here; the policy decides requirements.
Fault lifecycleDenial(const TelemetryFrame&) noexcept;
// Semantic eligibility, computed afresh from one record and now: FFB-01 inspect() under the binding's
// policy and domain with the RDB1 age limits, then lifecycleDenial(). Nothing is cached or renewed. Fault::none is
// necessary and never sufficient: MockSession, leases, monitor and model gates still decide.
Fault eligibility(const Telemetry&, const Binding&, Ns now) noexcept;
struct Change {
    Id seq;
    Ns when;
    unsigned slot, value;
    bool operator==(const Change&) const = default;
};
struct Batch {
    std::array<Change, 132> events{};
    unsigned count{};
    bool baseline{};
};
// One instance per explicitly authorized epoch. A failed stream cannot resynchronize itself.
class Actions {
    std::optional<Input> prior_;
    bool lost_{};

  public:
    std::optional<Batch> accept(const Input&);
    bool lost() const { return lost_; }
};
enum class Result { ok, busy, empty, lost };
// INT-01A-R1 AUD-05. Bounded ring with one storage block obtained at construction, off the call stack, and
// never resized or reallocated. push and pop copy trivially copyable packets and never allocate. Allocation
// failure, real or injected through Admit, leaves the queue permanently lost: valid() is false and every
// push and pop returns Result::lost. Order, try-lock busy reporting and the loss latch are unchanged.
template <class Packet, size_t N> class Fifo {
    static_assert(N > 0 && N <= 256);
    static_assert(std::is_trivially_copyable_v<Packet>, "hot-path copies must not allocate");
    struct Rows {
        std::array<Packet, N> row;
    };
    static_assert(sizeof(Rows) <= (std::size_t{4} << 20), "bounded storage, at most 4 MiB per queue");
    std::mutex mutex_;
    std::unique_ptr<Rows> rows_;
    size_t head_{}, count_{};
    bool lost_{};

  public:
    // Deterministic failure seam for tests. Returning false refuses the storage request.
    using Admit = bool (*)(std::size_t bytes) noexcept;
    static constexpr std::size_t capacity = N, storageBytes = sizeof(Rows);
    explicit Fifo(Admit admit = nullptr) noexcept
        : rows_(admit && !admit(sizeof(Rows)) ? nullptr : new (std::nothrow) Rows{}), lost_(!rows_) {}
    Fifo(const Fifo&) = delete;
    Fifo& operator=(const Fifo&) = delete;
    bool valid() const noexcept { return rows_ != nullptr; }
    Result push(const Packet& row) {
        std::unique_lock lock(mutex_, std::try_to_lock);
        if (!lock)
            return Result::busy;
        if (lost_ || count_ == N) {
            lost_ = true;
            return Result::lost;
        }
        rows_->row[(head_ + count_) % N] = row;
        ++count_;
        return Result::ok;
    }
    Result pop(Packet& row) {
        std::unique_lock lock(mutex_, std::try_to_lock);
        if (!lock)
            return Result::busy;
        if (lost_)
            return Result::lost;
        if (!count_)
            return Result::empty;
        row = rows_->row[head_];
        head_ = (head_ + 1) % N;
        --count_;
        return Result::ok;
    }
};
} // namespace rd::bridge
