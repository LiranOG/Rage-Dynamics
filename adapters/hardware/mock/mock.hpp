#pragma once
#include "core/hardware/backend.hpp"
namespace rd {
struct Frame {
    Fields fields;
    Tick advance = 1000000;
    Code error = Code::ok;
    bool repeatSequence = false;
};
std::vector<Frame> trace(bool clutch = true);
class MockHardwareBackend final : public Session {
  public:
    explicit MockHardwareBackend(std::vector<Frame> frames = trace(), bool clutch = true);
    ~MockHardwareBackend() override { close(); }
    bool present = true;
    bool hostClock = false;
    Code acquireError = Code::ok, retryError = Code::ok;
    unsigned retries{}, releases{};
    std::size_t size() const { return frames_.size(); }

  private:
    Status discover(Devices&) override;
    Status connect(const DeviceCapabilities&) override;
    Status sample(RawDeviceSample&) override;
    Status reacquire() override;
    Status release() noexcept override;
    std::vector<Frame> frames_;
    bool clutch_;
    Tick clock_ = 1000000000;
    std::size_t cursor_{};
};
} // namespace rd
