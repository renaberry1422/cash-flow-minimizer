// menu.cpp - the interactive program your professor described: a menu where you can sort, search by CUNY ID,
// add a transaction, look a transaction up, see statistics, and run the settlement. Every algorithm is timed with <chrono>.
// Build: g++ -std=c++17 -O2 menu.cpp -o menu
// Run:   ./menu data/friends_1k.bin
//   1 sort (by amount or time, low to high or high to low, with 3 algorithms timed)
//   2 search by CUNY ID (what the person OWES, or what is OWED to them, with 3 algorithms timed)
//   3 add a transaction     4 look up a transaction by its id     5 stats on the data     6 settle (minimize payments)
#include <algorithm>                                                // nth_element, max_element, reverse
#include <cmath>                                                    // llround: round dollars to whole cents
#include <cstdio>                                                   // printf, snprintf
#include <ctime>                                                    // std::time: the current Unix epoch time for new transactions
#include <iostream>                                                 // cin / cout for the menu
#include <string>                                                   // std::string, std::getline
#include <unordered_map>                                            // hash tables for the indexes
#include <vector>                                                   // std::vector
#include "bench.h"                                                  // timeMs and medianOf: the stopwatch
#include "search.h"                                                 // the three CUNY ID search algorithms
#include "settle.h"                                                 // net balances and the settlement engine
#include "sorts.h"                                                  // the sorting algorithms
#include "txn_io.h"                                                 // the Txn record, categories, CUNY ID rules
using namespace std;                                                // lets us write vector instead of std::vector

// ---------------------------------------------------------------- small helpers
static string usd(long long cents) {                                // format cents as dollars with commas, for example $1,234.56
    bool neg = cents < 0;                                           // remember the sign
    unsigned long long c = (unsigned long long)(neg ? -cents : cents);   // work with a positive number
    string whole = to_string(c / 100);                              // the dollar part as text
    for (int i = (int)whole.size() - 3; i > 0; i -= 3) whole.insert((size_t)i, ",");   // put a comma before every group of three digits
    char buf[16];                                                   // buffer for the cents part
    snprintf(buf, sizeof buf, ".%02llu", c % 100);                  // two digits of cents
    return string(neg ? "-$" : "$") + whole + buf;                  // join the pieces
}                                                                   // end of usd

static void printTxn(const Txn& t) {                                // show one transaction on one line
    printf("  #%-8d %d owes %d  %12s  %s  %s\n", t.id, t.from_cuny, t.to_cuny, usd(t.cents).c_str(),   // id, who owes whom, amount
           formatEpochUtc(t.ts).c_str(), categoryName(t.cat));      // readable time and category
}                                                                   // end of printTxn

static void printFirst(const vector<Txn>& v, size_t k) {            // show the first k transactions of a list
    for (size_t i = 0; i < v.size() && i < k; ++i) printTxn(v[i]);  // print each one
    if (v.size() > k) printf("  ... and %zu more\n", v.size() - k); // say how many were left out
}                                                                   // end of printFirst

static bool readLine(const string& prompt, string& out) {           // print a prompt and read one line; false means the input ended
    cout << prompt << flush;                                        // show the prompt now
    if (!getline(cin, out)) return false;                           // reading failed (input closed): tell the caller
    return true;                                                    // got a line
}                                                                   // end of readLine

static bool readNumber(const string& prompt, long long& value) {   // read a whole number; returns false if it is not one
    string s;                                                       // the typed text
    if (!readLine(prompt, s)) return false;                         // input ended
    try { size_t used = 0; value = stoll(s, &used); return used == s.size(); }   // the whole text must be a number
    catch (...) { return false; }                                   // not a number at all
}                                                                   // end of readNumber

// ---------------------------------------------------------------- the database the menu works on
struct Database {
    vector<Txn> txns;                                               // all transactions, in their original order
    CunyHashIndex cunyIdx;                                          // hash index: CUNY ID -> that person's transactions
    unordered_map<int, size_t> byId;                                // hash table: transaction id -> position in txns
    vector<Txn> sortedFrom, sortedTo;                               // copies sorted by CUNY ID, needed by binary search
    bool sortedStale = true;                                        // true when the sorted copies are missing or out of date
    int nextId = 0;                                                 // id the next added transaction will get

