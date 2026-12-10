#!/bin/bash
# build.sh - compiles every program into ./bin  (run from the project folder, inside the MSYS2 UCRT64 window)
set -e                                                              # stop at the first error
cd "$(dirname "$0")"                                                # work from the folder this script lives in
mkdir -p bin                                                        # the folder for the compiled programs
for p in generate menu bench_ops bench_sort_settle tests; do        # every program in the project
    echo "compiling $p ..."                                         # progress message
    g++ -std=c++17 -O2 -Wall src/$p.cpp -o bin/$p                   # compile with optimization (-O2) and warnings (-Wall)
done                                                                # end of the loop
echo "compiling api (used by the web page) ..."                     # the program the XAMPP page calls
g++ -std=c++17 -O2 -Wall -static src/api.cpp -o bin/api            # -static puts the C++ runtime inside the .exe so XAMPP can run it without MSYS2
echo "done: programs are in ./bin"                                  # finished
