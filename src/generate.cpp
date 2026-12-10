// generate.cpp - builds the CUNY community-aid club dataset ONCE and saves it to disk.
// Build:  g++ -std=c++17 -O2 generate.cpp -o generate
// Run:    ./generate N members seed out.bin [--random] [--narrow] [--csv]
//   ./generate 2000000 1000000 42 data/club_full.bin    every possible CUNY ID is a member (the web page uses this one)
//   ./generate 1000000 100000 42 data/club_1M.bin       100,000 members, 1,000,000 transactions
//   ./generate 1000 200 42 data/club_1k.bin --csv       also writes club_1k.csv you can open in Excel
//   --random  any member can owe any other member (one big connected network instead of pods)
//   --narrow  use CUNY IDs 24000000-24499999 only (fewer IDs = more repeat transactions per member)
// The club: members help each other with bills and expenses. Members belong to small "pods" of 3 to 8 students who help
// each other. When N >= members, every member is guaranteed to appear at least once as someone who owes and once as
// someone who is owed, so a search for any member's CUNY ID always finds results.
#include <algorithm>                                                // std::shuffle, std::min, std::max, std::max_element
#include <cmath>                                                    // log() and llround()
#include <cstdlib>                                                  // strtoull / strtoul convert text to numbers
#include <iostream>                                                 // cout / cerr for printing messages
#include <numeric>                                                  // std::iota fills a list with consecutive numbers
#include <random>                                                   // random number generators and distributions
#include <utility>                                                  // std::pair holds (who owes, who is owed)
#include "txn_io.h"                                                 // our Txn record and the save/load functions
using namespace std;                                                // lets us write vector instead of std::vector, and so on

