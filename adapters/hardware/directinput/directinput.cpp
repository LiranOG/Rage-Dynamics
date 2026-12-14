#include "directinput.hpp"
#include "core/timing/timing.hpp"
#include "device.hpp"
#include <objbase.h>
#include <wrl/client.h>
#include <algorithm>
#include <stdexcept>

namespace rd {
namespace {
using Microsoft::WRL::ComPtr;
using Device = IDirectInputDevice8W;

using di::error;
std::string utf8(const wchar_t* str) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, str, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 0)
        throw std::runtime_error("invalid device text");
    std::string out(size, '\0');
    if (!WideCharToMultiByte(CP_UTF8, 0, str, -1, out.data(), size, nullptr, nullptr))
        throw std::runtime_error("UTF-8 conversion failed");
    out.pop_back();
    return out;
}
std::string instance(REFGUID guid) {
    wchar_t text[40]{};
    if (!StringFromGUID2(guid, text, 40))
        throw std::runtime_error("instance GUID");
    return utf8(text);
}
template <class T> struct Items {
    std::vector<T> entries;
    bool failed = false;
    static BOOL CALLBACK collect(const T* value, void* data) noexcept {
        auto& items = *static_cast<Items*>(data);
        try {
            items.entries.push_back(*value);
        } catch (...) {
            items.failed = true;
            return DIENUM_STOP;
        }
        return DIENUM_CONTINUE;
    }
};

