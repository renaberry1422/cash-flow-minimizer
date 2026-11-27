// bench_ops.cpp - PARTNER A. Times insert / delete / search on every data structure, plus the CUNY ID search (3 algorithms).
// Build: g++ -std=c++17 -O2 bench_ops.cpp -o bench_ops
// Run:   ./bench_ops data/friends_1k.bin data/friends_10k.bin ... [--repeats 5] [--out results]
// Output: results/ops_results.csv   (experiment, structure, N, ops, median_ms, per_op_us)
// Fair-timing rules: records are inserted in SHUFFLED order; each store is built OUTSIDE the timer; every experiment is repeated
// and the median is kept. Structures whose delete/search is O(n) get a smaller workload (1M records would take hours otherwise),
// so compare the per_op_us column, not the total time.
#include <iostream>                                                 // cerr for the usage message
#include <memory>                                                   // unique_ptr
#include <random>                                                   // mt19937_64 and shuffle
#include <string>                                                   // std::string
#include <type_traits>                                              // is_same_v
#include "bench.h"                                                  // timeMs, medianOf, sink, Csv
#include "search.h"                                                 // all search algorithms
#include "sorts.h"                                                  // quickSort and key structs
#include "structures.h"                                             // the five data structures
#include "txn_io.h"                                                 // Txn and loadTxns
using namespace std;                                                // lets us write vector instead of std::vector

static vector<Txn> shuffledCopy(const vector<Txn>& v, uint64_t seed) {   // a randomly reordered copy of the data
    vector<Txn> c = v;                                              // copy
    mt19937_64 rng(seed);                                           // seeded generator: the same shuffle every run
    shuffle(c.begin(), c.end(), rng);                               // mix the order
    return c;                                                       // the shuffled copy
}                                                                   // end of shuffledCopy

// Q random lookups by transaction id: 90% ids that exist, 10% ids that do not (to test the "not found" path).
static vector<int> makeQueries(const vector<Txn>& data, size_t Q, uint64_t seed) {
    mt19937_64 rng(seed);                                           // seeded generator
    vector<int> q(Q);                                               // the query list
    for (size_t i = 0; i < Q; ++i)                                  // fill it
        q[i] = (i % 10 == 9) ? (int)(data.size() + rng() % data.size()) : data[rng() % data.size()].id;   // every 10th id is missing
    return q;                                                       // the queries
}                                                                   // end of makeQueries

struct Emit {                                                       // prints a progress line and appends a CSV row
    Csv& csv; size_t N;                                             // the CSV file and the dataset size
    void operator()(const char* experiment, const char* structure, size_t ops, double ms) const {   // one result
        double perOpUs = ms * 1000.0 / (double)ops;                 // time per operation in microseconds
        csv.row("%s,%s,%zu,%zu,%.4f,%.4f", experiment, structure, N, ops, ms, perOpUs);   // write the CSV row
        printf("  %-14s %-13s ops=%-8zu median=%10.3f ms  (%.4f us/op)\n", experiment, structure, ops, ms, perOpUs);   // show it on screen
    }                                                               // end of operator()
};                                                                  // end of Emit

