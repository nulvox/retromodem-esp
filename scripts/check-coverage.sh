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

# 1. Auto-detect SpanDSP and Mbed TLS so external ground-truth tests run during coverage too
SPANDSP_CFLAGS=()
SPANDSP_LIBS=()
if pkg-config --exists spandsp 2>/dev/null; then
    SPANDSP_CFLAGS+=(-DHAVE_SPANDSP=1)
    # shellcheck disable=SC2206
    SPANDSP_CFLAGS+=($(pkg-config --cflags spandsp))
    # shellcheck disable=SC2206
    SPANDSP_LIBS+=($(pkg-config --libs spandsp))
elif [[ -f /usr/include/spandsp.h ]]; then
    SPANDSP_CFLAGS+=(-DHAVE_SPANDSP=1)
    SPANDSP_LIBS+=(-lspandsp)
elif command -v nix >/dev/null 2>&1; then
    SDEV="$(nix build nixpkgs#spandsp.dev --no-link --print-out-paths 2>/dev/null || true)"
    SLIB="$(nix build nixpkgs#spandsp --no-link --print-out-paths 2>/dev/null || true)"
    TDEV="$(nix build nixpkgs#libtiff.dev --no-link --print-out-paths 2>/dev/null || true)"
    if [[ -n "${SDEV}" && -n "${SLIB}" && -n "${TDEV}" ]]; then
        SPANDSP_CFLAGS+=(-DHAVE_SPANDSP=1 "-I${SDEV}/include" "-I${TDEV}/include")
        SPANDSP_LIBS+=("-L${SLIB}/lib" "-Wl,-rpath,${SLIB}/lib" -lspandsp)
    fi
fi

MBEDTLS_CFLAGS=()
MBEDTLS_LIBS=()
if pkg-config --exists mbedtls 2>/dev/null; then
    MBEDTLS_CFLAGS+=(-DHAVE_MBEDTLS=1)
    # shellcheck disable=SC2206
    MBEDTLS_CFLAGS+=($(pkg-config --cflags mbedtls))
    # shellcheck disable=SC2206
    MBEDTLS_LIBS+=($(pkg-config --libs mbedtls mbedx509 mbedcrypto))
elif [[ -f /usr/include/mbedtls/ssl.h ]]; then
    MBEDTLS_CFLAGS+=(-DHAVE_MBEDTLS=1)
    MBEDTLS_LIBS+=(-lmbedtls -lmbedx509 -lmbedcrypto)
elif command -v nix >/dev/null 2>&1; then
    MDEV="$(nix build nixpkgs#mbedtls --no-link --print-out-paths 2>/dev/null || true)"
    if [[ -n "${MDEV}" ]]; then
        MBEDTLS_CFLAGS+=(-DHAVE_MBEDTLS=1 "-I${MDEV}/include")
        MBEDTLS_LIBS+=("-L${MDEV}/lib" "-Wl,-rpath,${MDEV}/lib" -lmbedtls -lmbedx509 -lmbedcrypto)
    fi
fi

# 2. Compile ONLY core firmware modules with --coverage (test files are NOT instrumented)
CORE_OBJS=()
CORE_GCNOS=()
for src in "${PROJECT_ROOT}"/components/modem_core/src/*.c; do
    base="$(basename "${src}" .c)"
    "${CC_BIN}" -std=c11 -Wall -Wextra -Werror -O0 --coverage \
        "${MBEDTLS_CFLAGS[@]}" \
        -I"${PROJECT_ROOT}/components/modem_core/include" \
        -c "${src}" -o "${base}.o"
    CORE_OBJS+=("${base}.o")
    CORE_GCNOS+=("${base}.gcno")
done

# 3. Compile the test driver WITHOUT --coverage so tests are excluded from metrics
"${CC_BIN}" -std=c11 -Wall -Wextra -Werror -O0 \
    "${SPANDSP_CFLAGS[@]}" \
    "${MBEDTLS_CFLAGS[@]}" \
    -I"${PROJECT_ROOT}/components/modem_core/include" \
    -c "${PROJECT_ROOT}/tests/test_modem_core.c" -o test_modem_core.o

# 4. Link and execute the test suite
"${CC_BIN}" --coverage "${CORE_OBJS[@]}" test_modem_core.o "${SPANDSP_LIBS[@]}" "${MBEDTLS_LIBS[@]}" -lm -o test_modem_core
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
