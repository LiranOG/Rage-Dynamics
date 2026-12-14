#include "mock.hpp"
#include "core/timing/timing.hpp"
#include <utility>
namespace rd {
// Deterministic fixture. Controls use slots 2/0/3/1 to catch fixed X/Y assumptions.
std::vector<Frame> trace(bool clutch) {
    std::vector<Frame> frames;
    for (int n = 0; n < 128; ++n) {
        Frame f{};
        const int sweep = n <= 1    ? 100
                          : n < 63  ? -900 + (n - 2) * 30
                          : n < 123 ? 900 - (n - 62) * 30
                                    : 100 + (n % 3) - 1;
        f.fields.axes[2] = sweep;
        f.fields.axes[0] = n < 2 ? 0 : (n - 2) % 51 * 20;
        f.fields.axes[3] = n < 2 ? 1000 : 1000 - ((n - 2) / 2) % 51 * 20;
        if (clutch)
            f.fields.axes[1] = n >= 30 && n <= 40 ? 1000 : 0;
        f.fields.buttons[0] = n == 9;
        f.fields.buttons[1] = n == 10;
        f.fields.buttons[2] = n == 11;
        f.fields.pov[0] = n == 12 ? 9000u : UINT32_MAX;
        f.advance = 1000000 + (n % 4) * 50000;
        frames.push_back(f);
    }
    return frames;
}
MockHardwareBackend::MockHardwareBackend(std::vector<Frame> frames, bool clutch)
    : frames_(std::move(frames)), clutch_(clutch) {}
Status MockHardwareBackend::discover(Devices& list) {
    if (!present)
        return {};
    DeviceCapabilities d;
    d.identity = {Backend::mock, {}, {}, "fixture-1", "Scripted wheel", {}};
    d.advertisedFF = false;
    d.countsValid = d.objectsValid = true;
    d.axes = clutch_ ? 4u : 3u;
    d.buttons = 3;
    d.hats = 1;
    for (unsigned i = 0; i < 4; ++i) {
        if (i == 1 && !clutch_)
            continue;
        d.objects.push_back({Kind::axis,
                             i,
                             "Axis " + std::to_string(i),
                             {},
                             {},
                             i,
                             i == 2 ? -900 : 0,
                             i == 2 ? 900 : 1000,
                             false});
    }
    for (unsigned i = 0; i < 3; ++i)
        d.objects.push_back({Kind::button, i + 4, "Button", {}, {}, i, {}, {}, false});
    d.objects.push_back({Kind::pov, 7, "Hat", {}, {}, 0, {}, {}, false});
    fingerprint(d);
    list.push_back(d);
    return {};
}
Status MockHardwareBackend::connect(const DeviceCapabilities&) {
    if (!present)
        return {Code::unavailable, "mock connect"};
    if (acquireError != Code::ok)
        return {acquireError, "mock acquire"};
    return {};
}
Status MockHardwareBackend::sample(RawDeviceSample& s) {
    if (!present)
        return {Code::disconnected, "mock removed"};
    if (cursor_ == frames_.size())
        return {Code::end, "trace exhausted"};
    const auto& f = frames_[cursor_++];
    clock_ += f.advance;
    if (f.error == Code::disconnected)
        present = false;
    if (f.error != Code::ok)
        return {f.error, "mock poll"};
    s.timestamp = hostClock ? now() : clock_;
    if (f.repeatSequence)
        --s.sequence;
    s.fields = f.fields;
    if (!clutch_)
        s.fields.axes[1].reset();
    return {};
}
Status MockHardwareBackend::reacquire() {
    ++retries;
    return {retryError, "mock retry"};
}
Status MockHardwareBackend::release() noexcept {
    ++releases;
    return {};
}
} // namespace rd
