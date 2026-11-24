// bench_sort_settle.cpp - PARTNER B. Times the sorting algorithms and the settlement engine.
//
// Build: g++ -std=c++17 -O2 bench_sort_settle.cpp -o bench_sort_settle
// Run:   ./bench_sort_settle data/friends_1k.bin data/friends_10k.bin ... [--repeats 5] [--out results] [--worst-max 32000]
// Output: results/sort_results.csv, results/worstcase.csv, results/settle_results.csv
#include <cmath>
#include <functional>
#include <iostream>
#include <random>
#include <string>
#include "bench.h"
#include "settle.h"
#include "sorts.h"
#include "txn_io.h"
using namespace std;

struct SortAlgo { const char* name; function<void(vector<Txn>&)> run; };

static vector<SortAlgo> algorithms() {
    return {
        {"quicksort", [](vector<Txn>& a) { quickSort(a, ByAmount{}); }},
        {"mergesort", [](vector<Txn>& a) { mergeSort(a, ByAmount{}); }},
        {"heapsort",  [](vector<Txn>& a) { heapSort(a, ByAmount{}); }},
        {"radixsort", [](vector<Txn>& a) { radixSort(a, ByAmount{}); }},
        {"std_sort",  [](vector<Txn>& a) { stdSort(a, ByAmount{}); }},     // reference line only
    };
}

// ---------------------------------------------------------------- sorting experiments
static void benchSorts(const vector<Txn>& data, Csv& csv, int reps) {
    const size_t N = data.size();
    const double nlogn = (double)N * log2((double)max<size_t>(N, 2));
    for (const char* scenario : {"random", "sorted", "reverse", "all_equal"}) {
        vector<Txn> base = data;                        // amounts are random in the file
        string sc = scenario;
        if (sc == "sorted")         stdSort(base, ByAmount{});
        else if (sc == "reverse")   { stdSort(base, ByAmount{}); reverse(base.begin(), base.end()); }
        else if (sc == "all_equal") for (Txn& t : base) t.cents = 1000;
        for (const SortAlgo& algo : algorithms()) {
            vector<double> t;
            bool ok = true;
            for (int r = 0; r < reps; ++r) {
                vector<Txn> work = base;                // copy OUTSIDE the timer: never time an already-sorted input by accident
                t.push_back(timeMs([&] { algo.run(work); }));
                ok = ok && isSortedBy(work, ByAmount{});
                sink(work[N / 2].cents);
            }
            double ms = medianOf(t);
            csv.row("%s,%s,%zu,%.4f,%d,%.4f", scenario, algo.name, N, ms, ok ? 1 : 0, ms * 1e6 / nlogn);
            printf("  %-9s %-10s N=%-8zu %10.3f ms  %s\n", scenario, algo.name, N, ms, ok ? "" : "NOT SORTED!");
        }
    }
}

// ---------------------------------------------------------------- worst case: naive vs our quicksort
static void benchWorstCase(Csv& csv, int reps, size_t maxN) {
    printf("\n=== worst case: last-element-pivot quicksort vs our randomized 3-way quicksort ===\n");
    for (size_t N = 1000; N <= maxN; N *= 2) {
        mt19937_64 rng(7);
        vector<Txn> rnd(N);
        for (size_t i = 0; i < N; ++i) rnd[i] = Txn{(int64_t)(rng() % 1000000) + 1, 0, (int32_t)i, 0, 1, 0};
        vector<Txn> sorted = rnd; stdSort(sorted, ByAmount{});
        vector<Txn> equal = rnd; for (Txn& t : equal) t.cents = 1000;
        struct Case { const char* name; const vector<Txn>* base; } cases[] = {{"random", &rnd}, {"sorted", &sorted}, {"all_equal", &equal}};
        for (const Case& c : cases) {
            for (int which = 0; which < 2; ++which) {
                vector<double> t;
                for (int r = 0; r < reps; ++r) {
                    vector<Txn> work = *c.base;
                    t.push_back(timeMs([&] { if (which == 0) naiveQuickSort(work, ByAmount{}); else quickSort(work, ByAmount{}); }));
                    sink(work[N / 2].cents);
                }
                double ms = medianOf(t);
                const char* name = which == 0 ? "naive_quicksort" : "our_quicksort";
                csv.row("%s,%s,%zu,%.4f", c.name, name, N, ms);
                printf("  %-9s %-16s N=%-7zu %10.3f ms\n", c.name, name, N, ms);
            }
        }
    }
}

