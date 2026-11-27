// settle.h - PARTNER B. The settlement engine (the "cash flow minimizer").
//
// MEANING OF A TRANSACTION: (from_cuny, to_cuny, cents) = "from_cuny OWES to_cuny this amount" (an IOU).
//   net[slot] = (money other people owe this person) - (money this person owes)   -> positive = creditor, negative = debtor
//   slot = CUNY ID - CUNY_ID_MIN, so every CUNY ID has its own place in the net array. All balances add up to exactly 0.
// GOAL: the fewest payments (debtor -> creditor) that bring every balance to 0.
//
//   buildNet           net balance of every person in one pass over the transactions
//   groupBalances      splits people into independent friend groups (union-find): people who never owed each other stay apart
//   greedySettle       two heaps, O(n log n), at most n-1 payments: fast, not always optimal
//   exactMinPayments   bitmask DP, the exact optimum, O(2^n * n), only for n <= 20 people with a nonzero balance
//   verifySettlement   applies the payments and checks that every balance becomes exactly 0
#pragma once                                                        // include this file only once per program
#include <algorithm>                                                // std::min, std::max, std::swap
#include <numeric>                                                  // std::iota
#include <queue>                                                    // std::priority_queue = a heap
#include <utility>                                                  // std::pair
#include <vector>                                                   // std::vector
#include "txn_io.h"                                                 // the Txn record and the CUNY ID range

struct Balance { int person; long long amt; };                      // person = array slot (CUNY ID - CUNY_ID_MIN), amt != 0 (cents)
struct Pay { int from, to; long long amt; };                        // slot `from` (a debtor) pays slot `to` (a creditor) amt cents

inline int32_t slotToCuny(int slot) { return CUNY_ID_MIN + slot; }  // convert an array slot back to the person's CUNY ID

// net[slot] for every possible CUNY ID, in one pass over the transactions. O(N).
inline std::vector<long long> buildNet(const std::vector<Txn>& txns) {
    std::vector<long long> net(ID_SPAN, 0);                         // one balance per possible CUNY ID, all starting at 0
    for (const Txn& t : txns) {                                     // look at every transaction once
        net[(size_t)(t.to_cuny - CUNY_ID_MIN)]   += t.cents;        // the person who is owed gains this amount
        net[(size_t)(t.from_cuny - CUNY_ID_MIN)] -= t.cents;        // the person who owes loses this amount
    }                                                               // end of the loop
    return net;                                                     // the balances
}                                                                   // end of buildNet

// Union-find (disjoint set union): keeps track of which people are connected, near O(1) per operation.
struct DSU {
    std::vector<int> p, sz;                                         // p[x] = parent of x (a root is its own parent); sz = size of each tree
    explicit DSU(size_t n) : p(n), sz(n, 1) { std::iota(p.begin(), p.end(), 0); }   // at first everyone is alone: parent of x is x
    int find(int x) {                                               // which group is x in? (returns the group's root)
        while (p[x] != x) { p[x] = p[p[x]]; x = p[x]; }             // walk up to the root, shortening the path as we go (path compression)
        return x;                                                   // the root
    }                                                               // end of find
    void unite(int a, int b) {                                      // merge the groups of a and b
        a = find(a); b = find(b);                                   // find both roots
        if (a == b) return;                                         // already the same group
        if (sz[a] < sz[b]) std::swap(a, b);                         // always attach the smaller tree under the bigger one
        p[b] = a; sz[a] += sz[b];                                   // merge and update the size
    }                                                               // end of unite
};                                                                  // end of DSU

// Friend groups = connected components of "who owes whom". Returns, per group, the people with a nonzero balance.
inline std::vector<std::vector<Balance>> groupBalances(const std::vector<Txn>& txns, const std::vector<long long>& net) {
    DSU dsu(net.size());                                            // everyone starts in a group of their own
    for (const Txn& t : txns) dsu.unite(t.from_cuny - CUNY_ID_MIN, t.to_cuny - CUNY_ID_MIN);   // two people in one transaction are in the same group
    std::vector<int> groupOf(net.size(), -1);                       // groupOf[root] = index of that group in `groups`, or -1 if not created yet
    std::vector<std::vector<Balance>> groups;                       // the result: a list of groups
    for (size_t i = 0; i < net.size(); ++i) {                       // go through every possible slot
        if (net[i] == 0) continue;                                  // people with a zero balance need no payments
        int r = dsu.find((int)i);                                   // which group is this person in?
        if (groupOf[r] < 0) { groupOf[r] = (int)groups.size(); groups.emplace_back(); }   // first member seen: create the group
        groups[groupOf[r]].push_back({(int)i, net[i]});             // add the person and their balance to the group
    }                                                               // end of the loop
    return groups;                                                  // all groups
}                                                                   // end of groupBalances

