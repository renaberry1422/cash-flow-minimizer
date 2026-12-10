// tests.cpp - checks that every algorithm and data structure is CORRECT before you trust any timing.
// Build: g++ -std=c++17 -O2 tests.cpp -o tests      Run: ./tests
// Uses small random data made inside the program (CUNY IDs 24000000 + a small number), so it needs no data files.
#include <cstdio>                                                   // printf
#include <functional>                                               // std::function
#include <map>                                                      // std::map
#include <random>                                                   // mt19937_64
#include <string>                                                   // std::string
#include "search.h"                                                 // all search algorithms
#include "settle.h"                                                 // settlement engine
#include "sorts.h"                                                  // all sorting algorithms
#include "structures.h"                                             // all data structures
#include "txn_io.h"                                                 // Txn, CUNY rules, categories, date formatting
using namespace std;                                                // lets us write vector instead of std::vector

static int failures = 0, checks = 0;                                // how many checks ran and how many failed
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { ++failures; printf("  FAIL: %s (line %d)\n", msg, __LINE__); } } while (0)   // count a check; report it if it fails

// Random test data: `people` different people (CUNY ID = CUNY_ID_MIN + 0..people-1), amounts 1..amountRange cents.
static vector<Txn> makeData(size_t n, int people, uint64_t seed, int64_t amountRange) {
    mt19937_64 rng(seed);                                           // seeded generator, so the tests are repeatable
    vector<Txn> v(n);                                               // the records
    for (size_t i = 0; i < n; ++i) {                                // create each record
        int a = (int)(rng() % people), b = (int)(rng() % people);   // two random people
        while (b == a) b = (int)(rng() % people);                   // they must differ
        v[i] = Txn{(int64_t)(rng() % (uint64_t)amountRange) + 1, EPOCH_START + (int64_t)(rng() % 100000), (int32_t)i,
                   CUNY_ID_MIN + a, CUNY_ID_MIN + b, (int32_t)(rng() % NUM_CATEGORIES)};   // amount, time, id, from, to, category
    }                                                               // end of the loop
    return v;                                                       // the data
}                                                                   // end of makeData

// ---------------------------------------------------------------- data model
static void testModel() {
    printf("data model (CUNY IDs, categories, Unix time)...\n");    // progress message
    CHECK(isValidCunyId(24000000) && isValidCunyId(24999999), "range ends are valid CUNY IDs");   // the professor's range
    CHECK(!isValidCunyId(23999999) && !isValidCunyId(25000000), "IDs outside the range are rejected");   // just outside
    CHECK(ID_SPAN == 1000000, "ID span is one million");            // 24000000..24999999
    CHECK(string(categoryName(0)) == "food" && string(categoryName(1)) == "transportation" && string(categoryName(10)) == "other", "category names");   // spot check
    CHECK(string(categoryName(99)) == "unknown", "bad category number is handled");   // guard
    bool distinct = true;                                           // are all names different?
    for (int a = 0; a < NUM_CATEGORIES; ++a) for (int b = a + 1; b < NUM_CATEGORIES; ++b) distinct = distinct && string(categoryName(a)) != categoryName(b);   // compare pairs
    CHECK(distinct, "all 11 category names are different");         // result
    CHECK(formatEpochUtc(0) == "1970-01-01 00:00:00", "epoch 0 is 1970-01-01");   // the origin of Unix time
    CHECK(formatEpochUtc(951782400) == "2000-02-29 00:00:00", "leap day 2000-02-29 formats correctly");   // leap-year handling
    CHECK(formatEpochUtc(1794596995) == "2026-11-13 19:09:55", "the example epoch time from the meeting");   // the professor's number
    CHECK(formatEpochUtc(1767225600) == "2026-01-01 00:00:00", "EPOCH_START is 2026-01-01");   // our window start
    CHECK(sizeof(Txn) == 32 && sizeof(Header) == 32, "record and header sizes");   // layout
}                                                                   // end of testModel

