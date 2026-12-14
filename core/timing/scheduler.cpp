#include "scheduler.hpp"
#include <windows.h>
#include <chrono>
#include <stdexcept>
#include <thread>
namespace rd {
Schedule::Schedule(Tick epoch, unsigned hz, unsigned milliseconds) : next_(epoch) {
    if ((hz != 250 && hz != 500 && hz != 1000) || milliseconds == 0 || milliseconds > 30000 ||
        epoch < 0 || epoch > INT64_MAX - 31000000000LL)
        throw std::invalid_argument("invalid schedule");
    period_ = 1000000000LL / hz;
    end_ = epoch + milliseconds * 1000000LL;
}
std::size_t Schedule::remaining() const {
    return next_ >= end_ ? 0 : static_cast<std::size_t>((end_ - next_ + period_ - 1) / period_);
}
std::optional<Slot> Schedule::claim(Tick wake) {
    if (wake < next_ || wake >= end_)
        return {};
    const auto skipped = (wake - next_) / period_;
    const auto due = next_ + skipped * period_;
    Slot s{next_, due, due + period_, static_cast<std::size_t>(skipped)};
    next_ = s.deadline;
    return s;
}
Waiter::Waiter(bool highResolution) {
    if (highResolution) {
        timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                        TIMER_MODIFY_STATE | SYNCHRONIZE);
        if (!timer_)
            throw std::runtime_error("high resolution wait unavailable");
    }
}
Waiter::~Waiter() {
    if (timer_)
        CloseHandle(timer_);
}
void Waiter::until(Tick target) const {
    for (;;) {
        auto delay = target - now();
        if (delay <= 0)
            return;
        if (!timer_) {
            std::this_thread::sleep_for(std::chrono::nanoseconds(delay));
            continue;
        }
        LARGE_INTEGER due{};
        due.QuadPart = -((delay + 99) / 100);
        if (!SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE) ||
            WaitForSingleObject(timer_, 1000) != WAIT_OBJECT_0)
            throw std::runtime_error("timer wait failed");
    }
}
Tick processCpuNs() {
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        throw std::runtime_error("CPU clock failed");
    auto ns = [](FILETIME t) { return ((Tick(t.dwHighDateTime) << 32) + t.dwLowDateTime) * 100; };
    return ns(kernel) + ns(user);
}
std::uint64_t processCycles() {
    ULONG64 cycles{};
    if (!QueryProcessCycleTime(GetCurrentProcess(), &cycles))
        throw std::runtime_error("CPU cycle counter failed");
    return cycles;
}
} // namespace rd
