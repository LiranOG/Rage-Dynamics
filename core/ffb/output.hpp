#pragma once
// Memory-only transport, single-use epoch. No session access from any service.
#include "eligibility.hpp"
#include <atomic>
#include <chrono>
#include <thread>
#include <memory>
#include <semaphore>

namespace rd::ffb::offline {
constexpr Ns guard = ms, quantum = 100'000;
constexpr Id terminal = Id{1} << 63;
constexpr Ns period = second / 120;
struct Packet {
    Id epoch{}, id{}, input{}, telemetry{};
    Ns sampled{}, recorded{}, issued{}, until{};
    double value{};
    Domain domain{Domain::NORMALIZED};
    Tier tier{Tier::A};
    Id clock{33}, config{21}, capability{5}, solver{1}, policy{1};
    bool valid{true};
    Provenance provenance{Provenance::SYNTHETIC};
    Confidence confidence{Confidence::none};
};
inline Ns deadline(const Packet& p, Id epoch, Ns now, Id previous) noexcept {
    if (!sequence(epoch) || p.epoch != epoch || p.id <= previous || p.id >= terminal ||
        !sequence(p.input) || !sequence(p.telemetry) || !p.sampled || !p.recorded ||
        p.sampled > p.issued || p.recorded > p.issued || p.issued > now ||
        p.issued > UINT64_MAX - 20*ms || p.until > p.issued + 20*ms || p.until <= now ||
        p.until - now <= guard || p.until - p.sampled > 50*ms || p.until - p.recorded > 3*period ||
        !p.valid || p.clock != 33 || p.config != 21 || p.capability != 5 || p.solver != 1 ||
        p.policy != 1 || p.tier != Tier::A || p.domain != Domain::NORMALIZED ||
        p.provenance != Provenance::SYNTHETIC || p.confidence != Confidence::none ||
        !(std::abs(p.value) <= 1))
        return 0;
    const Ns duration = (p.until - now - guard) / quantum * quantum;
    return duration ? now + duration : 0;
}
enum class Phase { idle, armed, active, fault, stopping, stopped, shutdown };
enum class Life { inactive, active, expired, stopped, released, terminalFault };
struct Observation {
    Id epoch{}, command{};
    Ns at{};
    double value{};
    bool matches(Id e, Id id, Ns request) const noexcept {
        return sequence(e) && epoch==e && command==id && at && at>=request && !value;
    }
};
struct Faults {
    bool dead{}, failedStop{}, failedRelease{}, stuck{};
    Ns ownerDelay{}, transportDelay{}, watchDelay{};
};
struct Event {
    Packet p{};
    Ns published{}, dispatched{}, applied{}, expiry{}, observed{};
};
struct Report {
    Phase phase{Phase::idle};
    Life life{Life::inactive};
    std::array<Event,512> events{};
    unsigned count{};
    std::array<Ns,3> cpuNs{};
    Ns requested{}, expired{}, watchAt{}, maxLate{}, maxCommit{};
    Observation ack{};
    double finalValue{};
    Id epoch{};
    bool confirmed() const noexcept {
        return requested && ack.matches(epoch,count ? events[count-1].p.id : 0,requested);
    }
};
// Shared arbitration word. Only the actuator commits. Any caller can irreversibly close it.
struct Gate {
    std::atomic<Id> word{};
    void stop() noexcept { word.fetch_or(terminal); }
    bool stopped() const noexcept { return word.load() >= terminal; }
};
static_assert(std::atomic<Id>::is_always_lock_free && std::atomic<bool>::is_always_lock_free);

// The effective value is a function of absolute time, including between service calls.
class Actuator final {
    Packet p_{};
    Ns last_{}, start_{}, end_{};
    Life life_{Life::inactive};
    const Id epoch_;
    const bool stuck_;
public:
    explicit Actuator(Id epoch, bool stuck=false) noexcept : epoch_(epoch), stuck_(stuck) {}
    Actuator(const Actuator&)=delete;
    double value(Ns t) const noexcept {
        return life_==Life::active && t>=start_ && (stuck_ || t<end_) ? p_.value : 0;
    }
    Life state() const noexcept { return life_; }
    Ns expiry() const noexcept { return end_; }
    bool service(Ns now, Gate& gate) noexcept {
        if (!now || now<last_) { gate.stop(); return false; }
        last_=now;
        if (life_==Life::active && now>=end_) {
            if (!stuck_) life_=Life::expired;
            gate.stop();
            return false;
        }
        return true;
    }
    bool apply(Packet next, Ns now, Gate& gate) noexcept {
        Id expected=p_.id;
        const auto limit=deadline(next,epoch_,now,expected);
        if (!service(now,gate) || !limit || (life_!=Life::inactive && life_!=Life::active) ||
            (expected && (next.issued<=p_.issued || next.input<p_.input || next.telemetry<p_.telemetry ||
             next.sampled<p_.sampled || next.recorded<p_.recorded ||
             ((next.input==p_.input)!=(next.sampled==p_.sampled)) ||
             ((next.telemetry==p_.telemetry)!=(next.recorded==p_.recorded)))) ||
            !gate.word.compare_exchange_strong(expected,next.id)) {
            gate.stop();
            return false;
        }
        p_=next;
        start_=now;
        end_=limit;
        life_=Life::active;
        return true;
    }
    Observation stop(Ns now, Gate& gate, bool failed) noexcept {
        gate.stop();
        if (!now || now<last_ || life_==Life::released || life_==Life::terminalFault) return {};
        service(now,gate);
        if (life_==Life::active && (failed || stuck_)) return {};
        if (life_!=Life::expired) life_=Life::stopped;
        return {epoch_,p_.id,now,value(now)};
    }
    void release(bool failed) noexcept {
        if (life_==Life::released || life_==Life::terminalFault || life_==Life::active) return;
        life_=failed ? Life::terminalFault : Life::released;
    }
};

// One producer, one consumer. No waiting, overwrite or lock shared with the watchdog.
class Slot final {
    static constexpr unsigned capacity=8;
    std::array<Event,capacity> ring_{};
    std::atomic<unsigned> head_{}, tail_{};
    std::counting_semaphore<capacity> available_{0};
    void take(Event& e) noexcept {
        const unsigned index=head_.load(std::memory_order_relaxed);
        e=ring_[index%capacity];
        head_.store(index+1,std::memory_order_release);
    }
public:
    bool push(const Event& e) noexcept {
        const unsigned index=tail_.load(std::memory_order_relaxed);
        if (index-head_.load(std::memory_order_acquire)>=capacity) return false;
        ring_[index%capacity]=e;
        tail_.store(index+1,std::memory_order_release);
        available_.release();
        return true;
    }
    bool pop(Event& e) noexcept {
        if (!available_.try_acquire_until(std::chrono::steady_clock::now()+std::chrono::microseconds(250)))
            return false;
        take(e);
        return true;
    }
};
using Clock=std::chrono::steady_clock;
inline Ns stamp() noexcept {
    return Ns(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count());
}
// PUB-F04. Ordinary sleeps round up to the OS timer tick, 15.625 ms by default on Windows Server, which is far
// coarser than this runtime's 250 us polling and its 20-50 ms lease budgets. On Windows every runtime wait uses a
// per-thread high-resolution waitable timer instead; elsewhere the standard sleep is used. Returns no earlier
// than t. If the timer is unavailable the ordinary sleep is used and the runtime fails closed on coarse hosts.
void waitUntil(Clock::time_point t) noexcept;
inline void waitFor(Ns d) noexcept { waitUntil(Clock::now()+std::chrono::nanoseconds(d)); }
bool preciseWaitAvailable() noexcept;
class Runtime final {
    const Id epoch_;
    const Faults faults_;
    Gate gate_;
    Slot pending_, transport_;
    Id submitted_{};
    Ns lastIssue_{};
    std::atomic<Ns> heartbeat_{}, requested_{};
    std::atomic<unsigned> ready_{};
    Report result_{};
    std::jthread owner_, watch_, actuator_;
    bool joined_{};
    void owner() noexcept;
    void watch() noexcept;
    void service() noexcept;
    Runtime(Id e, Faults f) : epoch_(e), faults_(f) { result_.epoch=e; }
public:
    static std::unique_ptr<Runtime> start(Id epoch, Faults={}, unsigned failAt=0) noexcept;
    ~Runtime() { finish(); }
#ifndef RD_COMPONENT_TEST
private:
    friend class Pipeline;
#endif
    bool publish(Packet) noexcept; // one producer
public:
    void stop() noexcept;
    bool closed() const noexcept { return gate_.stopped(); }
    Id committed() const noexcept { return gate_.word.load() & ~terminal; }
    const Report& finish() noexcept; // producer only, after all external callers return
};
} // namespace rd::ffb::offline
