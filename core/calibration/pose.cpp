#include "profile.hpp"
#include <algorithm>
#include <cmath>

namespace rd {
std::optional<Range> advertised(const DeviceCapabilities& d, int slot) {
    std::optional<Range> result;
    for (const auto& o : d.objects) {
        if (o.kind != Kind::axis || o.slot != static_cast<unsigned>(slot))
            continue;
        if (result || !o.minimum || !o.maximum || *o.maximum <= *o.minimum)
            return {};
        result = Range{*o.minimum, *o.maximum};
    }
    return result;
}
namespace {
double median(std::vector<double>& v) {
    std::ranges::sort(v);
    const auto n = v.size();
    return (v[n / 2] + v[(n - 1) / 2]) * 0.5;
}
}
Pose reduce(std::span<const std::optional<int>> raw, Range range, unsigned minimum) {
    Pose p;
    const double span = double(range.maximum) - range.minimum;
    if (span <= 0 || minimum < 5 || raw.size() < minimum || raw.size() > 500)
        return p;
    std::vector<double> values;
    for (auto x : raw) {
        if (!x)
            ++p.missing;
        else if (*x < range.minimum || *x > range.maximum) {
            p.status = {Code::invalidSample, "outside advertised range"};
            return p;
        } else
            values.push_back(*x);
    }
    if (values.size() < minimum)
        return p;
    const auto centre = median(values);
    std::vector<double> deviations;
    for (auto x : values)
        deviations.push_back(std::abs(x - centre));
    // Keep a small quantisation floor when the median absolute deviation is zero.
    const auto limit = std::max({2., span * 0.001, median(deviations) * 4.5});
    p.outliers = static_cast<unsigned>(std::erase_if(values, [=](double x) {
        return std::abs(x - centre) > limit;
    }));
    p.accepted = static_cast<unsigned>(values.size());
    p.fraction = double(p.accepted) / double(raw.size());
    if (p.accepted < minimum || p.fraction < 0.8)
        return p;
    p.median = median(values);
    p.spreadFraction = (values.back() - values.front()) / span;
    if (p.spreadFraction > 0.002)
        p.status = {Code::invalidSample, "unstable pose"};
    else
        p.status = {};
    return p;
}
} // namespace rd
