#pragma once
#include "core/hardware/backend.hpp"
#include <bitset>
namespace rd {
// Edges reference immutable values in the same raw row. Ordered by button then POV index.
struct Edges {
    std::uint64_t first{};
    std::bitset<128> buttons;
    std::bitset<4> pov;
    bool baseline{};
};
class EventStream {
  public:
    EventStream(int left, int right, Tick debounceNs);
    Edges observe(const RawDeviceSample&);
    void invalidate() noexcept;

  private:
    struct Button {
        std::optional<bool> stable;
        std::optional<Tick> since;
    };
    int left_, right_;
    Tick debounce_, last_{};
    std::uint64_t sequence_{}, device_{}, emitted_{};
    std::array<Button, 128> buttons_{};
    std::array<std::optional<std::uint32_t>, 4> pov_{};
};
} // namespace rd
