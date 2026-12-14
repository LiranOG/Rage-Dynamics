#pragma once
// Internal strict key=value grammar shared by FFB-02 configuration files. Same rules as schema 2:
// ASCII, at most 4096 bytes, one key=value per LF or CRLF line, every key exactly once, no comments,
// whitespace, defaults or unknown keys. Numbers consume the whole token.
#include "configuration.hpp"
#include <algorithm>
#include <charconv>
#include <span>

namespace rd::ffb::detail {
inline ConfigError lines(std::string_view text, std::span<const std::string_view> keys,
                         std::span<std::string_view> values) {
    const auto reject = [](std::string_view k, ConfigIssue why) { return ConfigError{"config." + std::string(k), why}; };
    if (text.size() > 4096)
        return reject("document", ConfigIssue::syntax);
    while (!text.empty()) {
        const auto newline = text.find('\n');
        auto line = text.substr(0, newline);
        text.remove_prefix(newline == std::string_view::npos ? text.size() : newline + 1);
        if (line.ends_with('\r'))
            line.remove_suffix(1);
        const auto split = line.find('=');
        if (!split || split == std::string_view::npos || line.find('=', split + 1) != std::string_view::npos)
            return reject("document", ConfigIssue::syntax);
        const auto key = line.substr(0, split);
        const auto it = std::find(keys.begin(), keys.end(), key);
        if (it == keys.end())
            return reject(key, ConfigIssue::unknownKey);
        auto& slot = values[std::size_t(it - keys.begin())];
        if (!slot.empty())
            return reject(key, ConfigIssue::duplicate);
        slot = line.substr(split + 1);
        if (slot.empty())
            return reject(key, ConfigIssue::missing);
    }
    for (std::size_t i = 0; i < keys.size(); ++i)
        if (values[i].empty())
            return reject(keys[i], ConfigIssue::missing);
    return {};
}
template <class T> bool number(std::string_view text, T& out) {
    if (text.empty())
        return false;
    const auto end = text.data() + text.size();
    const auto r = std::from_chars(text.data(), end, out);
    return r.ec == std::errc{} && r.ptr == end;
}
} // namespace rd::ffb::detail
