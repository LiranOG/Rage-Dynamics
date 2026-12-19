#pragma once

#include "contracts.hpp"

namespace rd::ffb {
constexpr unsigned fieldCount = 49;
constexpr Mask tel(unsigned n) {
    return n >= 1 && n <= fieldCount ? Mask{1} << (n - 1) : 0;
}
constexpr Mask allFields = (Mask{1} << fieldCount) - 1;
constexpr Mask bench = tel(1) | tel(2) | tel(3) | tel(42) | tel(45);
constexpr Mask lifecycle = tel(40) | tel(41) | tel(43) | tel(44) | tel(48) | tel(49);
constexpr Mask bMotion = tel(4) | tel(5) | tel(6);
constexpr Mask bProfile = tel(12) | tel(30) | tel(31) | tel(33) | tel(34) | tel(35);
constexpr Mask cWheel = tel(10) | tel(12) | tel(13) | tel(14);
constexpr Mask cKinematics = tel(15) | tel(16);
constexpr Mask steeringMap = tel(9) | tel(11);
enum class Layout : unsigned { fourFrontSteer = 1 };
enum class Quality : unsigned { unverified = 1, verified };
enum class Tier : unsigned { A = 1, B, C1, C2 };
enum class Context : unsigned { benchMock = 1, gameFixture };
enum class Support : unsigned { unknown, unsupported, available, unavailable };
enum class Unit : unsigned {
    rad = 1,
    radPerSec,
    speed,
    acceleration,
    ratio,
    flag,
    newtons,
    metres,
    code,
    nm,
    kg,
    inertia,
    stiffness,
    count,
    seconds,
    ns,
    identity,
    impulse,
    mask
};
enum class Kind : unsigned {
    scalar,
    positive,
    normalized,
    load,
    vector,
    heading,
    cg,
    dimensions,
    flag,
    damage,
    material,
    tick,
    timestamp,
    owner,
    vehicle,
    build
};
struct Descriptor {
    const char* name;
    Unit unit;
    Kind kind{Kind::scalar};
    bool wheel{};
};
inline constexpr std::array<Descriptor, fieldCount> registry{
    {{"rimAngle", Unit::rad},
     {"rimVelocity", Unit::radPerSec},
     {"rotation", Unit::rad, Kind::positive},
     {"vx", Unit::speed},
     {"vy", Unit::speed},
     {"yawRate", Unit::radPerSec},
     {"ay", Unit::acceleration},
     {"ax", Unit::acceleration},
     {"steer", Unit::ratio, Kind::normalized},
     {"roadAngle", Unit::rad, Kind::scalar, true},
     {"maximumSteer", Unit::rad, Kind::positive},
     {"steeringRatio", Unit::ratio, Kind::positive},
     {"contact", Unit::flag, Kind::flag, true},
     {"normalLoad", Unit::newtons, Kind::load, true},
     {"patchVelocity", Unit::speed, Kind::vector, true},
     {"heading", Unit::ratio, Kind::heading, true},
     {"slipAngle", Unit::rad, Kind::scalar, true},
     {"slipRatio", Unit::ratio, Kind::scalar, true},
     {"peripheralSpeed", Unit::speed, Kind::scalar, true},
     {"wheelSpeed", Unit::radPerSec, Kind::scalar, true},
     {"radius", Unit::metres, Kind::positive, true},
     {"friction", Unit::ratio, Kind::positive, true},
     {"damage", Unit::code, Kind::damage, true},
     {"compression", Unit::metres, Kind::scalar, true},
     {"suspensionSpeed", Unit::speed, Kind::scalar, true},
     {"lateralForce", Unit::newtons, Kind::scalar, true},
     {"longitudinalForce", Unit::newtons, Kind::scalar, true},
     {"aligningMoment", Unit::nm, Kind::scalar, true},
     {"native", Unit::nm},
     {"mass", Unit::kg, Kind::positive},
     {"cg", Unit::metres, Kind::cg},
     {"yawInertia", Unit::inertia, Kind::positive},
     {"wheelbaseTrack", Unit::metres, Kind::dimensions},
     {"mechanicalTrail", Unit::metres},
     {"pneumaticTrail", Unit::metres, Kind::positive},
     {"corneringStiffness", Unit::stiffness, Kind::positive},
     {"peakSlip", Unit::rad, Kind::positive},
     {"assist", Unit::ratio},
     {"engine", Unit::flag, Kind::flag},
     {"physicsSeq", Unit::count, Kind::tick},
     {"step", Unit::seconds, Kind::positive},
     {"sourceTimestamp", Unit::ns, Kind::timestamp},
     {"ownership", Unit::identity, Kind::owner},
     {"paused", Unit::flag, Kind::flag},
     {"focused", Unit::flag, Kind::flag},
     {"collision", Unit::impulse, Kind::vector},
     {"surface", Unit::code, Kind::material, true},
     {"class", Unit::code, Kind::vehicle},
     {"buildCapabilities", Unit::mask, Kind::build}}};
constexpr Mask wheels = [] {
    Mask result = 0;
    for (unsigned i = 0; i < fieldCount; ++i)
        if (registry[i].wheel)
            result |= tel(i + 1);
    return result;
}();

struct Vector {
    double x, y, z;
    bool operator==(const Vector&) const = default;
};
struct Dimensions {
    double wheelbase, track;
    bool operator==(const Dimensions&) const = default;
};
enum class Damage : unsigned { intact = 1, deflated, burst };
enum class Material : unsigned { paved = 1, loose, other };
enum class Vehicle : unsigned { car = 1, unsupported };
struct Ownership {
    Id vehicle;
    bool player;
    bool operator==(const Ownership&) const = default;
};
struct Build {
    Id fingerprint;
    Mask supported;
    bool operator==(const Build&) const = default;
};
using Payload = std::variant<std::monostate, double, Vector, Dimensions, bool, Damage, Material, Id,
                             Ownership, Vehicle, Build>;
struct Sample {
    Payload value;
    Ns sampled{};
    Quality quality{};
    Provenance provenance{};
    Id evidence{};
    bool operator==(const Sample&) const = default;
};
enum class Native : unsigned { unknown, column, rack };
struct AdapterCapabilities {
    unsigned version{};
    Id revision{}, adapter{}, build{};
    Provenance provenance{};
    Layout layout{};
    Frame frame{};
    Sign sign{};
    Mask supported{}, unsupported{}, unavailable{};
    std::array<Unit, fieldCount> units{};
    // TEL-n is the semantic identifier. Alternative representations require a separate declaration.
    std::array<unsigned, fieldCount> semantics{};
    Native native{};
    Coverage coverage;
    bool valid{};
    Support support(unsigned n) const noexcept;
};
struct TelemetryFrame {
    Header header;
    Id capabilityRevision{}, adapter{}, build{}, physicsSeq{};
    Layout layout{};
    double stepSeconds{};
    Ns nativePeriod{};
    Mask present{}, valid{};
    std::array<Mask, 4> wheelPresent{}, wheelValid{};
    std::array<std::array<Sample, 4>, fieldCount> fields{}; // FL FR RL RR. Scalar fields use lane zero.
    bool operator==(const TelemetryFrame&) const = default;
};
struct Policy {
    Tier tier{};
    Context context{};
    Id vehicle{}, mapEvidence{}, derivativeEvidence{}, rackGeometry{}, modelEvidence{}, profileEvidence{};
    Mask profileFields{};
};
struct Freshness {
    Ns input{}, telemetry{}, field{};
};
struct Eligibility {
    Fault fault{};
    Mask required{}, usable{}, stale{}, missingOptional{};
};
// FFB-01-AUDIT A02. Last present sample and validity of every lane seen in one session epoch.
// Absence never erases it. A lane may only advance, or repeat the identical sample without
// regaining validity. Bounded: one Sample per lane. Cleared only when a new epoch is armed.
struct Chronology {
    std::array<std::array<Sample, 4>, fieldCount> last{};
    std::array<Mask, 4> seen{}, valid{};
};
void remember(const TelemetryFrame&, Chronology&) noexcept;
// Age ceiling of TEL-n, expiring at equality. Shared by eligibility and the effective lease.
Ns fieldExpiry(unsigned n, Freshness, Ns nativePeriod) noexcept;
Fault validate(const AdapterCapabilities&) noexcept;
Eligibility inspect(const TelemetryFrame&, const AdapterCapabilities&, Session, Ns now, Freshness, Policy,
                    Domain, Mask required, bool allowUnverified, const TelemetryFrame* previous = nullptr,
                    const Chronology* history = nullptr) noexcept;
// INT-01A-R1 AUD-03. The structural stages of inspect() only: capabilities, header and binding, frame
// timing, masks, payload domains, quality and provenance tags, and chronology. No policy, tier, dependency,
// staleness of required lanes, focus, pause, ownership or vehicle decision. For a required mask within
// allFields, inspect() returns exactly this fault whenever it is not none. Fault::none never authorizes use.
Fault structure(const TelemetryFrame&, const AdapterCapabilities&, Session, Ns now, Freshness,
                const TelemetryFrame* previous = nullptr, const Chronology* history = nullptr) noexcept;

// FFB-01-AUDIT A01. The InputFrame is the single authority for rim angle and angular velocity.
// TEL-01/02 are echoes of an input observation and never a solver source. A usable echo cannot be
// newer than the authoritative input. At the same sample time, or at the time of a retained accepted
// input, it must be bit-identical. An older unmatched echo is unverified and expires on its own time.
struct RimObservation {
    Ns sampled{};
    double angle{}, velocity{};
};
constexpr std::size_t rimHistory = 16;
Fault coherent(const InputFrame&, const TelemetryFrame&, std::span<const RimObservation> accepted) noexcept;
} // namespace rd::ffb