// ---------------------------------------------------------------- sorting
static void testSorts() {
    printf("sorting algorithms...\n");                              // progress message
    struct Algo { const char* name; function<void(vector<Txn>&)> run; bool stable; };   // a named algorithm
    vector<Algo> algos = {                                          // all of our sorts, sorting by amount
        {"quicksort", [](vector<Txn>& a) { quickSort(a, ByAmount{}); }, false},
        {"naive_quicksort", [](vector<Txn>& a) { naiveQuickSort(a, ByAmount{}); }, false},
        {"mergesort", [](vector<Txn>& a) { mergeSort(a, ByAmount{}); }, true},
        {"heapsort", [](vector<Txn>& a) { heapSort(a, ByAmount{}); }, false},
        {"radixsort", [](vector<Txn>& a) { radixSort(a, ByAmount{}); }, true},
    };                                                              // end of the list
    vector<pair<string, vector<Txn>>> inputs;                       // test inputs of different shapes
    inputs.push_back({"random", makeData(5000, 50, 1, 1000000)});   // ordinary random data
    inputs.push_back({"many_duplicates", makeData(5000, 50, 2, 20)});   // only 20 different amounts
    auto sortedIn = makeData(3000, 50, 3, 1000000); stdSort(sortedIn, ByAmount{});   // already sorted
    inputs.push_back({"already_sorted", sortedIn});                 // add it
    auto revIn = sortedIn; reverse(revIn.begin(), revIn.end());     // sorted backwards
    inputs.push_back({"reverse_sorted", revIn});                    // add it
    auto eq = makeData(3000, 50, 4, 1000000); for (Txn& t : eq) t.cents = 777;   // every amount equal
    inputs.push_back({"all_equal", eq});                            // add it
    inputs.push_back({"empty", {}});                                // no records
    inputs.push_back({"single", makeData(1, 5, 5, 100)});           // one record
    inputs.push_back({"two", makeData(2, 5, 6, 100)});              // two records
    for (auto& [scenario, in] : inputs) {                           // every input ...
        vector<Txn> ref = in;                                       // reference answer made with the library's stable sort
        stable_sort(ref.begin(), ref.end(), [](const Txn& x, const Txn& y) { return x.cents < y.cents; });   // sort it
        for (const Algo& algo : algos) {                            // ... with every algorithm
            vector<Txn> a = in;                                     // fresh copy
            algo.run(a);                                            // sort it
            string label = string(algo.name) + " on " + scenario;   // label for failure messages
            bool sameKeys = a.size() == ref.size(), sameOrder = true;   // does it match the reference, and (for stable sorts) in the same order?
            long long s1 = 0, s2 = 0;                               // checksums of the ids: detect lost or duplicated records
            for (size_t i = 0; i < a.size() && sameKeys; ++i) {     // compare element by element
                sameKeys = sameKeys && a[i].cents == ref[i].cents;  // same amount in each position
                sameOrder = sameOrder && a[i].id == ref[i].id;      // same record in each position
                s1 += a[i].id; s2 += ref[i].id;                     // add up the ids
            }                                                       // end of the comparison
            CHECK(sameKeys && isSortedBy(a, ByAmount{}), (label + ": sorted and matches std::stable_sort").c_str());   // correct order
            CHECK(s1 == s2, (label + ": no record lost or duplicated").c_str());   // nothing lost
            if (algo.stable) CHECK(sameOrder, (label + ": stable (equal keys keep their order)").c_str());   // stability
        }                                                           // end of the algorithm loop
    }                                                               // end of the input loop
    auto d = makeData(4000, 40, 9, 1000000);                        // data for the other sort keys
    vector<Txn> a = d; quickSort(a, ByTime{});  CHECK(isSortedBy(a, ByTime{}), "quicksort by time");     // by Unix time
    a = d; radixSort(a, ByTime{});              CHECK(isSortedBy(a, ByTime{}), "radixsort by time");     // radix by Unix time
    a = d; heapSort(a, ById{});                 CHECK(isSortedBy(a, ById{}), "heapsort by transaction id");   // by id
    a = d; mergeSort(a, ByFrom{});              CHECK(isSortedBy(a, ByFrom{}), "mergesort by CUNY ID (from)");   // by payer
    a = d; radixSort(a, ByTo{});                CHECK(isSortedBy(a, ByTo{}), "radixsort by CUNY ID (to)");   // by receiver
}                                                                   // end of testSorts

