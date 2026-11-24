// tests.cpp - checks that every algorithm and data structure is CORRECT before you trust any timing.
// Build: g++ -std=c++17 -O2 tests.cpp -o tests      Run: ./tests
// Uses small random data generated inside the program, so it needs no data files.
#include <cstdio>
#include <functional>
#include <map>
#include <random>
#include <string>
#include "search.h"
#include "settle.h"
#include "sorts.h"
#include "structures.h"
#include "txn_io.h"
using namespace std;

static int failures = 0, checks = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { ++failures; printf("  FAIL: %s (line %d)\n", msg, __LINE__); } } while (0)

static vector<Txn> makeData(size_t n, int people, uint64_t seed, int64_t amountRange) {
    mt19937_64 rng(seed);
    vector<Txn> v(n);
    for (size_t i = 0; i < n; ++i) {
        int a = (int)(rng() % people), b = (int)(rng() % people);
        while (b == a) b = (int)(rng() % people);
        v[i] = Txn{(int64_t)(rng() % (uint64_t)amountRange) + 1, (int64_t)(rng() % 100000), (int32_t)i, a, b, 0};
    }
    return v;
}

// ---------------------------------------------------------------- sorting
static void testSorts() {
    printf("sorting algorithms...\n");
    struct Algo { const char* name; function<void(vector<Txn>&)> run; bool stable; };
    vector<Algo> algos = {
        {"quicksort", [](vector<Txn>& a) { quickSort(a, ByAmount{}); }, false},
        {"naive_quicksort", [](vector<Txn>& a) { naiveQuickSort(a, ByAmount{}); }, false},
        {"mergesort", [](vector<Txn>& a) { mergeSort(a, ByAmount{}); }, true},
        {"heapsort", [](vector<Txn>& a) { heapSort(a, ByAmount{}); }, false},
        {"radixsort", [](vector<Txn>& a) { radixSort(a, ByAmount{}); }, true},
    };
    vector<pair<string, vector<Txn>>> inputs;
    inputs.push_back({"random", makeData(5000, 50, 1, 1000000)});
    inputs.push_back({"many_duplicates", makeData(5000, 50, 2, 20)});
    auto sortedIn = makeData(3000, 50, 3, 1000000); stdSort(sortedIn, ByAmount{});
    inputs.push_back({"already_sorted", sortedIn});
    auto revIn = sortedIn; reverse(revIn.begin(), revIn.end());
    inputs.push_back({"reverse_sorted", revIn});
    auto eq = makeData(3000, 50, 4, 1000000); for (Txn& t : eq) t.cents = 777;
    inputs.push_back({"all_equal", eq});
    inputs.push_back({"empty", {}});
    inputs.push_back({"single", makeData(1, 5, 5, 100)});
    inputs.push_back({"two", makeData(2, 5, 6, 100)});

    for (auto& [scenario, in] : inputs) {
        vector<Txn> ref = in;
        stable_sort(ref.begin(), ref.end(), [](const Txn& x, const Txn& y) { return x.cents < y.cents; });
        for (const Algo& algo : algos) {
            vector<Txn> a = in;
            algo.run(a);
            string label = string(algo.name) + " on " + scenario;
            bool sameKeys = a.size() == ref.size(), samePerm = true, sameOrder = true;
            long long s1 = 0, s2 = 0;
            for (size_t i = 0; i < a.size() && sameKeys; ++i) {
                sameKeys = sameKeys && a[i].cents == ref[i].cents;
                sameOrder = sameOrder && a[i].id == ref[i].id;
                s1 += a[i].id; s2 += ref[i].id;
            }
            samePerm = (s1 == s2);
            CHECK(sameKeys && isSortedBy(a, ByAmount{}), (label + ": result is sorted and matches std::stable_sort").c_str());
            CHECK(samePerm, (label + ": no record lost or duplicated").c_str());
            if (algo.stable) CHECK(sameOrder, (label + ": stable (equal keys keep their order)").c_str());
        }
    }
    // other sort keys
    auto d = makeData(4000, 40, 9, 1000000);
    vector<Txn> a = d; quickSort(a, ByTime{});  CHECK(isSortedBy(a, ByTime{}), "quicksort by timestamp");
    a = d; radixSort(a, ByTime{});              CHECK(isSortedBy(a, ByTime{}), "radixsort by timestamp");
    a = d; heapSort(a, ById{});                 CHECK(isSortedBy(a, ById{}), "heapsort by id");
}