// ---------------------------------------------------------------- settlement experiment
static void benchSettle(const vector<Txn>& data, const Header& h, Csv& csv, int reps) {
    const size_t N = data.size();
    const int off = idOffset(data);
    const size_t span = off ? 10000 : h.banks;
    vector<long long> net;
    vector<vector<Balance>> groups;
    vector<Pay> pays;
    vector<double> t;

    for (int r = 0; r < reps; ++r) t.push_back(timeMs([&] { net = buildNet(data, span, off); }));
    double netMs = medianOf(t); t.clear();
    for (int r = 0; r < reps; ++r) t.push_back(timeMs([&] { groups = groupBalances(data, net, off); }));
    double groupMs = medianOf(t); t.clear();

    size_t people = 0;
    for (const auto& g : groups) people += g.size();

    // greedy, group by group (people only pay inside their own friend group)
    for (int r = 0; r < reps; ++r)
        t.push_back(timeMs([&] { pays.clear(); for (const auto& g : groups) { auto p = greedySettle(g); pays.insert(pays.end(), p.begin(), p.end()); } }));
    double greedyMs = medianOf(t); t.clear();
    sink((long long)pays.size());

    // exact DP on every group small enough (<= 20 people with a nonzero balance)
    vector<vector<long long>> small;
    size_t skipped = 0, greedyOnExact = 0;
    for (const auto& g : groups) {
        if (g.size() > 20) { ++skipped; continue; }
        vector<long long> amts;
        for (const Balance& b : g) amts.push_back(b.amt);
        small.push_back(amts);
        greedyOnExact += greedySettle(g).size();
    }
    size_t optimal = 0;
    for (int r = 0; r < reps; ++r)
        t.push_back(timeMs([&] { optimal = 0; for (const auto& amts : small) optimal += (size_t)exactMinPayments(amts); }));
    double dpMs = small.empty() ? 0.0 : medianOf(t);
    t.clear();
    sink((long long)optimal);

    // greedy with everybody allowed to pay everybody (ignores groups): shows the heap algorithm at full scale
    vector<Balance> all;
    for (const auto& g : groups) all.insert(all.end(), g.begin(), g.end());
    vector<Pay> globalPays;
    for (int r = 0; r < reps; ++r) t.push_back(timeMs([&] { globalPays = greedySettle(all); }));
    double globalMs = medianOf(t);

    bool verified = verifySettlement(net, pays) && verifySettlement(net, globalPays);

    csv.row("%zu,%u,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%zu,%.4f,%.4f,%.4f,%.4f,%.4f,%d",
            N, h.banks, people, groups.size(), pays.size(), small.size(), skipped, greedyOnExact, optimal,
            globalPays.size(), netMs, groupMs, greedyMs, dpMs, globalMs, verified ? 1 : 0);
    printf("  transactions in the file ............ %zu\n", N);
    printf("  people with a nonzero balance ....... %zu in %zu friend groups\n", people, groups.size());
    printf("  payments after greedy (per group) ... %zu   (%.2f%% of the original count)\n", pays.size(), 100.0 * (double)pays.size() / (double)N);
    if (!small.empty())
        printf("  exact optimum on the %zu groups <= 20 people: %zu payments vs greedy %zu on the same groups\n", small.size(), optimal, greedyOnExact);
    if (skipped) printf("  %zu group(s) had more than 20 nonzero balances: DP skipped, greedy only\n", skipped);
    printf("  greedy if anyone could pay anyone ... %zu payments (%.3f ms)\n", globalPays.size(), globalMs);
    printf("  time: net %.3f ms | groups %.3f ms | greedy %.3f ms | DP %.3f ms\n", netMs, groupMs, greedyMs, dpMs);
    printf("  every balance exactly 0 after settling: %s\n", verified ? "YES" : "NO  <-- BUG");
}

int main(int argc, char** argv) {
    int reps = 5;
    size_t worstMax = 32000;
    string outDir = "results";
    vector<string> files;
    for (int i = 1; i < argc; ++i) {
        string a = argv[i];
        if (a == "--repeats" && i + 1 < argc) reps = max(1, atoi(argv[++i]));
        else if (a == "--out" && i + 1 < argc) outDir = argv[++i];
        else if (a == "--worst-max" && i + 1 < argc) worstMax = (size_t)atoll(argv[++i]);
        else files.push_back(a);
    }
    if (files.empty()) { cerr << "usage: " << argv[0] << " data1.bin [data2.bin ...] [--repeats 5] [--out results] [--worst-max 32000]\n"; return 1; }

    Csv sortCsv(outDir + "/sort_results.csv", "scenario,algorithm,N,median_ms,sorted_ok,ns_per_nlogn");
    Csv worstCsv(outDir + "/worstcase.csv", "scenario,algorithm,N,median_ms");
    Csv settleCsv(outDir + "/settle_results.csv",
                  "N,parties,people_nonzero,groups,greedy_payments,groups_exact,groups_skipped,"
                  "greedy_on_exact_groups,optimal_on_exact_groups,greedy_global_payments,net_ms,group_ms,greedy_ms,dp_ms,greedy_global_ms,verified");
    for (const string& f : files) {
        Header h;
        vector<Txn> data = loadTxns(f, h);
        printf("\n=== %s: N = %zu records, %d repeats ===\n", f.c_str(), data.size(), reps);
        printf("-- sorting by amount --\n");
        benchSorts(data, sortCsv, reps);
        printf("-- settlement --\n");
        benchSettle(data, h, settleCsv, reps);
    }
    benchWorstCase(worstCsv, reps, worstMax);
    printf("\nsaved CSVs in %s/ (checksum %lld)\n", outDir.c_str(), (long long)g_sink);
    return 0;
}
