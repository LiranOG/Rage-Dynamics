#pragma once
#include "core/calibration/profile.hpp"
namespace rd {
struct InputState {
    static constexpr unsigned version = 1;
    std::uint64_t sequence{};
    Tick timestamp{};
    std::optional<double> steering, steeringRad, accelerator, brake, clutch;
    Buttons buttons{};
    std::optional<bool> left, right;
    bool saturated{};
    Status status{Code::invalidSample, "empty"};
};
InputState normalize(const RawDeviceSample&, const CalibrationProfile&);
} // namespace rd
