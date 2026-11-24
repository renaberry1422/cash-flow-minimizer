#!/bin/bash
# Compiles every program into ./bin  (run it from the project folder, inside the MSYS2 UCRT64 window)
set -e
cd "$(dirname "$0")"
mkdir -p bin
for p in generate bench_ops bench_sort_settle tests; do
    echo "compiling $p ..."
    g++ -std=c++17 -O2 -Wall src/$p.cpp -o bin/$p
done
echo "done: programs are in ./bin"
