// bench.h - SHARED timing helpers used by every benchmark program.
// Rules that keep the timings honest:
//   * only the operation itself is inside the timer (build/copy data OUTSIDE it)
//   * every run is repeated and the MEDIAN is reported (one run can be disturbed by other programs)
//   * results are pushed into a volatile "sink" so -O2 cannot delete work whose result is unused
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

// Runs fn() once and returns how many milliseconds it took (steady_clock never jumps backwards).
template <typename F>
double timeMs(F&& fn) {
    auto start = std::chrono::steady_clock::now();      // stopwatch start
    fn();                                               // the work being measured
    auto end = std::chrono::steady_clock::now();        // stopwatch stop
    return std::chrono::duration<double, std::milli>(end - start).count();
}

// Median of a list of timings (the middle value after sorting).
inline double medianOf(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

// Anything written here is "used", so the compiler cannot optimize the measured work away.
inline volatile long long g_sink = 0;
inline void sink(long long x) { g_sink = g_sink + x; }

// Tiny CSV writer. It creates the output folder if needed and flushes after every row,
// so a long run that is stopped early still leaves usable results.
class Csv {
public:
    Csv(const std::string& path, const char* header) {
        std::filesystem::path p(path);
        if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path());
        f_ = std::fopen(path.c_str(), "w");
        if (!f_) { std::fprintf(stderr, "cannot write %s\n", path.c_str()); std::exit(1); }
        std::fprintf(f_, "%s\n", header);
    }
    ~Csv() { if (f_) std::fclose(f_); }
    Csv(const Csv&) = delete;
    Csv& operator=(const Csv&) = delete;
    void row(const char* fmt, ...) {                    // printf-style: csv.row("%s,%zu,%.3f", ...)
        va_list ap; va_start(ap, fmt);
        std::vfprintf(f_, fmt, ap);
        va_end(ap);
        std::fputc('\n', f_);
        std::fflush(f_);
    }
private:
    FILE* f_ = nullptr;
};
