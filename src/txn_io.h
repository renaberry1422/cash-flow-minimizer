// txn_io.h - shared transaction type plus save/load helpers.
// Generate the dataset ONCE with generate.cpp, then load it in every other program.
#pragma once
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

// In --friends mode, from/to are CUNY-style IDs: CUNY_BASE + 4 random digits (24040000..24049999).
// Array slot for an ID = id - CUNY_BASE.
constexpr int32_t CUNY_BASE = 24040000;

struct Txn {
    int64_t cents;   // amount in whole cents (never double)
    int64_t ts;      // timestamp, seconds since start of the trading window
    int32_t id;      // unique transaction ID, 0..N-1
    int32_t from;    // paying bank, 0..banks-1
    int32_t to;      // receiving bank, 0..banks-1, never equal to from
    int32_t cat;     // category: 0 lunch, 1 transport, 2 event, 3 groceries, 4 rent share, 5 other (0 in bank mode)
};
static_assert(sizeof(Txn) == 32, "Txn must be 32 bytes");

struct Header {
    uint32_t magic = 0x434D4631;  // "CMF1"
    uint32_t version = 1;
    uint64_t n = 0;               // number of transactions
    uint32_t banks = 0;           // number of banks
    uint32_t pad = 0;
    uint64_t seed = 0;
};

inline void saveTxns(const std::string& path, const Header& h, const std::vector<Txn>& v) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) throw std::runtime_error("cannot open " + path);
    std::fwrite(&h, sizeof h, 1, f);
    std::fwrite(v.data(), sizeof(Txn), v.size(), f);
    std::fclose(f);
}

inline std::vector<Txn> loadTxns(const std::string& path, Header& h) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) throw std::runtime_error("cannot open " + path);
    if (std::fread(&h, sizeof h, 1, f) != 1 || h.magic != 0x434D4631)
        throw std::runtime_error("bad file header");
    std::vector<Txn> v(h.n);
    if (std::fread(v.data(), sizeof(Txn), v.size(), f) != v.size())
        throw std::runtime_error("file is truncated");
    std::fclose(f);
    return v;
}
