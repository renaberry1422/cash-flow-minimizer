// generate.cpp - builds the transaction dataset ONCE and saves it to disk.
//
// Build:  g++ -std=c++17 -O2 generate.cpp -o generate
// Run:    ./generate N parties seed out.bin [--friends] [--csv]
//   bank mode (default):  ./generate 1000000 1000 42 data_bank_1M.bin
//   friends mode:         ./generate 1000000 200000 42 data_friends_1M.bin --friends
//   small, with a CSV to open in Excel:  ./generate 1000 40 42 data_1k.bin --friends --csv
//
// In friends mode every person gets a CUNY-style ID: 2404 followed by 4 random digits (24040000-24049999),
// so at most 10,000 different people are possible. The ID is stored directly in the from/to fields.
//
// Bank mode:    a few big banks do most of the trading (Zipf), amounts are log-normal.
// Friends mode: people are split into friend groups of 3-8. Every payment is between two
//               friends in the SAME group, for lunch, transport, events, groceries, or a
//               rent share, with amounts that match the activity (small, often whole dollars).
//               Many groups together give a payment-app-sized dataset (millions of records),
//               and each group is a small, independent settlement problem.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <numeric>
#include <random>
#include "txn_io.h"
using namespace std;

static const char* CAT_NAME[6] = {"lunch", "transport", "event", "groceries", "rent_share", "other"};

