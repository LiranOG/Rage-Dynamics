// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "core/bridge/deadline.hpp"
#include "core/bridge/wire.hpp"
#include <windows.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

// Only for a cooperating local test pair. No object names, registry or discovery.
// INT-01A-R1: test fixture only. Never link into a production peer or a synchronous control loop.
namespace rd::bridge::win {
inline void check(bool b) {
    if (!b)
        throw std::runtime_error("Win32 channel error " + std::to_string(GetLastError()));
}
struct Handle {
    HANDLE h{};
    explicit Handle(HANDLE handle = nullptr) : h(handle) {}
    ~Handle() {
        if (h)
            CloseHandle(h);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    HANDLE share(DWORD rights) const {
        HANDLE copy{};
        check(DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &copy, rights, TRUE, 0) != 0);
        return copy;
    }
};
constexpr size_t envelope = 32, sectionSize = envelope + telemetryBytes;
struct Mapping {
    void* ptr;
    Mapping(HANDLE file, DWORD access) : ptr(MapViewOfFile(file, access, 0, 0, sectionSize)) {}
    ~Mapping() {
        if (ptr)
            UnmapViewOfFile(ptr);
    }
    Mapping(const Mapping&) = delete;
    Mapping& operator=(const Mapping&) = delete;
};
inline Id ticks() {
    LARGE_INTEGER q{};
    check(QueryPerformanceCounter(&q) != 0);
    return Id(q.QuadPart);
}
inline Id frequency() {
    LARGE_INTEGER f{};
    check(QueryPerformanceFrequency(&f) != 0 && f.QuadPart > 0);
    return Id(f.QuadPart);
}
inline void put(Byte* p, Id n) {
    for (unsigned i = 0; i < 8; i++)
        p[i] = Byte(n >> (i * 8));
}
inline Id get(const Byte* p) {
    Id v{};
    for (unsigned i = 0; i < 8; i++)
        v |= Id(p[i]) << (i * 8);
    return v;
}
enum class Test : unsigned {
    normal,
    died,
    odd,
    corrupt,
    wrongSize,
    badVersion,
    stalled,
    noWrite,
    replay,
    expired,
    full,
    telemetry,
    // INT-01A-R1 writer faults, appended so earlier codes keep their values.
    presignalStall, // waits 250 ms before taking the lock or signalling readiness
    hang,           // maps the section and never publishes; exits by itself after 60 s at most
    silentDeath,    // dies holding the lock with a partial row, readiness never signalled
    lateDeath,      // publishes a complete row, signals readiness, dies before the acknowledgement
    duplicate,      // after an acknowledged row, signals readiness again without a new row
    stalledLong,    // like stalled, but keeps the lock 2500 ms after signalling readiness
    last
};
constexpr DWORD waitMs = 3000;
constexpr Id version = 0x0000000131435052ULL;
struct Endpoints {
    HANDLE map, mutex, ready, ack;
};
inline int publish(Endpoints h, Test test, View packet, Id index, Byte* page) {
    if (packet.size() != inputBytes && packet.size() != telemetryBytes)
        return 10;
    if (test == Test::presignalStall)
        Sleep(250);
    if (WaitForSingleObject(h.mutex, waitMs) != WAIT_OBJECT_0)
        return 11;
    put(page, version);
    put(page + 8, packet.size());
    put(page + 16, 2 * index - 1);
    put(page + 24, ticks());
    if (test == Test::died || test == Test::silentDeath) {
        std::memcpy(page + envelope, packet.data(), packet.size() / 2);
        if (test == Test::died)
            SetEvent(h.ready);
        ExitProcess(test == Test::died ? 41 : 44); // Test writer dies with ownership and a partial row.
    }
    std::memcpy(page + envelope, packet.data(), packet.size());
    if (test == Test::corrupt)
        page[envelope + 100] ^= 1;
    if (test == Test::wrongSize)
        put(page + 8, UINT64_MAX);
    if (test == Test::badVersion)
        put(page, 0);
    if (test != Test::odd)
        put(page + 16, test == Test::replay ? 0 : 2 * index);
    const bool stall = test == Test::stalled || test == Test::stalledLong;
    if (stall) {
        SetEvent(h.ready);
        Sleep(test == Test::stalled ? 200 : 2500);
    }
    if (!ReleaseMutex(h.mutex))
        return 12;
    if (!stall && !SetEvent(h.ready))
        return 13;
    if (test == Test::lateDeath)
        ExitProcess(45);
    const int rc = WaitForSingleObject(h.ack, test == Test::full ? 100 : waitMs) == WAIT_OBJECT_0 ? 0 : 14;
    if (rc == 0 && test == Test::duplicate) {
        if (!SetEvent(h.ready)) // spurious readiness for an already acknowledged row
            return 13;
        WaitForSingleObject(h.ack, waitMs); // released by the reader's cleanup
    }
    return rc;
}
// cancelled is appended so the INT-01A values keep their codes.
enum class State { ok, timeout, abandoned, invalid, exited, failed, cancelled };
// Result of the bounded child cleanup. confirmed is false only when an owned child could not be confirmed
// gone within closeMs. That is reported once and never retried without bound.
struct Teardown {
    bool owned{}, running{}, terminated{}, confirmed{};
    DWORD exitCode{};
};
constexpr DWORD closeMs = 2000;
constexpr UINT terminatedCode = 0xDEAD;
struct Channel {
    Handle file{
        CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, DWORD(sectionSize), nullptr)};
    Handle mutex{CreateMutexW(nullptr, FALSE, nullptr)};
    Handle ready{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    Handle ack{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    Handle cancelled{CreateEventW(nullptr, TRUE, FALSE, nullptr)}; // manual reset, never cleared
    Handle job{CreateJobObjectW(nullptr, nullptr)};                // private, holds only our child
    Mapping view{file.h, FILE_MAP_READ};
    Handle child;
    bool closed{}, pending{};
    Id expected{1};
    Id hz{};
    // INT-01A-R2 (DR-03). The counter receive() reads for every deadline decision. A test may script it on
    // its own channel to place a late observation at an exact stage. Writer stamps, the frequency and
    // teardown always use the real counter. A null counter makes receive() fail without a state change.
    using Counter = Id (*)();
    Counter counter{ticks};
    bool owned{};    // child was created by launch() into this channel's job
    bool finished{}; // close() ran; the channel never re-arms
    Teardown last{};
    Channel() {
        check(file.h && mutex.h && ready.h && ack.h && cancelled.h && job.h && view.ptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jobLimits{};
        jobLimits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
                                                     JOB_OBJECT_LIMIT_ACTIVE_PROCESS |
                                                     JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
        jobLimits.BasicLimitInformation.ActiveProcessLimit = 1;
        check(SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &jobLimits,
                                      sizeof(jobLimits)) != 0);
        hz = frequency();
    }
    Channel(const Channel&) = delete;
    Channel& operator=(const Channel&) = delete;
    ~Channel() {
        const auto t = close();
        if (t.owned && !t.confirmed)
            std::fputs("rd::bridge::win::Channel: owned child exit not confirmed; job close is the backstop\n",
                       stderr);
    }
    // image overrides the executable for launch-failure tests only.
    void launch(Test which, unsigned count, const wchar_t* image = nullptr) {
        check(!child.h && !closed && !finished && count && count <= 100000);
        Handle mapOut(file.share(FILE_MAP_WRITE)), lockOut(mutex.share(SYNCHRONIZE | MUTEX_MODIFY_STATE));
        Handle readyOut(ready.share(EVENT_MODIFY_STATE)), ackOut(ack.share(SYNCHRONIZE));
        HANDLE list[]{mapOut.h, lockOut.h, readyOut.h, ackOut.h};
        std::vector<wchar_t> exe(32768);
        auto n = GetModuleFileNameW(nullptr, exe.data(), DWORD(exe.size()));
        check(n && n < exe.size());
        std::wstring args = L"\"" + std::wstring(exe.data()) + L"\" --producer " +
                            std::to_wstring(unsigned(which)) + L" " + std::to_wstring(count);
        for (HANDLE h : list)
            args += L" " + std::to_wstring(reinterpret_cast<uintptr_t>(h));
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        check(size > 0);
        std::vector<Byte> data(size);
        STARTUPINFOEXW info{};
        info.StartupInfo.cb = sizeof(info);
        info.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(data.data());
        check(InitializeProcThreadAttributeList(info.lpAttributeList, 1, 0, &size) != 0);
        PROCESS_INFORMATION pi{};
        // Created suspended so it joins this channel's empty job before running any code.
        bool ok = UpdateProcThreadAttribute(info.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                            list, sizeof(list), nullptr, nullptr) &&
                  CreateProcessW(image ? image : exe.data(), args.data(), nullptr, nullptr, TRUE,
                                 EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
                                 nullptr, &info.StartupInfo, &pi);
        DeleteProcThreadAttributeList(info.lpAttributeList);
        check(ok);
        Handle thread(pi.hThread);
        if (!AssignProcessToJobObject(job.h, pi.hProcess)) {
            const auto error = GetLastError();
            TerminateProcess(pi.hProcess, terminatedCode); // suspended, created here, never ran
            WaitForSingleObject(pi.hProcess, closeMs);
            CloseHandle(pi.hProcess);
            SetLastError(error);
            check(false);
        }
        child.h = pi.hProcess;
        owned = true;
        check(ResumeThread(thread.h) != DWORD(-1));
    }
    // One absolute deadline covers readiness, the lock and the copy. A zero budget is already expired.
    // A negative or oversized budget, a wrong size, or a closed channel is an argument error: failed, no
    // state change. Otherwise the channel closes first and only accept() re-arms it. Every result but ok
    // zeroes dst, stamp and arrival, so a late, partial or rejected payload is never presented.
    State receive(std::span<Byte> dst, Id& stamp, Id& arrival, Deadline::Budget budget) {
        const auto due = counter ? Deadline::after(counter(), hz, budget) : Deadline{};
        if (closed || finished || !child.h || !due.valid() ||
            (dst.size() != inputBytes && dst.size() != telemetryBytes))
            return State::failed;
        closed = true;
        const auto fail = [&](State s) {
            std::fill(dst.begin(), dst.end(), Byte{});
            stamp = arrival = 0;
            return s;
        };
        HANDLE signals[]{cancelled.h, ready.h, child.h};
        for (;;) {
            if (due.expired(counter()))
                return fail(State::timeout);
            const auto rc = WaitForMultipleObjects(3, signals, FALSE, due.waitMs(counter()));
            if (rc == WAIT_OBJECT_0)
                return fail(State::cancelled);
            if (rc == WAIT_OBJECT_0 + 2)
                return fail(State::exited);
            if (rc == WAIT_OBJECT_0 + 1)
                break;
            if (rc != WAIT_TIMEOUT)
                return fail(State::failed);
        }
        if (due.expired(counter()))
            return fail(State::timeout); // readiness observed only after the deadline
        HANDLE lockSignals[]{cancelled.h, mutex.h};
        for (;;) {
            const auto rc = WaitForMultipleObjects(2, lockSignals, FALSE, due.waitMs(counter()));
            if (rc == WAIT_OBJECT_0 + 1)
                break;
            if (rc == WAIT_ABANDONED_0 + 1) {
                ReleaseMutex(mutex.h); // The writer died holding the lock. Never read that row.
                return fail(State::abandoned);
            }
            if (rc == WAIT_OBJECT_0)
                return fail(State::cancelled);
            if (rc != WAIT_TIMEOUT)
                return fail(State::failed);
            if (due.expired(counter()))
                return fail(State::timeout);
        }
        const auto* p = static_cast<const Byte*>(view.ptr);
        const bool late = due.expired(counter()); // lock obtained too late: release without reading
        const bool ok = !late && get(p) == version && get(p + 8) == dst.size() && get(p + 16) == expected * 2;
        if (ok) {
            stamp = get(p + 24);
            std::memcpy(dst.data(), p + envelope, dst.size());
        }
        if (!ReleaseMutex(mutex.h))
            return fail(State::failed);
        arrival = counter();
        if (late || due.expired(arrival))
            return fail(State::timeout);
        if (WaitForSingleObject(child.h, 0) != WAIT_TIMEOUT)
            return fail(State::exited);
        if (!ok || !stamp || arrival < stamp)
            return fail(State::invalid);
        pending = true;
        return State::ok;
    }
    // INT-01A whole-millisecond form. INFINITE and anything above Deadline::maximum are refused.
    State receive(std::span<Byte> dst, Id& stamp, Id& arrival, DWORD limitMs = waitMs) {
        return receive(dst, stamp, arrival, std::chrono::milliseconds(limitMs));
    }
    // Caller must validate the private copy before allowing another publication.
    bool accept() {
        if (!closed || !pending || finished || WaitForSingleObject(cancelled.h, 0) != WAIT_TIMEOUT ||
            !SetEvent(ack.h))
            return false;
        ++expected;
        pending = false;
        closed = false;
        return true;
    }
    // The only call allowed from another thread. A blocked or later receive returns cancelled. Permanent.
    void cancel() noexcept { SetEvent(cancelled.h); }
    // Bounded wait for the child to exit by itself. On timeout close() stops an owned child and this throws.
    DWORD join(DWORD limitMs = waitMs + 1000) {
        check(child.h != nullptr);
        if (WaitForSingleObject(child.h, limitMs) != WAIT_OBJECT_0) {
            close();
            check(false);
        }
        DWORD exitCode{};
        check(GetExitCodeProcess(child.h, &exitCode) != 0);
        return exitCode;
    }
    // Bounded, idempotent teardown on the owner thread. Refuse new work and wake waits, then stop only the
    // child this channel created: its private job holds nothing else, so no external or unrelated process
    // can be affected. Confirm the exit within closeMs. The destructor then releases the child handle, the
    // view, the job (kill on close as a backstop), the events, the lock and the section, in that order.
    // The lock is never held between calls, so teardown never waits on it.
    Teardown close() noexcept {
        if (finished)
            return last;
        finished = true;
        closed = true;
        pending = false;
        SetEvent(cancelled.h);
        Teardown t{};
        t.owned = owned && child.h;
        if (t.owned) {
            t.running = WaitForSingleObject(child.h, 0) == WAIT_TIMEOUT;
            if (t.running)
                t.terminated = TerminateJobObject(job.h, terminatedCode) != 0;
            t.confirmed = WaitForSingleObject(child.h, t.running ? closeMs : 0) == WAIT_OBJECT_0;
            if (!GetExitCodeProcess(child.h, &t.exitCode))
                t.exitCode = 0;
        }
        last = t;
        return t;
    }
};
} // namespace rd::bridge::win
