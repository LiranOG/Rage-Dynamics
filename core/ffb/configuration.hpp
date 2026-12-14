#pragma once
#include "telemetry.hpp"
#include <string_view>

namespace rd::ffb {
enum class ConfigIssue {
    none,
    syntax,
    unknownKey,
    duplicate,
    missing,
    range,
    version,
    domain,
    relation,
    revision
};
struct ConfigError {
    std::string path;
    ConfigIssue issue{};
    explicit operator bool() const { return issue != ConfigIssue::none; }
};
struct ConfigData {
    Id version{}, revision{}, policyRevision{}, flags{}, capabilityRevision{};
    Domain domain{};
    Torque magnitude;
    struct Rate {
        Domain domain{};
        double perSecond{};
    } slew;
    double userGain{}, mixGain{};
    Freshness age;
    Ns timeout{}, lifetime{}, maxLife{};
    Mask required{};
};
class ConfigSnapshot final {
    ConfigData data_;
    explicit ConfigSnapshot(ConfigData data) : data_(data) {}

  public:
    const ConfigData& get() const noexcept { return data_; }
    static std::optional<ConfigSnapshot> load(std::string_view, ConfigError&);
};
} // namespace rd::ffb