int main(int argc, char** argv) {
    if (argc < 5) {
        cerr << "usage: " << argv[0] << " N parties seed out.bin [--friends] [--csv]\n";
        return 1;
    }
    const uint64_t N = strtoull(argv[1], nullptr, 10);
    const uint32_t parties = (uint32_t)strtoul(argv[2], nullptr, 10);
    const uint64_t seed = strtoull(argv[3], nullptr, 10);
    const string out = argv[4];
    bool csv = false, friends = false;
    for (int i = 5; i < argc; ++i) {
        if (string(argv[i]) == "--csv") csv = true;
        if (string(argv[i]) == "--friends") friends = true;
    }
    if (parties < 2 || (friends && parties < 3)) { cerr << "need at least 2 parties (3 for --friends)\n"; return 1; }

    if (friends && parties > 10000) {
        cerr << "friends mode uses IDs 2404 + 4 random digits, so at most 10000 people are possible\n";
        return 1;
    }
    mt19937_64 rng(seed);                           // fixed seed => identical data every time
    vector<Txn> v(N);

    if (!friends) {
        // ---------------- bank mode ----------------
        vector<double> w(parties);
        for (uint32_t i = 0; i < parties; ++i) w[i] = 1.0 / (i + 1);
        discrete_distribution<int> pickBank(w.begin(), w.end());
        lognormal_distribution<double> amount(log(1'000'000.0), 1.5);   // median $10,000
        uniform_int_distribution<int64_t> when(0, 30LL * 24 * 3600 - 1);
        for (uint64_t i = 0; i < N; ++i) {
            int a = pickBank(rng), b = pickBank(rng);
            while (b == a) b = pickBank(rng);
            int64_t c = clamp<int64_t>((int64_t)amount(rng), 100, 10'000'000'000LL);
            v[i] = Txn{c, when(rng), (int32_t)i, a, b, 0};
        }
    } else {
        // ---------------- friends mode ----------------
        // 1) shuffle people, then cut them into groups of 3..8
        vector<int> people(parties);
        iota(people.begin(), people.end(), 0);
        shuffle(people.begin(), people.end(), rng);
        vector<vector<int>> groups;
        uniform_int_distribution<int> gsize(3, 8);
        for (size_t i = 0; i < people.size();) {
            size_t s = min<size_t>(gsize(rng), people.size() - i);
            if (s < 3 && !groups.empty()) {                      // leftover 1-2 people join the last group
                for (size_t k = 0; k < s; ++k) groups.back().push_back(people[i + k]);
                break;
            }
            groups.emplace_back(people.begin() + i, people.begin() + i + s);
            i += s;
        }
        // 1b) give each person a unique random CUNY-style ID: 2404 + 4 random digits
        vector<int32_t> suffix(10000);
        iota(suffix.begin(), suffix.end(), 0);
        shuffle(suffix.begin(), suffix.end(), rng);
        vector<int32_t> pid(parties);
        for (uint32_t i = 0; i < parties; ++i) pid[i] = CUNY_BASE + suffix[i];
        // 2) activity categories: weight, median cents, log-normal spread
        const double catW[6]   = {0.35, 0.20, 0.20, 0.15, 0.05, 0.05};
        const double median[6] = {1500, 1200, 4000, 3500, 80000, 2500};
        const double sigma[6]  = {0.5,  0.6,  0.6,  0.6,  0.4,   0.8};
        discrete_distribution<int> pickCat(catW, catW + 6);
        uniform_int_distribution<size_t> pickGroup(0, groups.size() - 1);
        uniform_real_distribution<double> unit(0.0, 1.0);
        uniform_int_distribution<int64_t> when(0, 365LL * 24 * 3600 - 1);   // one year
        for (uint64_t i = 0; i < N; ++i) {
            auto& g = groups[pickGroup(rng)];
            uniform_int_distribution<size_t> pm(0, g.size() - 1);
            size_t a = pm(rng), b = pm(rng);
            while (b == a) b = pm(rng);
            int cat = pickCat(rng);
            double dollars = lognormal_distribution<double>(log(median[cat]), sigma[cat])(rng) / 100.0;
            int64_t c = (unit(rng) < 0.7) ? (int64_t)llround(dollars) * 100      // people like round numbers
                                          : (int64_t)llround(dollars * 100);
            c = max<int64_t>(c, 100);                                            // at least $1
            v[i] = Txn{c, when(rng), (int32_t)i, pid[g[a]], pid[g[b]], cat};
        }
    }

    Header h; h.n = N; h.banks = parties; h.seed = seed;     // "banks" field = number of parties
    saveTxns(out, h, v);

    if (csv) {
        string cp = out.substr(0, out.rfind('.')) + ".csv";
        FILE* f = fopen(cp.c_str(), "w");
        fprintf(f, friends ? "id,from_id,to_id,cents,ts,category\n" : "id,from,to,cents,ts,category\n");
        for (auto& t : v)
            fprintf(f, "%d,%d,%d,%lld,%lld,%s\n", t.id, t.from, t.to, (long long)t.cents, (long long)t.ts,
                    friends ? CAT_NAME[t.cat] : "n/a");
        fclose(f);
    }

    // ---- sanity checks: reload from disk and verify the dataset rules ----
    Header h2; auto r = loadTxns(out, h2);
    const int32_t off = friends ? CUNY_BASE : 0;           // CUNY ID -> slot 0..9999
    const size_t span = friends ? 10000 : parties;
    vector<long long> net(span, 0);
    bool ok = (r.size() == N);
    for (auto& t : r) {
        int64_t fi = (int64_t)t.from - off, ti = (int64_t)t.to - off;
        ok = ok && t.from != t.to && t.cents > 0 && fi >= 0 && ti >= 0
                && (uint64_t)fi < span && (uint64_t)ti < span;
        if (ok) { net[ti] += t.cents; net[fi] -= t.cents; }
    }
    long long total = 0; size_t nonzero = 0;
    for (auto x : net) { total += x; nonzero += (x != 0); }

    cout << "mode: " << (friends ? "friends" : "bank") << "\n"
         << "wrote " << out << ": " << N << " transactions, " << parties << " parties, seed " << seed << "\n"
         << "file size: " << (sizeof(Header) + N * sizeof(Txn)) / (1024.0 * 1024.0) << " MB\n"
         << "rules ok (no self-pay, ids/amounts valid): " << (ok ? "yes" : "NO") << "\n"
         << "sum of all net balances: " << total << " (must be 0)\n"
         << "parties with nonzero net balance: " << nonzero << " of " << parties << "\n"
         << "largest creditor: " << *max_element(net.begin(), net.end()) / 100.0 << "  largest debtor: "
         << *min_element(net.begin(), net.end()) / 100.0 << "\n";
    return (ok && total == 0) ? 0 : 2;
}