// ---------------------------------------------------------------- data structures
template <class S>
static void testStore(const vector<Txn>& data) {
    S s;
    vector<Txn> order = data;
    mt19937_64 rng(11);
    shuffle(order.begin(), order.end(), rng);
    for (const Txn& t : order) s.insert(t);
    string n = S::name();
    CHECK(s.size() == data.size(), (n + ": size after inserts").c_str());
    bool allFound = true;
    for (const Txn& t : data) { const Txn* p = s.search(t.id); allFound = allFound && p && p->cents == t.cents && p->id == t.id; }
    CHECK(allFound, (n + ": every inserted id is found with the right data").c_str());
    CHECK(s.search((int)data.size() + 5) == nullptr, (n + ": missing id returns nullptr").c_str());
    CHECK(s.search(-1) == nullptr, (n + ": negative id returns nullptr").c_str());
    size_t removed = 0; bool removeOk = true;
    for (const Txn& t : data) if (t.id % 2 == 0) { removeOk = removeOk && s.remove(t.id); ++removed; }
    CHECK(removeOk, (n + ": remove() true for present ids").c_str());
    CHECK(s.size() == data.size() - removed, (n + ": size after removals").c_str());
    bool state = true;
    for (const Txn& t : data) { bool present = s.search(t.id) != nullptr; state = state && (present == (t.id % 2 == 1)); }
    CHECK(state, (n + ": removed ids are gone, the rest remain").c_str());
    CHECK(!s.remove(0), (n + ": removing an already-removed id returns false").c_str());
}

static void testStores() {
    printf("data structures...\n");
    auto data = makeData(3000, 40, 21, 1000000);
    testStore<ArrayStore>(data);
    testStore<ListStore>(data);
    testStore<HashStore>(data);
    testStore<TreeStore>(data);
    testStore<HeapStore>(data);
    HeapStore h;                                          // heap-specific behavior
    for (const Txn& t : data) h.insert(t);
    CHECK(h.isHeap(), "heap property holds after inserts");
    for (const Txn& t : data) if (t.id % 3 == 0) h.remove(t.id);
    CHECK(h.isHeap(), "heap property holds after removals by id");
    int64_t prev = INT64_MAX; bool desc = true; Txn out;
    while (h.popMax(out)) { desc = desc && out.cents <= prev; prev = out.cents; }
    CHECK(desc && h.size() == 0, "popMax returns amounts in non-increasing order");
}

// ---------------------------------------------------------------- searches
static void testSearches() {
    printf("search algorithms...\n");
    vector<Txn> a;
    mt19937_64 rng(31);
    int id = 0;
    for (int i = 0; i < 5000; ++i) { id += 1 + (int)(rng() % 7); a.push_back(Txn{100, 0, id, 0, 1, 0}); }   // sorted ids with gaps
    bool ok = true;
    for (size_t i = 0; i < a.size(); ++i) {
        ok = ok && linearSearchId(a, a[i].id) == (long)i && binarySearchId(a, a[i].id) == (long)i && interpolationSearchId(a, a[i].id) == (long)i;
    }
    CHECK(ok, "linear, binary, interpolation agree on every present id");
    bool miss = true;
    for (int x : {0, -5, a.back().id + 1, a.back().id + 1000, a[10].id + 1, a[100].id - 1}) {
        bool present = false;
        for (auto& t : a) if (t.id == x) present = true;
        if (!present) miss = miss && linearSearchId(a, x) == -1 && binarySearchId(a, x) == -1 && interpolationSearchId(a, x) == -1;
    }
    CHECK(miss, "all three return -1 for missing ids");
    vector<Txn> empty, one = {Txn{1, 0, 7, 0, 1, 0}};
    CHECK(binarySearchId(empty, 3) == -1 && interpolationSearchId(empty, 3) == -1, "empty array");
    CHECK(binarySearchId(one, 7) == 0 && interpolationSearchId(one, 7) == 0 && interpolationSearchId(one, 8) == -1, "single element");
}

// ---------------------------------------------------------------- settlement
static int bruteForceMin(const vector<long long>& bal) {     // independent check: try every way to split people into groups
    int n = (int)bal.size(), best = 0;
    vector<long long> gs;
    function<void(int)> rec = [&](int i) {
        if (i == n) {
            for (long long x : gs) if (x != 0) return;
            best = max(best, (int)gs.size());
            return;
        }
        for (size_t g = 0; g < gs.size(); ++g) { gs[g] += bal[i]; rec(i + 1); gs[g] -= bal[i]; }
        gs.push_back(bal[i]); rec(i + 1); gs.pop_back();
    };
    rec(0);
    return n - best;
}

