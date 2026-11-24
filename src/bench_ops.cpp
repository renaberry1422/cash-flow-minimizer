// bench_ops.cpp - PARTNER A. Times insert / delete / search on every data structure.
//
// Build: g++ -std=c++17 -O2 bench_ops.cpp -o bench_ops
// Run:   ./bench_ops data/friends_1k.bin data/friends_10k.bin ... [--repeats 5] [--out results]
// Output: results/ops_results.csv   (experiment, structure, N, ops, median_ms, per_op_us)
//
// Fair-timing rules used here: records are inserted in SHUFFLED order; each store is built OUTSIDE the timer;
// every experiment is repeated and the median is kept. Structures whose delete/search is O(n) get a smaller
// workload (otherwise 1M records would take hours), so compare the per_op_us column, not total time.
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <type_traits>
#include "bench.h"
#include "search.h"
#include "sorts.h"
#include "structures.h"
#include "txn_io.h"
using namespace std;

static vector<Txn> shuffledCopy(const vector<Txn>& v, uint64_t seed) {
    vector<Txn> c = v;
    mt19937_64 rng(seed);
    shuffle(c.begin(), c.end(), rng);
    return c;
}

// Q random lookups: 90% ids that exist, 10% ids that do not (to test the "not found" path).
static vector<int> makeQueries(const vector<Txn>& data, size_t Q, uint64_t seed) {
    mt19937_64 rng(seed);
    vector<int> q(Q);
    for (size_t i = 0; i < Q; ++i)
        q[i] = (i % 10 == 9) ? (int)(data.size() + rng() % data.size()) : data[rng() % data.size()].id;
    return q;
}

struct Emit {                                           // prints a progress line and appends a CSV row
    Csv& csv; size_t N;
    void operator()(const char* experiment, const char* structure, size_t ops, double ms) const {
        double perOpUs = ms * 1000.0 / (double)ops;
        csv.row("%s,%s,%zu,%zu,%.4f,%.4f", experiment, structure, N, ops, ms, perOpUs);
        printf("  %-14s %-13s ops=%-8zu median=%10.3f ms  (%.4f us/op)\n", experiment, structure, ops, ms, perOpUs);
    }
};

// Runs insert / delete / search on any store type S. Returns the per-search time (us) so the caller can
// work out the sort-then-binary-search crossover point.
template <class S>
double benchStore(const vector<Txn>& data, const Emit& emit, int reps) {
    const size_t N = data.size();
    const vector<Txn> ins = shuffledCopy(data, 1);      // insertion order
    const vector<Txn> del = shuffledCopy(data, 2);      // which ids get deleted
    size_t D = max<size_t>(1, N / 10);                  // delete 10% of the records ...
    size_t Q = 100000;                                  // ... and run 100,000 lookups
    if (S::kLinear) {                                   // O(n) structures: cap the work at ~3e8 steps
        size_t budget = 300000000ULL / N;
        D = min(D, max<size_t>(50, budget));
        Q = min(Q, max<size_t>(100, budget));
    }
    D = min(D, N);
    const vector<int> q = makeQueries(data, Q, 3);

    vector<double> t;
    // ---- INSERT all N records
    for (int r = 0; r < reps; ++r) {
        unique_ptr<S> s(new S);
        t.push_back(timeMs([&] { for (const Txn& x : ins) s->insert(x); }));
        sink((long long)s->size());
    }
    emit("insert", S::name(), N, medianOf(t));

    // ---- DELETE D random records (a fresh, full store is built OUTSIDE the timer each repeat)
    t.clear();
    for (int r = 0; r < reps; ++r) {
        unique_ptr<S> s(new S);
        for (const Txn& x : ins) s->insert(x);
        long long removed = 0;
        t.push_back(timeMs([&] { for (size_t i = 0; i < D; ++i) removed += s->remove(del[i].id); }));
        sink(removed);
    }
    emit("delete", S::name(), D, medianOf(t));

    // ---- SEARCH Q lookups (store is not modified, so build once)
    unique_ptr<S> s(new S);
    for (const Txn& x : ins) s->insert(x);
    t.clear();
    for (int r = 0; r < reps; ++r) {
        long long acc = 0;
        t.push_back(timeMs([&] { for (int id : q) { const Txn* p = s->search(id); acc += p ? p->cents : -1; } }));
        sink(acc);
    }
    double searchMs = medianOf(t);
    emit("search", S::name(), Q, searchMs);

    // ---- heap only: removing the maximum is the operation a heap is good at, O(log n)
    if constexpr (is_same_v<S, HeapStore>) {
        size_t P = max<size_t>(1, N / 10);
        t.clear();
        for (int r = 0; r < reps; ++r) {
            unique_ptr<S> h(new S);
            for (const Txn& x : ins) h->insert(x);
            long long acc = 0;
            t.push_back(timeMs([&] { Txn out{}; for (size_t i = 0; i < P; ++i) { h->popMax(out); acc += out.cents; } }));
            sink(acc);
        }
        emit("pop_max", S::name(), P, medianOf(t));
    }
    return searchMs * 1000.0 / (double)Q;
}

