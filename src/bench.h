// bench.h - SHARED timing helpers used by every benchmark program and by the menu program.
#pragma once                                                        // include this file only once per program
#include <algorithm>                                                // std::sort, used to find the median
#include <chrono>                                                   // std::chrono::steady_clock, the stopwatch
#include <cstdarg>                                                  // va_list, so the CSV writer can take printf-style arguments
#include <cstdio>                                                   // FILE, fopen, fprintf, fclose
#include <cstdlib>                                                  // std::exit
#include <filesystem>                                               // create the output folder if it does not exist
#include <string>                                                   // std::string for file paths
#include <vector>                                                   // std::vector to hold repeated timings

// Runs fn() once and returns how many milliseconds it took.
template <typename F>                                               // F can be any callable (a lambda in our case)
double timeMs(F&& fn) {                                             // fn = the work we want to measure
    auto start = std::chrono::steady_clock::now();                  // read the stopwatch BEFORE the work (steady_clock never jumps backwards)
    fn();                                                           // run the work being measured
    auto end = std::chrono::steady_clock::now();                    // read the stopwatch AFTER the work
    return std::chrono::duration<double, std::milli>(end - start).count();   // subtract the two readings and express the result in milliseconds
}                                                                   // end of timeMs

// Median of a list of timings: the middle value after sorting (ignores one unlucky slow run).
inline double medianOf(std::vector<double> v) {                     // v is copied on purpose, so the caller's list is not reordered
    std::sort(v.begin(), v.end());                                  // put the timings in increasing order
    return v[v.size() / 2];                                         // the middle one
}                                                                   // end of medianOf

// Anything written here counts as "used", so the compiler cannot delete the measured work as pointless.
inline volatile long long g_sink = 0;                               // volatile = the compiler must really store every write
inline void sink(long long x) { g_sink = g_sink + x; }              // fold a result into the sink

// Tiny CSV writer: creates the folder, writes a header line, then one line per row().
class Csv {                                                         // a small class that owns one open file
public:                                                             // everything below can be used from outside
    Csv(const std::string& path, const char* header) {              // constructor: opens the file and writes the column names
        std::filesystem::path p(path);                              // treat the text as a file path
        if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path());   // make the folder (for example results/) if needed
        f_ = std::fopen(path.c_str(), "w");                         // open the file for writing as text
        if (!f_) { std::fprintf(stderr, "cannot write %s\n", path.c_str()); std::exit(1); }   // stop with a message if it cannot be created
        std::fprintf(f_, "%s\n", header);                           // first line = the column names
    }                                                               // end of the constructor
    ~Csv() { if (f_) std::fclose(f_); }                             // destructor: close the file automatically when the object goes away
    Csv(const Csv&) = delete;                                       // forbid copying (two objects must not close the same file)
    Csv& operator=(const Csv&) = delete;                            // forbid assignment for the same reason
    void row(const char* fmt, ...) {                                // printf-style: csv.row("%s,%zu,%.3f", ...)
        va_list ap; va_start(ap, fmt);                              // start reading the extra arguments
        std::vfprintf(f_, fmt, ap);                                 // write them using the format string
        va_end(ap);                                                 // finish reading the extra arguments
        std::fputc('\n', f_);                                       // end the line
        std::fflush(f_);                                            // push it to disk now, so a stopped run still leaves usable results
    }                                                               // end of row
private:                                                            // only the class itself can touch this
    FILE* f_ = nullptr;                                             // the open file
};                                                                  // end of the Csv class
