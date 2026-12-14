#include "output.hpp"
#include <algorithm>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#ifdef RD_TEST_TIMING
#include "tests/ffb03/cpu.hpp"
#endif

namespace rd::ffb::offline {
namespace {
#ifdef _WIN32
struct PreciseTimer {
    HANDLE handle=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                         TIMER_MODIFY_STATE|SYNCHRONIZE);
    PreciseTimer()=default;
    PreciseTimer(const PreciseTimer&)=delete;
    PreciseTimer& operator=(const PreciseTimer&)=delete;
    ~PreciseTimer() { if (handle) CloseHandle(handle); }
};
PreciseTimer& preciseTimer() noexcept {
    thread_local PreciseTimer timer;
    return timer;
}
#endif
// Absolute polling deadlines. Skip missed slots rather than spinning to catch up.
void pause(Clock::time_point& next, Ns delay=0) noexcept {
    next += std::chrono::microseconds(250);
    const auto now=Clock::now();
    if (next<=now) next=now+std::chrono::microseconds(250);
    waitUntil(next+std::chrono::nanoseconds(delay));
}
}
bool preciseWaitAvailable() noexcept {
#ifdef _WIN32
    return preciseTimer().handle!=nullptr;
#else
    return true;
#endif
}
void waitUntil(Clock::time_point t) noexcept {
#ifdef _WIN32
    if (const HANDLE timer=preciseTimer().handle) {
        for (;;) {
            const auto left=std::chrono::duration_cast<std::chrono::nanoseconds>(t-Clock::now()).count();
            if (left<=0) return;
            LARGE_INTEGER due{};
            due.QuadPart=-std::max<long long>(1,(left+99)/100);
            const auto bound=DWORD(std::min<long long>(left/1000000+1000,60000));
            if (!SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE) ||
                WaitForSingleObject(timer,bound)!=WAIT_OBJECT_0) break;
        }
    }
#endif
    std::this_thread::sleep_until(t);
}
std::unique_ptr<Runtime> Runtime::start(Id epoch, Faults f, unsigned failAt) noexcept {
    if (!sequence(epoch) || std::max({f.ownerDelay,f.watchDelay,f.transportDelay})>100*ms) return {};
    try {
        if (failAt==1) throw std::bad_alloc{};
        std::unique_ptr<Runtime> r(new Runtime(epoch,f));
        r->result_.phase=Phase::armed;
        if (failAt==2) throw std::bad_alloc{};
        r->actuator_=std::jthread(&Runtime::service,r.get());
        if (failAt==3) throw std::bad_alloc{};
        r->watch_=std::jthread(&Runtime::watch,r.get());
        if (failAt==4) throw std::bad_alloc{};
        r->owner_=std::jthread(&Runtime::owner,r.get());
        auto until=Clock::now()+std::chrono::seconds(1);
        while (r->ready_.load()!=3) {
            if (Clock::now()>=until) return {};
            waitFor(100'000); // 100 us
        }
        return r;
    } catch (...) { return {}; }
}
void Runtime::stop() noexcept {
    gate_.stop();
    Ns empty=0;
    requested_.compare_exchange_strong(empty,stamp());
}
bool Runtime::publish(Packet p) noexcept {
    const Ns now=stamp(), prior=heartbeat_.load();
    if (closed() || p.issued<=lastIssue_ || (prior && now>=prior) ||
        !deadline(p,epoch_,now,submitted_) || !pending_.push({p,now})) {
        stop();
        return false;
    }
    submitted_=p.id;
    lastIssue_=p.issued;
    heartbeat_.store(p.until);
    return !closed();
}
void Runtime::owner() noexcept {
    auto next=Clock::now();
    ++ready_;
    while(!closed()) {
        Event e;
        if (pending_.pop(e)) {
            if (faults_.ownerDelay) pause(next,faults_.ownerDelay);
            e.dispatched=stamp();
            if (e.dispatched<e.published || !deadline(e.p,epoch_,e.dispatched,committed()) ||
                closed() || !transport_.push(e)) stop();
        }
    }
#ifdef RD_TEST_TIMING
    result_.cpuNs[0]=threadNs();
#endif
}
void Runtime::watch() noexcept {
    auto next=Clock::now();
    ++ready_;
    while (!closed()) {
        const Ns limit=heartbeat_.load(), now=stamp();
        if (limit && now>=limit) {
            result_.watchAt=now;
            stop();
        }
        pause(next,faults_.watchDelay);
    }
#ifdef RD_TEST_TIMING
    result_.cpuNs[1]=threadNs();
#endif
}
void Runtime::service() noexcept {
    Actuator a(epoch_,faults_.stuck);
    Event e;
    bool waiting=false;
    auto next=Clock::now();
    ++ready_;
    auto& r=result_;
    for (;;) {
        const auto now=stamp();
        if (!a.service(now,gate_)) stop();
        if (a.state()==Life::expired && !r.expired) {
            r.expired=now;
            r.maxLate=now-a.expiry();
        }
        if (closed()) {
            stop();
            r.phase=Phase::stopping;
            r.requested=requested_.load();
            r.ack=a.stop(stamp(),gate_,faults_.dead || faults_.failedStop);
            if (a.state()==Life::expired && !r.expired) {
                r.expired=r.ack.at;
                r.maxLate=r.expired-a.expiry();
            }
            if (a.state()!=Life::active || faults_.stuck) break;
        } else {
            if (!waiting) waiting=transport_.pop(e);
            const auto arrival=stamp();
            if (waiting && arrival>=e.dispatched && arrival-e.dispatched>=faults_.transportDelay) {
                waiting=false;
                if ((faults_.dead && r.count) || r.count==r.events.size()) { stop(); continue; }
                const auto start=stamp();
                const auto previous=a.expiry();
                if (!a.apply(e.p,start,gate_)) { stop(); continue; }
                e.applied=stamp();
                e.expiry=a.expiry();
                r.maxCommit=std::max(r.maxCommit,e.applied-start);
                if (e.applied<start || e.applied>=e.expiry || (previous && e.applied>=previous)) {
                    // Scheduling interruption across commit. No live exposure outside the window.
                    a.stop(e.applied,gate_,false);
                    stop();
                    continue;
                }
                e.observed=stamp();
                r.events[r.count++]=e;
                r.phase=Phase::active;
            }
        }
        if (waiting || closed()) pause(next);
    }
    r.finalValue=a.value(stamp());
    a.release(faults_.failedRelease);
    r.life=a.state();
    r.phase=r.confirmed() && r.life==Life::released ? Phase::stopped : Phase::fault;
#ifdef RD_TEST_TIMING
    result_.cpuNs[2]=threadNs();
#endif
}
const Report& Runtime::finish() noexcept {
    if (!joined_) {
        stop();
        if (owner_.joinable()) owner_.join();
        if (watch_.joinable()) watch_.join();
        if (actuator_.joinable()) actuator_.join();
        if (result_.phase==Phase::stopped) result_.phase=Phase::shutdown;
        joined_=true;
    }
    return result_;
}
} // namespace rd::ffb::offline