// Sorted-array searches. Binary / interpolation search need the array sorted by id first, so we also time
// that one-off sort and work out how many searches it takes to pay for itself.
static void benchSortedArray(const vector<Txn>& data, const Emit& emit, int reps, double linearUs) {
    const size_t N = data.size();
    const vector<Txn> base = shuffledCopy(data, 4);
    vector<double> t;
    for (int r = 0; r < reps; ++r) {
        vector<Txn> work = base;                        // copy OUTSIDE the timer
        t.push_back(timeMs([&] { quickSort(work, ById{}); }));
        sink(work[N / 2].id);
    }
    double sortMs = medianOf(t);
    emit("sort_by_id", "array", N, sortMs);

    vector<Txn> sorted = base;
    quickSort(sorted, ById{});
    const size_t Q = 100000;
    const vector<int> q = makeQueries(data, Q, 3);

    t.clear();
    for (int r = 0; r < reps; ++r) {
        long long acc = 0;
        t.push_back(timeMs([&] { for (int id : q) acc += binarySearchId(sorted, id); }));
        sink(acc);
    }
    double binMs = medianOf(t);
    emit("search_binary", "sorted_array", Q, binMs);

    t.clear();
    for (int r = 0; r < reps; ++r) {
        long long acc = 0;
        t.push_back(timeMs([&] { for (int id : q) acc += interpolationSearchId(sorted, id); }));
        sink(acc);
    }
    emit("search_interp", "sorted_array", Q, medianOf(t));

    double binUs = binMs * 1000.0 / (double)Q;
    if (linearUs > binUs)
        printf("  >> crossover: sorting once (%.1f ms) beats repeated linear search after about %.0f searches\n",
               sortMs, sortMs * 1000.0 / (linearUs - binUs));
}

int main(int argc, char** argv) {
    int reps = 5;
    string outDir = "results";
    vector<string> files;
    for (int i = 1; i < argc; ++i) {
        string a = argv[i];
        if (a == "--repeats" && i + 1 < argc) reps = max(1, atoi(argv[++i]));
        else if (a == "--out" && i + 1 < argc) outDir = argv[++i];
        else files.push_back(a);
    }
    if (files.empty()) { cerr << "usage: " << argv[0] << " data1.bin [data2.bin ...] [--repeats 5] [--out results]\n"; return 1; }

    Csv csv(outDir + "/ops_results.csv", "experiment,structure,N,ops,median_ms,per_op_us");
    for (const string& f : files) {
        Header h;
        vector<Txn> data = loadTxns(f, h);
        printf("\n=== %s: N = %zu records, %d repeats ===\n", f.c_str(), data.size(), reps);
        Emit emit{csv, data.size()};
        double linearUs = benchStore<ArrayStore>(data, emit, reps);
        benchStore<ListStore>(data, emit, reps);
        benchStore<HashStore>(data, emit, reps);
        benchStore<TreeStore>(data, emit, reps);
        benchStore<HeapStore>(data, emit, reps);
        benchSortedArray(data, emit, reps, linearUs);
    }
    printf("\nsaved %s/ops_results.csv (checksum %lld)\n", outDir.c_str(), (long long)g_sink);
    return 0;
}
