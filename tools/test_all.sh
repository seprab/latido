#!/usr/bin/env bash
# Runs every test suite. Needs: PlatformIO (pio), Node 20+, Python 3.
set -euo pipefail
cd "$(dirname "$0")/.."
echo "== generate fixtures and assets"; python3 tools/gen_fixtures.py && python3 tools/build.py
echo "== firmware core (native)"; (cd firmware && pio test -e native && pio test -e native-launcher)
echo "== relay"; (cd relay && node --test test/*.test.js)
echo "== simulator"; node simulator/test/e2e.test.mjs
