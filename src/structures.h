// structures.h - PARTNER A. Five ways to store transactions behind the SAME interface:
//     void   insert(const Txn&)        add a record
//     bool   remove(int id)            delete the record with this transaction id
//     const Txn* search(int id) const  find a record by id (nullptr if missing)
//     size_t size() const
// Because every store has the same function names, the benchmark code is written once
// (as a template) and runs on all of them.
#pragma once
#include <algorithm>
#include <map>
#include <unordered_map>
#include <vector>
#include "txn_io.h"

// 1) DYNAMIC ARRAY -------------------------------------------------------------
//    insert O(1) amortized | remove O(n) (find, then shift everything after it) | search O(n)
struct ArrayStore {
    static constexpr bool kLinear = true;               // remove/search are O(n): benchmarks use a smaller workload
    static const char* name() { return "array"; }
    std::vector<Txn> a;
    void insert(const Txn& t) { a.push_back(t); }
    bool remove(int id) {
        for (size_t i = 0; i < a.size(); ++i)
            if (a[i].id == id) { a.erase(a.begin() + (long)i); return true; }   // erase shifts later items left
        return false;
    }
    const Txn* search(int id) const {
        for (const Txn& t : a) if (t.id == id) return &t;                       // check every item in turn
        return nullptr;
    }
    size_t size() const { return a.size(); }
};

// 2) SINGLY LINKED LIST (hand-written) ------------------------------------------
//    insert O(1) at the head | remove O(n) (follow the chain) | search O(n)
struct ListStore {
    static constexpr bool kLinear = true;
    static const char* name() { return "linked_list"; }
    struct Node { Txn t; Node* next; };
    Node* head = nullptr;
    size_t n = 0;
    ListStore() = default;
    ListStore(const ListStore&) = delete;               // copying raw pointers would double-free
    ListStore& operator=(const ListStore&) = delete;
    ~ListStore() { while (head) { Node* nx = head->next; delete head; head = nx; } }
    void insert(const Txn& t) { head = new Node{t, head}; ++n; }               // new node becomes the head
    bool remove(int id) {
        Node** link = &head;                            // pointer to the pointer that points at the current node
        while (*link) {
            if ((*link)->t.id == id) {
                Node* dead = *link;
                *link = dead->next;                     // unlink the node
                delete dead; --n;
                return true;
            }
            link = &(*link)->next;
        }
        return false;
    }
    const Txn* search(int id) const {
        for (const Node* p = head; p; p = p->next) if (p->t.id == id) return &p->t;
        return nullptr;
    }
    size_t size() const { return n; }
};

// 3) HASH TABLE (std::unordered_map) --------------------------------------------
//    insert / remove / search all O(1) on average
struct HashStore {
    static constexpr bool kLinear = false;
    static const char* name() { return "hash_table"; }
    std::unordered_map<int, Txn> m;
    void insert(const Txn& t) { m.emplace(t.id, t); }
    bool remove(int id) { return m.erase(id) > 0; }
    const Txn* search(int id) const { auto it = m.find(id); return it == m.end() ? nullptr : &it->second; }
    size_t size() const { return m.size(); }
};

// 4) BALANCED BINARY SEARCH TREE (std::map, a red-black tree) ---------------------
//    insert / remove / search all O(log n), and the data stays sorted by id
struct TreeStore {
    static constexpr bool kLinear = false;
    static const char* name() { return "balanced_bst"; }
    std::map<int, Txn> m;
    void insert(const Txn& t) { m.emplace(t.id, t); }
    bool remove(int id) { return m.erase(id) > 0; }
    const Txn* search(int id) const { auto it = m.find(id); return it == m.end() ? nullptr : &it->second; }
    size_t size() const { return m.size(); }
};

// 5) MAX-HEAP keyed by amount (hand-written) --------------------------------------
//    insert O(log n) | popMax O(log n) | remove-by-id and search-by-id are O(n) (a heap is not ordered by id)
struct HeapStore {
    static constexpr bool kLinear = true;
    static const char* name() { return "max_heap"; }
    std::vector<Txn> h;                                 // h[0] is always the largest amount
    void siftUp(size_t i) {                             // move h[i] up until its parent is >= it
        Txn x = h[i];
        while (i > 0) {
            size_t p = (i - 1) / 2;
            if (h[p].cents >= x.cents) break;
            h[i] = h[p]; i = p;
        }
        h[i] = x;
    }
    void siftDown(size_t i) {                           // move h[i] down until both children are <= it
        size_t n = h.size();
        Txn x = h[i];
        while (true) {
            size_t c = 2 * i + 1;
            if (c >= n) break;
            if (c + 1 < n && h[c + 1].cents > h[c].cents) ++c;   // pick the larger child
            if (h[c].cents <= x.cents) break;
            h[i] = h[c]; i = c;
        }
        h[i] = x;
    }
    void insert(const Txn& t) { h.push_back(t); siftUp(h.size() - 1); }
    bool popMax(Txn& out) {                             // remove and return the largest amount
        if (h.empty()) return false;
        out = h[0];
        h[0] = h.back(); h.pop_back();
        if (!h.empty()) siftDown(0);
        return true;
    }
    bool remove(int id) {
        size_t i = 0;
        while (i < h.size() && h[i].id != id) ++i;      // O(n) search for the id
        if (i == h.size()) return false;
        h[i] = h.back(); h.pop_back();                  // fill the hole with the last item, then repair the heap
        if (i < h.size()) { siftDown(i); siftUp(i); }
        return true;
    }
    const Txn* search(int id) const {
        for (const Txn& t : h) if (t.id == id) return &t;
        return nullptr;
    }
    size_t size() const { return h.size(); }
    bool isHeap() const {                               // used by the tests
        for (size_t i = 1; i < h.size(); ++i) if (h[(i - 1) / 2].cents < h[i].cents) return false;
        return true;
    }
};
