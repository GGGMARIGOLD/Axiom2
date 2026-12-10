#!/usr/bin/env bash
# Build Axiom and run it locally at http://localhost:8080 (data kept in ./data).
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j"$(nproc 2>/dev/null || sysctl -n hw.ncpu)"
exec ./build/axiom-server --port "${PORT:-8080}" --data data --web web