    void build() {                                                  // prepare every index from the loaded data
        cunyIdx.build(txns);                                        // hash index for CUNY ID searches
        byId.clear();                                               // empty the id table
        for (size_t i = 0; i < txns.size(); ++i) {                  // register every transaction
            byId[txns[i].id] = i;                                   // id -> position
            nextId = max(nextId, txns[i].id + 1);                   // the next free id is one more than the biggest id
        }                                                           // end of the loop
        sortedStale = true;                                         // the sorted copies must be (re)built before binary search
    }                                                               // end of build

    double ensureSorted() {                                         // build the sorted copies if needed; returns how long that took (ms)
        if (!sortedStale) return 0.0;                               // already up to date
        double ms = timeMs([&] { sortedFrom = sortedCopy(txns, ByFrom{}); sortedTo = sortedCopy(txns, ByTo{}); });   // sort two copies
        sortedStale = false;                                        // now they are current
        return ms;                                                  // report the one-off cost
    }                                                               // end of ensureSorted
};                                                                  // end of Database

// ---------------------------------------------------------------- 1. SORT
static void doSort(Database& db) {
    string s;                                                       // typed answers
    if (!readLine("Sort by:  1) amount   2) time  > ", s)) return;  // choose the field
    bool byTime = (s == "2");                                       // anything but 2 means amount
    if (!readLine("Order:  a) low to high   b) high to low  > ", s)) return;   // choose the direction
    bool desc = (!s.empty() && (s[0] == 'b' || s[0] == 'B'));       // b means high to low
    struct Algo { const char* name; bool taught; };                 // names of the algorithms we run
    const Algo algos[] = {{"quicksort", true}, {"mergesort", true}, {"heapsort", true}, {"radixsort", false}};   // radix sort was not taught in class
    vector<Txn> result;                                             // keeps the last sorted result so we can show it
    printf("\n  %-12s %12s   sorted?\n", "algorithm", "time (ms)");  // table heading
    for (const Algo& a : algos) {                                   // run each algorithm on a fresh copy
        vector<double> t;                                           // timings of the repeats
        bool ok = true;                                             // did every repeat produce a correct order?
        for (int r = 0; r < 3; ++r) {                               // repeat 3 times, keep the median
            vector<Txn> work = db.txns;                             // copy OUTSIDE the timer
            t.push_back(timeMs([&] {                                // time the sort (and the reversal for high-to-low)
                string n = a.name;                                  // which algorithm
                if (byTime) {                                       // sorting by time
                    if (n == "quicksort") quickSort(work, ByTime{}); else if (n == "mergesort") mergeSort(work, ByTime{});
                    else if (n == "heapsort") heapSort(work, ByTime{}); else radixSort(work, ByTime{});
                } else {                                            // sorting by amount
                    if (n == "quicksort") quickSort(work, ByAmount{}); else if (n == "mergesort") mergeSort(work, ByAmount{});
                    else if (n == "heapsort") heapSort(work, ByAmount{}); else radixSort(work, ByAmount{});
                }                                                   // end of the field choice
                if (desc) reverse(work.begin(), work.end());        // high to low = sort low to high, then flip the list (O(n))
            }));                                                    // end of the timed block
            if (desc) { vector<Txn> chk = work; reverse(chk.begin(), chk.end()); ok = ok && (byTime ? isSortedBy(chk, ByTime{}) : isSortedBy(chk, ByAmount{})); }   // verify the order
            else ok = ok && (byTime ? isSortedBy(work, ByTime{}) : isSortedBy(work, ByAmount{}));   // verify the order
            if (r == 2) result = work;                              // keep the final result
        }                                                           // end of the repeats
        printf("  %-12s %12.3f   %s%s\n", a.name, medianOf(t), ok ? "yes" : "NO", a.taught ? "" : "   (extra: not taught in class)");   // one table row
    }                                                               // end of the algorithm loop
    printf("\nFirst 10 transactions sorted by %s, %s:\n", byTime ? "time" : "amount", desc ? "high to low" : "low to high");   // heading for the result
    printFirst(result, 10);                                         // show the top of the sorted list
}                                                                   // end of doSort

