// search.h - PARTNER A. Searching.
//   Part 1: by TRANSACTION id in a vector<Txn>: linear, binary, and interpolation (interpolation is NOT taught in class).
//   Part 2: by CUNY ID (the professor's request): "find every transaction where this person is the payer / the receiver",
//           with THREE algorithms: linear scan, binary search on an array sorted by CUNY ID, and a hash index.
#pragma once                                                        // include this file only once per program
#include <cstdint>                                                  // int32_t, int64_t
#include <unordered_map>                                            // the hash index
#include <vector>                                                   // std::vector
#include "sorts.h"                                                  // key structs (ByFrom, ByTo) and quickSort
#include "txn_io.h"                                                 // the Txn record

// ---------------------------------------------------------------- Part 1: by transaction id (return the index, or -1 if missing)
inline long linearSearchId(const std::vector<Txn>& a, int id) {     // look at every item: O(n), works on unsorted data
    for (size_t i = 0; i < a.size(); ++i) if (a[i].id == id) return (long)i;   // found: return its position
    return -1;                                                      // not found
}                                                                   // end of linearSearchId

inline long binarySearchId(const std::vector<Txn>& a, int id) {     // halve the range each step: O(log n); REQUIRES a sorted by id
    long lo = 0, hi = (long)a.size() - 1;                           // the range still to search
    while (lo <= hi) {                                              // until the range is empty
        long mid = lo + (hi - lo) / 2;                              // the middle position
        if (a[mid].id == id) return mid;                            // found it
        if (a[mid].id < id) lo = mid + 1; else hi = mid - 1;        // keep only the half that could contain id
    }                                                               // end of the loop
    return -1;                                                      // not found
}                                                                   // end of binarySearchId

// Interpolation search (NOT taught in class): guess where the id should be from its VALUE, like opening a phone book near the right letter.
// O(log log n) on evenly spread ids, but it degrades toward O(n) on skewed data. REQUIRES a sorted by id.
inline long interpolationSearchId(const std::vector<Txn>& a, int id) {
    long lo = 0, hi = (long)a.size() - 1;                           // the range still to search
    while (lo <= hi && id >= a[lo].id && id <= a[hi].id) {          // stop if the id is outside the range's values
        if (a[hi].id == a[lo].id) return a[lo].id == id ? lo : -1;  // all ids equal: avoid dividing by zero
        long pos = lo + (long)((double)(id - a[lo].id) * (double)(hi - lo) / (double)(a[hi].id - a[lo].id));   // estimated position
        if (a[pos].id == id) return pos;                            // the guess was right
        if (a[pos].id < id) lo = pos + 1; else hi = pos - 1;        // otherwise narrow the range around the guess
    }                                                               // end of the loop
    return -1;                                                      // not found
}                                                                   // end of interpolationSearchId

// ---------------------------------------------------------------- Part 2: by CUNY ID
// asFrom = true  -> transactions where the person is `from_cuny`: what this person OWES to others
// asFrom = false -> transactions where the person is `to_cuny`:   what OTHERS OWE this person
// All three algorithms return the matching transactions (copies) so their answers can be compared directly.

// Algorithm 1: linear scan, O(n). Checks every transaction; needs no preparation.
inline std::vector<Txn> findByCunyLinear(const std::vector<Txn>& a, int32_t cuny, bool asFrom) {
    std::vector<Txn> out;                                           // the matches
    for (const Txn& t : a)                                          // look at every transaction
        if ((asFrom ? t.from_cuny : t.to_cuny) == cuny) out.push_back(t);   // keep it if the chosen column matches the CUNY ID
    return out;                                                     // all matches, in the original order
}                                                                   // end of findByCunyLinear

// First position whose key is >= k in an array sorted by key (hand-written binary search).
template <class Key>
size_t lowerBoundKey(const std::vector<Txn>& a, int64_t k, Key key) {
    size_t lo = 0, hi = a.size();                                   // search the half-open range [lo, hi)
    while (lo < hi) {                                               // until it is empty
        size_t mid = lo + (hi - lo) / 2;                            // middle position
        if (key(a[mid]) < k) lo = mid + 1; else hi = mid;           // the answer is to the right of mid, or at mid / to its left
    }                                                               // end of the loop
    return lo;                                                      // first position with key >= k
}                                                                   // end of lowerBoundKey

// First position whose key is > k in an array sorted by key.
template <class Key>
size_t upperBoundKey(const std::vector<Txn>& a, int64_t k, Key key) {
    size_t lo = 0, hi = a.size();                                   // search the half-open range [lo, hi)
    while (lo < hi) {                                               // until it is empty
        size_t mid = lo + (hi - lo) / 2;                            // middle position
        if (key(a[mid]) <= k) lo = mid + 1; else hi = mid;          // same as above but skips past equal keys
    }                                                               // end of the loop
    return lo;                                                      // first position with key > k
}                                                                   // end of upperBoundKey

// Algorithm 2: binary search, O(log n + k) where k = number of matches. REQUIRES `sorted` to be sorted by the same key
// (build it once with sortedCopy). All matches sit side by side, so we find where they start and where they end.
template <class Key>
std::vector<Txn> findByCunyBinary(const std::vector<Txn>& sorted, int32_t cuny, Key key) {
    size_t lo = lowerBoundKey(sorted, cuny, key);                   // where the matches start
    size_t hi = upperBoundKey(sorted, cuny, key);                   // where the matches end
    return std::vector<Txn>(sorted.begin() + (long)lo, sorted.begin() + (long)hi);   // copy that block
}                                                                   // end of findByCunyBinary

// One-off preparation for the binary search: a copy of the data sorted by the chosen CUNY ID column (uses our own quicksort).
template <class Key>
std::vector<Txn> sortedCopy(const std::vector<Txn>& a, Key key) {
    std::vector<Txn> c = a;                                         // copy, so the original order is untouched
    quickSort(c, key);                                              // sort the copy by CUNY ID
    return c;                                                       // the sorted copy
}                                                                   // end of sortedCopy

// Algorithm 3: hash index, O(1) average to reach a person's list of transactions, then O(k) to read them.
// One hash table per column: CUNY ID -> positions of that person's transactions in the main array.
struct CunyHashIndex {
    std::unordered_map<int32_t, std::vector<uint32_t>> from, to;    // from[id] = transactions where id owes; to[id] = where id is owed
    void build(const std::vector<Txn>& a) {                         // one pass over all transactions, O(n)
        from.clear(); to.clear();                                   // start empty
        for (uint32_t i = 0; i < a.size(); ++i) add(a[i], i);       // register every transaction
    }                                                               // end of build
    void add(const Txn& t, uint32_t pos) {                          // register one transaction located at position pos
        from[t.from_cuny].push_back(pos);                           // the payer's list gets this position
        to[t.to_cuny].push_back(pos);                               // the receiver's list gets this position
    }                                                               // end of add
    std::vector<Txn> find(const std::vector<Txn>& a, int32_t cuny, bool asFrom) const {   // look a person up
        std::vector<Txn> out;                                       // the matches
        const auto& m = asFrom ? from : to;                         // choose the right table
        auto it = m.find(cuny);                                     // jump straight to the person
        if (it == m.end()) return out;                              // nobody with that ID has any transaction
        out.reserve(it->second.size());                             // make room for all matches at once
        for (uint32_t pos : it->second) out.push_back(a[pos]);      // copy each of their transactions
        return out;                                                 // the matches, in the original order
    }                                                               // end of find
};                                                                  // end of CunyHashIndex
