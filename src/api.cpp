// api.cpp: command-line front end for the web page. It reuses the same headers as menu.cpp, but prints JSON instead of text.
// Usage:  api <datafile.bin> <command> [key=value ...]
// Commands: info, list, stats, sort, search, lookup, add, added, delete, reset, settle
#include <algorithm>                                                // sort helpers: min, max, reverse, nth_element
#include <cmath>                                                    // llround: dollars to whole cents
#include <cstdio>                                                   // printf, fopen, fread, fwrite
#include <cstdlib>                                                  // strtod, strtoll
#include <ctime>                                                    // time(nullptr): current Unix time for new transactions
#include <map>                                                      // key=value argument table
#include <string>                                                   // std::string
#include <unordered_map>                                            // hash table: transaction id -> position
#include <vector>                                                   // std::vector
#include "bench.h"                                                  // timeMs and medianOf: the stopwatch
#include "search.h"                                                 // linear, binary, interpolation search and the CUNY ID hash index
#include "settle.h"                                                 // net balances, union-find groups, greedy settlement, exact DP
#include "sorts.h"                                                  // quicksort, merge sort, heap sort, radix sort
#include "txn_io.h"                                                 // the Txn record, categories, CUNY ID rules
using namespace std;                                                // lets us write vector instead of std::vector

typedef map<string, string> Args;                                   // the key=value words typed after the command

static string jsonStr(const string& s) {                            // turn text into a quoted, escaped JSON string
    string o = "\"";                                                // opening quote
    for (char c : s) {                                              // look at every character
        if (c == '"' || c == '\\') { o += '\\'; o += c; }           // escape quotes and backslashes
        else if ((unsigned char)c < 32) o += ' ';                   // replace control characters with a space
        else o += c;                                                // normal character
    }                                                               // end of the loop
    return o + "\"";                                                // closing quote
}                                                                   // end of jsonStr

static int fail(const string& msg) {                                // print an error as JSON and give a failing exit code
    printf("{\"error\":%s}\n", jsonStr(msg).c_str());               // the web page shows this message
    return 1;                                                       // non-zero means "something went wrong"
}                                                                   // end of fail

static string argStr(const Args& a, const string& k, const string& def = "") {   // read a text argument, or use a default
    auto it = a.find(k);                                            // look the key up
    return it == a.end() ? def : it->second;                        // found it, or fall back
}                                                                   // end of argStr

static long long argNum(const Args& a, const string& k, long long def) {   // read a whole-number argument, or use a default
    auto it = a.find(k);                                            // look the key up
    if (it == a.end() || it->second.empty()) return def;            // missing: use the default
    char* end = nullptr;                                            // where parsing stopped
    long long v = strtoll(it->second.c_str(), &end, 10);            // parse the digits
    return (end && *end == 0) ? v : def;                            // the whole text must be a number
}                                                                   // end of argNum

static void printTxnJson(const Txn& t) {                            // print one transaction as a JSON object
    printf("{\"id\":%d,\"from\":%d,\"to\":%d,\"cents\":%lld,\"ts\":%lld,\"when\":\"%s\",\"cat\":%d,\"category\":\"%s\"}",
           t.id, t.from_cuny, t.to_cuny, (long long)t.cents, (long long)t.ts,   // id, who owes whom, amount, Unix time
           formatEpochUtc(t.ts).c_str(), t.cat, categoryName(t.cat));   // readable time, category number and name
}                                                                   // end of printTxnJson

static void printRows(const vector<Txn>& v, size_t limit) {         // print up to `limit` transactions as a JSON array
    printf("[");                                                    // start of the array
    for (size_t i = 0; i < v.size() && i < limit; ++i) {            // each transaction, up to the limit
        if (i) printf(",");                                         // commas go between items
        printTxnJson(v[i]);                                         // the item itself
    }                                                               // end of the loop
    printf("]");                                                    // end of the array
}                                                                   // end of printRows

