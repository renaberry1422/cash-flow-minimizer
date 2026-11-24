#!/bin/bash
# Generates the datasets ONCE (skips any that already exist), runs the correctness tests,
# then runs both benchmark programs. Results land in ./results as CSV files.
#   ./run_all.sh              full run (5 repeats per measurement)
#   REPEATS=1 ./run_all.sh    quick smoke test
set -e
cd "$(dirname "$0")"
REPEATS=${REPEATS:-5}
mkdir -p data results
[ -f data/friends_1k.bin ]   || ./bin/generate 1000    200   42 data/friends_1k.bin   --friends --csv
[ -f data/friends_10k.bin ]  || ./bin/generate 10000   2000  42 data/friends_10k.bin  --friends
[ -f data/friends_100k.bin ] || ./bin/generate 100000  5000  42 data/friends_100k.bin --friends
[ -f data/friends_1M.bin ]   || ./bin/generate 1000000 10000 42 data/friends_1M.bin   --friends

./bin/tests

FILES="data/friends_1k.bin data/friends_10k.bin data/friends_100k.bin data/friends_1M.bin"
./bin/bench_ops         $FILES --repeats $REPEATS --out results
./bin/bench_sort_settle $FILES --repeats $REPEATS --out results
echo "all done: see the CSV files in ./results"
