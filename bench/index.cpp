// Optional, repeatable open/index benchmark. Fixture creation is outside timing.
#include "editor.hpp"
#include <chrono>
#include <iostream>
#include <sys/resource.h>
using namespace brie;
int main(int argc, char** argv) {
    if (argc < 2 || argc > 3) { std::cerr << "Usage: brie_index_bench file [runs]\n"; return 1; }
    try {
        int runs = argc == 3 ? std::stoi(argv[2]) : 3;
        if (runs < 1 || runs > 20) throw std::runtime_error("runs must be 1..20");
        auto bytes = std::filesystem::file_size(argv[1]);
        for (int run = 1; run <= runs; ++run) {
            rusage before{}, after{};
            getrusage(RUSAGE_SELF, &before);
            auto start = std::chrono::steady_clock::now();
            auto buffer = Buffer::load(argv[1]);
            // Include first display access, while keeping output and fixture I/O
            // outside timing. A complete initial line count is mandatory.
            auto first = buffer.line(0, 0, 80);
            (void)first;
            auto stop = std::chrono::steady_clock::now();
            getrusage(RUSAGE_SELF, &after);
            auto cpu = [](const rusage& r) { return r.ru_utime.tv_sec + r.ru_utime.tv_usec / 1e6 + r.ru_stime.tv_sec + r.ru_stime.tv_usec / 1e6; };
#ifdef __APPLE__
            double rss = after.ru_maxrss / (1024.0 * 1024.0);
#else
            double rss = after.ru_maxrss / 1024.0;
#endif
            std::cout << "{\"run\":" << run << ",\"bytes\":" << bytes << ",\"lines\":" << buffer.line_count()
                      << ",\"chars\":" << buffer.document.length() << ",\"seconds\":" << std::chrono::duration<double>(stop-start).count()
                      << ",\"cpu_seconds\":" << cpu(after)-cpu(before) << ",\"peak_rss_mib\":" << rss << "}\n";
        }
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
