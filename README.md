# Cash Flow Minimizer

Stores up to 1,000,000 debts between people identified by their **CUNY ID** (24000000-24999999), lets you sort,
search, add, look up and summarize them (menu program), times insert / delete / search / sort on five data structures
and sorting algorithms, and computes the fewest payments that settle everyone (greedy vs exact DP).

**Meaning of a transaction:** `(from_cuny, to_cuny, cents)` = `from_cuny` owes `to_cuny` that amount.
Net balance = (money others owe you) - (money you owe). Positive = creditor, negative = debtor; all balances sum to 0.
**Time** is Unix epoch seconds (for example 1794596995 = 2026-11-13 19:09:55 UTC). **13 categories:** food, coffee_snacks,
groceries, rides, gas_parking, events, entertainment, travel, rent_share, utilities, subscriptions, shopping_gifts, other.

## Presenting order (what to say about each file)

| # | File | One-sentence explanation |
|---|---|---|
| 1 | `src/txn_io.h` | The data model: one 32-byte record per transaction, the CUNY ID range, the 13 categories, Unix-time formatting, and save/load of the data file |
| 2 | `src/generate.cpp` | Creates the dataset once with a fixed seed: unique random CUNY IDs, from != to, random amounts per category, Unix times; checks its own output |
| 3 | `src/bench.h` | The `<chrono>` stopwatch (`timeMs`), the median of repeated runs, and the CSV writer used for every timing |
| 4 | `src/structures.h` | Array, linked list, hash table, balanced tree, and heap behind one interface (insert / remove / search) |
| 5 | `src/search.h` | Searching: linear, binary, interpolation by transaction id; and the 3 CUNY ID searches (linear scan, binary search on sorted data, hash index) |
| 6 | `src/sorts.h` | Hand-written quicksort, merge sort, heap sort, radix sort, plus a naive quicksort that shows the worst case |
| 7 | `src/settle.h` | The cash flow minimizer: net balances, friend groups (union-find), greedy two-heap settlement, exact bitmask DP, verifier |
| 8 | `src/menu.cpp` | The menu program from the meeting: 1 sort, 2 search by CUNY ID, 3 add, 4 look up, 5 stats, 6 settle (every algorithm timed) |
| 9 | `src/tests.cpp` | 179 correctness checks, so the timings can be trusted |
| 10 | `src/bench_ops.cpp` | Times insert, delete, search on every structure and the CUNY ID search |
| 11 | `src/bench_sort_settle.cpp` | Times the sorts (random / sorted / reverse / all equal), the worst case, and the settlement |

Algorithms not taught in class: radix sort, interpolation search, union-find, bitmask DP.

## Build and run (MSYS2 UCRT64 window, inside this folder)

```
bash build.sh                 # compiles everything into ./bin
bash run_all.sh               # generates data once, runs tests, runs both benchmarks -> ./results/*.csv
REPEATS=1 bash run_all.sh     # quick smoke test
```

The menu program (needs a data file, so run `run_all.sh` once first, or generate one):
```
./bin/generate 1000 200 42 data/friends_1k.bin --csv       # N, people, seed, file  (--csv also writes a CSV)
./bin/menu data/friends_1k.bin
./bin/menu data/friends_1M.bin
```

Generator options: `--random` (anyone can owe anyone) and `--narrow` (IDs 24000000-24499999 only, so each ID appears
in more transactions). Without options you get friend groups of 3-8 people.

## Output files (`results/`)

* `ops_results.csv`: experiment, structure, N, ops, median_ms, **per_op_us** (compare per_op_us: slow structures run a smaller workload)
* `sort_results.csv`: scenario, algorithm, N, median_ms, sorted_ok, ns_per_nlogn (flat ns_per_nlogn = O(n log n))
* `worstcase.csv`: naive vs our quicksort on random / sorted / all-equal input
* `settle_results.csv`: payments left by greedy, exact optimum on small groups, timings, `verified` (must be 1)

## Notes

* Run the final benchmarks on ONE computer with other programs closed. Never mix timings from two machines.
* In the plots use log-log axes; slope ~1 means O(n), slightly above 1 means O(n log n), 2 means O(n^2).
* Random data rarely has zero-sum subgroups, so greedy usually equals the optimum. `tests.cpp` contains a small
  example (+6 -4 -2 +5 -5) where greedy needs 4 payments and the exact optimum is 3.
* Data files made by an older version of `generate` will not load ("bad file header"): regenerate them.