// EnumObjects dwOfs is native. Resolve each supported slot in the negotiated format by object ID.
void bindSlots(Device& dev, DeviceCapabilities& caps, Kind kind, unsigned count, DWORD baseOffset,
               DWORD stride) {
    for (unsigned slot = 0; slot < count; ++slot) {
        DIDEVICEOBJECTINSTANCEW info{};
        info.dwSize = sizeof(info);
        const DWORD offset = baseOffset + slot * stride;
        auto h = dev.GetObjectInfo(&info, offset, DIPH_BYOFFSET);
        if (h == DIERR_OBJECTNOTFOUND)
            continue;
        if (FAILED(h)) {
            caps.diagnostics.push_back(error(h, "GetObjectInfo"));
            continue;
        }
        auto it = std::ranges::find(caps.objects, info.dwType, &Object::id);
        if (it == caps.objects.end() || it->kind != kind || it->slot) {
            caps.diagnostics.push_back({Code::unsupported, "ambiguous format slot"});
            continue;
        }
        it->slot = slot;
        it->formatOffset = offset;
    }
}
Status describe(Device& dev, DeviceCapabilities& caps) {
    DIPROPDWORD ids{{sizeof(ids), sizeof(DIPROPHEADER), 0, DIPH_DEVICE}, 0};
    auto h = dev.GetProperty(DIPROP_VIDPID, &ids.diph);
    if (h == DI_OK && ids.dwData) {
        caps.identity.vendor = LOWORD(ids.dwData);
        caps.identity.product = HIWORD(ids.dwData);
    } else
        caps.diagnostics.push_back({Code::unsupported, "VIDPID unavailable", h});
    DIDEVCAPS dc{};
    dc.dwSize = sizeof(dc);
    h = dev.GetCapabilities(&dc);
    if (FAILED(h))
        return error(h, "GetCapabilities");
    caps.countsValid = true;
    caps.axes = dc.dwAxes;
    caps.buttons = dc.dwButtons;
    caps.hats = dc.dwPOVs;
    caps.advertisedFF = (dc.dwFlags & DIDC_FORCEFEEDBACK) != 0;
    h = dev.SetDataFormat(&c_dfDIJoystick2);
    if (FAILED(h))
        return error(h, "SetDataFormat");
    Items<DIDEVICEOBJECTINSTANCEW> items;
    h = dev.EnumObjects(items.collect, &items, DIDFT_AXIS | DIDFT_BUTTON | DIDFT_POV);
    if (FAILED(h))
        return error(h, "EnumObjects");
    if (items.failed)
        return {Code::api, "object callback"};
    for (const auto& info : items.entries) {
        Object obj;
        obj.id = info.dwType;
        obj.label = utf8(info.tszName);
        obj.nativeOffset = info.dwOfs;
        obj.actuator = (info.dwFlags & DIDOI_FFACTUATOR) != 0;
        auto type = DIDFT_GETTYPE(info.dwType);
        if (type & DIDFT_AXIS) {
            obj.kind = Kind::axis;
            DIPROPRANGE range{{sizeof(range), sizeof(DIPROPHEADER), info.dwType, DIPH_BYID}, 0, 0};
            h = dev.GetProperty(DIPROP_RANGE, &range.diph);
            if (h == DI_OK && range.lMin < range.lMax && range.lMin != DIPROPRANGE_NOMIN &&
                range.lMax != DIPROPRANGE_NOMAX) {
                obj.minimum = range.lMin;
                obj.maximum = range.lMax;
            } else
                caps.diagnostics.push_back({Code::unsupported, "axis range unavailable", h});
        } else if (type & DIDFT_BUTTON)
            obj.kind = Kind::button;
        else if (type & DIDFT_POV)
            obj.kind = Kind::pov;
        else
            continue;
        caps.objects.push_back(obj);
    }
    caps.objectsValid = true;
    static_assert(offsetof(DIJOYSTATE2, rglSlider) == 6 * sizeof(LONG));
    bindSlots(dev, caps, Kind::axis, 8, offsetof(DIJOYSTATE2, lX), sizeof(LONG));
    bindSlots(dev, caps, Kind::button, 128, offsetof(DIJOYSTATE2, rgbButtons), sizeof(BYTE));
    bindSlots(dev, caps, Kind::pov, 4, offsetof(DIJOYSTATE2, rgdwPOV), sizeof(DWORD));
    fingerprint(caps);
    return {};
}
class WindowsInput final : public di::InputDevice {
    ComPtr<IDirectInput8W> api_;
    Items<DIDEVICEINSTANCEW> instances_;
    GUID guid_{};
    HWND window_{};
    ComPtr<Device> dev_;
    Status inventory(Devices& result) override {
        if (!api_) {
            void* raw = nullptr;
            auto h = DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W,
                                        &raw, nullptr);
            if (FAILED(h))
                return error(h, "DirectInput8Create");
            api_.Attach(static_cast<IDirectInput8W*>(raw));
        }
        instances_ = {};
        auto h =
            api_->EnumDevices(DI8DEVCLASS_GAMECTRL, instances_.collect, &instances_, DIEDFL_ATTACHEDONLY);
        if (FAILED(h))
            return error(h, "EnumDevices");
        if (instances_.failed)
            return {Code::api, "inventory callback"};
        for (const auto& item : instances_.entries) {
            DeviceCapabilities caps;
            caps.identity = {Backend::directInput,      {}, {}, instance(item.guidInstance),
                             utf8(item.tszProductName), {}};
            ComPtr<Device> query;
            h = api_->CreateDevice(item.guidInstance, query.GetAddressOf(), nullptr);
            auto status = FAILED(h) ? error(h, "inventory CreateDevice") : describe(*query.Get(), caps);
            if (!status)
                caps.diagnostics.push_back(status);
            result.push_back(std::move(caps));
        }
        return {};
    }
    Status prepare(const DeviceCapabilities& selected, DeviceCapabilities& actual) override {
        if (!selected.objectsValid)
            return {Code::unsupported, "unknown layout"};
        const auto it = std::ranges::find_if(instances_.entries, [&](const auto& d) {
            return instance(d.guidInstance) == selected.identity.instance;
        });
        if (it == instances_.entries.end())
            return {Code::unavailable, "instance changed"};
        guid_ = it->guidInstance;
        auto h = api_->CreateDevice(guid_, dev_.GetAddressOf(), nullptr);
        if (FAILED(h))
            return error(h, "CreateDevice");
        actual = {};
        actual.identity.backend = Backend::directInput;
        actual.identity.instance = selected.identity.instance;
        actual.identity.productName = selected.identity.productName;
        return describe(*dev_.Get(), actual);
    }
    Status cooperate() override {
        window_ = CreateWindowExW(0, L"STATIC", L"wheel_probe", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
        if (!window_)
            return error(HRESULT_FROM_WIN32(GetLastError()), "CreateWindowExW");
        auto h = dev_->SetCooperativeLevel(window_, DISCL_NONEXCLUSIVE | DISCL_BACKGROUND);
        if (FAILED(h))
            return error(h, "SetCooperativeLevel");
        return {};
    }
    HRESULT acquire() override { return dev_->Acquire(); }
    HRESULT attached() override { return api_->GetDeviceStatus(guid_); }
    Status pump() override {
        MSG msg{};
        for (int i = 0; i < 32 && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE); ++i) {
            if (msg.message == WM_QUIT || (msg.hwnd == window_ && msg.message == WM_CLOSE))
                return {Code::notAcquired, "window closing"};
            DispatchMessageW(&msg);
        }
        return {};
    }
    HRESULT poll() override { return dev_->Poll(); }
    HRESULT state(DIJOYSTATE2& data) override { return dev_->GetDeviceState(sizeof(data), &data); }
    HRESULT unacquire() noexcept override { return dev_->Unacquire(); }
    Status dispose() noexcept override {
        Status status;
        dev_.Reset();
        if (window_ && !DestroyWindow(window_) && status)
            status = error(HRESULT_FROM_WIN32(GetLastError()), "DestroyWindow");
        window_ = nullptr;
        return status;
    }

};

