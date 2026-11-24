// search.h - PARTNER A. Searching a vector<Txn> by transaction id.
// Hash and tree lookups live inside HashStore / TreeStore (structures.h).
// All functions return the index of the match, or -1 if the id is not there.
#pragma once
#include <vector>
#include "txn_io.h"

// Linear search: look at every item. O(n). Works on unsorted data.
inline long linearSearchId(const std::vector<Txn>& a, int id) {
    for (size_t i = 0; i < a.size(); ++i) if (a[i].id == id) return (long)i;
    return -1;
}

// Binary search: repeatedly halve the range. O(log n). REQUIRES the array to be sorted by id.
inline long binarySearchId(const std::vector<Txn>& a, int id) {
    long lo = 0, hi = (long)a.size() - 1;
    while (lo <= hi) {
        long mid = lo + (hi - lo) / 2;
        if (a[mid].id == id) return mid;
        if (a[mid].id < id) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}

// Interpolation search (NOT covered in class): instead of always probing the middle, guess where the id
// should be from its value, like opening a phone book near the right letter. O(log log n) when ids are
// spread evenly (ours are 0..N-1, so it is nearly instant), but it degrades toward O(n) on skewed data.
// REQUIRES the array to be sorted by id.
inline long interpolationSearchId(const std::vector<Txn>& a, int id) {
    long lo = 0, hi = (long)a.size() - 1;
    while (lo <= hi && id >= a[lo].id && id <= a[hi].id) {
        if (a[hi].id == a[lo].id) return a[lo].id == id ? lo : -1;
        long pos = lo + (long)((double)(id - a[lo].id) * (double)(hi - lo) / (double)(a[hi].id - a[lo].id));
        if (a[pos].id == id) return pos;
        if (a[pos].id < id) lo = pos + 1; else hi = pos - 1;
    }
    return -1;
}