// ---------------------------------------------------------------- 2. SEARCH BY CUNY ID
static void doSearch(Database& db) {
    string s;                                                       // typed answers
    if (!readLine("Search:  1) the amount this person OWES   2) the amount OWED to this person  > ", s)) return;   // choose the column
    bool asFrom = (s != "2");                                       // 1 = person is the payer (from); 2 = person is the receiver (to)
    long long id = 0;                                               // the CUNY ID the user types
    if (!readNumber("Enter a CUNY ID (24000000-24999999): ", id) || !isValidCunyId(id)) { printf("That is not a valid CUNY ID.\n"); return; }   // validate
    double prep = db.ensureSorted();                                // binary search needs the sorted copies
    if (prep > 0) printf("(one-time cost of sorting the data for binary search: %.3f ms)\n", prep);   // be honest about that cost
    const vector<Txn>& sortedCol = asFrom ? db.sortedFrom : db.sortedTo;   // the sorted copy for the chosen column
    vector<Txn> r1, r2, r3;                                         // the answers of the three algorithms
    vector<double> t1, t2, t3;                                      // their timings
    for (int r = 0; r < 7; ++r) {                                   // repeat 7 times: one search is only microseconds, so we keep the median
        t1.push_back(timeMs([&] { r1 = findByCunyLinear(db.txns, (int32_t)id, asFrom); }));   // algorithm 1: linear scan
        t2.push_back(timeMs([&] { r2 = asFrom ? findByCunyBinary(sortedCol, (int32_t)id, ByFrom{}) : findByCunyBinary(sortedCol, (int32_t)id, ByTo{}); }));   // algorithm 2: binary search
        t3.push_back(timeMs([&] { r3 = db.cunyIdx.find(db.txns, (int32_t)id, asFrom); }));   // algorithm 3: hash index
    }                                                               // end of the repeats
    long long total = 0;                                            // total amount over all matches
    for (const Txn& t : r1) total += t.cents;                       // add them up
    printf("\n  %-26s %12s   matches\n", "algorithm", "time (us)");  // table heading
    printf("  %-26s %12.2f   %zu\n", "1. linear scan  O(n)", medianOf(t1) * 1000, r1.size());          // timings in microseconds
    printf("  %-26s %12.2f   %zu\n", "2. binary search O(log n)", medianOf(t2) * 1000, r2.size());     // (ms * 1000 = us)
    printf("  %-26s %12.2f   %zu\n", "3. hash index   O(1)", medianOf(t3) * 1000, r3.size());          // third algorithm
    printf("  all three agree on the number of matches: %s\n", (r1.size() == r2.size() && r2.size() == r3.size()) ? "yes" : "NO");   // consistency check
    printf("\n%s %d across %zu transactions: %s\n", asFrom ? "Total this person OWES, CUNY ID" : "Total OWED to CUNY ID", (int)id, r1.size(), usd(total).c_str());   // the answer
    printFirst(r1, 10);                                             // show the first matches
}                                                                   // end of doSearch

// ---------------------------------------------------------------- 3. ADD A TRANSACTION
static void doAdd(Database& db) {
    long long from = 0, to = 0, cat = 0;                            // typed values
    string s;                                                       // typed text
    if (!readNumber("Who owes the money (CUNY ID): ", from) || !isValidCunyId(from)) { printf("Not a valid CUNY ID.\n"); return; }   // validate the payer
    if (!readNumber("Who is owed the money (CUNY ID): ", to) || !isValidCunyId(to)) { printf("Not a valid CUNY ID.\n"); return; }    // validate the receiver
    if (from == to) { printf("A person cannot owe themselves.\n"); return; }   // the professor's rule: to and from must differ
    if (!readLine("Amount in dollars (for example 12.50): ", s)) return;   // read the amount as text
    long long cents = 0;                                            // the amount in whole cents
    try { cents = llround(stod(s) * 100.0); } catch (...) { printf("Not a number.\n"); return; }   // convert dollars to cents
    if (cents <= 0) { printf("The amount must be positive.\n"); return; }   // amounts must be positive
    for (int c = 0; c < NUM_CATEGORIES; ++c) printf("  %2d) %s\n", c, categoryName(c));   // list the categories
    if (!readNumber("Category number: ", cat) || cat < 0 || cat >= NUM_CATEGORIES) { printf("Not a valid category.\n"); return; }   // validate the category
    Txn t{cents, (int64_t)time(nullptr), db.nextId++, (int32_t)from, (int32_t)to, (int32_t)cat};   // build the record, stamped with the current Unix time
    db.txns.push_back(t);                                           // append it to the data
    db.byId[t.id] = db.txns.size() - 1;                             // register it in the id table
    db.cunyIdx.add(t, (uint32_t)(db.txns.size() - 1));              // register it in the CUNY ID hash index
    db.sortedStale = true;                                          // the sorted copies no longer include it
    printf("Added:\n"); printTxn(t);                                // confirm
    printf("(in memory only: the .bin file is not changed, so restarting the program forgets it)\n");   // be clear about what was saved
}                                                                   // end of doAdd