static vector<Txn> loadAll(const string& path, Header& h, size_t& baseCount) {   // load the main file plus any added transactions
    vector<Txn> v = loadTxns(path, h);                              // the generated dataset (never changed by the web page)
    baseCount = v.size();                                           // remember how many came from the main file
    FILE* f = fopen((path + ".added").c_str(), "rb");               // the side file where transactions added in the browser are kept
    if (f) {                                                        // it only exists after the first "add"
        Txn t;                                                      // one record at a time
        while (fread(&t, sizeof t, 1, f) == 1) v.push_back(t);      // append every saved record
        fclose(f);                                                  // close the file
    }                                                               // end of the side-file branch
    return v;                                                       // everything together
}                                                                   // end of loadAll

static vector<Txn> readSideFile(const string& path) {               // the transactions added through the web page (empty if none)
    vector<Txn> v;                                                  // the records
    FILE* f = fopen((path + ".added").c_str(), "rb");               // the side file
    if (!f) return v;                                               // it only exists after the first "add"
    Txn t;                                                          // one record at a time
    while (fread(&t, sizeof t, 1, f) == 1) v.push_back(t);          // read every complete record
    fclose(f);                                                      // close the file
    return v;                                                       // the added transactions
}                                                                   // end of readSideFile

static bool readHeaderOnly(const string& path, Header& h) {         // read just the 32-byte header (fast, even for a huge file)
    FILE* f = fopen(path.c_str(), "rb");                            // open the data file
    if (!f) return false;                                           // missing
    bool ok = fread(&h, sizeof h, 1, f) == 1 && h.magic == 0x434D4633;   // read it and check the signature
    fclose(f);                                                      // close the file
    return ok;                                                      // false for old or foreign files
}                                                                   // end of readHeaderOnly

static int cmdInfo(const Header& h, size_t added) {                 // basic facts about the data (does not load the records)
    printf("{\"n\":%llu,\"base\":%llu,\"added\":%zu,\"people\":%u,\"mode\":%u,\"seed\":%llu,\"categories\":[",
           (unsigned long long)h.n + added, (unsigned long long)h.n, added, h.people, h.mode, (unsigned long long)h.seed);   // counts and generator settings
    for (int c = 0; c < NUM_CATEGORIES; ++c) printf("%s\"%s\"", c ? "," : "", categoryName(c));   // category names in order
    printf("]}\n");                                                 // end of the JSON object
    return 0;                                                       // success
}                                                                   // end of cmdInfo

static int cmdList(const string& path, const Header& h, const Args& a) {   // the "data" view: one page of transactions, read straight from the file
    vector<Txn> side = readSideFile(path);                          // added transactions come after the generated ones
    unsigned long long total = h.n + side.size();                   // how many records exist in all
    unsigned long long offset = (unsigned long long)max(0LL, argNum(a, "offset", 0));   // first record to show
    size_t limit = (size_t)max(1LL, min(200LL, argNum(a, "limit", 50)));   // page size
    if (offset >= total) offset = total ? total - 1 : 0;            // stay inside the data
    vector<Txn> rows;                                               // the page
    FILE* f = fopen(path.c_str(), "rb");                            // the data file
    if (!f) return fail("cannot open " + path);                     // missing
    for (unsigned long long i = offset; i < total && rows.size() < limit; ) {   // collect records offset .. offset+limit-1
        if (i < h.n) {                                              // this record is in the generated file
            size_t want = (size_t)min<unsigned long long>(limit - rows.size(), h.n - i);   // how many we can read in one go
            vector<Txn> chunk(want);                                // room for them
            fseek(f, (long)(sizeof(Header) + i * sizeof(Txn)), SEEK_SET);   // jump straight to record i
            size_t got = fread(chunk.data(), sizeof(Txn), want, f); // read them
            rows.insert(rows.end(), chunk.begin(), chunk.begin() + (long)got);   // keep what we got
            i += got ? got : want;                                  // move on
        } else {                                                    // this record is one of the added ones
            rows.push_back(side[(size_t)(i - h.n)]); ++i;           // take it from the side file
        }                                                           // end of the two cases
    }                                                               // end of the loop
    fclose(f);                                                      // close the file
    printf("{\"total\":%llu,\"offset\":%llu,\"rows\":", total, offset); printRows(rows, rows.size()); printf("}\n");   // the page
    return 0;                                                       // success
}                                                                   // end of cmdList

