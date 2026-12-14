#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rd {
using Tick = std::int64_t; // ns, monotonic host domain or deterministic trace
enum class Code {
    ok,
    unavailable,
    disconnected,
    denied,
    notAcquired,
    invalidSample,
    unsupported,
    configuration,
    api,
    lost,
    pending,
    initializationTimeout,
    end
};
enum class State { uninitialized, available, opening, active, disconnected, fault, closed };
struct Status {
    Code code = Code::ok;
    const char* operation = "ok";
    std::optional<std::int32_t> hr{};
    explicit operator bool() const { return code == Code::ok; }
};
const char* name(Code);
const char* name(State);
enum class Backend { mock, directInput };
struct DeviceIdentity {
    static constexpr unsigned version = 1;
    Backend backend{};
    std::optional<unsigned> vendor, product;
    std::string instance, productName, fingerprint;
    bool operator==(const DeviceIdentity&) const = default;
};
enum class Kind { axis, button, pov };
struct Object {
    Kind kind{};
    unsigned id{};
    std::string label;
    std::optional<unsigned> nativeOffset, formatOffset, slot;
    std::optional<std::int32_t> minimum, maximum;
    bool actuator{};
};
struct DeviceCapabilities {
    static constexpr unsigned version = 1;
    DeviceIdentity identity;
    std::vector<Object> objects;
    bool countsValid{}, objectsValid{}, mappingComplete{};
    unsigned axes{}, buttons{}, hats{};
    std::optional<bool> advertisedFF;
    std::vector<Status> diagnostics;
    bool has(Kind, unsigned slot) const;
};
void fingerprint(DeviceCapabilities&);
std::uint64_t reference(const DeviceIdentity&);
using Devices = std::vector<DeviceCapabilities>;
using Buttons = std::array<std::optional<bool>, 128>;
struct Fields {
    std::array<std::optional<std::int32_t>, 8> axes{};
    Buttons buttons{};
    std::array<std::optional<std::uint32_t>, 4> pov{};
    bool operator==(const Fields&) const = default;
};
struct RawDeviceSample {
    static constexpr unsigned version = 1;
    std::uint64_t device{}, sequence{};
    Tick timestamp{};
    Fields fields{};
    State connection = State::uninitialized;
    Status status{Code::invalidSample, "empty"};
    std::optional<Status> primary, recovery; // preserved even when recovery succeeds
};
bool valid(const RawDeviceSample&);
class IHardwareBackend {
  public:
    IHardwareBackend() = default;
    virtual ~IHardwareBackend() = default;
    IHardwareBackend(const IHardwareBackend&) = delete;
    IHardwareBackend& operator=(const IHardwareBackend&) = delete;
    virtual Status enumerate(Devices&) = 0; // includes capability discovery
    virtual Status open(std::string_view instance) = 0;
    virtual RawDeviceSample read() = 0;
    virtual State state() const = 0;
    virtual Status close() noexcept = 0;
};
// Single-threaded. Each implementation closes while its virtual hooks still exist.
class Session : public IHardwareBackend {
  public:
    Status enumerate(Devices&) final;
    Status open(std::string_view) final;
    RawDeviceSample read() final;
    State state() const final { return state_; }
    Status close() noexcept final;

  protected:
    virtual Status discover(Devices&) = 0;
    virtual Status connect(const DeviceCapabilities&) = 0;
    virtual Status sample(RawDeviceSample&) = 0;
    virtual Status reacquire() = 0;
    virtual Status release() noexcept = 0;

  private:
    State state_ = State::uninitialized;
    Devices devices_;
    std::uint64_t device_{}, sequence_{};
    Tick last_{};
    bool opened_{};
    bool retryUsed_{};
    Status fail(Status);
};
} // namespace rd