// ---------------------------------------------------------------- 4. LOOK UP A TRANSACTION
static void doLookup(Database& db) {
    long long id = 0;                                               // the transaction id
    if (!readNumber("Transaction id: ", id)) { printf("Not a number.\n"); return; }   // read it
    const Txn* hit = nullptr;                                       // result of the hash lookup
    double hashMs = timeMs([&] { auto it = db.byId.find((int)id); hit = (it == db.byId.end()) ? nullptr : &db.txns[it->second]; });   // hash lookup
    long lin = -1;                                                  // result of the linear search
    double linMs = timeMs([&] { lin = linearSearchId(db.txns, (int)id); });   // linear search for comparison
    if (!hit) { printf("No transaction with id %lld.\n", id); return; }   // not found
    printTxn(*hit);                                                 // show it
    printf("  hash lookup %.4f ms | linear search %.4f ms (found at position %ld)\n", hashMs, linMs, lin);   // compare the two
}                                                                   // end of doLookup

// ---------------------------------------------------------------- 5. STATS
static void doStats(Database& db) {
    const vector<Txn>& v = db.txns;                                 // shorthand
    if (v.empty()) { printf("No data.\n"); return; }                // nothing to summarize
    int64_t total = 0, mn = v[0].cents, mx = v[0].cents;                // total volume, smallest and biggest amount (int64_t matches the record type)
    int64_t t0 = v[0].ts, t1 = v[0].ts;                             // earliest and latest time
    size_t cnt[NUM_CATEGORIES] = {0}; long long sum[NUM_CATEGORIES] = {0};   // per-category count and total
    vector<long long> amounts; amounts.reserve(v.size());           // all amounts, for the median
    for (const Txn& t : v) {                                        // one pass over everything
        total += t.cents; mn = min(mn, t.cents); mx = max(mx, t.cents);   // update the totals and extremes
        t0 = min(t0, t.ts); t1 = max(t1, t.ts);                     // update the time range
        ++cnt[t.cat]; sum[t.cat] += t.cents;                        // update the category figures
        amounts.push_back(t.cents);                                 // remember the amount
    }                                                               // end of the pass
    nth_element(amounts.begin(), amounts.begin() + (long)amounts.size() / 2, amounts.end());   // put the median in the middle in O(n)
    long long median = amounts[amounts.size() / 2];                 // the median amount
    vector<long long> net = buildNet(v);                            // net balance of every person
    size_t creditors = 0, debtors = 0;                                  // how many people are owed money / owe money
    int bestC = 0, bestD = 0;                                       // slots of the biggest creditor and biggest debtor
    for (size_t i = 0; i < net.size(); ++i) {                       // look at every slot
        if (net[i] > 0) ++creditors; else if (net[i] < 0) ++debtors;   // creditor or debtor
        if (net[i] > net[(size_t)bestC]) bestC = (int)i;            // track the biggest creditor
        if (net[i] < net[(size_t)bestD]) bestD = (int)i;            // track the biggest debtor
    }                                                               // end of the loop
    printf("\n  transactions ............ %zu\n", v.size());       // how many records
    printf("  distinct people ......... %zu as payer, %zu as receiver\n", db.cunyIdx.from.size(), db.cunyIdx.to.size());   // from the hash index
    printf("  total money moved ....... %s\n", usd(total).c_str()); // the sum of all amounts
    printf("  average / median ........ %s / %s\n", usd(total / (long long)v.size()).c_str(), usd(median).c_str());   // typical amounts
    printf("  smallest / largest ...... %s / %s\n", usd(mn).c_str(), usd(mx).c_str());   // extremes
    printf("  time range (UTC) ........ %s  to  %s\n", formatEpochUtc(t0).c_str(), formatEpochUtc(t1).c_str());   // earliest and latest
    printf("  people owed money ....... %zu   people who owe money ... %zu\n", creditors, debtors);   // how many creditors and debtors there are (people with a balance of 0 are in neither group)
    printf("  biggest creditor ........ CUNY ID %d is owed %s overall\n", slotToCuny(bestC), usd(net[(size_t)bestC]).c_str());   // best net balance
    printf("  biggest debtor .......... CUNY ID %d owes %s overall\n", slotToCuny(bestD), usd(-net[(size_t)bestD]).c_str());      // worst net balance
    printf("\n  %-16s %10s %14s %12s\n", "category", "count", "total", "average");   // category table heading
    for (int c = 0; c < NUM_CATEGORIES; ++c)                        // one row per category
        printf("  %-16s %10zu %14s %12s\n", categoryName(c), cnt[c], usd(sum[c]).c_str(), cnt[c] ? usd(sum[c] / (long long)cnt[c]).c_str() : "-");
}                                                                   // end of doStats

