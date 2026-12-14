#pragma once
#include "decode.hpp"
#include <memory>

namespace rd::di {
// All native handles stay behind this read-only boundary. Tests inject a scripted device.
struct InputDevice {
    virtual ~InputDevice() = default;
    virtual Status inventory(Devices&) = 0;
    virtual Status prepare(const DeviceCapabilities&, DeviceCapabilities& actual) = 0;
    virtual Status cooperate() = 0;
    virtual HRESULT acquire() = 0;
    virtual HRESULT attached() = 0;
    virtual Status pump() = 0;
    virtual HRESULT poll() = 0;
    virtual HRESULT state(DIJOYSTATE2&) = 0;
    virtual HRESULT unacquire() noexcept = 0;
    virtual Status dispose() noexcept = 0;
};
std::unique_ptr<IHardwareBackend> makeBackend(std::unique_ptr<InputDevice>);
} // namespace rd::di
