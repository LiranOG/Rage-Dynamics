#include "events.hpp"
#include <stdexcept>
namespace rd {
EventStream::EventStream(int left, int right, Tick debounceNs)
    : left_(left), right_(right), debounce_(debounceNs) {
    if (left < -1 || left >= 128 || right < -1 || right >= 128 ||
        (left >= 0 && left == right) || debounceNs < 0 || debounceNs > 100000000)
        throw std::invalid_argument("invalid event policy");
}
void EventStream::invalidate() noexcept {
    device_ = sequence_ = 0;
    last_ = 0;
    buttons_ = {};
    pov_ = {};
}
Edges EventStream::observe(const RawDeviceSample& s) {
    Edges result;
    if (!valid(s)) {
        invalidate();
        return result;
    }
    if (s.device != device_)
        invalidate();
    if (s.sequence <= sequence_ || s.timestamp <= last_)
        return result;
    result.baseline = !device_;
    device_ = s.device;
    sequence_ = s.sequence;
    last_ = s.timestamp;
    for (int i = 0; i < 128; ++i) {
        auto& b = buttons_[i];
        const auto current = s.fields.buttons[i];
        if (!b.stable || !current || b.stable == current) {
            b = {current, {}};
            continue;
        }
        if (!b.since)
            b.since = last_;
        if (i == left_ || i == right_ || last_ - *b.since >= debounce_) {
            b = {current, {}};
            result.buttons.set(i);
        }
    }
    for (unsigned i = 0; i < pov_.size(); ++i) {
        const auto current = s.fields.pov[i];
        if (pov_[i] && current && pov_[i] != current)
            result.pov.set(i);
        pov_[i] = current;
    }
    result.first = emitted_ + 1;
    emitted_ += result.buttons.count() + result.pov.count();
    return result;
}
} // namespace rd
