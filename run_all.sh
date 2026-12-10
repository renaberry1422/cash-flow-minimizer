#!/bin/bash
# run_all.sh - generates the datasets ONCE (skips any that already exist), runs the tests, then both benchmarks.
#   bash run_all.sh              full run (5 repeats per measurement)
#   REPEATS=1 bash run_all.sh    quick smoke test
set -e                                                              # stop at the first error
cd "$(dirname "$0")"                                                # work from the folder this script lives in
REPEATS=${REPEATS:-5}                                               # repeats per measurement (default 5)
mkdir -p data results                                               # folders for the data and the results
[ -f data/club_1k.bin ]   || ./bin/generate 1000    200    42 data/club_1k.bin   --csv    # members = about 1/5 of the transactions
[ -f data/club_10k.bin ]  || ./bin/generate 10000   2000   42 data/club_10k.bin
[ -f data/club_100k.bin ] || ./bin/generate 100000  20000  42 data/club_100k.bin
[ -f data/club_1M.bin ]   || ./bin/generate 1000000 100000 42 data/club_1M.bin
[ -f data/random_100k.bin ]  || ./bin/generate 100000  20000  42 data/random_100k.bin --random    # anyone can owe anyone (one big network)
[ -f data/club_full.bin ]  || ./bin/generate 2000000 1000000 42 data/club_full.bin    # EVERY possible CUNY ID is a member: used by the web page

./bin/tests                                                         # check correctness BEFORE trusting any timing

FILES="data/club_1k.bin data/club_10k.bin data/club_100k.bin data/club_1M.bin"   # the four standard sizes
./bin/bench_ops         $FILES --repeats $REPEATS --out results     # insert / delete / search / CUNY ID search timings
./bin/bench_sort_settle $FILES data/random_100k.bin --repeats $REPEATS --out results   # sorting and settlement timings
echo "all done: see the CSV files in ./results"                     # finished
