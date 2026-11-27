// structures.h - PARTNER A. Five ways to store transactions behind the SAME interface:
//     void insert(const Txn&)          add a record
//     bool remove(int id)              delete the record with this TRANSACTION id
//     const Txn* search(int id) const  find a record by transaction id (nullptr if missing)
//     size_t size() const              how many records are stored
// Every store has the same function names, so the benchmark code is written once (as a template) and runs on all of them.
#pragma once                                                        // include this file only once per program
#include <algorithm>                                                // std::erase helpers and general algorithms
#include <map>                                                      // std::map = balanced binary search tree
#include <unordered_map>                                            // std::unordered_map = hash table
#include <vector>                                                   // std::vector = dynamic array
#include "txn_io.h"                                                 // the Txn record

// 1) DYNAMIC ARRAY: insert O(1) amortized | remove O(n) (find, then shift everything after it) | search O(n)
struct ArrayStore {                                                 // records sit side by side in memory
    static constexpr bool kLinear = true;                           // remove/search are O(n), so benchmarks use a smaller workload
    static const char* name() { return "array"; }                   // label used in the results files
    std::vector<Txn> a;                                             // the records
    void insert(const Txn& t) { a.push_back(t); }                   // add at the end: usually instant
    bool remove(int id) {                                           // delete by transaction id
        for (size_t i = 0; i < a.size(); ++i)                       // look at every item from the start
            if (a[i].id == id) { a.erase(a.begin() + (long)i); return true; }   // found: erase shifts every later item one place left
        return false;                                               // not found
    }                                                               // end of remove
    const Txn* search(int id) const {                               // find by transaction id
        for (const Txn& t : a) if (t.id == id) return &t;           // check every item in turn
        return nullptr;                                             // not found
    }                                                               // end of search
    size_t size() const { return a.size(); }                        // number of records
};                                                                  // end of ArrayStore

// 2) SINGLY LINKED LIST (hand-written): insert O(1) at the head | remove O(n) | search O(n)
struct ListStore {                                                  // each record points to the next one
    static constexpr bool kLinear = true;                           // O(n) delete and search
    static const char* name() { return "linked_list"; }             // label used in the results files
    struct Node { Txn t; Node* next; };                             // one link in the chain: a record plus a pointer to the next link
    Node* head = nullptr;                                           // first link (nullptr = empty list)
    size_t n = 0;                                                   // how many records the list holds
    ListStore() = default;                                          // empty list to start with
    ListStore(const ListStore&) = delete;                           // forbid copying (copying raw pointers would free the same memory twice)
    ListStore& operator=(const ListStore&) = delete;                // forbid assignment for the same reason
    ~ListStore() { while (head) { Node* nx = head->next; delete head; head = nx; } }   // free every node when the list is destroyed
    void insert(const Txn& t) { head = new Node{t, head}; ++n; }    // the new node points at the old head and becomes the head
    bool remove(int id) {                                           // delete by transaction id
        Node** link = &head;                                        // pointer to the pointer that points at the current node
        while (*link) {                                             // walk until the end of the chain
            if ((*link)->t.id == id) {                              // this node is the one to delete
                Node* dead = *link;                                 // remember it
                *link = dead->next;                                 // unlink it: whatever pointed at it now points at the next node
                delete dead; --n;                                   // free its memory and update the count
                return true;                                        // deleted
            }                                                       // end of the match case
            link = &(*link)->next;                                  // move on to the next node's pointer
        }                                                           // end of the walk
        return false;                                               // not found
    }                                                               // end of remove
    const Txn* search(int id) const {                               // find by transaction id
        for (const Node* p = head; p; p = p->next)                  // follow the chain from the start
            if (p->t.id == id) return &p->t;                        // found it
        return nullptr;                                             // reached the end without finding it
    }                                                               // end of search
    size_t size() const { return n; }                               // number of records
};                                                                  // end of ListStore

// 3) HASH TABLE (std::unordered_map): insert / remove / search are all O(1) on average
struct HashStore {                                                  // a formula turns the id into a location, like a coat-check ticket
    static constexpr bool kLinear = false;                          // fast operations: full-size workload
    static const char* name() { return "hash_table"; }              // label used in the results files
    std::unordered_map<int, Txn> m;                                 // key = transaction id, value = the record
    void insert(const Txn& t) { m.emplace(t.id, t); }               // add the record under its id
    bool remove(int id) { return m.erase(id) > 0; }                 // erase returns how many items it removed (0 or 1)
    const Txn* search(int id) const { auto it = m.find(id); return it == m.end() ? nullptr : &it->second; }   // jump straight to the item
    size_t size() const { return m.size(); }                        // number of records
};                                                                  // end of HashStore

