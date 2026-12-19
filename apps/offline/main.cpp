// SPDX-License-Identifier: GPL-3.0-only
#include "synthetic.hpp"
#include <iostream>
using namespace rd::bridge;
using namespace rd::bridge::fixture;
int main(int argc, char** argv) try {
    std::cout << "RDB1 SYNTHETIC | non-native | uncalibrated | offline mock only\n";
    if (argc == 1)
        return 0;
    if (argc != 2 || std::string_view(argv[1]) != "--replay")
        return 2;
    Setup config;
    auto sink = config.make();
    Fifo<InputBytes, 16> fifo;
    InputBytes row{};
    auto t = require(encode(samples(), config.b));
    if (!sink.begin(origin, {}, require(encode(axes())), t))
        return 3;
    unsigned count = 0;
    for (unsigned k = 1; k <= 100; k++) {
        Ns now = origin + k * 2'000'000ULL;
        auto x = axes(k + 1, now);
        x.buttons[1] = k == 2;
        if (fifo.push(require(encode(x))) != Result::ok || fifo.pop(row) != Result::ok)
            return 4;
        const unsigned frame = k * 120 / 500;
        bool fresh = frame != (k - 1) * 120 / 500;
        if (fresh)
            t = require(encode(samples(1 + frame, now, now), config.b));
        auto batch = sink.step(now, row, fresh ? std::optional<View>(t) : std::nullopt);
        if (!batch)
            return 5;
        count += batch->count;
    }
    std::cout << "steps=100 transitions=" << count << " mock_deadline_ns=" << sink.deadline() << "\n";
    return count == 2 ? 0 : 6;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 7;
}