// Runs insert / delete / search on any store type S. Returns the per-search time (us) for the crossover calculation.
template <class S>
double benchStore(const vector<Txn>& data, const Emit& emit, int reps) {
    const size_t N = data.size();                                   // dataset size
    const vector<Txn> ins = shuffledCopy(data, 1);                  // the order in which records are inserted
    const vector<Txn> del = shuffledCopy(data, 2);                  // which records get deleted
    size_t D = max<size_t>(1, N / 10);                              // delete 10% of the records ...
    size_t Q = 100000;                                              // ... and run 100,000 lookups
    if (S::kLinear) {                                               // O(n) structures: cap the work at about 3e8 steps
        size_t budget = 300000000ULL / N;                           // how many O(n) operations fit in that budget
        D = min(D, max<size_t>(50, budget));                        // smaller delete workload
        Q = min(Q, max<size_t>(100, budget));                       // smaller search workload
    }                                                               // end of the cap
    D = min(D, N);                                                  // never delete more records than exist
    const vector<int> q = makeQueries(data, Q, 3);                  // the lookups

    vector<double> t;                                               // timings of the repeats
    for (int r = 0; r < reps; ++r) {                                // ---- INSERT all N records
        unique_ptr<S> s(new S);                                     // a fresh empty store each repeat
        t.push_back(timeMs([&] { for (const Txn& x : ins) s->insert(x); }));   // time only the insertions
        sink((long long)s->size());                                 // use the result so it cannot be optimized away
    }                                                               // end of the repeats
    emit("insert", S::name(), N, medianOf(t));                      // record the median

    t.clear();                                                      // ---- DELETE D random records
    for (int r = 0; r < reps; ++r) {                                // repeat for a stable median
        unique_ptr<S> s(new S);                                     // fresh store
        for (const Txn& x : ins) s->insert(x);                      // fill it OUTSIDE the timer
        long long removed = 0;                                      // counts successful deletions
        t.push_back(timeMs([&] { for (size_t i = 0; i < D; ++i) removed += s->remove(del[i].id); }));   // time only the deletions
        sink(removed);                                              // use the result
    }                                                               // end of the repeats
    emit("delete", S::name(), D, medianOf(t));                      // record the median

    unique_ptr<S> s(new S);                                         // ---- SEARCH Q lookups (the store is not modified, so build once)
    for (const Txn& x : ins) s->insert(x);                          // fill it OUTSIDE the timer
    t.clear();                                                      // reset the timings
    for (int r = 0; r < reps; ++r) {                                // repeat for a stable median
        long long acc = 0;                                          // accumulates results so the work is "used"
        t.push_back(timeMs([&] { for (int id : q) { const Txn* p = s->search(id); acc += p ? p->cents : -1; } }));   // time the lookups
        sink(acc);                                                  // use the result
    }                                                               // end of the repeats
    double searchMs = medianOf(t);                                  // median total search time
    emit("search", S::name(), Q, searchMs);                         // record it

    if constexpr (is_same_v<S, HeapStore>) {                        // heap only: removing the maximum is what a heap is good at, O(log n)
        size_t P = max<size_t>(1, N / 10);                          // how many maximums to pop
        t.clear();                                                  // reset the timings
        for (int r = 0; r < reps; ++r) {                            // repeat for a stable median
            unique_ptr<S> h(new S);                                 // fresh heap
            for (const Txn& x : ins) h->insert(x);                  // fill it OUTSIDE the timer
            long long acc = 0;                                      // result accumulator
            t.push_back(timeMs([&] { Txn out{}; for (size_t i = 0; i < P; ++i) { h->popMax(out); acc += out.cents; } }));   // time the pops
            sink(acc);                                              // use the result
        }                                                           // end of the repeats
        emit("pop_max", S::name(), P, medianOf(t));                 // record the median
    }                                                               // end of the heap-only part
    return searchMs * 1000.0 / (double)Q;                           // per-search time in microseconds
}                                                                   // end of benchStore

// Sorted-array searches by transaction id: binary and interpolation need the array sorted first, so we also time that one-off sort.
static void benchSortedArray(const vector<Txn>& data, const Emit& emit, int reps, double linearUs) {
    const size_t N = data.size();                                   // dataset size
    const vector<Txn> base = shuffledCopy(data, 4);                 // shuffled starting point
    vector<double> t;                                               // timings of the repeats
    for (int r = 0; r < reps; ++r) {                                // time the one-off sort
        vector<Txn> work = base;                                    // copy OUTSIDE the timer
        t.push_back(timeMs([&] { quickSort(work, ById{}); }));      // sort by transaction id
        sink(work[N / 2].id);                                       // use the result
    }                                                               // end of the repeats
    double sortMs = medianOf(t);                                    // median sort time
    emit("sort_by_id", "array", N, sortMs);                         // record it

    vector<Txn> sorted = base;                                      // the array the searches will use
    quickSort(sorted, ById{});                                      // sorted by transaction id
    const size_t Q = 100000;                                        // number of lookups
    const vector<int> q = makeQueries(data, Q, 3);                  // the lookups

    t.clear();                                                      // reset the timings
    for (int r = 0; r < reps; ++r) {                                // binary search timing
        long long acc = 0;                                          // result accumulator
        t.push_back(timeMs([&] { for (int id : q) acc += binarySearchId(sorted, id); }));   // time the lookups
        sink(acc);                                                  // use the result
    }                                                               // end of the repeats
    double binMs = medianOf(t);                                     // median
    emit("search_binary", "sorted_array", Q, binMs);                // record it

    t.clear();                                                      // reset the timings
    for (int r = 0; r < reps; ++r) {                                // interpolation search timing
        long long acc = 0;                                          // result accumulator
        t.push_back(timeMs([&] { for (int id : q) acc += interpolationSearchId(sorted, id); }));   // time the lookups
        sink(acc);                                                  // use the result
    }                                                               // end of the repeats
    emit("search_interp", "sorted_array", Q, medianOf(t));          // record it

    double binUs = binMs * 1000.0 / (double)Q;                      // binary search time per lookup
    if (linearUs > binUs)                                           // is sorting once worth it at all?
        printf("  >> crossover: sorting once (%.1f ms) beats repeated linear search after about %.0f searches\n",
               sortMs, sortMs * 1000.0 / (linearUs - binUs));       // sort cost divided by the saving per search
}                                                                   // end of benchSortedArray