// ---------------------------------------------------------------- data structures
template <class S>
static void testStore(const vector<Txn>& data) {                    // runs the same checks on any store type
    S s;                                                            // an empty store
    vector<Txn> order = data;                                       // insert in shuffled order
    mt19937_64 rng(11);                                             // seeded generator
    shuffle(order.begin(), order.end(), rng);                       // mix the order
    for (const Txn& t : order) s.insert(t);                         // insert everything
    string n = S::name();                                           // label for failure messages
    CHECK(s.size() == data.size(), (n + ": size after inserts").c_str());   // count
    bool allFound = true;                                           // is every record findable?
    for (const Txn& t : data) { const Txn* p = s.search(t.id); allFound = allFound && p && p->cents == t.cents && p->id == t.id; }   // look each one up
    CHECK(allFound, (n + ": every inserted id is found with the right data").c_str());   // result
    CHECK(s.search((int)data.size() + 5) == nullptr, (n + ": missing id returns nullptr").c_str());   // missing id
    CHECK(s.search(-1) == nullptr, (n + ": negative id returns nullptr").c_str());   // odd id
    size_t removed = 0; bool removeOk = true;                       // remove all even ids
    for (const Txn& t : data) if (t.id % 2 == 0) { removeOk = removeOk && s.remove(t.id); ++removed; }   // delete them
    CHECK(removeOk, (n + ": remove() true for present ids").c_str());   // all deletions succeeded
    CHECK(s.size() == data.size() - removed, (n + ": size after removals").c_str());   // count again
    bool state = true;                                              // evens gone, odds remain?
    for (const Txn& t : data) { bool present = s.search(t.id) != nullptr; state = state && (present == (t.id % 2 == 1)); }   // check each id
    CHECK(state, (n + ": removed ids are gone, the rest remain").c_str());   // result
    CHECK(!s.remove(0), (n + ": removing an already-removed id returns false").c_str());   // double delete
}                                                                   // end of testStore

static void testStores() {
    printf("data structures...\n");                                 // progress message
    auto data = makeData(3000, 40, 21, 1000000);                    // test data
    testStore<ArrayStore>(data); testStore<ListStore>(data); testStore<HashStore>(data); testStore<TreeStore>(data); testStore<HeapStore>(data);   // all five stores
    HeapStore h;                                                    // heap-specific checks
    for (const Txn& t : data) h.insert(t);                          // fill it
    CHECK(h.isHeap(), "heap property holds after inserts");         // every parent >= its children
    for (const Txn& t : data) if (t.id % 3 == 0) h.remove(t.id);    // remove a third of the records by id
    CHECK(h.isHeap(), "heap property holds after removals by id");  // still a valid heap
    int64_t prev = INT64_MAX; bool desc = true; Txn out;            // popMax must come out biggest first
    while (h.popMax(out)) { desc = desc && out.cents <= prev; prev = out.cents; }   // check the order
    CHECK(desc && h.size() == 0, "popMax returns amounts in non-increasing order");   // result
}                                                                   // end of testStores

// ---------------------------------------------------------------- searches
static vector<long long> idsOf(const vector<Txn>& v) {              // the sorted list of transaction ids in a result
    vector<long long> r; for (const Txn& t : v) r.push_back(t.id);  // collect them
    sort(r.begin(), r.end());                                       // sort, so results from different algorithms are comparable
    return r;                                                       // the ids
}                                                                   // end of idsOf

