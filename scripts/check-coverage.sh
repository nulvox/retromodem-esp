#!/usr/bin/env bash
# Measure line & branch coverage of components/modem_core/src/*.c (excluding tests/*)
# and enforce a minimum line coverage threshold (default: 95%).

set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MIN_COVERAGE="${MIN_COVERAGE:-95}"
CC_BIN="${CC:-gcc}"

# Locate gcov (handles standard Linux PATH as well as Nix gcc-wrapper)
if command -v gcov >/dev/null 2>&1; then
    GCOV_BIN="gcov"
else
    CC_PATH="$(command -v "${CC_BIN}")"
    GCOV_DIR="$(grep -o '/nix/store/[^"/]*-gcc-[0-9.][^"/]*/bin' "${CC_PATH}" 2>/dev/null | head -n1 || true)"
    if [[ -n "${GCOV_DIR}" && -x "${GCOV_DIR}/gcov" ]]; then
        GCOV_BIN="${GCOV_DIR}/gcov"
    else
        echo "Error: 'gcov' not found in PATH." >&2
        exit 1
    fi
fi

COV_DIR="$(mktemp -d)"
trap 'rm -rf "${COV_DIR}"' EXIT

cd "${COV_DIR}"

# 1. Compile ONLY core firmware modules with --coverage (test files are NOT instrumented)
CORE_OBJS=()
CORE_GCNOS=()
for src in "${PROJECT_ROOT}"/components/modem_core/src/*.c; do
    base="$(basename "${src}" .c)"
    "${CC_BIN}" -std=c11 -Wall -Wextra -Werror -O0 --coverage \
        -I"${PROJECT_ROOT}/components/modem_core/include" \
        -c "${src}" -o "${base}.o"
    CORE_OBJS+=("${base}.o")
    CORE_GCNOS+=("${base}.gcno")
done

# 2. Compile the test driver WITHOUT --coverage so tests are excluded from metrics
"${CC_BIN}" -std=c11 -Wall -Wextra -Werror -O0 \
    -I"${PROJECT_ROOT}/components/modem_core/include" \
    -c "${PROJECT_ROOT}/tests/test_modem_core.c" -o test_modem_core.o

# 3. Link and execute the test suite
"${CC_BIN}" --coverage "${CORE_OBJS[@]}" test_modem_core.o -lm -o test_modem_core
./test_modem_core

# 4. Run gcov on core modules only
echo ""
echo "=== Core Firmware Coverage Report (tests excluded) ==="
GCOV_OUT="$("${GCOV_BIN}" -b "${CORE_GCNOS[@]}")"
echo "${GCOV_OUT}"

# Extract aggregate "Lines executed:XX.XX% of YYYY" summary line
SUMMARY_LINE="$(echo "${GCOV_OUT}" | grep '^Lines executed:' | tail -n1)"
PCT_STR="$(echo "${SUMMARY_LINE}" | sed -E 's/^Lines executed:([0-9.]+)%.*/\1/')"
PCT_INT="${PCT_STR%.*}"

echo "======================================================"
echo "Aggregate Core Line Coverage: ${PCT_STR}% (Minimum required: ${MIN_COVERAGE}%)"

if (( PCT_INT < MIN_COVERAGE )); then
    echo "FAIL: Core line coverage (${PCT_STR}%) is below ${MIN_COVERAGE}% threshold." >&2
    exit 1
fi

echo "PASS: Core line coverage meets threshold (>= ${MIN_COVERAGE}%)."
