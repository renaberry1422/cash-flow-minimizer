// bench_sort_settle.cpp - PARTNER B. Times the sorting algorithms and the settlement engine.
// Build: g++ -std=c++17 -O2 bench_sort_settle.cpp -o bench_sort_settle
// Run:   ./bench_sort_settle data/friends_1k.bin ... [--repeats 5] [--out results] [--worst-max 32000]
// Output: results/sort_results.csv, results/worstcase.csv, results/settle_results.csv
#include <cmath>                                                    // log2
#include <functional>                                               // std::function, to store the sort algorithms in a list
#include <iostream>                                                 // cerr for the usage message
#include <random>                                                   // mt19937_64
#include <string>                                                   // std::string
#include "bench.h"                                                  // timeMs, medianOf, sink, Csv
#include "settle.h"                                                 // settlement engine
#include "sorts.h"                                                  // sorting algorithms
#include "txn_io.h"                                                 // Txn and loadTxns
using namespace std;                                                // lets us write vector instead of std::vector

struct SortAlgo { const char* name; function<void(vector<Txn>&)> run; };   // a named sorting algorithm

static vector<SortAlgo> algorithms() {                              // the list of algorithms to compare
    return {                                                        // each sorts by amount
        {"quicksort", [](vector<Txn>& a) { quickSort(a, ByAmount{}); }},   // ours: random pivot, 3-way partition
        {"mergesort", [](vector<Txn>& a) { mergeSort(a, ByAmount{}); }},   // ours: merge sort
        {"heapsort",  [](vector<Txn>& a) { heapSort(a, ByAmount{}); }},    // ours: heap sort
        {"radixsort", [](vector<Txn>& a) { radixSort(a, ByAmount{}); }},   // ours: radix sort (not taught in class)
        {"std_sort",  [](vector<Txn>& a) { stdSort(a, ByAmount{}); }},     // library sort: reference line only
    };                                                              // end of the list
}                                                                   // end of algorithms

// ---------------------------------------------------------------- sorting experiments
static void benchSorts(const vector<Txn>& data, Csv& csv, int reps) {
    const size_t N = data.size();                                   // dataset size
    const double nlogn = (double)N * log2((double)max<size_t>(N, 2));   // n log n, to show time / (n log n) is flat for O(n log n) algorithms
    for (const char* scenario : {"random", "sorted", "reverse", "all_equal"}) {   // four kinds of input
        vector<Txn> base = data;                                    // amounts are random in the file
        string sc = scenario;                                       // easier to compare as a string
        if (sc == "sorted")         stdSort(base, ByAmount{});      // already in order
        else if (sc == "reverse")   { stdSort(base, ByAmount{}); reverse(base.begin(), base.end()); }   // in the opposite order
        else if (sc == "all_equal") for (Txn& t : base) t.cents = 1000;   // every amount identical
        for (const SortAlgo& algo : algorithms()) {                 // try each algorithm on this input
            vector<double> t;                                       // timings of the repeats
            bool ok = true;                                         // did every repeat produce a sorted result?
            for (int r = 0; r < reps; ++r) {                        // repeat for a stable median
                vector<Txn> work = base;                            // copy OUTSIDE the timer so we never sort already-sorted input by accident
                t.push_back(timeMs([&] { algo.run(work); }));       // time only the sort
                ok = ok && isSortedBy(work, ByAmount{});            // verify the result
                sink(work[N / 2].cents);                            // use the result
            }                                                       // end of the repeats
            double ms = medianOf(t);                                // median time
            csv.row("%s,%s,%zu,%.4f,%d,%.4f", scenario, algo.name, N, ms, ok ? 1 : 0, ms * 1e6 / nlogn);   // CSV row
            printf("  %-9s %-10s N=%-8zu %10.3f ms  %s\n", scenario, algo.name, N, ms, ok ? "" : "NOT SORTED!");   // screen line
        }                                                           // end of the algorithm loop
    }                                                               // end of the scenario loop
}                                                                   // end of benchSorts