// ---------------------------------------------------------------- 6. SETTLE (minimize the number of payments)
static void doSettle(Database& db) {
    vector<long long> net;                                          // net balances
    vector<vector<Balance>> groups;                                 // friend groups with nonzero balances
    vector<Pay> pays;                                               // the settlement payments
    double msNet = timeMs([&] { net = buildNet(db.txns); });        // step 1: compute every net balance
    double msGrp = timeMs([&] { groups = groupBalances(db.txns, net); });   // step 2: find the independent friend groups
    double msGreedy = timeMs([&] { for (const auto& g : groups) { auto p = greedySettle(g); pays.insert(pays.end(), p.begin(), p.end()); } });   // step 3: greedy per group
    size_t exactGroups = 0, optimal = 0, greedyOnThose = 0, skipped = 0;   // statistics for the exact DP
    double msDp = timeMs([&] {                                      // step 4: exact DP on every group with <= 20 people
        for (const auto& g : groups) {                              // each group
            if (g.size() > 20) { ++skipped; continue; }             // too big for the DP
            vector<long long> amts; for (const Balance& b : g) amts.push_back(b.amt);   // just the balances
            optimal += (size_t)exactMinPayments(amts); greedyOnThose += greedySettle(g).size(); ++exactGroups;   // compare the two
        }                                                           // end of the group loop
    });                                                             // end of the timed block
    bool ok = verifySettlement(net, pays);                          // check that every balance becomes exactly 0
    printf("\n  transactions before ..... %zu\n", db.txns.size());  // starting point
    printf("  payments after greedy ... %zu  (%.2f%% of the original)\n", pays.size(), 100.0 * (double)pays.size() / (double)db.txns.size());   // the result
    printf("  friend groups ........... %zu   exact DP ran on %zu groups: optimum %zu vs greedy %zu (%zu groups too big for DP)\n", groups.size(), exactGroups, optimal, greedyOnThose, skipped);
    printf("  time (ms) ............... net %.3f | groups %.3f | greedy %.3f | exact DP %.3f\n", msNet, msGrp, msGreedy, msDp);   // timings
    printf("  every balance exactly 0 . %s\n", ok ? "YES" : "NO <-- BUG");   // correctness
    printf("\nFirst 10 payments (debtor pays creditor):\n");          // heading
    for (size_t i = 0; i < pays.size() && i < 10; ++i)              // show a few payments
        printf("  %d pays %d  %s\n", slotToCuny(pays[i].from), slotToCuny(pays[i].to), usd(pays[i].amt).c_str());
}                                                                   // end of doSettle

// ---------------------------------------------------------------- main menu loop
int main(int argc, char** argv) {
    string path = argc > 1 ? argv[1] : "data/friends_1k.bin";       // which saved dataset to use
    Database db;                                                    // the working data
    Header h;                                                       // receives the file header
    try { db.txns = loadTxns(path, h); }                            // load the saved file (it is never regenerated here)
    catch (const exception& e) { fprintf(stderr, "error: %s\n", e.what()); return 1; }   // explain what went wrong
    db.build();                                                     // build the id table and the CUNY ID hash index
    printf("Loaded %zu transactions from %s\n", db.txns.size(), path.c_str());   // confirm
    while (true) {                                                  // keep showing the menu until the user quits
        printf("\n=== Cash Flow Minimizer ===\n");                  // title
        printf(" 1. sort\n 2. search by CUNY ID\n 3. add a transaction\n 4. look up a transaction\n 5. stats on the data\n 6. settle (minimize payments)\n 0. quit\n");   // the options
        string s;                                                   // the choice
        if (!readLine("> ", s)) break;                              // input ended: leave the loop
        if (s == "1") doSort(db);                                   // sort
        else if (s == "2") doSearch(db);                            // search
        else if (s == "3") doAdd(db);                               // add
        else if (s == "4") doLookup(db);                            // look up
        else if (s == "5") doStats(db);                             // stats
        else if (s == "6") doSettle(db);                            // settle
        else if (s == "0" || s == "q") break;                       // quit
        else printf("Please type a number from the menu.\n");       // anything else
    }                                                               // end of the loop
    printf("Goodbye.\n");                                           // leave politely
    return 0;                                                       // success
}                                                                   // end of main
