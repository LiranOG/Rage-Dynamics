#include "timing.hpp"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
namespace rd {
Tick now() {
    static const auto frequency = [] {
        LARGE_INTEGER f{};
        if (!QueryPerformanceFrequency(&f) || f.QuadPart <= 0)
            throw std::runtime_error("QPF failed");
        return f.QuadPart;
    }();
    LARGE_INTEGER value{};
    if (!QueryPerformanceCounter(&value))
        throw std::runtime_error("QPC failed");
    return (value.QuadPart / frequency) * 1000000000LL +
           static_cast<Tick>(static_cast<double>(value.QuadPart % frequency) * 1e9 /
                             static_cast<double>(frequency));
}
std::optional<Statistics> statistics(std::vector<Tick> samples) {
    if (samples.empty())
        return {};
    std::ranges::sort(samples);
    const auto n = samples.size();
    const auto count = static_cast<double>(n);
    const auto mean = std::accumulate(samples.begin(), samples.end(), 0.0) / count;
    auto rank = [&](unsigned p) { return static_cast<double>(samples[(p * n + 99) / 100 - 1]); };
    double variance = 0;
    for (auto x : samples) {
        auto delta = static_cast<double>(x) - mean;
        variance += delta * delta;
    }
    return Statistics{n,
                      static_cast<double>(samples.front()),
                      static_cast<double>(samples.back()),
                      mean,
                      rank(50),
                      rank(95),
                      rank(99),
                      std::sqrt(variance / count)};
}
void Observations::observe(const RawDeviceSample& s) {
    if (!valid(s)) {
        ++failed;
        previous.reset();
        lastChange = 0;
        return;
    }
    if (previous) {
        if (*previous == s.fields)
            ++duplicates;
        else {
            ++changes;
            if (lastChange)
                changeIntervals.push_back(s.timestamp - lastChange);
            lastChange = s.timestamp;
        }
    }
    previous = s.fields;
}
} // namespace rd
