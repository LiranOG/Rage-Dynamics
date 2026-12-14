#pragma once
#include "timing.hpp"
namespace rd {
struct Slot {
    Tick target{}, due{}, deadline{};
    std::size_t skipped{};
};
class Schedule {
  public:
    Schedule(Tick epoch, unsigned hz, unsigned milliseconds);
    Tick next() const { return next_; }
    Tick end() const { return end_; }
    std::size_t remaining() const;
    std::optional<Slot> claim(Tick wake);
    static bool missed(const Slot& slot, Tick finished) { return finished > slot.deadline; }

  private:
    Tick next_, end_, period_;
};
class Waiter {
  public:
    explicit Waiter(bool highResolution);
    ~Waiter();
    Waiter(const Waiter&) = delete;
    Waiter& operator=(const Waiter&) = delete;
    void until(Tick target) const;

  private:
    void* timer_{};
};
Tick processCpuNs();
std::uint64_t processCycles();
} // namespace rd
