// sorts.h - PARTNER B. Hand-written sorting algorithms on vector<Txn>.
// Every sort takes a KEY function (which field to sort by), e.g. ByAmount{}, ByTime{}, ById{}.
//   quickSort      randomized pivot + 3-way partition   O(n log n) average, O(n^2) only with astronomically bad luck
//   naiveQuickSort last-element pivot (the "worst case" demo) O(n^2) on sorted / all-equal input
//   mergeSort      O(n log n) guaranteed, O(n) extra space
//   heapSort       O(n log n) guaranteed, in place
//   radixSort      (NOT covered in class) O(n * digits), no comparisons at all; keys must be >= 0
#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>
#include "txn_io.h"

struct ByAmount { int64_t operator()(const Txn& t) const { return t.cents; } };
struct ByTime   { int64_t operator()(const Txn& t) const { return t.ts; } };
struct ById     { int64_t operator()(const Txn& t) const { return (int64_t)t.id; } };

template <class Key>
bool isSortedBy(const std::vector<Txn>& a, Key key) {
    for (size_t i = 1; i < a.size(); ++i) if (key(a[i - 1]) > key(a[i])) return false;
    return true;
}

// Reference only: the library's sort (introsort). Used as a baseline line on the graphs.
template <class Key>
void stdSort(std::vector<Txn>& a, Key key) {
    std::sort(a.begin(), a.end(), [&](const Txn& x, const Txn& y) { return key(x) < key(y); });
}

// ---------------------------------------------------------------- quicksort (ours)
inline uint64_t& pivotRng() { static uint64_t s = 88172645463325252ULL; return s; }
inline uint64_t nextPivotRand() {                       // xorshift64: tiny, fast pseudo-random numbers
    uint64_t& x = pivotRng();
    x ^= x << 13; x ^= x >> 7; x ^= x << 17;
    return x;
}

template <class Key>
void quickSortRange(std::vector<Txn>& a, long lo, long hi, Key key) {
    while (lo < hi) {
        int64_t p = key(a[lo + (long)(nextPivotRand() % (uint64_t)(hi - lo + 1))]);   // RANDOM pivot value
        long lt = lo, i = lo, gt = hi;                  // 3-way (Dutch flag) partition:
        while (i <= gt) {                               //   [lo, lt)  < pivot
            int64_t k = key(a[i]);                      //   [lt, gt]  == pivot  (duplicates are done after one pass)
            if (k < p)      std::swap(a[lt++], a[i++]); //   (gt, hi]  > pivot
            else if (k > p) std::swap(a[i], a[gt--]);
            else            ++i;
        }
        // Recurse into the SMALLER side and loop on the larger one, so stack depth stays O(log n).
        if (lt - lo < hi - gt) { quickSortRange(a, lo, lt - 1, key); lo = gt + 1; }
        else                   { quickSortRange(a, gt + 1, hi, key); hi = lt - 1; }
    }
}
template <class Key>
void quickSort(std::vector<Txn>& a, Key key) {
    if (a.size() > 1) quickSortRange(a, 0, (long)a.size() - 1, key);
}

// ---------------------------------------------------------------- naive quicksort (worst-case demo)
// Classic Lomuto partition with the LAST element as pivot and no randomization.
// On already-sorted or all-equal data every partition splits (n-1, 0), so the total work is O(n^2).
template <class Key>
void naiveQuickSortRange(std::vector<Txn>& a, long lo, long hi, Key key) {
    while (lo < hi) {
        int64_t p = key(a[hi]);
        long i = lo;
        for (long j = lo; j < hi; ++j) if (key(a[j]) < p) std::swap(a[i++], a[j]);
        std::swap(a[i], a[hi]);                         // pivot lands in its final place at index i
        if (i - lo < hi - i) { naiveQuickSortRange(a, lo, i - 1, key); lo = i + 1; }
        else                 { naiveQuickSortRange(a, i + 1, hi, key); hi = i - 1; }
    }
}
template <class Key>
void naiveQuickSort(std::vector<Txn>& a, Key key) {
    if (a.size() > 1) naiveQuickSortRange(a, 0, (long)a.size() - 1, key);
}

// ---------------------------------------------------------------- merge sort
template <class Key>
void mergeSortRec(std::vector<Txn>& a, std::vector<Txn>& tmp, size_t lo, size_t hi, Key key) {   // sorts [lo, hi)
    if (hi - lo < 2) return;
    size_t mid = lo + (hi - lo) / 2;
    mergeSortRec(a, tmp, lo, mid, key);                 // sort the left half
    mergeSortRec(a, tmp, mid, hi, key);                 // sort the right half
    size_t i = lo, j = mid, k = lo;                     // merge the two sorted halves into tmp
    while (i < mid && j < hi) tmp[k++] = (key(a[j]) < key(a[i])) ? a[j++] : a[i++];   // ties take the left one: stable
    while (i < mid) tmp[k++] = a[i++];
    while (j < hi)  tmp[k++] = a[j++];
    std::copy(tmp.begin() + (long)lo, tmp.begin() + (long)hi, a.begin() + (long)lo);  // copy the merged run back
}
template <class Key>
void mergeSort(std::vector<Txn>& a, Key key) {
    std::vector<Txn> tmp(a.size());                     // one buffer, allocated once
    mergeSortRec(a, tmp, 0, a.size(), key);
}

// ---------------------------------------------------------------- heap sort
template <class Key>
void heapSiftDown(std::vector<Txn>& a, size_t root, size_t n, Key key) {   // restore max-heap order below `root`
    Txn x = a[root];
    int64_t kx = key(x);
    while (true) {
        size_t c = 2 * root + 1;
        if (c >= n) break;
        if (c + 1 < n && key(a[c + 1]) > key(a[c])) ++c;
        if (key(a[c]) <= kx) break;
        a[root] = a[c]; root = c;
    }
    a[root] = x;
}
template <class Key>
void heapSort(std::vector<Txn>& a, Key key) {
    size_t n = a.size();
    for (size_t i = n / 2; i-- > 0;) heapSiftDown(a, i, n, key);        // 1) build a max-heap in place
    for (size_t end = n; end-- > 1;) {                                   // 2) repeatedly move the max to the end
        std::swap(a[0], a[end]);
        heapSiftDown(a, 0, end, key);
    }
}

// ---------------------------------------------------------------- radix sort (LSD, 8 bits per pass)
// Sorts by one BYTE of the key at a time, starting with the least significant byte. Each pass is a stable
// counting sort, so after the last pass the whole array is sorted. Keys must be >= 0.
template <class Key>
void radixSort(std::vector<Txn>& a, Key key) {
    size_t n = a.size();
    if (n < 2) return;
    uint64_t mx = 0;
    for (const Txn& t : a) mx = std::max<uint64_t>(mx, (uint64_t)key(t));
    std::vector<Txn> tmp(n);
    Txn* src = a.data();
    Txn* dst = tmp.data();
    for (int shift = 0; shift < 64 && (mx >> shift) > 0; shift += 8) {    // only as many passes as the biggest key needs
        size_t cnt[257] = {0};
        for (size_t i = 0; i < n; ++i) cnt[(((uint64_t)key(src[i]) >> shift) & 0xFF) + 1]++;   // count each byte value
        for (int b = 0; b < 256; ++b) cnt[b + 1] += cnt[b];                                    // prefix sums = start positions
        for (size_t i = 0; i < n; ++i) dst[cnt[((uint64_t)key(src[i]) >> shift) & 0xFF]++] = src[i];   // place stably
        std::swap(src, dst);
    }
    if (src != a.data()) std::copy(src, src + n, a.data());               // result ended up in tmp: copy it back
}