int main(int argc, char** argv) {                                   // program starts here; argv holds the words typed after ./generate
    if (argc < 5) {                                                 // we need: program, N, members, seed, outfile
        cerr << "usage: " << argv[0] << " N members seed out.bin [--random] [--narrow] [--csv]\n";   // show how to use the program
        return 1;                                                   // exit with an error code
    }                                                               // end of the usage check
    const uint64_t N = strtoull(argv[1], nullptr, 10);              // 1st argument: how many transactions to create
    const uint32_t people = (uint32_t)strtoul(argv[2], nullptr, 10);// 2nd argument: how many different CUNY IDs (members) take part
    const uint64_t seed = strtoull(argv[3], nullptr, 10);           // 3rd argument: the random seed (for example 42)
    const string out = argv[4];                                     // 4th argument: the output file name
    bool csv = false, randomMode = false, narrow = false;           // option flags, all off until we see them
    for (int i = 5; i < argc; ++i) {                                // look at every extra argument after the 4 required ones
        string a = argv[i];                                         // the current extra argument
        if (a == "--csv") csv = true;                               // also write a CSV file
        if (a == "--random") randomMode = true;                     // use random pairs instead of pods
        if (a == "--narrow") narrow = true;                         // use the narrower CUNY ID range
    }                                                               // end of option parsing
    const int32_t idMax = narrow ? CUNY_ID_MAX_NARROW : CUNY_ID_MAX;// largest ID we may hand out
    const uint32_t idCount = (uint32_t)(idMax - CUNY_ID_MIN + 1);   // how many different IDs are available in the chosen range
    if (people < (randomMode ? 2u : 3u)) { cerr << "need at least 2 members (3 for pods)\n"; return 1; }   // too few members to make payments
    if (people > idCount) { cerr << "only " << idCount << " different IDs exist in that range\n"; return 1; }   // cannot give out more unique IDs than exist

    mt19937_64 rng(seed);                                           // the random number generator; the same seed gives identical data every run
    vector<int32_t> pool(idCount);                                  // list of every possible CUNY ID in the range
    iota(pool.begin(), pool.end(), CUNY_ID_MIN);                    // fill it with 24000000, 24000001, ...
    shuffle(pool.begin(), pool.end(), rng);                         // mix them randomly
    pool.resize(people);                                            // keep only the first `people` IDs: these are the club's members

    // Category settings, in the same order as categoryName(): how often it happens, typical amount in cents, and spread.
    //                                   food  transp. entert. travel books childc. clothes subscr. grocer. utilit. other
    const double catW[NUM_CATEGORIES]   = {0.18, 0.14,  0.07,   0.04,  0.09, 0.07,   0.06,   0.07,   0.16,   0.08,   0.04};   // frequency of each category (adds to 1.0)
    const double median[NUM_CATEGORIES] = {1800, 1500,  2500,   12000, 6500, 9000,   4500,   1200,   4000,   7000,   2500};   // typical amount in cents ($18, $15, $25, ...)
    const double sigma[NUM_CATEGORIES]  = {0.5,  0.5,   0.7,    0.8,   0.5,  0.6,    0.6,    0.3,    0.5,    0.5,    0.8};    // how spread out the amounts are
    discrete_distribution<int> pickCat(catW, catW + NUM_CATEGORIES);// picks a category number using the frequencies above
    uniform_real_distribution<double> unit(0.0, 1.0);               // random number between 0 and 1 (used for the "round dollars" rule)
    uniform_int_distribution<int64_t> when(0, SECONDS_PER_YEAR - 1);// a random second inside the one-year window

    // Step 1: decide WHO owes WHOM for every transaction. Each pair is (payer CUNY ID, receiver CUNY ID).
    vector<pair<int32_t, int32_t>> pairs;                           // one entry per transaction
    pairs.reserve(N);                                               // allocate once
    if (randomMode) {                                               // ===== random mode: anyone can owe anyone =====
        for (size_t i = 0; i < pool.size() && pairs.size() < N; ++i)   // coverage ring: member i owes member i+1 (the last owes the first)
            pairs.emplace_back(pool[i], pool[(i + 1) % pool.size()]);  // so every member owes once and is owed once
        uniform_int_distribution<size_t> pick(0, pool.size() - 1);  // picks a random position in the ID list
        while (pairs.size() < N) {                                  // the rest of the transactions are random pairs
            size_t a = pick(rng), b = pick(rng);                    // pick two members
            while (b == a) b = pick(rng);                           // if it is the same person, pick again (from and to must differ)
            pairs.emplace_back(pool[a], pool[b]);                   // record the pair
        }                                                           // end of the random pairs
    } else {                                                        // ===== pod mode (default) =====
        vector<vector<int32_t>> groups;                             // a list of pods; each pod is a list of CUNY IDs
        uniform_int_distribution<int> gsize(3, 8);                  // each pod has 3 to 8 members
        for (size_t i = 0; i < pool.size();) {                      // walk through the shuffled IDs, cutting off one pod at a time
            size_t s = min<size_t>((size_t)gsize(rng), pool.size() - i);   // choose a pod size, but never more members than remain
            if (s < 3 && !groups.empty()) {                         // 1-2 leftover members would be too few for a pod
                for (size_t k = 0; k < s; ++k) groups.back().push_back(pool[i + k]);   // add them to the previous pod instead
                break;                                              // everyone is placed, so stop
            }                                                       // end of the leftover case
            groups.emplace_back(pool.begin() + (long)i, pool.begin() + (long)(i + s));   // create a new pod from the next s IDs
            i += s;                                                 // move past the members we just placed
        }                                                           // end of the grouping loop
        for (const auto& g : groups)                                // coverage ring inside every pod
            for (size_t j = 0; j < g.size() && pairs.size() < N; ++j)   // member j owes member j+1 (the last owes the first)
                pairs.emplace_back(g[j], g[(j + 1) % g.size()]);    // so every member owes once and is owed once
        uniform_int_distribution<size_t> pickGroup(0, groups.size() - 1);   // picks any pod with equal chance
        while (pairs.size() < N) {                                  // the rest of the transactions are random pairs inside a pod
            auto& g = groups[pickGroup(rng)];                       // choose a random pod
            uniform_int_distribution<size_t> pm(0, g.size() - 1);   // picks a member position inside that pod
            size_t a = pm(rng), b = pm(rng);                        // pick two members
            while (b == a) b = pm(rng);                             // if it is the same person, pick again (from and to must differ)
            pairs.emplace_back(g[a], g[b]);                         // record the pair
        }                                                           // end of the random pairs
    }                                                               // end of the mode choice
    shuffle(pairs.begin(), pairs.end(), rng);                       // mix the order so the coverage transactions are not all at the start

    // Step 2: give every pair an amount, a time and a category, and number the transactions 0, 1, 2, ...
    vector<Txn> v(N);                                               // the list that will hold all N transactions
    for (uint64_t i = 0; i < N; ++i) {                              // build transaction number i
        int cat = pickCat(rng);                                     // pick a category (food, transportation, books, ...)
        double dollars = lognormal_distribution<double>(log(median[cat]), sigma[cat])(rng) / 100.0;   // random amount around the category's typical price
        int64_t c = (unit(rng) < 0.7) ? (int64_t)llround(dollars) * 100   // 70% of the time: whole dollars (people like round numbers)
                                      : (int64_t)llround(dollars * 100);  // other 30%: exact cents
        c = max<int64_t>(c, 100);                                   // never less than $1.00 (100 cents)
        v[i] = Txn{c, EPOCH_START + when(rng), (int32_t)i, pairs[i].first, pairs[i].second, cat};   // cents, Unix time, id, who owes, who is owed, category
    }                                                               // end of the loop

    Header h; h.n = N; h.people = people; h.mode = randomMode ? 1 : 0; h.seed = seed;   // fill in the file header
    saveTxns(out, h, v);                                            // write the header and all transactions to the .bin file

    if (csv) {                                                      // only if --csv was requested
        string cp = out.substr(0, out.rfind('.')) + ".csv";         // CSV name = same as the .bin name but ending in .csv
        FILE* f = fopen(cp.c_str(), "w");                           // open the CSV file for writing as text
        fprintf(f, "id,from_cuny_id,to_cuny_id,amount_cents,amount_usd,unix_time,datetime_utc,category\n");   // first row: the column names
        for (auto& t : v)                                           // write one row per transaction
            fprintf(f, "%d,%d,%d,%lld,%lld.%02lld,%lld,%s,%s\n",   // id, from ID, to ID, cents, dollars.cents, epoch time, readable time, category
                    t.id, t.from_cuny, t.to_cuny, (long long)t.cents, (long long)(t.cents / 100), (long long)(t.cents % 100),   // the numbers
                    (long long)t.ts, formatEpochUtc(t.ts).c_str(), categoryName(t.cat));   // epoch time, readable time, category name
        fclose(f);                                                  // close the CSV file
    }                                                               // end of the CSV section

    // ---- sanity checks: reload from disk and verify every rule ----
    Header h2; auto r = loadTxns(out, h2);                          // read back the file we just wrote, to test the saved copy
    vector<long long> net(ID_SPAN, 0);                              // net[slot] = running balance of a person; slot = id - CUNY_ID_MIN
    vector<char> owes(ID_SPAN, 0), owed(ID_SPAN, 0);                // did this ID ever appear as a payer / as a receiver?
    vector<size_t> catCount(NUM_CATEGORIES, 0);                     // how many transactions fall in each category
    bool ok = (r.size() == N);                                      // check 1: we got back exactly N transactions
    for (auto& t : r) {                                             // check every transaction
        ok = ok && isValidCunyId(t.from_cuny) && isValidCunyId(t.to_cuny)   // both CUNY IDs must be inside 24000000..24999999
                && t.from_cuny != t.to_cuny                         // nobody owes themselves
                && t.cents > 0                                      // the amount is positive
                && t.ts >= EPOCH_START && t.ts < EPOCH_START + SECONDS_PER_YEAR   // the Unix time is inside the one-year window
                && t.cat >= 0 && t.cat < NUM_CATEGORIES;            // the category number exists
        if (ok) {                                                   // only do the bookkeeping while everything is valid
            net[(size_t)(t.to_cuny - CUNY_ID_MIN)] += t.cents;      // the person who is owed gains
            net[(size_t)(t.from_cuny - CUNY_ID_MIN)] -= t.cents;    // the person who owes loses
            owes[(size_t)(t.from_cuny - CUNY_ID_MIN)] = 1;          // this ID has appeared as a payer
            owed[(size_t)(t.to_cuny - CUNY_ID_MIN)] = 1;            // this ID has appeared as a receiver
            ++catCount[(size_t)t.cat];                              // count this category
        }                                                           // end of the bookkeeping
    }                                                               // end of the checking loop
    long long total = 0; size_t nonzero = 0;                        // total of all balances, and how many people end with a nonzero balance
    for (auto x : net) { total += x; nonzero += (x != 0); }         // add up every balance and count the nonzero ones
    size_t withOwes = 0, withOwed = 0, withBoth = 0;                // coverage counters
    for (int32_t id : pool) {                                       // look at every member
        size_t s = (size_t)(id - CUNY_ID_MIN);                      // the member's slot
        withOwes += owes[s]; withOwed += owed[s]; withBoth += (owes[s] && owed[s]);   // count the roles they appear in
    }                                                               // end of the coverage loop
    bool coverageOk = (N < people) || (withBoth == people);         // with N >= members, every member must appear in both roles

    cout << "mode: " << (randomMode ? "random pairs" : "pods of 3-8 members") << (narrow ? ", narrow ID range" : "") << "\n"   // which mode ran
         << "wrote " << out << ": " << N << " transactions, " << people << " members, seed " << seed << "\n"            // what was created
         << "file size: " << (sizeof(Header) + N * sizeof(Txn)) / (1024.0 * 1024.0) << " MB\n"                         // size in megabytes
         << "rules ok (valid CUNY IDs, from != to, amounts > 0, Unix times, categories): " << (ok ? "yes" : "NO") << "\n"   // did every rule hold?
         << "coverage: " << withOwes << " of " << people << " members appear as a payer, " << withOwed << " as a receiver, "
         << withBoth << " as both" << (coverageOk ? "" : "  <-- NOT every member is covered") << "\n"                  // how many members have results
         << "sum of all net balances: " << total << " (must be 0)\n"                                                    // money only moves around, so this is 0
         << "members with a nonzero net balance: " << nonzero << " of " << people << "\n"                               // who still owes or is owed
         << "largest creditor: " << *max_element(net.begin(), net.end()) / 100.0                                       // biggest positive balance, dollars
         << "  largest debtor: " << *min_element(net.begin(), net.end()) / 100.0 << "\n"                               // biggest negative balance, dollars
         << "transactions per category:";                                                                              // start of the category list
    for (int c = 0; c < NUM_CATEGORIES; ++c) cout << " " << categoryName(c) << "=" << catCount[(size_t)c];            // print each category and its count
    cout << "\n";                                                   // end the line
    return (ok && total == 0 && coverageOk) ? 0 : 2;                // exit 0 if every check passed, otherwise 2
}                                                                   // end of main