static void testSearches() {
    printf("search algorithms...\n");                               // progress message
    vector<Txn> a; mt19937_64 rng(31); int id = 0;                  // sorted transaction ids with gaps
    for (int i = 0; i < 5000; ++i) { id += 1 + (int)(rng() % 7); a.push_back(Txn{100, EPOCH_START, id, CUNY_ID_MIN, CUNY_ID_MIN + 1, 0}); }   // build the array
    bool ok = true;                                                 // do the three id searches agree on every present id?
    for (size_t i = 0; i < a.size(); ++i) ok = ok && linearSearchId(a, a[i].id) == (long)i && binarySearchId(a, a[i].id) == (long)i && interpolationSearchId(a, a[i].id) == (long)i;   // compare
    CHECK(ok, "linear, binary, interpolation agree on every present id");   // result
    bool miss = true;                                               // and on missing ids?
    for (int x : {0, -5, a.back().id + 1, a.back().id + 1000, a[10].id + 1, a[100].id - 1}) {   // some ids that may be absent
        bool present = false; for (auto& t : a) if (t.id == x) present = true;   // is it really absent?
        if (!present) miss = miss && linearSearchId(a, x) == -1 && binarySearchId(a, x) == -1 && interpolationSearchId(a, x) == -1;   // all must say -1
    }                                                               // end of the loop
    CHECK(miss, "all three return -1 for missing ids");             // result
    vector<Txn> empty, one = {Txn{1, 0, 7, CUNY_ID_MIN, CUNY_ID_MIN + 1, 0}};   // edge cases
    CHECK(binarySearchId(empty, 3) == -1 && interpolationSearchId(empty, 3) == -1, "empty array");   // nothing to find
    CHECK(binarySearchId(one, 7) == 0 && interpolationSearchId(one, 7) == 0 && interpolationSearchId(one, 8) == -1, "single element");   // one item

    // ---- the professor's search: all transactions for a CUNY ID, three algorithms
    auto d = makeData(6000, 120, 77, 100000);                       // 6000 transactions among 120 people
    auto sFrom = sortedCopy(d, ByFrom{}); auto sTo = sortedCopy(d, ByTo{});   // prepared sorted copies
    CunyHashIndex idx; idx.build(d);                                // prepared hash index
    bool agree = true, plausible = true;                            // do all three agree, and do the matches really match?
    for (int p = -3; p < 125; ++p) {                                // every person, plus IDs nobody has
        int32_t cid = CUNY_ID_MIN + p;                              // the CUNY ID to look up
        for (bool asFrom : {true, false}) {                         // as payer and as receiver
            auto r1 = findByCunyLinear(d, cid, asFrom);             // algorithm 1
            auto r2 = asFrom ? findByCunyBinary(sFrom, cid, ByFrom{}) : findByCunyBinary(sTo, cid, ByTo{});   // algorithm 2
            auto r3 = idx.find(d, cid, asFrom);                     // algorithm 3
            agree = agree && idsOf(r1) == idsOf(r2) && idsOf(r2) == idsOf(r3);   // same set of transactions
            for (const Txn& t : r1) plausible = plausible && (asFrom ? t.from_cuny : t.to_cuny) == cid;   // every match has the right ID in the right column
        }                                                           // end of the asFrom loop
    }                                                               // end of the person loop
    CHECK(agree, "linear scan, binary search and hash index return the same transactions for every CUNY ID");   // main check
    CHECK(plausible, "every match has the requested CUNY ID in the requested column");   // sanity check
    long long totalFrom = 0, totalTo = 0;                           // money owed from / to everybody
    for (int p = 0; p < 120; ++p) {                                 // add up over all people
        for (auto& t : idx.find(d, CUNY_ID_MIN + p, true)) totalFrom += t.cents;    // what each person owes
        for (auto& t : idx.find(d, CUNY_ID_MIN + p, false)) totalTo += t.cents;     // what each person is owed
    }                                                               // end of the loop
    CHECK(totalFrom == totalTo, "total owed equals total receivable (money is conserved)");   // every IOU has two sides
    Txn extra{500, EPOCH_START, 6000, CUNY_ID_MIN + 3, CUNY_ID_MIN + 4, 1};   // a newly added transaction (what menu option 3 does)
    d.push_back(extra); idx.add(extra, (uint32_t)(d.size() - 1));   // add it to the data and the index
    bool found = false; for (auto& t : idx.find(d, CUNY_ID_MIN + 3, true)) found = found || t.id == 6000;   // can the hash index see it?
    CHECK(found, "a transaction added after the index was built can be found");   // incremental add works
}                                                                   // end of testSearches

// ---------------------------------------------------------------- settlement
static int bruteForceMin(const vector<long long>& bal) {            // independent check: try every way to split people into groups
    int n = (int)bal.size(), best = 0;                              // number of people, best number of zero-sum groups found
    vector<long long> gs;                                           // running sums of the groups being built
    function<void(int)> rec = [&](int i) {                          // place person i into some group
        if (i == n) {                                               // everybody is placed
            for (long long x : gs) if (x != 0) return;              // every group must sum to zero
            best = max(best, (int)gs.size());                       // remember the most groups
            return;                                                 // done with this arrangement
        }                                                           // end of the base case
        for (size_t g = 0; g < gs.size(); ++g) { gs[g] += bal[i]; rec(i + 1); gs[g] -= bal[i]; }   // try each existing group
        gs.push_back(bal[i]); rec(i + 1); gs.pop_back();            // or start a new group
    };                                                              // end of rec
    rec(0);                                                         // start with person 0
    return n - best;                                                // people minus groups = payments
}                                                                   // end of bruteForceMin