// ---------------------------------------------------------------- worst case: naive quicksort vs our quicksort
static void benchWorstCase(Csv& csv, int reps, size_t maxN) {
    printf("\n=== worst case: last-element-pivot quicksort vs our randomized 3-way quicksort ===\n");   // heading
    for (size_t N = 1000; N <= maxN; N *= 2) {                      // sizes 1000, 2000, 4000, ... (doubling shows O(n^2) growth clearly)
        mt19937_64 rng(7);                                          // seeded generator
        vector<Txn> rnd(N);                                         // random amounts
        for (size_t i = 0; i < N; ++i) rnd[i] = Txn{(int64_t)(rng() % 1000000) + 1, 0, (int32_t)i, CUNY_ID_MIN, CUNY_ID_MIN + 1, 0};   // simple records
        vector<Txn> sorted = rnd; stdSort(sorted, ByAmount{});      // the same data, already sorted
        vector<Txn> equal = rnd; for (Txn& t : equal) t.cents = 1000;   // the same data, all amounts equal
        struct Case { const char* name; const vector<Txn>* base; } cases[] = {{"random", &rnd}, {"sorted", &sorted}, {"all_equal", &equal}};   // the inputs
        for (const Case& c : cases) {                               // each input
            for (int which = 0; which < 2; ++which) {               // 0 = naive quicksort, 1 = ours
                vector<double> t;                                   // timings of the repeats
                for (int r = 0; r < reps; ++r) {                    // repeat for a stable median
                    vector<Txn> work = *c.base;                     // copy OUTSIDE the timer
                    t.push_back(timeMs([&] { if (which == 0) naiveQuickSort(work, ByAmount{}); else quickSort(work, ByAmount{}); }));   // time the sort
                    sink(work[N / 2].cents);                        // use the result
                }                                                   // end of the repeats
                double ms = medianOf(t);                            // median time
                const char* name = which == 0 ? "naive_quicksort" : "our_quicksort";   // label
                csv.row("%s,%s,%zu,%.4f", c.name, name, N, ms);     // CSV row
                printf("  %-9s %-16s N=%-7zu %10.3f ms\n", c.name, name, N, ms);   // screen line
            }                                                       // end of the which loop
        }                                                           // end of the case loop
    }                                                               // end of the size loop
}                                                                   // end of benchWorstCase

// ---------------------------------------------------------------- settlement experiment
static void benchSettle(const vector<Txn>& data, const Header& h, Csv& csv, int reps) {
    const size_t N = data.size();                                   // dataset size
    vector<long long> net;                                          // net balance per CUNY ID slot
    vector<vector<Balance>> groups;                                 // friend groups with nonzero balances
    vector<Pay> pays;                                               // payments produced
    vector<double> t;                                               // timings of the repeats

    for (int r = 0; r < reps; ++r) t.push_back(timeMs([&] { net = buildNet(data); }));   // time computing every net balance
    double netMs = medianOf(t); t.clear();                          // median, then reset
    for (int r = 0; r < reps; ++r) t.push_back(timeMs([&] { groups = groupBalances(data, net); }));   // time finding the friend groups
    double groupMs = medianOf(t); t.clear();                        // median, then reset

    size_t people = 0;                                              // how many people have a nonzero balance
    for (const auto& g : groups) people += g.size();                // add up the group sizes

    for (int r = 0; r < reps; ++r)                                  // greedy, group by group (people only pay inside their own friend group)
        t.push_back(timeMs([&] { pays.clear(); for (const auto& g : groups) { auto p = greedySettle(g); pays.insert(pays.end(), p.begin(), p.end()); } }));
    double greedyMs = medianOf(t); t.clear();                       // median, then reset
    sink((long long)pays.size());                                   // use the result

    vector<vector<long long>> small;                                // groups small enough for the exact DP (<= 20 people)
    size_t skipped = 0, greedyOnExact = 0;                          // groups too big for the DP, and greedy's payments on the small ones
    for (const auto& g : groups) {                                  // look at every group
        if (g.size() > 20) { ++skipped; continue; }                 // too big: 2^n subsets would be far too many
        vector<long long> amts;                                     // just the balances
        for (const Balance& b : g) amts.push_back(b.amt);           // collect them
        small.push_back(amts);                                      // remember the group
        greedyOnExact += greedySettle(g).size();                    // payments greedy needs for this group
    }                                                               // end of the loop
    size_t optimal = 0;                                             // payments the exact DP needs in total
    for (int r = 0; r < reps; ++r)                                  // time the exact DP on every small group
        t.push_back(timeMs([&] { optimal = 0; for (const auto& amts : small) optimal += (size_t)exactMinPayments(amts); }));
    double dpMs = small.empty() ? 0.0 : medianOf(t);                // median (0 if there was nothing to solve)
    t.clear();                                                      // reset
    sink((long long)optimal);                                       // use the result

    vector<Balance> all;                                            // everybody with a nonzero balance, ignoring groups
    for (const auto& g : groups) all.insert(all.end(), g.begin(), g.end());   // flatten
    vector<Pay> globalPays;                                         // payments if anyone could pay anyone
    for (int r = 0; r < reps; ++r) t.push_back(timeMs([&] { globalPays = greedySettle(all); }));   // time the heap algorithm on everybody at once
    double globalMs = medianOf(t);                                  // median

    bool verified = verifySettlement(net, pays) && verifySettlement(net, globalPays);   // both settlements must leave everyone at exactly 0

    csv.row("%zu,%u,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%.4f,%.4f,%.4f,%.4f,%.4f,%d",   // one CSV row for this dataset
            N, h.people, people, groups.size(), pays.size(), small.size(), skipped, greedyOnExact, optimal,
            globalPays.size(), netMs, groupMs, greedyMs, dpMs, globalMs, verified ? 1 : 0);
    printf("  transactions in the file ............ %zu\n", N);   // how many transactions we started with
    printf("  people with a nonzero balance ....... %zu in %zu friend groups\n", people, groups.size());   // who still owes money
    printf("  payments after greedy (per group) ... %zu   (%.2f%% of the original count)\n", pays.size(), 100.0 * (double)pays.size() / (double)N);   // the result
    if (!small.empty())                                             // only if the DP ran on something
        printf("  exact optimum on the %zu groups <= 20 people: %zu payments vs greedy %zu on the same groups\n", small.size(), optimal, greedyOnExact);
    if (skipped) printf("  %zu group(s) had more than 20 nonzero balances: DP skipped, greedy only\n", skipped);   // mention what was skipped
    printf("  greedy if anyone could pay anyone ... %zu payments (%.3f ms)\n", globalPays.size(), globalMs);   // the one-big-group version
    printf("  time: net %.3f ms | groups %.3f ms | greedy %.3f ms | DP %.3f ms\n", netMs, groupMs, greedyMs, dpMs);   // timings
    printf("  every balance exactly 0 after settling: %s\n", verified ? "YES" : "NO  <-- BUG");   // the correctness check
}                                                                   // end of benchSettle

