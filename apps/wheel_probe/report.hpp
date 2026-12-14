#pragma once
#include "core/input/normalize.hpp"
#include "core/timing/timing.hpp"
#include "core/input/events.hpp"
#include "core/timing/scheduler.hpp"
#include <iosfwd>
namespace rd {
void inventory(std::ostream&, const Devices&);
void diagnostic(std::ostream&, Status);
struct Row {
    Tick pollStart{}, readBegin{}, read{}, normalization{}, processing{}, recording{};
    Edges edges;
    std::optional<Slot> slot;
    bool deadlineMiss{};
    RawDeviceSample raw;
    std::optional<InputState> input;
};
struct RunStats {
    unsigned hz{}, ms{}, debounceMs{};
    const char* timer = "unpaced";
    const char* reason = "complete";
    std::size_t remaining{}, warmup{};
    Tick elapsed{}, cpu{}, warmupNs{};
    std::uint64_t cycles{};
    std::optional<RawDeviceSample> initializationError;
    bool interrupted{};
};
void report(std::ostream&, const DeviceCapabilities&, const std::vector<Row>&, Status shutdown,
            const RunStats&, const CalibrationProfile*);
} // namespace rd