// 4) BALANCED BINARY SEARCH TREE (std::map, a red-black tree): insert / remove / search are O(log n), and the data stays sorted by id
struct TreeStore {                                                  // records are kept in a sorted tree
    static constexpr bool kLinear = false;                          // fast operations: full-size workload
    static const char* name() { return "balanced_bst"; }            // label used in the results files
    std::map<int, Txn> m;                                           // key = transaction id, value = the record
    void insert(const Txn& t) { m.emplace(t.id, t); }               // add the record in its sorted place
    bool remove(int id) { return m.erase(id) > 0; }                 // remove by id
    const Txn* search(int id) const { auto it = m.find(id); return it == m.end() ? nullptr : &it->second; }   // walk down the tree
    size_t size() const { return m.size(); }                        // number of records
};                                                                  // end of TreeStore

// 5) MAX-HEAP keyed by AMOUNT (hand-written): insert O(log n) | popMax O(log n) | remove-by-id and search-by-id are O(n)
struct HeapStore {                                                  // the biggest amount is always on top
    static constexpr bool kLinear = true;                           // a heap is not ordered by id, so id searches are O(n)
    static const char* name() { return "max_heap"; }                // label used in the results files
    std::vector<Txn> h;                                             // h[0] is the largest amount; the children of h[i] are h[2i+1] and h[2i+2]
    void siftUp(size_t i) {                                         // move h[i] up until its parent is at least as big
        Txn x = h[i];                                               // hold the moving record
        while (i > 0) {                                             // stop at the root
            size_t p = (i - 1) / 2;                                 // index of the parent
            if (h[p].cents >= x.cents) break;                       // parent is big enough: the heap rule holds
            h[i] = h[p]; i = p;                                     // otherwise pull the parent down and keep climbing
        }                                                           // end of the climb
        h[i] = x;                                                   // drop the record into its final place
    }                                                               // end of siftUp
    void siftDown(size_t i) {                                       // move h[i] down until both children are no bigger
        size_t n = h.size();                                        // current size
        Txn x = h[i];                                               // hold the moving record
        while (true) {                                              // keep sinking
            size_t c = 2 * i + 1;                                   // index of the left child
            if (c >= n) break;                                      // no children: done
            if (c + 1 < n && h[c + 1].cents > h[c].cents) ++c;      // pick the larger of the two children
            if (h[c].cents <= x.cents) break;                       // the larger child is not bigger than x: done
            h[i] = h[c]; i = c;                                     // pull the child up and keep sinking
        }                                                           // end of the sink
        h[i] = x;                                                   // drop the record into its final place
    }                                                               // end of siftDown
    void insert(const Txn& t) { h.push_back(t); siftUp(h.size() - 1); }   // add at the end, then repair upward
    bool popMax(Txn& out) {                                         // remove and return the largest amount
        if (h.empty()) return false;                                // nothing to remove
        out = h[0];                                                 // the biggest record is at the top
        h[0] = h.back(); h.pop_back();                              // move the last record to the top and shrink
        if (!h.empty()) siftDown(0);                                // repair downward
        return true;                                                // success
    }                                                               // end of popMax
    bool remove(int id) {                                           // delete by transaction id
        size_t i = 0;                                               // position to examine
        while (i < h.size() && h[i].id != id) ++i;                  // O(n) walk to find the id
        if (i == h.size()) return false;                            // not found
        h[i] = h.back(); h.pop_back();                              // fill the hole with the last record
        if (i < h.size()) { siftDown(i); siftUp(i); }               // the moved record may need to go either direction
        return true;                                                // deleted
    }                                                               // end of remove
    const Txn* search(int id) const {                               // find by transaction id
        for (const Txn& t : h) if (t.id == id) return &t;           // check every item
        return nullptr;                                             // not found
    }                                                               // end of search
    size_t size() const { return h.size(); }                        // number of records
    bool isHeap() const {                                           // used by the tests: does every parent have an amount >= its children?
        for (size_t i = 1; i < h.size(); ++i) if (h[(i - 1) / 2].cents < h[i].cents) return false;   // a child bigger than its parent breaks the rule
        return true;                                                // the rule holds everywhere
    }                                                               // end of isHeap
};                                                                  // end of HeapStore
