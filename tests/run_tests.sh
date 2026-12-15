#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Warehouse Planet's tests: every host-simulator script in app/tests/*.txt, then the companion files test.
# A line "FAIL ..." in any of them fails the run. With WP_FINGERPRINT=1 the outputs are also compared with
# app/tests/baseline.sha (byte for byte: the same compiler as the one that recorded it).
#   sh tests/run_tests.sh [OUT_DIR]
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
OUT="${1:-app/build/tests}"
./build.sh --host
HOST=app/build/host/warehouse-planet_host
rm -rf "$OUT"; mkdir -p "$OUT"
export FM1B_HOST_CPU_PCT=40
fails=0
for f in app/tests/*.txt; do
    t=$(basename "$f" .txt)
    mkdir -p "$OUT/$t"
    if ! "$HOST" "$f" "$OUT/$t" > "$OUT/$t.log" 2>&1; then
        echo "FAIL $t: the simulator stopped (exit $?)"; fails=$((fails + 1))
    fi
    n=$(grep -c '^  ok' "$OUT/$t.log" || true)
    if grep -q '^FAIL' "$OUT/$t.log"; then
        echo "FAIL $t:"; grep '^FAIL' "$OUT/$t.log" | head -5; fails=$((fails + 1))
    else
        echo "ok   $t ($n checks)"
    fi
done
if "${PYTHON:-python3}" app/tests/companion_test.py "$OUT/companion" > "$OUT/companion.log" 2>&1; then
    echo "ok   companion ($(grep -c '^  ok' "$OUT/companion.log") checks)"
else
    echo "FAIL companion:"; grep '^FAIL' "$OUT/companion.log" | head -5; tail -3 "$OUT/companion.log"; fails=$((fails + 1))
fi
if [ "${WP_FINGERPRINT:-0}" = 1 ]; then
    "${PYTHON:-python3}" app/tools/fingerprint.py "$OUT" --check app/tests/baseline.sha || fails=$((fails + 1))
fi
[ "$fails" = 0 ] && echo "all ok" || { echo "$fails failed"; exit 1; }
