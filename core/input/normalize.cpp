#include "normalize.hpp"
#include <algorithm>
#include <cmath>
namespace rd {
InputState normalize(const RawDeviceSample& s, const CalibrationProfile& p) {
    InputState out;
    auto status = validate(p);
    if (!status) {
        out.status = status;
        return out;
    }
    if (!valid(s) || s.device != reference(p.device))
        return out;
    auto value = [&](const Mapping& m) -> std::optional<double> {
        if (m.slot < 0)
            return {};
        const auto raw = s.fields.axes[m.slot];
        if (!raw)
            return {};
        const double x = *raw;
        out.saturated |= x < m.low || x > m.high;
        return std::clamp(x, m.low, m.high);
    };
    auto pedal = [&](const Mapping& m) -> std::optional<double> {
        const auto raw = value(m);
        if (!raw)
            return {};
        const auto x = (*raw - m.low) / (m.high - m.low);
        return m.invert ? 1 - x : x;
    };
    const auto raw = value(p.steering);
    auto gas = pedal(p.accelerator), brake = pedal(p.brake);
    if (!raw || !gas || !brake)
        return out;
    const double span = *raw < p.centre ? p.centre - p.steering.low : p.steering.high - p.centre;
    double signedValue = (*raw - p.centre) / span;
    if (p.steering.invert)
        signedValue = -signedValue;
    if (p.deadzone > 0)
        signedValue =
            std::copysign(std::max(0., std::abs(signedValue) - p.deadzone) / (1 - p.deadzone), signedValue);
    const auto clutch = pedal(p.clutch);
    if (p.clutch.slot >= 0 && !clutch)
        return {};
    out.steering = signedValue;
    if (p.rotationRad)
        out.steeringRad = signedValue * (*p.rotationRad * 0.5);
    out.accelerator = gas;
    out.brake = brake;
    out.clutch = clutch;
    out.sequence = s.sequence;
    out.timestamp = s.timestamp;
    out.buttons = s.fields.buttons;
    if (p.left >= 0)
        out.left = out.buttons[p.left];
    if (p.right >= 0)
        out.right = out.buttons[p.right];
    out.status = {};
    return out;
}
} // namespace rd