static int cmdAdded(const string& path) {                           // list the transactions added through the web page
    vector<Txn> side = readSideFile(path);                          // read the side file
    printf("{\"rows\":"); printRows(side, side.size()); printf("}\n");   // all of them
    return 0;                                                       // success
}                                                                   // end of cmdAdded

static int cmdDelete(const string& path, const Args& a) {           // delete ONE added transaction (generated data can never be deleted)
    long long id = argNum(a, "id", -1);                             // which transaction
    vector<Txn> side = readSideFile(path);                          // the added transactions
    vector<Txn> keep;                                               // the ones that stay
    bool found = false;                                             // did we find the one to delete?
    for (const Txn& t : side) { if (t.id == id && !found) found = true; else keep.push_back(t); }   // drop the first match
    if (!found) return fail("That transaction was not added through this page, so it cannot be deleted.");   // generated data is protected
    string sidePath = path + ".added";                              // the side file's name
    if (keep.empty()) remove(sidePath.c_str());                     // nothing left: remove the file
    else {                                                          // otherwise rewrite it without the deleted record
        FILE* f = fopen(sidePath.c_str(), "wb");                    // overwrite
        if (!f) return fail("Could not write the side file. Check folder permissions.");   // e.g. read-only folder
        fwrite(keep.data(), sizeof(Txn), keep.size(), f); fclose(f);   // save the remaining records
    }                                                               // end of the rewrite
    printf("{\"ok\":true,\"id\":%lld}\n", id);                      // confirm
    return 0;                                                       // success
}                                                                   // end of cmdDelete

static int cmdStats(const vector<Txn>& v) {                         // the "stats" menu option
    if (v.empty()) return fail("no data");                          // nothing to summarize
    int64_t total = 0, mn = v[0].cents, mx = v[0].cents;            // total money moved, smallest and biggest amount
    int64_t t0 = v[0].ts, t1 = v[0].ts;                             // earliest and latest time
    size_t cnt[NUM_CATEGORIES] = {0};                               // transactions per category
    long long sum[NUM_CATEGORIES] = {0};                            // money per category
    vector<long long> amounts; amounts.reserve(v.size());          // all amounts, for the median
    for (const Txn& t : v) {                                        // one pass over everything
        total += t.cents; mn = min(mn, t.cents); mx = max(mx, t.cents);   // totals and extremes
        t0 = min(t0, t.ts); t1 = max(t1, t.ts);                     // time range
        ++cnt[t.cat]; sum[t.cat] += t.cents;                        // per-category figures
        amounts.push_back(t.cents);                                 // remember the amount
    }                                                               // end of the pass
    nth_element(amounts.begin(), amounts.begin() + (long)amounts.size() / 2, amounts.end());   // median in O(n)
    CunyHashIndex idx; idx.build(v);                                // hash index, used to count distinct people
    vector<long long> net = buildNet(v);                            // net balance of every person
    size_t creditors = 0, debtors = 0; int bestC = 0, bestD = 0;    // counts and the slots of the biggest creditor/debtor
    for (size_t i = 0; i < net.size(); ++i) {                       // look at every slot
        if (net[i] > 0) ++creditors; else if (net[i] < 0) ++debtors;   // creditor or debtor
        if (net[i] > net[(size_t)bestC]) bestC = (int)i;            // track the biggest creditor
        if (net[i] < net[(size_t)bestD]) bestD = (int)i;            // track the biggest debtor
    }                                                               // end of the loop
    size_t both = 0;                                                // members who appear both as a payer and as a receiver
    for (const auto& kv : idx.from) both += idx.to.count(kv.first); // count the overlap
    size_t covered = idx.from.size() + idx.to.size() - both;        // distinct CUNY IDs that appear anywhere
    printf("{\"covered\":%zu,\"bothRoles\":%zu,\"possible\":%d,", covered, both, ID_SPAN);   // coverage of the 1,000,000 possible IDs
    printf("\"n\":%zu,\"payers\":%zu,\"receivers\":%zu,\"totalCents\":%lld,\"avgCents\":%lld,\"medianCents\":%lld,",
           v.size(), idx.from.size(), idx.to.size(), (long long)total, (long long)(total / (int64_t)v.size()), amounts[amounts.size() / 2]);
    printf("\"minCents\":%lld,\"maxCents\":%lld,\"from\":\"%s\",\"to\":\"%s\",", (long long)mn, (long long)mx,
           formatEpochUtc(t0).c_str(), formatEpochUtc(t1).c_str());   // extremes and time range
    printf("\"creditors\":%zu,\"debtors\":%zu,\"bestCreditor\":{\"cuny\":%d,\"cents\":%lld},\"bestDebtor\":{\"cuny\":%d,\"cents\":%lld},\"categories\":[",
           creditors, debtors, slotToCuny(bestC), net[(size_t)bestC], slotToCuny(bestD), -net[(size_t)bestD]);   // who is owed / owes the most
    for (int c = 0; c < NUM_CATEGORIES; ++c)                        // one entry per category
        printf("%s{\"name\":\"%s\",\"count\":%zu,\"totalCents\":%lld,\"avgCents\":%lld}", c ? "," : "", categoryName(c),
               cnt[c], sum[c], cnt[c] ? sum[c] / (long long)cnt[c] : 0LL);
    printf("]}\n");                                                 // end of the JSON object
    return 0;                                                       // success
}                                                                   // end of cmdStats

