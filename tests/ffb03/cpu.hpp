#pragma once
// Test binaries only. Read the calling software thread's CPU time.
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <time.h>
#endif
#include <cstdint>
inline std::uint64_t threadNs() noexcept {
#ifdef _WIN32
    FILETIME start{}, end{}, kernel{}, user{};
    if(!GetThreadTimes(GetCurrentThread(),&start,&end,&kernel,&user)) return 0;
    auto ticks=[](FILETIME t){return (std::uint64_t(t.dwHighDateTime)<<32)+t.dwLowDateTime;};
    return 100*(ticks(kernel)+ticks(user));
#else
    timespec t{};
    if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t)) return 0;
    return std::uint64_t(t.tv_sec)*1000000000+t.tv_nsec;
#endif
}
