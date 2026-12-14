#pragma once
#include "core/hardware/backend.hpp"
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
namespace rd::di {
inline Status error(HRESULT h, const char* op) {
    Code c = Code::api;
    if (h == static_cast<HRESULT>(DIERR_UNPLUGGED) || h == HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED))
        c = Code::disconnected;
    else if (h == DIERR_NOTFOUND || h == DIERR_DEVICENOTREG)
        c = Code::unavailable;
    else if (h == DIERR_OTHERAPPHASPRIO)
        c = Code::denied;
    else if (h == DIERR_NOTACQUIRED)
        c = Code::notAcquired;
    else if (h == DIERR_INPUTLOST)
        c = Code::lost;
    else if (h == DIERR_UNSUPPORTED || h == E_NOINTERFACE)
        c = Code::unsupported;
    else if (h == E_PENDING)
        c = Code::pending;
    else if (h == DIERR_INVALIDPARAM)
        c = Code::configuration;
    return {c, op, h};
}
// P01-WP02 DEF-01. After Acquire, DirectInput returned a synthetic state on the T300 (every ranged axis at
// the midpoint, buttons clear, POVs centred) for about 188 ms until the first device report. True when
// every bound object matches that signature and at least one bound axis has a known range.
inline bool placeholder(const DeviceCapabilities& layout, const DIJOYSTATE2& state) {
    const LONG axes[]{state.lX,  state.lY,  state.lZ,           state.lRx,
                      state.lRy, state.lRz, state.rglSlider[0], state.rglSlider[1]};
    bool ranged = false;
    for (const auto& obj : layout.objects) {
        if (!obj.slot)
            continue;
        const auto slot = *obj.slot;
        switch (obj.kind) {
        case Kind::axis:
            if (slot >= 8)
                return false;
            if (obj.minimum && obj.maximum) {
                const auto twice = 2LL * axes[slot] - (static_cast<long long>(*obj.minimum) + *obj.maximum);
                if (twice < -1 || twice > 1)
                    return false;
                ranged = true;
            }
            break;
        case Kind::button:
            if (slot >= 128 || (state.rgbButtons[slot] & 0x80))
                return false;
            break;
        case Kind::pov:
            if (slot >= 4 || LOWORD(state.rgdwPOV[slot]) != 0xffff)
                return false;
            break;
        }
    }
    return ranged;
}
inline Status decode(const DeviceCapabilities& layout, const DIJOYSTATE2& state, Fields& fields) {
    fields = {};
    const LONG axes[]{state.lX,  state.lY,  state.lZ,           state.lRx,
                      state.lRy, state.lRz, state.rglSlider[0], state.rglSlider[1]};
    for (const auto& obj : layout.objects)
        if (obj.slot) {
            const auto slot = *obj.slot;
            if ((obj.kind == Kind::axis && slot >= fields.axes.size()) ||
                (obj.kind == Kind::button && slot >= fields.buttons.size()) ||
                (obj.kind == Kind::pov && slot >= fields.pov.size()))
                return {Code::unsupported, "slot bounds"};
            switch (obj.kind) {
            case Kind::axis:
                fields.axes[slot] = axes[slot];
                break;
            case Kind::button:
                fields.buttons[slot] = (state.rgbButtons[slot] & 0x80) != 0;
                break;
            case Kind::pov: {
                auto value = state.rgdwPOV[slot];
                fields.pov[slot] = LOWORD(value) == 0xffff ? UINT32_MAX : value;
                break;
            }
            }
        }
    return {};
}
} // namespace rd::di