static int cmdSort(const vector<Txn>& v, const Args& a) {          // the "sort" menu option: 4 algorithms, timed
    bool byTime = argStr(a, "field") == "time";                     // sort by time, otherwise by amount
    bool desc = argStr(a, "order") == "desc";                       // high to low, otherwise low to high
    size_t limit = (size_t)max(1LL, min(200LL, argNum(a, "limit", 20)));   // how many rows to send back
    const char* names[4] = {"quicksort", "mergesort", "heapsort", "radixsort"};   // the algorithms
    vector<Txn> result;                                             // the final sorted list
    printf("{\"field\":\"%s\",\"order\":\"%s\",\"algorithms\":[", byTime ? "time" : "amount", desc ? "desc" : "asc");   // start of the JSON
    for (int k = 0; k < 4; ++k) {                                   // run each algorithm
        vector<double> t; bool ok = true;                           // timings of the repeats, and whether the order was right
        for (int r = 0; r < 3; ++r) {                               // 3 repeats, keep the median
            vector<Txn> work = v;                                   // fresh copy, made OUTSIDE the timer
            t.push_back(timeMs([&] {                                // time the sort (and the flip for high-to-low)
                if (byTime) {                                       // sorting by time
                    if (k == 0) quickSort(work, ByTime{}); else if (k == 1) mergeSort(work, ByTime{});
                    else if (k == 2) heapSort(work, ByTime{}); else radixSort(work, ByTime{});
                } else {                                            // sorting by amount
                    if (k == 0) quickSort(work, ByAmount{}); else if (k == 1) mergeSort(work, ByAmount{});
                    else if (k == 2) heapSort(work, ByAmount{}); else radixSort(work, ByAmount{});
                }                                                   // end of the field choice
                if (desc) reverse(work.begin(), work.end());        // high to low = sort low to high, then flip
            }));                                                    // end of the timed block
            vector<Txn> chk = work; if (desc) reverse(chk.begin(), chk.end());   // undo the flip to check the order
            ok = ok && (byTime ? isSortedBy(chk, ByTime{}) : isSortedBy(chk, ByAmount{}));   // verify it is in order
            if (r == 2) result.swap(work);                          // keep the last result
        }                                                           // end of the repeats
        printf("%s{\"name\":\"%s\",\"ms\":%.3f,\"ok\":%s,\"taught\":%s}", k ? "," : "", names[k], medianOf(t), ok ? "true" : "false", k == 3 ? "false" : "true");
    }                                                               // end of the algorithm loop
    printf("],\"rows\":"); printRows(result, limit); printf("}\n"); // the first rows of the sorted list
    return 0;                                                       // success
}                                                                   // end of cmdSort

