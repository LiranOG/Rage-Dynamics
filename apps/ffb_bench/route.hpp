// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 LiranOG
#pragma once
#include <string_view>

namespace rd::bench {
enum class Route { help, dry, checkpoint, deny };
constexpr Route route(int argc, const char* const* argv) noexcept {
    if (argc == 1) return Route::help;
    if (argc != 2 || !argv || !argv[1]) return Route::deny;
    const std::string_view mode(argv[1]);
    if (mode == "--help") return Route::help;
    if (mode == "--dry-run") return Route::dry;
    if (mode == "--t0") return Route::checkpoint;
    return Route::deny;
}
} // namespace rd::bench
