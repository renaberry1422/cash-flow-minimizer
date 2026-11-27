// txn_io.h - the shared data model: one transaction record, CUNY ID rules, categories, and save/load of the data file.
#pragma once                                                        // include this file only once per program, even if several files include it
#include <cstdint>                                                  // fixed-size integer types such as int32_t and int64_t
#include <cstdio>                                                   // C file functions: fopen, fread, fwrite, fclose, snprintf
#include <stdexcept>                                                // std::runtime_error, used to report problems
#include <string>                                                   // std::string for file names and date text
#include <vector>                                                   // std::vector, a resizable array

constexpr int32_t CUNY_ID_MIN = 24000000;                           // smallest allowed CUNY ID (the professor's range starts here)
constexpr int32_t CUNY_ID_MAX = 24999999;                           // largest allowed CUNY ID (full range = 1,000,000 possible IDs)
constexpr int32_t CUNY_ID_MAX_NARROW = 24499999;                    // upper end of the narrower range (more repeat transactions per person)
constexpr int32_t ID_SPAN = CUNY_ID_MAX - CUNY_ID_MIN + 1;          // 1,000,000: the array slot of an ID is (id - CUNY_ID_MIN)
constexpr int64_t EPOCH_START = 1767225600;                         // Unix time of 2026-01-01 00:00:00 UTC; generated times fall in the year after it
constexpr int64_t SECONDS_PER_YEAR = 365LL * 24 * 3600;             // length of the generated time window in seconds
constexpr int NUM_CATEGORIES = 13;                                  // how many transaction categories exist

// Category numbers 0..12 are stored in each record; this turns a number into a readable name.
inline const char* categoryName(int c) {                            // c = category number
    static const char* const names[NUM_CATEGORIES] = {              // one name per category number, in order
        "food", "coffee_snacks", "groceries", "rides", "gas_parking", "events", "entertainment",   // 0..6
        "travel", "rent_share", "utilities", "subscriptions", "shopping_gifts", "other"};          // 7..12
    return (c >= 0 && c < NUM_CATEGORIES) ? names[c] : "unknown";   // guard against a bad number
}                                                                   // end of categoryName

inline bool isValidCunyId(int64_t id) {                             // true if id is inside the allowed CUNY ID range
    return id >= CUNY_ID_MIN && id <= CUNY_ID_MAX;                  // 24000000 <= id <= 24999999
}                                                                   // end of isValidCunyId

// Converts Unix epoch seconds (seconds since 1970-01-01 00:00:00 UTC) to text like "2026-11-13 19:14:55".
inline std::string formatEpochUtc(int64_t t) {                      // t = Unix epoch seconds
    int64_t days = t / 86400, secs = t % 86400;                     // whole days since 1970, and seconds into that day
    if (secs < 0) { secs += 86400; --days; }                        // handle times before 1970 correctly
    int64_t z = days + 719468;                                      // shift the day count so the calendar math starts at year 0, March 1
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;               // which 400-year block we are in
    int64_t doe = z - era * 146097;                                 // day number inside that 400-year block
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;   // year inside the block (accounts for leap years)
    int64_t y = yoe + era * 400;                                    // the year (counting from March)
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);          // day of the year, counting from March 1
    int64_t mp = (5 * doy + 2) / 153;                               // month number where March = 0
    int64_t d = doy - (153 * mp + 2) / 5 + 1;                       // day of the month, 1..31
    int64_t m = mp < 10 ? mp + 3 : mp - 9;                          // calendar month, 1..12
    if (m <= 2) ++y;                                                // January and February belong to the next calendar year in this scheme
    char buf[64];                                                   // small text buffer for the result
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d:%02d",   // format as YYYY-MM-DD HH:MM:SS
                  (int)y, (int)m, (int)d,                           // year, month, day
                  (int)(secs / 3600), (int)((secs % 3600) / 60), (int)(secs % 60));   // hour, minute, second
    return std::string(buf);                                        // hand back the text
}                                                                   // end of formatEpochUtc

// One transaction. MEANING: `from_cuny` OWES `to_cuny` the amount (an IOU between two people).
struct Txn {                                                        // one record in the dataset
    int64_t cents;                                                  // amount in whole cents (never double, so there are no rounding errors)
    int64_t ts;                                                     // Unix epoch time in seconds when the transaction happened
    int32_t id;                                                     // unique transaction number: 0, 1, 2, ...
    int32_t from_cuny;                                              // CUNY ID (24000000..24999999) of the person who owes the money
    int32_t to_cuny;                                                // CUNY ID of the person who is owed the money (never equal to from_cuny)
    int32_t cat;                                                    // category number 0..12 (see categoryName)
};                                                                  // end of the Txn definition
static_assert(sizeof(Txn) == 32, "Txn must be 32 bytes");           // compile-time check: 8+8+4+4+4+4 = 32 bytes with no hidden padding

// Small block written at the start of the data file.
struct Header {                                                     // describes the data that follows it
    uint32_t magic = 0x434D4632;                                    // signature ("CMF2") so we can tell this is our file type
    uint32_t version = 2;                                           // file format version
    uint64_t n = 0;                                                 // how many transactions follow the header
    uint32_t people = 0;                                            // how many different CUNY IDs the generator used
    uint32_t mode = 0;                                              // 0 = friend groups, 1 = random pairs
    uint64_t seed = 0;                                              // the random seed, so the data can be recreated exactly
};                                                                  // end of the Header definition
static_assert(sizeof(Header) == 32, "Header must be 32 bytes");     // compile-time size check

inline void saveTxns(const std::string& path, const Header& h, const std::vector<Txn>& v) {   // writes header + all records to a file
    FILE* f = std::fopen(path.c_str(), "wb");                       // open the file for writing in binary mode
    if (!f) throw std::runtime_error("cannot open " + path);        // stop with a message if the file cannot be created
    std::fwrite(&h, sizeof h, 1, f);                                // write the header first
    std::fwrite(v.data(), sizeof(Txn), v.size(), f);                // then write every record in one block
    std::fclose(f);                                                 // close the file so everything is saved to disk
}                                                                   // end of saveTxns

inline std::vector<Txn> loadTxns(const std::string& path, Header& h) {   // reads a saved file back into memory
    FILE* f = std::fopen(path.c_str(), "rb");                       // open the file for reading in binary mode
    if (!f) throw std::runtime_error("cannot open " + path);        // stop with a message if the file is missing
    if (std::fread(&h, sizeof h, 1, f) != 1 || h.magic != 0x434D4632)   // read the header and check the signature
        throw std::runtime_error("bad file header (regenerate the data with the current generate program)");   // wrong or old file type
    std::vector<Txn> v(h.n);                                        // make room for exactly n records
    if (std::fread(v.data(), sizeof(Txn), v.size(), f) != v.size()) // read all records and check that we got every one
        throw std::runtime_error("file is truncated");              // the file ended early
    std::fclose(f);                                                 // close the file
    return v;                                                       // give the records back to the caller
}                                                                   // end of loadTxns