static int cmdSearch(const vector<Txn>& v, const Args& a) {         // the "search by CUNY ID" menu option
    bool asFrom = argStr(a, "mode", "owes") != "owed";              // owes = the person is the payer; owed = the receiver
    long long id = argNum(a, "cuny", 0);                            // the CUNY ID typed in the page
    if (!isValidCunyId(id)) return fail("That is not a valid CUNY ID (24000000-24999999).");   // validate
    size_t limit = (size_t)max(1LL, min(200LL, argNum(a, "limit", 20)));   // how many rows to send back
    vector<Txn> sortedCol;                                          // sorted copy needed by binary search
    double prepSort = timeMs([&] { sortedCol = asFrom ? sortedCopy(v, ByFrom{}) : sortedCopy(v, ByTo{}); });   // one-time cost of sorting
    CunyHashIndex idx;                                              // hash index needed by the third algorithm
    double prepHash = timeMs([&] { idx.build(v); });                // one-time cost of building the index
    vector<Txn> r1, r2, r3; vector<double> t1, t2, t3;              // answers and timings of the three algorithms
    for (int r = 0; r < 7; ++r) {                                   // 7 repeats, keep the median
        t1.push_back(timeMs([&] { r1 = findByCunyLinear(v, (int32_t)id, asFrom); }));   // algorithm 1: linear scan
        t2.push_back(timeMs([&] { r2 = asFrom ? findByCunyBinary(sortedCol, (int32_t)id, ByFrom{}) : findByCunyBinary(sortedCol, (int32_t)id, ByTo{}); }));   // algorithm 2: binary search
        t3.push_back(timeMs([&] { r3 = idx.find(v, (int32_t)id, asFrom); }));   // algorithm 3: hash index
    }                                                               // end of the repeats
    long long total = 0; for (const Txn& t : r1) total += t.cents;  // total amount over all matches
    printf("{\"cuny\":%lld,\"mode\":\"%s\",\"matches\":%zu,\"totalCents\":%lld,\"agree\":%s,\"prepSortMs\":%.3f,\"prepHashMs\":%.3f,",
           id, asFrom ? "owes" : "owed", r1.size(), total, (r1.size() == r2.size() && r2.size() == r3.size()) ? "true" : "false", prepSort, prepHash);
    printf("\"algorithms\":[{\"name\":\"linear scan\",\"big_o\":\"O(n)\",\"us\":%.2f},{\"name\":\"binary search\",\"big_o\":\"O(log n)\",\"us\":%.2f},{\"name\":\"hash index\",\"big_o\":\"O(1)\",\"us\":%.2f}],\"rows\":",
           medianOf(t1) * 1000, medianOf(t2) * 1000, medianOf(t3) * 1000);   // ms * 1000 = microseconds
    printRows(r1, limit); printf("}\n");                             // the first matching transactions
    return 0;                                                       // success
}                                                                   // end of cmdSearch

static int cmdLookup(const vector<Txn>& v, const Args& a) {         // the "look up a transaction" menu option
    long long id = argNum(a, "id", -1);                             // the transaction id typed in the page
    if (id < 0) return fail("Enter a transaction id (a whole number).");   // validate
    vector<Txn> byId = v;                                           // binary and interpolation search need the list sorted by id
    if (!isSortedBy(byId, ById{})) quickSort(byId, ById{});         // it normally already is, so this is skipped
    unordered_map<int, size_t> table;                               // hash table: id -> position
    double prepHash = timeMs([&] { table.reserve(v.size()); for (size_t i = 0; i < v.size(); ++i) table[v[i].id] = i; });   // one-time cost
    long pLin = -1, pBin = -1, pInt = -1; const Txn* hit = nullptr; // the answers of the four methods
    vector<double> tL, tB, tI, tH;                                  // their timings
    for (int r = 0; r < 101; ++r) {                                 // one lookup is tiny, so repeat 101 times and keep the median
        tL.push_back(timeMs([&] { pLin = linearSearchId(v, (int)id); }));          // algorithm 1: linear search
        tB.push_back(timeMs([&] { pBin = binarySearchId(byId, (int)id); }));       // algorithm 2: binary search
        tI.push_back(timeMs([&] { pInt = interpolationSearchId(byId, (int)id); })); // algorithm 3: interpolation search
        tH.push_back(timeMs([&] { auto it = table.find((int)id); hit = it == table.end() ? nullptr : &v[it->second]; }));   // algorithm 4: hash table
    }                                                               // end of the repeats
    printf("{\"id\":%lld,\"found\":%s,\"prepHashMs\":%.3f,\"algorithms\":[", id, hit ? "true" : "false", prepHash);   // start of the JSON
    printf("{\"name\":\"linear search\",\"big_o\":\"O(n)\",\"us\":%.3f},{\"name\":\"binary search\",\"big_o\":\"O(log n)\",\"us\":%.3f},", medianOf(tL) * 1000, medianOf(tB) * 1000);
    printf("{\"name\":\"interpolation search\",\"big_o\":\"O(log log n)\",\"us\":%.3f},{\"name\":\"hash table\",\"big_o\":\"O(1)\",\"us\":%.3f}],\"agree\":%s,\"txn\":",
           medianOf(tI) * 1000, medianOf(tH) * 1000, ((pLin >= 0) == (pBin >= 0) && (pBin >= 0) == (pInt >= 0) && (pInt >= 0) == (hit != nullptr)) ? "true" : "false");
    if (hit) printTxnJson(*hit); else printf("null");                // the transaction itself, if it exists
    printf("}\n");                                                  // end of the JSON object
    return 0;                                                       // success
}                                                                   // end of cmdLookup

