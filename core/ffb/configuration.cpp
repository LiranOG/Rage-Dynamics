#include "configuration.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <string_view>

namespace rd::ffb {
namespace {
using Key = std::string_view;
constexpr Key keys[]{"schema",
                     "revision",
                     "policy_revision",
                     "flags",
                     "capability_revision",
                     "domain",
                     "magnitude_nm",
                     "slew_nm_s",
                     "magnitude_normalized",
                     "slew_normalized_s",
                     "user_gain",
                     "mix_gain",
                     "input_ns",
                     "telemetry_ns",
                     "field_ns",
                     "service_ns",
                     "lifetime_ns",
                     "max_life_ns",
                     "required"};
template <class T> bool parse(Key text, T& out) {
    if (text.empty())
        return false;
    const auto end = text.data() + text.size();
    auto r = std::from_chars(text.data(), end, out);
    return r.ec == std::errc{} && r.ptr == end;
}
} // namespace
std::optional<ConfigSnapshot> ConfigSnapshot::load(Key text, ConfigError& error) {
    error = {};
    auto reject = [&](Key k, ConfigIssue why) -> std::optional<ConfigSnapshot> {
        error = {"config." + std::string(k), why};
        return {};
    };
    if (text.size() > 4096)
        return reject("document", ConfigIssue::syntax);
    std::array<Key, std::size(keys)> values{};
    while (!text.empty()) {
        const auto newline = text.find('\n');
        auto line = text.substr(0, newline);
        text.remove_prefix(newline == Key::npos ? text.size() : newline + 1);
        if (line.ends_with('\r'))
            line.remove_suffix(1);
        const auto split = line.find('=');
        if (!split || split == Key::npos || line.find('=', split + 1) != Key::npos)
            return reject("document", ConfigIssue::syntax);
        const auto key = line.substr(0, split);
        auto it = std::find(std::begin(keys), std::end(keys), key);
        if (it == std::end(keys))
            return reject(key, ConfigIssue::unknownKey);
        auto& slot = values[it - keys];
        if (!slot.empty())
            return reject(key, ConfigIssue::duplicate);
        slot = line.substr(split + 1);
        if (slot.empty())
            return reject(key, ConfigIssue::missing);
    }
    ConfigData d{};
    if (values[5] == "NM")
        d.domain = Domain::NM;
    else if (values[5] == "NORMALIZED")
        d.domain = Domain::NORMALIZED;
    else
        return reject(keys[5], values[5].empty() ? ConfigIssue::missing : ConfigIssue::domain);
    const unsigned first = d.domain == Domain::NM ? 6 : 8;
    for (unsigned i = 0; i < values.size(); ++i) {
        if (i >= 6 && i <= 9 && (i < first || i > first + 1)) {
            if (!values[i].empty())
                return reject(keys[i], ConfigIssue::domain);
        } else if (values[i].empty())
            return reject(keys[i], ConfigIssue::missing);
    }
    for (auto [i, number] : {std::pair<unsigned, Id*>{0, &d.version},
                             {1, &d.revision},
                             {2, &d.policyRevision},
                             {3, &d.flags},
                             {4, &d.capabilityRevision},
                             {12, &d.age.input},
                             {13, &d.age.telemetry},
                             {14, &d.age.field},
                             {15, &d.timeout},
                             {16, &d.lifetime},
                             {17, &d.maxLife},
                             {18, &d.required}}) {
        if (!parse(values[i], *number) || (!*number && i != 3 && i != 18) || *number == UINT64_MAX ||
            (i >= 12 && i <= 17 && *number > second))
            return reject(keys[i], ConfigIssue::range);
    }
    if (d.version != schema)
        return reject(keys[0], ConfigIssue::version);
    if (d.policyRevision != 1)
        return reject(keys[2], ConfigIssue::version);
    if (d.flags > 1)
        return reject(keys[3], ConfigIssue::range);
    if (d.required & ~allFields)
        return reject(keys[18], ConfigIssue::range);
    if (d.lifetime > d.maxLife)
        return reject(keys[16], ConfigIssue::relation);
    if (d.maxLife > d.timeout)
        return reject(keys[17], ConfigIssue::relation);
    double cap{};
    for (auto [i, v] : {std::pair<unsigned, double*>{first, &cap},
                        {first + 1, &d.slew.perSecond},
                        {10, &d.userGain},
                        {11, &d.mixGain}}) {
        if (!parse(values[i], *v) || !std::isnormal(*v) || *v <= 0 ||
            *v > (i >= 10 || i == 8 ? 1.0 : 1e100))
            return reject(keys[i], ConfigIssue::range);
    }
    if (!std::isnormal(d.userGain * d.mixGain))
        return reject(keys[11], ConfigIssue::relation);
    d.magnitude = d.domain == Domain::NM ? Torque(Nm(cap)) : Torque(Normalized(cap));
    d.slew.domain = d.domain;
    return ConfigSnapshot(d);
}
} // namespace rd::ffb