int main(int argc, char** argv) {                                   // program starts here
    int reps = 5;                                                   // how many times each measurement is repeated
    size_t worstMax = 32000;                                        // biggest size for the worst-case test (the naive sort is slow)
    string outDir = "results";                                      // where the CSV files go
    vector<string> files;                                           // the data files to benchmark
    for (int i = 1; i < argc; ++i) {                                // read the command-line words
        string a = argv[i];                                         // the current word
        if (a == "--repeats" && i + 1 < argc) reps = max(1, atoi(argv[++i]));   // --repeats N
        else if (a == "--out" && i + 1 < argc) outDir = argv[++i];  // --out folder
        else if (a == "--worst-max" && i + 1 < argc) worstMax = (size_t)atoll(argv[++i]);   // --worst-max N
        else files.push_back(a);                                    // anything else is a data file
    }                                                               // end of argument parsing
    if (files.empty()) { cerr << "usage: " << argv[0] << " data1.bin [data2.bin ...] [--repeats 5] [--out results] [--worst-max 32000]\n"; return 1; }   // need a file

    Csv sortCsv(outDir + "/sort_results.csv", "scenario,algorithm,N,median_ms,sorted_ok,ns_per_nlogn");   // sorting results
    Csv worstCsv(outDir + "/worstcase.csv", "scenario,algorithm,N,median_ms");   // worst-case results
    Csv settleCsv(outDir + "/settle_results.csv",                   // settlement results
                  "N,people_in_file,people_nonzero,groups,greedy_payments,groups_exact,groups_skipped,"
                  "greedy_on_exact_groups,optimal_on_exact_groups,greedy_global_payments,net_ms,group_ms,greedy_ms,dp_ms,greedy_global_ms,verified");
    for (const string& f : files) {                                 // benchmark each data file
        Header h;                                                   // receives the file header
        vector<Txn> data = loadTxns(f, h);                          // load the saved dataset
        printf("\n=== %s: N = %zu records, %d repeats ===\n", f.c_str(), data.size(), reps);   // announce the file
        printf("-- sorting by amount --\n");                        // section heading
        benchSorts(data, sortCsv, reps);                            // time the sorts
        printf("-- settlement --\n");                               // section heading
        benchSettle(data, h, settleCsv, reps);                      // time the settlement
    }                                                               // end of the file loop
    benchWorstCase(worstCsv, reps, worstMax);                       // naive vs our quicksort
    printf("\nsaved CSVs in %s/ (checksum %lld)\n", outDir.c_str(), (long long)g_sink);   // report where the results are
    return 0;                                                       // success
}                                                                   // end of main
