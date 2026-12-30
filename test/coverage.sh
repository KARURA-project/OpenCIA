#!/bin/sh
# Keep the instrumented compilation and profiles outside normal build trees.
set -eu
cd "$(dirname "$0")/.."
dir=build-coverage
mkdir -p "$dir"
cmake -S . -B "$dir" -DCMAKE_CXX_COMPILER=g++ -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_CXX_FLAGS=--coverage -DOPENCIA_BUILD_EXAMPLES=OFF
cmake --build "$dir" --parallel "${JOBS:-4}"
find "$dir" -name '*.gcda' -delete
(cd "$dir" && ctest --output-on-failure)
gcovr --root . --filter 'src/' --filter 'include/opencia/' --filter 'tools/opencia_cli.cpp' \
  --exclude-unreachable-branches --exclude-throw-branches \
  --html-details "$dir/index.html" --xml "$dir/coverage.xml" --print-summary "$dir"