static int cmdAdd(const string& path, const Header& h, const Args& a) {   // the "add a transaction" menu option
    long long from = argNum(a, "from", 0), to = argNum(a, "to", 0), cat = argNum(a, "cat", -1);   // typed values
    if (!isValidCunyId(from)) return fail("The paying CUNY ID is not valid (24000000-24999999).");   // validate the payer
    if (!isValidCunyId(to)) return fail("The receiving CUNY ID is not valid (24000000-24999999).");  // validate the receiver
    if (from == to) return fail("A person cannot owe themselves.");  // the rule: from and to must differ
    string d = argStr(a, "dollars");                                // the amount in dollars, as text
    char* end = nullptr; double dollars = strtod(d.c_str(), &end);  // parse it
    if (d.empty() || !end || *end != 0) return fail("The amount is not a number.");   // not a number
    long long cents = llround(dollars * 100.0);                     // dollars to whole cents
    if (cents <= 0) return fail("The amount must be positive.");    // amounts must be positive
    if (cat < 0 || cat >= NUM_CATEGORIES) return fail("Pick a category.");   // validate the category
    int nextId = (int)h.n;                                          // generated ids are 0..n-1, so the next free id starts at n
    for (const Txn& t : readSideFile(path)) nextId = max(nextId, t.id + 1);   // or one more than the largest added id
    Txn t{cents, (int64_t)time(nullptr), nextId, (int32_t)from, (int32_t)to, (int32_t)cat};   // build the record, stamped with the current Unix time
    FILE* f = fopen((path + ".added").c_str(), "ab");               // append to the side file (the main file is never touched)
    if (!f) return fail("Could not write the side file next to the data file. Check folder permissions.");   // e.g. read-only folder
    fwrite(&t, sizeof t, 1, f); fclose(f);                          // save the record
    printf("{\"ok\":true,\"txn\":"); printTxnJson(t); printf("}\n"); // confirm with the saved record
    return 0;                                                       // success
}                                                                   // end of cmdAdd

static int cmdReset(const string& path) {                           // remove every transaction added through the page
    bool removed = remove((path + ".added").c_str()) == 0;          // delete the side file
    printf("{\"ok\":true,\"removed\":%s}\n", removed ? "true" : "false");   // say whether there was anything to remove
    return 0;                                                       // success
}                                                                   // end of cmdReset