static void testSettlement() {
    printf("settlement engine...\n");
    CHECK(exactMinPayments({10, -5, -5}) == 2, "known case: +10 -5 -5 needs 2 payments");
    CHECK(exactMinPayments({5, -5, 3, -3}) == 2, "known case: two independent pairs need 2 payments");
    CHECK(exactMinPayments({}) == 0, "no balances need 0 payments");
    {   // a case where greedy is NOT optimal: group 1 = +6 -4 -2, group 2 = +5 -5. Greedy mixes the groups.
        vector<Balance> b = {{0, 6}, {1, -4}, {2, -2}, {3, 5}, {4, -5}};
        CHECK(greedySettle(b).size() == 4, "greedy needs 4 payments on the +6 -4 -2 +5 -5 example");
        CHECK(exactMinPayments({6, -4, -2, 5, -5}) == 3, "the exact optimum for that example is 3 payments");
    }

    // random friend groups, slot ids 0..399 (offset 0)
    mt19937_64 rng(41);
    vector<Txn> txns;
    int person = 0, tid = 0;
    while (person + 8 < 400) {
        int size = 3 + (int)(rng() % 6);
        for (int k = 0; k < 60; ++k) {
            int a = person + (int)(rng() % size), b = person + (int)(rng() % size);
            while (b == a) b = person + (int)(rng() % size);
            txns.push_back(Txn{(int64_t)(rng() % 20000) + 100, 0, tid++, a, b, 0});
        }
        person += size;
    }
    auto net = buildNet(txns, 400, 0);
    long long total = 0; for (long long x : net) total += x;
    CHECK(total == 0, "net balances sum to exactly 0");
    auto groups = groupBalances(txns, net, 0);
    CHECK(!groups.empty(), "found friend groups");

    vector<Pay> all;
    bool dpLeGreedy = true, dpMatchesBrute = true, greedyBound = true;
    int subOptimal = 0;
    for (const auto& g : groups) {
        auto pays = greedySettle(g);
        vector<long long> amts; for (auto& b : g) amts.push_back(b.amt);
        int opt = exactMinPayments(amts);
        dpLeGreedy = dpLeGreedy && opt <= (int)pays.size();
        greedyBound = greedyBound && (int)pays.size() <= (int)g.size() - 1;
        if (g.size() <= 8) dpMatchesBrute = dpMatchesBrute && opt == bruteForceMin(amts);
        if (opt < (int)pays.size()) ++subOptimal;
        for (auto& p : pays) all.push_back(p);
    }
    CHECK(verifySettlement(net, all), "greedy leaves every balance at exactly 0");
    CHECK(dpLeGreedy, "exact DP never needs more payments than greedy");
    CHECK(greedyBound, "greedy uses at most (people - 1) payments per group");
    CHECK(dpMatchesBrute, "bitmask DP equals brute-force enumeration on groups of <= 8");
    printf("  (greedy was beaten by the exact answer in %d of %zu groups)\n", subOptimal, groups.size());

    vector<Balance> flat; for (auto& g : groups) for (auto& b : g) flat.push_back(b);
    CHECK(verifySettlement(net, greedySettle(flat)), "greedy on everybody at once also settles to 0");

    // a deliberately broken settlement must be caught
    auto broken = all;
    if (!broken.empty()) { broken[0].amt += 1; CHECK(!verifySettlement(net, broken), "verifySettlement detects a wrong payment"); }

    // CUNY-style ids map back to slots
    vector<Txn> cuny = {Txn{500, 0, 0, (int32_t)CUNY_BASE + 17, (int32_t)CUNY_BASE + 4242, 0}};
    CHECK(idOffset(cuny) == CUNY_BASE, "CUNY ids detected");
    auto cn = buildNet(cuny, 10000, idOffset(cuny));
    CHECK(cn[17] == -500 && cn[4242] == 500, "CUNY ids map to slots id - CUNY_BASE");
}

int main() {
    testSorts();
    testStores();
    testSearches();
    testSettlement();
    printf("\n%d checks, %d failed -> %s\n", checks, failures, failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
    return failures == 0 ? 0 : 1;
}
