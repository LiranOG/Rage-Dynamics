#pragma once

#include "core/input/normalize.hpp"
#include "core/safety/supervisor.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <variant>

namespace rd::ffb {
using Id = std::uint64_t;
using Ns = std::uint64_t;
using Mask = std::uint64_t;
constexpr Ns second = 1'000'000'000;
constexpr unsigned schema = 2;
constexpr bool sequence(Id n) {
    return n && n != UINT64_MAX;
}
enum class Domain : unsigned { NM = 1, NORMALIZED };
constexpr bool known(Domain d) {
    return d == Domain::NM || d == Domain::NORMALIZED;
}
template <Domain D> struct Amount {
    double value;
    explicit constexpr Amount(double v) : value(v) {}
    bool operator==(const Amount&) const = default;
};
using Nm = Amount<Domain::NM>;
using Normalized = Amount<Domain::NORMALIZED>;
// Wire tags remain independently checkable. An absent or inconsistent tag fails closed.
struct Torque {
    Domain domain{};
    std::variant<std::monostate, Nm, Normalized> amount{};
    Torque() = default;
    explicit Torque(Nm n) : domain(Domain::NM), amount(n) {}
    explicit Torque(Normalized n) : domain(Domain::NORMALIZED), amount(n) {}
    std::optional<double> read(Domain expected) const noexcept;
    bool operator==(const Torque&) const = default;
};
enum class Frame : unsigned { wp03 = 1, vehicle };
enum class Sign : unsigned { right = 1, left };
enum class Source : unsigned { input = 1, telemetry, command, diagnostics };
enum class Fault : unsigned {
    none,
    emergency,
    disconnect,
    focus,
    pause,
    ownership,
    version,
    source,
    epoch,
    clock,
    time,
    order,
    revision,
    coordinate,
    capabilities,
    layout,
    mask,
    payload,
    number,
    staleInput,
    staleTelemetry,
    dependency,
    domain,
    component,
    overlap,
    reference,
    lease,
    expired,
    configuration,
    acknowledgement,
    invalidState,
    service,
    oscillation // FFB-02: external mock detector trip. Appended; codes 0-31 unchanged.
};
struct Header {
    unsigned version{};
    Source source{};
    Id epoch{}, seq{};
    Ns sampled{}, captured{};
    Id clock{}, config{};
    Mask reasons{};
    Frame frame{};
    Sign sign{};
    bool operator==(const Header&) const = default;
};
struct Session {
    Id epoch{}, clock{}, config{};
};
Fault validate(const Header&, Source, Session, Ns now, const Header* prior = nullptr) noexcept;

struct InputFrame {
    Header header;
    double steering{}, rimRad{}, velocity{}, yaw{}, accelerator{}, brake{};
    std::optional<double> clutch;
    bool valid{};
    bool operator==(const InputFrame&) const = default;
};
struct LegacyObservation {
    unsigned version{};
    Frame frame{};
    Sign sign{};
    InputState sample;
    double velocity{}, yaw{};
};
std::optional<InputFrame> canonical(const LegacyObservation&, Session, Ns captured) noexcept;
bool validInput(const InputFrame&) noexcept;

struct TorqueCommandV2 {
    Header header;
    Ns issued{}, lifetime{};
    Torque torque;
    bool valid{};
    Id inputSeq{}, telemetrySeq{};
};
struct TorqueCalibration {
    unsigned version{schema};
    std::optional<Id> device, hardware, driver, firmware, method, measurementSource, date, setupRevision;
    std::optional<Nm> minimum, maximum, uncertainty;
    bool valid{false};
    // V2 reserves a binding but admits only an empty, disabled record.
    bool emptyInvalid() const noexcept {
        return version == schema && !valid && !device && !hardware && !driver && !firmware && !method &&
               !measurementSource && !date && !setupRevision && !minimum && !maximum && !uncertainty;
    }
};
struct PhysicalObservation {
    Nm value, uncertainty;
    Ns sampled;
    Id source;
};
struct TorqueObservations {
    std::optional<Nm> requested;
    std::optional<Normalized> demand;
    std::optional<PhysicalObservation> estimated, measuredRim;
};

enum class Provenance : unsigned { SYNTHETIC = 1, ESTIMATED_MODEL, MEASURED };
constexpr bool known(Provenance p) {
    return p >= Provenance::SYNTHETIC && p <= Provenance::MEASURED;
}
enum class Confidence : unsigned { none, low, medium, high };
enum class ComponentId : unsigned {
    native = 1,
    aligning,
    centring,
    damping,
    friction,
    lock,
    assist,
    texture
};
constexpr std::size_t capacity = 8;
constexpr Mask contribution(ComponentId id) {
    return id >= ComponentId::native && id <= ComponentId::texture ? Mask{1} << (unsigned(id) - 1) : 0;
}
constexpr Mask contributions = (Mask{1} << capacity) - 1;
struct Coverage {
    Mask included{}, excluded{}; // Neither implies unknown.
    bool valid() const noexcept;
};
struct FfbComponent {
    ComponentId id{};
    Provenance provenance{};
    Torque torque;
    Mask inclusion{};
    Confidence confidence{};
    Id inputSeq{}, telemetrySeq{};
    Mask fields{};
    bool valid{};
    Mask reasons{};
};
struct Composition {
    std::array<FfbComponent, capacity> components{};
    std::size_t count{};
    Torque total;
};
Fault compose(std::span<const FfbComponent>, Domain, Coverage, Id input, Id telemetry, Mask usable,
              Composition&) noexcept;
} // namespace rd::ffb
