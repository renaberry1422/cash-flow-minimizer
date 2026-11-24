// settle.h - PARTNER B. The settlement engine.
//
// MEANING OF A TRANSACTION: record (from, to, cents) means "`from` owes `to` this amount" (an IOU).
//   net[i] = (money other people owe i) - (money i owes)       -> positive = creditor, negative = debtor
//   The sum of all net balances is always exactly 0.
// GOAL: the fewest payments (debtor -> creditor) that make every net balance 0.
//
// Pieces:
//   groupBalances      splits people into independent friend groups (union-find) -- people who never owed
//                      each other cannot be asked to pay each other
//   greedySettle       two heaps, O(n log n), at most n-1 payments, fast but not always optimal
//   exactMinPayments   bitmask DP, exact optimum, O(2^n * n), only for n <= 20 people with nonzero balance
//   verifySettlement   applies the payments and checks that every balance becomes exactly 0
#pragma once
#include <algorithm>
#include <numeric>
#include <queue>
#include <utility>
#include <vector>
#include "txn_io.h"

struct Balance { int person; long long amt; };          // person = array slot, amt != 0
struct Pay { int from, to; long long amt; };            // `from` (a debtor) pays `to` (a creditor) amt cents

// Friends mode stores CUNY-style IDs (24040000+...), bank mode stores plain indexes 0..banks-1.
inline int idOffset(const std::vector<Txn>& v) {
    return (!v.empty() && v[0].from >= CUNY_BASE) ? (int)CUNY_BASE : 0;
}

// net[slot] for every person, in one pass over the transactions. O(N).
inline std::vector<long long> buildNet(const std::vector<Txn>& txns, size_t span, int off) {
    std::vector<long long> net(span, 0);
    for (const Txn& t : txns) {
        net[(size_t)(t.to - off)]   += t.cents;         // the creditor is owed more
        net[(size_t)(t.from - off)] -= t.cents;         // the debtor owes more
    }
    return net;
}

// Union-find (disjoint set union): near O(1) per operation with path compression + union by size.
struct DSU {
    std::vector<int> p, sz;
    explicit DSU(size_t n) : p(n), sz(n, 1) { std::iota(p.begin(), p.end(), 0); }
    int find(int x) { while (p[x] != x) { p[x] = p[p[x]]; x = p[x]; } return x; }
    void unite(int a, int b) {
        a = find(a); b = find(b);
        if (a == b) return;
        if (sz[a] < sz[b]) std::swap(a, b);
        p[b] = a; sz[a] += sz[b];
    }
};

// Friend groups = connected components of "who owes whom". Returns, per group, the people with nonzero balance.
inline std::vector<std::vector<Balance>> groupBalances(const std::vector<Txn>& txns,
                                                       const std::vector<long long>& net, int off) {
    DSU dsu(net.size());
    for (const Txn& t : txns) dsu.unite(t.from - off, t.to - off);
    std::vector<int> groupOf(net.size(), -1);
    std::vector<std::vector<Balance>> groups;
    for (size_t i = 0; i < net.size(); ++i) {
        if (net[i] == 0) continue;
        int r = dsu.find((int)i);
        if (groupOf[r] < 0) { groupOf[r] = (int)groups.size(); groups.emplace_back(); }
        groups[groupOf[r]].push_back({(int)i, net[i]});
    }
    return groups;
}

// GREEDY: repeatedly match the biggest creditor with the biggest debtor and settle min(c, d).
// Someone always hits zero, so each step removes at least one person => at most n-1 payments.
inline std::vector<Pay> greedySettle(const std::vector<Balance>& bal) {
    std::priority_queue<std::pair<long long, int>> cred, debt;     // max-heaps of (amount, person)
    for (const Balance& b : bal) {
        if (b.amt > 0) cred.push({b.amt, b.person});
        else if (b.amt < 0) debt.push({-b.amt, b.person});
    }
    std::vector<Pay> out;
    while (!cred.empty() && !debt.empty()) {
        auto [c, ci] = cred.top(); cred.pop();
        auto [d, di] = debt.top(); debt.pop();
        long long m = std::min(c, d);
        out.push_back({di, ci, m});                     // debtor pays creditor m
        if (c > m) cred.push({c - m, ci});              // push back whoever still has a leftover
        if (d > m) debt.push({d - m, di});
    }
    return out;
}

// EXACT: minimum payments = (people with nonzero balance) - (maximum number of disjoint zero-sum groups).
// dp[mask] = most zero-sum groups that fit inside the subset `mask`. Limited to n <= 20 (2^20 masks).
inline int exactMinPayments(const std::vector<long long>& bal) {
    int n = (int)bal.size();
    if (n == 0) return 0;
    std::vector<long long> sum((size_t)1 << n, 0);
    std::vector<int> dp((size_t)1 << n, 0);
    for (size_t m = 1; m < ((size_t)1 << n); ++m) {
        sum[m] = sum[m & (m - 1)] + bal[(size_t)__builtin_ctzll((unsigned long long)m)];   // sum of the subset, built from a smaller one
        for (int i = 0; i < n; ++i)
            if (m >> i & 1) dp[m] = std::max(dp[m], dp[m ^ ((size_t)1 << i)]);              // best result without person i
        if (sum[m] == 0) dp[m]++;                                                            // this whole subset cancels out: one more group
    }
    return n - dp[((size_t)1 << n) - 1];
}

// Apply the payments to a copy of net and confirm everybody ends at exactly 0.
inline bool verifySettlement(std::vector<long long> net, const std::vector<Pay>& pays) {
    for (const Pay& p : pays) {
        net[(size_t)p.from] += p.amt;                   // debtor's balance rises toward 0
        net[(size_t)p.to]   -= p.amt;                   // creditor's balance falls toward 0
    }
    for (long long x : net) if (x != 0) return false;
    return true;
}
