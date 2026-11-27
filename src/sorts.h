// sorts.h - PARTNER B. Hand-written sorting algorithms on vector<Txn>.
// Every sort takes a KEY function that says which field to sort by: ByAmount{}, ByTime{}, ById{}, ByFrom{}, ByTo{}.
//   quickSort      randomized pivot + 3-way partition       O(n log n) average
//   naiveQuickSort last-element pivot (worst-case demo)      O(n^2) on sorted / all-equal input
//   mergeSort      O(n log n) guaranteed, O(n) extra space
//   heapSort       O(n log n) guaranteed, in place
//   radixSort      (NOT taught in class) O(n * digits), no comparisons at all; keys must be >= 0
#pragma once                                                        // include this file only once per program
#include <algorithm>                                                // std::swap, std::copy, std::sort (reference only)
#include <cstdint>                                                  // int64_t, uint64_t
#include <vector>                                                   // std::vector
#include "txn_io.h"                                                 // the Txn record

struct ByAmount { int64_t operator()(const Txn& t) const { return t.cents; } };       // sort key = amount in cents
struct ByTime   { int64_t operator()(const Txn& t) const { return t.ts; } };          // sort key = Unix epoch time
struct ById     { int64_t operator()(const Txn& t) const { return (int64_t)t.id; } }; // sort key = transaction id
struct ByFrom   { int64_t operator()(const Txn& t) const { return (int64_t)t.from_cuny; } };   // sort key = CUNY ID of the person who owes
struct ByTo     { int64_t operator()(const Txn& t) const { return (int64_t)t.to_cuny; } };     // sort key = CUNY ID of the person who is owed

template <class Key>                                                // Key is one of the key structs above
bool isSortedBy(const std::vector<Txn>& a, Key key) {               // true if a is in non-decreasing key order
    for (size_t i = 1; i < a.size(); ++i) if (key(a[i - 1]) > key(a[i])) return false;   // a neighbouring pair is out of order
    return true;                                                    // every pair was in order
}                                                                   // end of isSortedBy

// Reference only: the library's sort (introsort). Used as a baseline line on the graphs, never as "our" algorithm.
template <class Key>
void stdSort(std::vector<Txn>& a, Key key) {
    std::sort(a.begin(), a.end(), [&](const Txn& x, const Txn& y) { return key(x) < key(y); });   // compare two records by their keys
}                                                                   // end of stdSort

// ---------------------------------------------------------------- quicksort (ours)
inline uint64_t& pivotRng() { static uint64_t s = 88172645463325252ULL; return s; }   // the random generator's state (one copy, shared)
inline uint64_t nextPivotRand() {                                   // xorshift64: a tiny, fast pseudo-random number generator
    uint64_t& x = pivotRng();                                       // the current state
    x ^= x << 13; x ^= x >> 7; x ^= x << 17;                        // scramble the bits (three shifts and xors)
    return x;                                                       // the new random number
}                                                                   // end of nextPivotRand

template <class Key>
void quickSortRange(std::vector<Txn>& a, long lo, long hi, Key key) {   // sorts a[lo..hi]
    while (lo < hi) {                                               // a range with 0 or 1 items is already sorted
        int64_t p = key(a[lo + (long)(nextPivotRand() % (uint64_t)(hi - lo + 1))]);   // pick a RANDOM item and use its key as the pivot
        long lt = lo, i = lo, gt = hi;                              // 3-way (Dutch flag) partition pointers
        while (i <= gt) {                                           // scan until the pointers meet
            int64_t k = key(a[i]);                                  // key of the item being examined
            if (k < p)      std::swap(a[lt++], a[i++]);             // smaller than pivot: move it to the left block
            else if (k > p) std::swap(a[i], a[gt--]);               // bigger than pivot: move it to the right block
            else            ++i;                                    // equal to pivot: leave it in the middle block
        }                                                           // now [lo,lt) < pivot, [lt,gt] == pivot, (gt,hi] > pivot
        if (lt - lo < hi - gt) { quickSortRange(a, lo, lt - 1, key); lo = gt + 1; }   // recurse into the SMALLER side, loop on the larger one
        else                   { quickSortRange(a, gt + 1, hi, key); hi = lt - 1; }   // (this keeps the stack depth at O(log n))
    }                                                               // end of the loop
}                                                                   // end of quickSortRange
template <class Key>
void quickSort(std::vector<Txn>& a, Key key) {                      // public entry point
    if (a.size() > 1) quickSortRange(a, 0, (long)a.size() - 1, key);   // sort the whole array
}                                                                   // end of quickSort

// ---------------------------------------------------------------- naive quicksort (worst-case demo)
// Classic partition with the LAST element as pivot and no randomization: on sorted or all-equal data every split is (n-1, 0).
template <class Key>
void naiveQuickSortRange(std::vector<Txn>& a, long lo, long hi, Key key) {   // sorts a[lo..hi]
    while (lo < hi) {                                               // stop when the range has 0 or 1 items
        int64_t p = key(a[hi]);                                     // pivot = the last item (a bad choice on sorted data)
        long i = lo;                                                // boundary of the "smaller than pivot" block
        for (long j = lo; j < hi; ++j) if (key(a[j]) < p) std::swap(a[i++], a[j]);   // move smaller items to the left block
        std::swap(a[i], a[hi]);                                     // the pivot lands in its final place at index i
        if (i - lo < hi - i) { naiveQuickSortRange(a, lo, i - 1, key); lo = i + 1; }   // recurse on the smaller side
        else                 { naiveQuickSortRange(a, i + 1, hi, key); hi = i - 1; }   // loop on the larger side
    }                                                               // end of the loop
}                                                                   // end of naiveQuickSortRange
template <class Key>
void naiveQuickSort(std::vector<Txn>& a, Key key) {                 // public entry point
    if (a.size() > 1) naiveQuickSortRange(a, 0, (long)a.size() - 1, key);   // sort the whole array
}                                                                   // end of naiveQuickSort