class DirectInputBackend final : public Session {
    std::unique_ptr<di::InputDevice> io_;
    DeviceCapabilities layout_;
    bool acquired_{}, awaitingState_{};
    unsigned pending_{};
    Tick acquiredAt_{};

    Status discover(Devices& devices) override { return io_->inventory(devices); }

    Status connect(const DeviceCapabilities& selected) override {
        layout_ = {};
        auto check = io_->prepare(selected, layout_);
        if (!check)
            return check;
        if (layout_.identity != selected.identity)
            return {Code::configuration, "device changed"};
        if (!layout_.mappingComplete || layout_.objects.empty())
            return {Code::unsupported, "incomplete layout"};
        for (const auto& obj : layout_.objects)
            if (obj.kind == Kind::axis && (!obj.minimum || !obj.maximum || *obj.minimum >= *obj.maximum))
                return {Code::unsupported, "unknown axis range"};
        check = io_->cooperate();
        return check ? reacquire() : check;
    }

    Status readError(HRESULT h, const char* op) {
        auto result = error(h, op);
        if ((result.code == Code::lost || result.code == Code::notAcquired ||
             result.code == Code::unavailable) && io_->attached() == DI_NOTATTACHED)
            result.code = Code::disconnected;
        return result;
    }
    Status reacquire() override {
        const auto h = io_->acquire();
        if (FAILED(h))
            return readError(h, "Acquire");
        acquired_ = awaitingState_ = true;
        pending_ = 0;
        acquiredAt_ = now();
        return {Code::ok, "Acquire", h};
    }
    Status pending(Status why) {
        if (++pending_ >= 501 || now() - acquiredAt_ >= 1500000000LL)
            return {Code::initializationTimeout, "ambiguous midpoint or pending timeout", why.hr};
        return why;
    }
    Status sample(RawDeviceSample& out) override {
        auto messages = io_->pump();
        if (!messages)
            return messages;
        auto h = io_->poll();
        if (FAILED(h))
            return h == E_PENDING ? pending(error(h, "Poll")) : readError(h, "Poll");
        DIJOYSTATE2 state{};
        h = io_->state(state);
        if (h != DI_OK)
            return h == E_PENDING ? pending(error(h, "GetDeviceState")) : readError(h, "GetDeviceState");
        out.timestamp = now();
        // Identical real and synthetic initial values are indistinguishable. Never accept on timeout.
        if (awaitingState_ && di::placeholder(layout_, state))
            return pending({Code::pending, "ambiguous midpoint"});
        auto decoded = di::decode(layout_, state, out.fields);
        if (!decoded)
            return decoded;
        for (const auto& obj : layout_.objects)
            if (obj.kind == Kind::axis && obj.slot) {
                const auto raw = out.fields.axes[*obj.slot];
                if (!raw || *raw < *obj.minimum || *raw > *obj.maximum)
                    return {Code::invalidSample, "axis outside advertised range"};
            }
        pending_ = 0;
        awaitingState_ = false;
        return {};
    }
    Status release() noexcept override {
        Status status;
        if (acquired_) {
            auto h = io_->unacquire();
            if (FAILED(h))
                status = error(h, "Unacquire");
            acquired_ = false;
        }
        auto cleanup = io_->dispose();
        return status ? cleanup : status;
    }

  public:
    explicit DirectInputBackend(std::unique_ptr<di::InputDevice> io) : io_(std::move(io)) {
        if (!io_)
            throw std::invalid_argument("missing input device");
    }
    ~DirectInputBackend() override { close(); }
};
} // namespace
std::unique_ptr<IHardwareBackend> di::makeBackend(std::unique_ptr<di::InputDevice> io) {
    return std::make_unique<DirectInputBackend>(std::move(io));
}
std::unique_ptr<IHardwareBackend> makeDirectInput() {
    return di::makeBackend(std::make_unique<WindowsInput>());
}
} // namespace rd