static int cmdSettle(const vector<Txn>& v, const Args& a) {         // the "settle" option: minimize the payments
    size_t limit = (size_t)max(1LL, min(500LL, argNum(a, "limit", 25)));   // how many payments to send back
    vector<long long> net; vector<vector<Balance>> groups; vector<Pay> pays;   // net balances, friend groups, payments
    double msNet = timeMs([&] { net = buildNet(v); });              // step 1: net balance of every person
    double msGrp = timeMs([&] { groups = groupBalances(v, net); }); // step 2: independent friend groups (union-find)
    double msGreedy = timeMs([&] { for (const auto& g : groups) { auto p = greedySettle(g); pays.insert(pays.end(), p.begin(), p.end()); } });   // step 3: greedy per group
    size_t exactGroups = 0, optimal = 0, greedyOnThose = 0, skipped = 0, largest = 0;   // statistics for the exact DP
    double msDp = timeMs([&] {                                      // step 4: exact DP on groups of at most 20 people
        for (const auto& g : groups) {                              // each group
            largest = max(largest, g.size());                       // track the biggest group
            if (g.size() > 20) { ++skipped; continue; }             // too big for the DP
            vector<long long> amts; for (const Balance& b : g) amts.push_back(b.amt);   // just the balances
            optimal += (size_t)exactMinPayments(amts); greedyOnThose += greedySettle(g).size(); ++exactGroups;   // compare the two
        }                                                           // end of the group loop
    });                                                             // end of the timed block
    bool ok = verifySettlement(net, pays);                          // every balance must become exactly 0
    printf("{\"before\":%zu,\"after\":%zu,\"pct\":%.2f,\"groups\":%zu,\"largestGroup\":%zu,\"exactGroups\":%zu,\"optimal\":%zu,\"greedyOnThose\":%zu,\"skipped\":%zu,",
           v.size(), pays.size(), 100.0 * (double)pays.size() / (double)v.size(), groups.size(), largest, exactGroups, optimal, greedyOnThose, skipped);
    printf("\"msNet\":%.3f,\"msGroups\":%.3f,\"msGreedy\":%.3f,\"msDp\":%.3f,\"verified\":%s,\"payments\":[", msNet, msGrp, msGreedy, msDp, ok ? "true" : "false");
    for (size_t i = 0; i < pays.size() && i < limit; ++i)           // the first payments
        printf("%s{\"from\":%d,\"to\":%d,\"cents\":%lld}", i ? "," : "", slotToCuny(pays[i].from), slotToCuny(pays[i].to), pays[i].amt);
    printf("]}\n");                                                 // end of the JSON object
    return 0;                                                       // success
}                                                                   // end of cmdSettle

int main(int argc, char** argv) {                                   // program entry point
    if (argc < 3) return fail("usage: api <datafile.bin> <command> [key=value ...]");   // need at least a file and a command
    string path = argv[1], cmd = argv[2];                           // the data file and the command
    Args args;                                                      // the key=value words
    for (int i = 3; i < argc; ++i) {                                // read every extra word
        string w = argv[i]; size_t eq = w.find('=');                // split at the first =
        if (eq != string::npos) args[w.substr(0, eq)] = w.substr(eq + 1);   // store key and value
    }                                                               // end of the loop
    if (cmd == "reset") return cmdReset(path);                      // reset does not need the data loaded
    if (cmd == "added") return cmdAdded(path);                      // neither does listing the added transactions
    if (cmd == "delete") return cmdDelete(path, args);              // nor deleting one of them
    Header h;                                                       // the file header
    if (!readHeaderOnly(path, h)) return fail("bad file header: this data file is missing or was made by an older generate program. Regenerate it.");
    if (cmd == "info") return cmdInfo(h, readSideFile(path).size());   // info and list read only what they need
    if (cmd == "list") return cmdList(path, h, args);               // a page of the data
    if (cmd == "add") return cmdAdd(path, h, args);                 // add a transaction (needs only the header and side file)
    size_t base = 0; vector<Txn> v;                                 // base count and all transactions
    try { v = loadAll(path, h, base); }                             // load the saved file (it is never regenerated here)
    catch (const exception& e) { return fail(e.what()); }           // explain what went wrong
    if (cmd == "stats") return cmdStats(v);                         // stats
    if (cmd == "sort") return cmdSort(v, args);                     // sort
    if (cmd == "search") return cmdSearch(v, args);                 // search by CUNY ID
    if (cmd == "lookup") return cmdLookup(v, args);                 // look up one transaction
    if (cmd == "settle") return cmdSettle(v, args);                 // settle
    return fail("unknown command: " + cmd);                         // anything else
}                                                                   // end of main