// ---------------------------------------------------------------- merge sort
template <class Key>
void mergeSortRec(std::vector<Txn>& a, std::vector<Txn>& tmp, size_t lo, size_t hi, Key key) {   // sorts a[lo, hi)
    if (hi - lo < 2) return;                                        // 0 or 1 items: already sorted
    size_t mid = lo + (hi - lo) / 2;                                // split point
    mergeSortRec(a, tmp, lo, mid, key);                             // sort the left half
    mergeSortRec(a, tmp, mid, hi, key);                             // sort the right half
    size_t i = lo, j = mid, k = lo;                                 // read positions in the two halves, write position in tmp
    while (i < mid && j < hi) tmp[k++] = (key(a[j]) < key(a[i])) ? a[j++] : a[i++];   // take the smaller front item (ties take the left: stable)
    while (i < mid) tmp[k++] = a[i++];                              // copy whatever is left of the left half
    while (j < hi)  tmp[k++] = a[j++];                              // copy whatever is left of the right half
    std::copy(tmp.begin() + (long)lo, tmp.begin() + (long)hi, a.begin() + (long)lo);   // copy the merged run back into a
}                                                                   // end of mergeSortRec
template <class Key>
void mergeSort(std::vector<Txn>& a, Key key) {                      // public entry point
    std::vector<Txn> tmp(a.size());                                 // one scratch buffer, allocated once
    mergeSortRec(a, tmp, 0, a.size(), key);                         // sort the whole array
}                                                                   // end of mergeSort

// ---------------------------------------------------------------- heap sort
template <class Key>
void heapSiftDown(std::vector<Txn>& a, size_t root, size_t n, Key key) {   // restore max-heap order below `root`, looking only at a[0..n)
    Txn x = a[root];                                                // the record being sunk
    int64_t kx = key(x);                                            // its key
    while (true) {                                                  // keep sinking
        size_t c = 2 * root + 1;                                    // left child
        if (c >= n) break;                                          // no children: done
        if (c + 1 < n && key(a[c + 1]) > key(a[c])) ++c;            // pick the child with the bigger key
        if (key(a[c]) <= kx) break;                                 // that child is not bigger: done
        a[root] = a[c]; root = c;                                   // pull the child up and continue below it
    }                                                               // end of the sink
    a[root] = x;                                                    // put the sunk record in its final place
}                                                                   // end of heapSiftDown
template <class Key>
void heapSort(std::vector<Txn>& a, Key key) {                       // public entry point
    size_t n = a.size();                                            // number of items
    for (size_t i = n / 2; i-- > 0;) heapSiftDown(a, i, n, key);    // 1) build a max-heap in place, starting from the last parent
    for (size_t end = n; end-- > 1;) {                              // 2) repeatedly move the biggest item to the end
        std::swap(a[0], a[end]);                                    // the root (biggest) goes to its final place
        heapSiftDown(a, 0, end, key);                               // repair the shrunken heap
    }                                                               // end of the loop
}                                                                   // end of heapSort

// ---------------------------------------------------------------- radix sort (LSD, 8 bits per pass)
// Sorts by one BYTE of the key at a time, least significant byte first. Each pass is a stable counting sort. Keys must be >= 0.
template <class Key>
void radixSort(std::vector<Txn>& a, Key key) {                      // public entry point
    size_t n = a.size();                                            // number of items
    if (n < 2) return;                                              // nothing to sort
    uint64_t mx = 0;                                                // the biggest key (tells us how many passes we need)
    for (const Txn& t : a) mx = std::max<uint64_t>(mx, (uint64_t)key(t));   // find it
    std::vector<Txn> tmp(n);                                        // scratch buffer for the passes
    Txn* src = a.data();                                            // where this pass reads from
    Txn* dst = tmp.data();                                          // where this pass writes to
    for (int shift = 0; shift < 64 && (mx >> shift) > 0; shift += 8) {   // one pass per byte, only as many as the biggest key needs
        size_t cnt[257] = {0};                                      // counts per byte value (index shifted by one for prefix sums)
        for (size_t i = 0; i < n; ++i) cnt[(((uint64_t)key(src[i]) >> shift) & 0xFF) + 1]++;   // count how often each byte value appears
        for (int b = 0; b < 256; ++b) cnt[b + 1] += cnt[b];         // prefix sums: cnt[b] = where byte value b starts in the output
        for (size_t i = 0; i < n; ++i) dst[cnt[((uint64_t)key(src[i]) >> shift) & 0xFF]++] = src[i];   // place each item stably
        std::swap(src, dst);                                        // the output becomes the next pass's input
    }                                                               // end of the passes
    if (src != a.data()) std::copy(src, src + n, a.data());         // if the result ended up in the scratch buffer, copy it back
}                                                                   // end of radixSort
