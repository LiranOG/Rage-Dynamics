#include "backend.hpp"
#include <algorithm>
#include <sstream>

namespace rd {
const char* name(Code c) {
    constexpr const char* names[]{"ok",           "unavailable",    "disconnected", "denied",
                                  "not_acquired", "invalid_sample", "unsupported",  "configuration",
                                  "api",          "input_lost",     "pending", "initialization_timeout", "end"};
    return names[static_cast<unsigned>(c)];
}
const char* name(State s) {
    constexpr const char* names[]{
        "UNINITIALIZED", "DEVICE_AVAILABLE", "OPENING", "ACTIVE", "DISCONNECTED", "FAULT", "CLOSED"};
    return names[static_cast<unsigned>(s)];
}
static std::uint64_t digest(std::string_view key, std::uint64_t h = 14695981039346656037ull) {
    for (unsigned char b : key)
        h = (h ^ b) * 1099511628211ull;
    return h;
}
std::uint64_t reference(const DeviceIdentity& id) {
    auto h = digest(id.instance);
    for (unsigned field :
         {static_cast<unsigned>(id.backend), id.vendor.value_or(65536), id.product.value_or(65536)}) {
        for (int shift = 0; shift < 32; shift += 8)
            h = (h ^ ((field >> shift) & 255)) * 1099511628211ull;
    }
    return digest(id.fingerprint, h);
}
bool DeviceCapabilities::has(Kind kind, unsigned slot) const {
    return std::ranges::any_of(objects, [&](const Object& o) { return o.kind == kind && o.slot == slot; });
}
void fingerprint(DeviceCapabilities& d) {
    std::ranges::sort(d.objects, {}, &Object::id);
    std::ostringstream key;
    key << d.axes << ':' << d.buttons << ':' << d.hats << ':' << d.advertisedFF.has_value()
        << d.advertisedFF.value_or(false);
    d.mappingComplete = d.objectsValid && d.countsValid && d.objects.size() == d.axes + d.buttons + d.hats;
    for (const auto& o : d.objects) {
        if (!o.slot)
            d.mappingComplete = false;
        key << '|' << static_cast<int>(o.kind) << ':' << o.id << ':' << o.slot.value_or(999) << ':'
            << o.actuator;
        if (o.minimum && o.maximum)
            key << ':' << *o.minimum << ':' << *o.maximum;
    }
    d.identity.fingerprint = std::to_string(digest(key.str()));
}
bool valid(const RawDeviceSample& s) {
    if (!s.status || !s.device || !s.sequence || s.timestamp <= 0 || s.connection != State::active)
        return false;
    bool any = false;
    for (auto v : s.fields.axes)
        any |= v.has_value();
    for (auto v : s.fields.buttons)
        any |= v.has_value();
    for (auto v : s.fields.pov)
        if (v) {
            if (*v >= 36000 && *v != UINT32_MAX)
                return false;
            any = true;
        }
    return any;
}
Status Session::fail(Status why) {
    state_ = (why.code == Code::disconnected || why.code == Code::unavailable) ? State::disconnected
                                                                               : State::fault;
    return why;
}
Status Session::enumerate(Devices& result) {
    result.clear();
    if (opened_)
        return {Code::configuration, "close before enumeration"};
    devices_.clear();
    auto status = discover(devices_);
    if (!status) {
        devices_.clear();
        return fail(status);
    }
    result = devices_;
    state_ = result.empty() ? State::disconnected : State::available;
    return {};
}
Status Session::open(std::string_view instance) {
    if (!opened_ && state_ == State::disconnected && devices_.empty())
        return {Code::unavailable, "empty inventory"};
    if (state_ != State::available || instance.empty())
        return {Code::configuration, "select an enumerated instance"};
    const DeviceCapabilities* selected = nullptr;
    for (const auto& d : devices_)
        if (d.identity.instance == instance) {
            if (selected)
                return {Code::configuration, "ambiguous instance"};
            selected = &d;
        }
    if (!selected)
        return {Code::unavailable, "selection"};
    state_ = State::opening;
    opened_ = true; // even an incomplete connection must be closed
    auto status = connect(*selected);
    if (!status)
        return fail(status);
    device_ = reference(selected->identity);
    retryUsed_ = false;
    return {};
}
RawDeviceSample Session::read() {
    RawDeviceSample s;
    if (state_ != State::opening && state_ != State::active) {
        s.connection = state_;
        s.status = {state_ == State::disconnected ? Code::disconnected : Code::notAcquired,
                    "read outside session"};
        return s;
    }
    s.device = device_;
    s.sequence = sequence_ + 1;
    s.connection = State::active;
    s.status = sample(s);
    if (s.status && (!valid(s) || s.sequence <= sequence_ || s.timestamp <= last_))
        s.status = {Code::invalidSample, "ordering or validity"};
    if (!s.status) {
        const auto primary = s.status;
        auto why = primary;
        std::optional<Status> recovery;
        if (why.code == Code::lost && !retryUsed_) {
            retryUsed_ = true;
            state_ = State::opening;
            recovery = reacquire();
            if (!*recovery)
                why = fail(*recovery);
        } else if (why.code == Code::pending)
            state_ = State::opening;
        else
            fail(why);
        s = {}; // no stale payload, even on a successful reacquire
        s.primary = primary;
        s.recovery = recovery;
        s.status = why;
        s.connection = state_;
        return s;
    }
    retryUsed_ = false;
    sequence_ = s.sequence;
    last_ = s.timestamp;
    state_ = State::active;
    return s;
}
Status Session::close() noexcept {
    Status result;
    if (opened_)
        result = release();
    opened_ = false;
    devices_.clear();
    state_ = State::closed;
    return result;
}
} // namespace rd