// THE PROFESSOR'S SEARCH: all transactions where a CUNY ID is the payer (from), using three algorithms.
static void benchCunySearch(const vector<Txn>& data, const Emit& emit, int reps) {
    const size_t N = data.size();                                   // dataset size
    size_t Q = 2000;                                                // how many CUNY IDs to look up with the fast algorithms
    size_t budget = max<size_t>(20, 300000000ULL / N);              // linear scan is O(n) per query, so cap its workload
    size_t Ql = min(Q, budget);                                     // number of queries for the linear scan
    mt19937_64 rng(5);                                              // seeded generator
    vector<int32_t> ids(Q);                                         // the CUNY IDs to look up
    for (size_t i = 0; i < Q; ++i) ids[i] = data[rng() % N].from_cuny;   // real IDs that appear as a payer, chosen at random

    vector<double> t;                                               // timings of the repeats
    for (int r = 0; r < reps; ++r) {                                // time the one-off preparation of the binary search
        vector<Txn> keep;                                           // holds the sorted copy
        t.push_back(timeMs([&] { keep = sortedCopy(data, ByFrom{}); }));   // sort a copy by CUNY ID
        sink((long long)keep.size());                               // use the result
    }                                                               // end of the repeats
    emit("cuny_build_sort", "sorted_array", N, medianOf(t));        // record the cost

    t.clear();                                                      // reset the timings
    for (int r = 0; r < reps; ++r) {                                // time the one-off preparation of the hash index
        CunyHashIndex idx;                                          // empty index
        t.push_back(timeMs([&] { idx.build(data); }));              // build it from the data
        sink((long long)idx.from.size());                           // use the result
    }                                                               // end of the repeats
    emit("cuny_build_hash", "hash_index", N, medianOf(t));          // record the cost

    vector<Txn> sorted = sortedCopy(data, ByFrom{});                // the prepared sorted array
    CunyHashIndex idx; idx.build(data);                             // the prepared hash index

    t.clear();                                                      // reset the timings
    for (int r = 0; r < reps; ++r) {                                // algorithm 1: linear scan
        long long acc = 0;                                          // result accumulator
        t.push_back(timeMs([&] { for (size_t i = 0; i < Ql; ++i) acc += (long long)findByCunyLinear(data, ids[i], true).size(); }));   // time it
        sink(acc);                                                  // use the result
    }                                                               // end of the repeats
    emit("cuny_linear", "array", Ql, medianOf(t));                  // record it

    t.clear();                                                      // reset the timings
    for (int r = 0; r < reps; ++r) {                                // algorithm 2: binary search on the sorted copy
        long long acc = 0;                                          // result accumulator
        t.push_back(timeMs([&] { for (size_t i = 0; i < Q; ++i) acc += (long long)findByCunyBinary(sorted, ids[i], ByFrom{}).size(); }));   // time it
        sink(acc);                                                  // use the result
    }                                                               // end of the repeats
    emit("cuny_binary", "sorted_array", Q, medianOf(t));            // record it

    t.clear();                                                      // reset the timings
    for (int r = 0; r < reps; ++r) {                                // algorithm 3: hash index
        long long acc = 0;                                          // result accumulator
        t.push_back(timeMs([&] { for (size_t i = 0; i < Q; ++i) acc += (long long)idx.find(data, ids[i], true).size(); }));   // time it
        sink(acc);                                                  // use the result
    }                                                               // end of the repeats
    emit("cuny_hash", "hash_index", Q, medianOf(t));                // record it
}                                                                   // end of benchCunySearch

int main(int argc, char** argv) {                                   // program starts here
    int reps = 5;                                                   // how many times each measurement is repeated
    string outDir = "results";                                      // where the CSV goes
    vector<string> files;                                           // the data files to benchmark
    for (int i = 1; i < argc; ++i) {                                // read the command-line words
        string a = argv[i];                                         // the current word
        if (a == "--repeats" && i + 1 < argc) reps = max(1, atoi(argv[++i]));   // --repeats N
        else if (a == "--out" && i + 1 < argc) outDir = argv[++i];  // --out folder
        else files.push_back(a);                                    // anything else is a data file
    }                                                               // end of argument parsing
    if (files.empty()) { cerr << "usage: " << argv[0] << " data1.bin [data2.bin ...] [--repeats 5] [--out results]\n"; return 1; }   // need at least one file

    Csv csv(outDir + "/ops_results.csv", "experiment,structure,N,ops,median_ms,per_op_us");   // create the CSV with its column names
    for (const string& f : files) {                                 // benchmark each data file
        Header h;                                                   // receives the file header
        vector<Txn> data = loadTxns(f, h);                          // load the saved dataset (it is never regenerated)
        printf("\n=== %s: N = %zu records, %d repeats ===\n", f.c_str(), data.size(), reps);   // announce the file
        Emit emit{csv, data.size()};                                // reporter for this dataset size
        double linearUs = benchStore<ArrayStore>(data, emit, reps); // array (also gives the linear-search time per lookup)
        benchStore<ListStore>(data, emit, reps);                    // singly linked list
        benchStore<HashStore>(data, emit, reps);                    // hash table
        benchStore<TreeStore>(data, emit, reps);                    // balanced tree
        benchStore<HeapStore>(data, emit, reps);                    // max-heap
        benchSortedArray(data, emit, reps, linearUs);               // binary and interpolation search by transaction id
        benchCunySearch(data, emit, reps);                          // CUNY ID search with three algorithms
    }                                                               // end of the file loop
    printf("\nsaved %s/ops_results.csv (checksum %lld)\n", outDir.c_str(), (long long)g_sink);   // report where the results are
    return 0;                                                       // success
}                                                                   // end of main