static void testSettlement() {
    printf("settlement engine...\n");                               // progress message
    CHECK(exactMinPayments({10, -5, -5}) == 2, "known case: +10 -5 -5 needs 2 payments");   // simple case
    CHECK(exactMinPayments({5, -5, 3, -3}) == 2, "known case: two independent pairs need 2 payments");   // two pairs
    CHECK(exactMinPayments({}) == 0, "no balances need 0 payments");   // empty case
    {   // a case where greedy is NOT optimal: group 1 = +6 -4 -2, group 2 = +5 -5. Greedy mixes the two groups.
        vector<Balance> b = {{0, 6}, {1, -4}, {2, -2}, {3, 5}, {4, -5}};   // five people
        CHECK(greedySettle(b).size() == 4, "greedy needs 4 payments on the +6 -4 -2 +5 -5 example");   // greedy's answer
        CHECK(exactMinPayments({6, -4, -2, 5, -5}) == 3, "the exact optimum for that example is 3 payments");   // the true minimum
    }                                                               // end of the example

    mt19937_64 rng(41);                                             // random friend groups among 400 people
    vector<Txn> txns; int person = 0, tid = 0;                      // transactions, next unused person, next transaction id
    while (person + 8 < 400) {                                      // build groups until we run out of people
        int size = 3 + (int)(rng() % 6);                            // group size 3..8
        for (int k = 0; k < 60; ++k) {                              // 60 transactions inside the group
            int a = person + (int)(rng() % size), b = person + (int)(rng() % size);   // two members
            while (b == a) b = person + (int)(rng() % size);        // they must differ
            txns.push_back(Txn{(int64_t)(rng() % 20000) + 100, EPOCH_START, tid++, CUNY_ID_MIN + a, CUNY_ID_MIN + b, 0});   // record
        }                                                           // end of the group's transactions
        person += size;                                             // next group starts after this one
    }                                                               // end of the loop
    auto net = buildNet(txns);                                      // net balances
    long long total = 0; for (long long x : net) total += x;        // add them all up
    CHECK(total == 0, "net balances sum to exactly 0");             // money is conserved
    CHECK(net.size() == (size_t)ID_SPAN, "one balance slot per possible CUNY ID");   // array size
    auto groups = groupBalances(txns, net);                         // friend groups
    CHECK(!groups.empty(), "found friend groups");                  // at least one
    vector<Pay> all;                                                // all payments from all groups
    bool dpLeGreedy = true, dpMatchesBrute = true, greedyBound = true;   // flags for the per-group checks
    int subOptimal = 0;                                             // in how many groups greedy was beaten
    for (const auto& g : groups) {                                  // each group
        auto pays = greedySettle(g);                                // greedy answer
        vector<long long> amts; for (auto& b : g) amts.push_back(b.amt);   // balances only
        int opt = exactMinPayments(amts);                           // exact answer
        dpLeGreedy = dpLeGreedy && opt <= (int)pays.size();         // the optimum can never be worse than greedy
        greedyBound = greedyBound && (int)pays.size() <= (int)g.size() - 1;   // greedy uses at most (people - 1) payments
        if (g.size() <= 8) dpMatchesBrute = dpMatchesBrute && opt == bruteForceMin(amts);   // DP equals brute force on small groups
        if (opt < (int)pays.size()) ++subOptimal;                   // count the groups where greedy was beaten
        for (auto& p : pays) all.push_back(p);                      // collect the payments
    }                                                               // end of the group loop
    CHECK(verifySettlement(net, all), "greedy leaves every balance at exactly 0");   // correctness
    CHECK(dpLeGreedy, "exact DP never needs more payments than greedy");   // optimality
    CHECK(greedyBound, "greedy uses at most (people - 1) payments per group");   // bound
    CHECK(dpMatchesBrute, "bitmask DP equals brute-force enumeration on groups of <= 8");   // DP correctness
    printf("  (greedy was beaten by the exact answer in %d of %zu groups)\n", subOptimal, groups.size());   // informational
    vector<Balance> flat; for (auto& g : groups) for (auto& b : g) flat.push_back(b);   // everyone together
    CHECK(verifySettlement(net, greedySettle(flat)), "greedy on everybody at once also settles to 0");   // global version
    auto broken = all;                                              // a deliberately wrong settlement must be caught
    if (!broken.empty()) { broken[0].amt += 1; CHECK(!verifySettlement(net, broken), "verifySettlement detects a wrong payment"); }   // one cent off
    vector<Txn> cuny = {Txn{500, EPOCH_START, 0, CUNY_ID_MIN + 17, CUNY_ID_MIN + 999999, 0}};   // the first and last slots of the ID range
    auto cn = buildNet(cuny);                                       // balances
    CHECK(cn[17] == -500 && cn[999999] == 500, "CUNY ID 24000017 owes, 24999999 is owed (slot = id - 24000000)");   // mapping
    CHECK(slotToCuny(17) == 24000017, "slot back to CUNY ID");     // reverse mapping
}                                                                   // end of testSettlement

int main() {                                                        // program starts here
    testModel();                                                    // CUNY IDs, categories, dates
    testSorts();                                                    // sorting algorithms
    testStores();                                                   // data structures
    testSearches();                                                 // searching
    testSettlement();                                               // settlement
    printf("\n%d checks, %d failed -> %s\n", checks, failures, failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");   // final result
    return failures == 0 ? 0 : 1;                                   // exit code 0 = all passed
}                                                                   // end of main
