#pragma once
#include "core/hardware/backend.hpp"
#include <filesystem>
#include <atomic>
#include <span>
namespace rd {
struct Mapping {
    int slot = -1;
    double low{}, high{};
    bool invert{};
    bool operator==(const Mapping&) const = default;
};
struct Range {
    std::int32_t minimum{}, maximum{};
    bool operator==(const Range&) const = default;
};
struct Quality {
    unsigned windowMs{}, poses{}, minAccepted{};
    double minFraction{}, maxSpreadFraction{};
    bool operator==(const Quality&) const = default;
};
struct Pose {
    double median{}, spreadFraction{}, fraction{};
    unsigned accepted{}, outliers{}, missing{};
    Status status{Code::configuration, "insufficient samples"};
};
std::optional<Range> advertised(const DeviceCapabilities&, int slot);
Pose reduce(std::span<const std::optional<int>>, Range, unsigned minimum);
struct CalibrationProfile {
    unsigned version = 1;
    DeviceIdentity device;
    Mapping steering, accelerator, brake, clutch;
    double centre{}, deadzone{};
    std::optional<double> rotationRad;
    int left = -1, right = -1;
    std::string provenance;
    bool validated{};
    std::array<Range, 8> ranges{};
    Quality quality{};
    bool operator==(const CalibrationProfile&) const = default;
};
CalibrationProfile fixtureProfile(const DeviceCapabilities&);
Status validate(const CalibrationProfile&, const DeviceCapabilities* caps = nullptr);
Status loadProfile(const std::filesystem::path&, CalibrationProfile&);
Status migrate(CalibrationProfile&, const DeviceCapabilities&);
Status saveProfile(const std::filesystem::path&, const CalibrationProfile&,
                   const DeviceCapabilities* = nullptr, const std::atomic_bool* cancelled = nullptr);
} // namespace rd
