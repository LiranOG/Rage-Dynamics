#pragma once
#include "core/hardware/backend.hpp"
namespace rd {
Tick now();
struct Statistics {
    std::size_t count;
    double minimum, maximum, mean, p50, p95, p99, jitter;
};
std::optional<Statistics> statistics(std::vector<Tick> samples);
struct Observations {
    std::size_t duplicates{}, changes{}, failed{};
    std::optional<Fields> previous;
    Tick lastChange{};
    std::vector<Tick> changeIntervals;
    void observe(const RawDeviceSample&);
};
} // namespace rd
