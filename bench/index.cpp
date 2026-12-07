// Optional, repeatable open/index benchmark. Fixture creation is outside timing.
#include "editor.hpp"
#include <chrono>
#include <iostream>
#ifdef _WIN32
#include <psapi.h>
#else
#include <sys/resource.h>
#endif
using namespace brie;
#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    if (argc < 2 || argc > 3) { std::cerr << "Usage: brie_index_bench file [runs]\n"; return 1; }
    try {
        int runs = argc == 3 ? std::stoi(argv[2]) : 3;
        if (runs < 1 || runs > 20) throw std::runtime_error("runs must be 1..20");
        auto bytes = std::filesystem::file_size(argv[1]);
        for (int run = 1; run <= runs; ++run) {
#ifdef _WIN32
            auto cpu = [] {
                FILETIME start{}, exit{}, kernel{}, user{};
                if (!GetProcessTimes(GetCurrentProcess(), &start, &exit, &kernel, &user))
                    throw std::runtime_error("Cannot get process times");
                auto ticks = [](FILETIME time) {
                    return (static_cast<uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
                };
                return (ticks(kernel) + ticks(user)) / 1e7;
            };
            double cpu_before = cpu();
#else
            rusage before{}, after{};
            getrusage(RUSAGE_SELF, &before);
#endif
            auto start = std::chrono::steady_clock::now();
            auto buffer = Buffer::load(utf8_path(std::filesystem::path(argv[1])));
            // Include first display access, while keeping output and fixture I/O
            // outside timing. A complete initial line count is mandatory.
            auto first = buffer.line(0, 0, 80);
            (void)first;
            auto stop = std::chrono::steady_clock::now();
#ifdef _WIN32
            double cpu_seconds = cpu() - cpu_before;
            PROCESS_MEMORY_COUNTERS memory{};
            if (!GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory)))
                throw std::runtime_error("Cannot get process memory counters");
            double rss = memory.PeakWorkingSetSize / (1024.0 * 1024.0);
#else
            getrusage(RUSAGE_SELF, &after);
            auto cpu = [](const rusage& r) { return r.ru_utime.tv_sec + r.ru_utime.tv_usec / 1e6 + r.ru_stime.tv_sec + r.ru_stime.tv_usec / 1e6; };
#ifdef __APPLE__
            double rss = after.ru_maxrss / (1024.0 * 1024.0);
#else
            double rss = after.ru_maxrss / 1024.0;
#endif
            double cpu_seconds = cpu(after) - cpu(before);
#endif
            std::cout << "{\"run\":" << run << ",\"bytes\":" << bytes << ",\"lines\":" << buffer.line_count()
                      << ",\"chars\":" << buffer.document.length() << ",\"seconds\":" << std::chrono::duration<double>(stop-start).count()
                      << ",\"cpu_seconds\":" << cpu_seconds << ",\"peak_rss_mib\":" << rss << "}\n";
        }
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