// GREEDY: repeatedly match the biggest creditor with the biggest debtor and settle min(c, d).
// Someone always reaches zero, so each step removes at least one person => at most n-1 payments.
inline std::vector<Pay> greedySettle(const std::vector<Balance>& bal) {
    std::priority_queue<std::pair<long long, int>> cred, debt;      // two max-heaps of (amount, person): creditors and debtors
    for (const Balance& b : bal) {                                  // sort everybody into the right heap
        if (b.amt > 0) cred.push({b.amt, b.person});                // positive balance = creditor
        else if (b.amt < 0) debt.push({-b.amt, b.person});          // negative balance = debtor (stored as a positive amount)
    }                                                               // end of the loop
    std::vector<Pay> out;                                           // the payments we will produce
    while (!cred.empty() && !debt.empty()) {                        // until one side is used up
        auto [c, ci] = cred.top(); cred.pop();                      // biggest creditor: amount c, person ci
        auto [d, di] = debt.top(); debt.pop();                      // biggest debtor: amount d, person di
        long long m = std::min(c, d);                               // the debtor pays as much as possible, but not more than the creditor is owed
        out.push_back({di, ci, m});                                 // record the payment: debtor di pays creditor ci the amount m
        if (c > m) cred.push({c - m, ci});                          // the creditor is still owed something: push the leftover back
        if (d > m) debt.push({d - m, di});                          // the debtor still owes something: push the leftover back
    }                                                               // end of the loop
    return out;                                                     // all payments
}                                                                   // end of greedySettle

// EXACT: minimum payments = (people with a nonzero balance) - (maximum number of disjoint zero-sum groups).
// dp[mask] = the most zero-sum groups that fit inside the subset `mask`. Limited to n <= 20 (2^20 subsets).
inline int exactMinPayments(const std::vector<long long>& bal) {
    int n = (int)bal.size();                                        // number of people
    if (n == 0) return 0;                                           // nobody: no payments
    std::vector<long long> sum((size_t)1 << n, 0);                  // sum[mask] = total balance of the people in the subset
    std::vector<int> dp((size_t)1 << n, 0);                         // dp[mask] = most zero-sum groups inside the subset
    for (size_t m = 1; m < ((size_t)1 << n); ++m) {                 // every non-empty subset (a bit pattern: bit i set = person i included)
        int low = -1;                                               // position of the lowest person in this subset (-1 = not found yet)
        for (int i = 0; i < n; ++i)                                 // look at each person in turn
            if (m >> i & 1) {                                       // is person i in this subset?
                if (low < 0) low = i;                               // the first one we meet is the lowest member
                dp[m] = std::max(dp[m], dp[m ^ ((size_t)1 << i)]);  // the best result of the subset without person i is also valid here
            }                                                       // end of the membership test
        sum[m] = sum[m & (m - 1)] + bal[(size_t)low];               // subset sum = (subset without its lowest member) + that member
        if (sum[m] == 0) dp[m]++;                                   // this whole subset cancels out: that is one more group
    }                                                               // end of the loop
    return n - dp[((size_t)1 << n) - 1];                            // people minus groups = fewest payments
}                                                                   // end of exactMinPayments

// Apply the payments to a copy of net and confirm everybody ends at exactly 0.
inline bool verifySettlement(std::vector<long long> net, const std::vector<Pay>& pays) {
    for (const Pay& p : pays) {                                     // apply each payment
        net[(size_t)p.from] += p.amt;                               // the debtor's balance rises toward 0
        net[(size_t)p.to]   -= p.amt;                               // the creditor's balance falls toward 0
    }                                                               // end of the loop
    for (long long x : net) if (x != 0) return false;               // anyone left with a balance means the settlement is wrong
    return true;                                                    // everybody is at exactly 0
}                                                                   // end of verifySettlement
