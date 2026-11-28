#!/usr/bin/env bash
# Build ESP32-S3 Retro Modem firmware inside an OCI-compliant container (Podman or Docker)
# and export flashable binaries into a host-mounted output directory (default: ./dist).

set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="${OUT_DIR:-${PROJECT_ROOT}/dist}"
IMAGE_NAME="${IMAGE_NAME:-retromodem-esp-builder:latest}"
IDF_BASE_IMAGE="${IDF_BASE_IMAGE:-docker.io/espressif/idf:v5.3.2}"

# Auto-detect OCI runtime (prefer podman if available, fallback to docker)
if [[ -z "${OCI_RUNTIME:-}" ]]; then
    if command -v podman >/dev/null 2>&1; then
        OCI_RUNTIME="podman"
    elif command -v docker >/dev/null 2>&1; then
        OCI_RUNTIME="docker"
    else
        echo "Error: Neither 'podman' nor 'docker' was found in PATH." >&2
        echo "Install podman/docker or use 'nix develop' / 'nix build' with flake.nix." >&2
        exit 1
    fi
fi

mkdir -p "${OUT_DIR}"
OUT_DIR_ABS="$(cd "${OUT_DIR}" && pwd)"

echo "==> Using OCI runtime: ${OCI_RUNTIME}"
echo "==> Building builder image (${IMAGE_NAME}) from Containerfile..."
"${OCI_RUNTIME}" build \
    -f "${PROJECT_ROOT}/Containerfile" \
    -t "${IMAGE_NAME}" \
    "${PROJECT_ROOT}"

# Preserve host file ownership on mounted output volume
USER_ARGS=()
if [[ "${OCI_RUNTIME}" == "podman" ]]; then
    USER_ARGS+=(--userns=keep-id)
elif [[ "${OCI_RUNTIME}" == "docker" ]]; then
    USER_ARGS+=(--user "$(id -u):$(id -g)")
fi

echo "==> Building firmware and exporting artifacts to ${OUT_DIR_ABS}..."
"${OCI_RUNTIME}" run --rm \
    "${USER_ARGS[@]}" \
    -e HOME=/tmp \
    -v "${PROJECT_ROOT}:/workspace:ro,Z" \
    -v "${OUT_DIR_ABS}:/out:rw,Z" \
    "${IMAGE_NAME}"

echo "==> Build complete. Flashable artifacts in ${OUT_DIR_ABS}:"
ls -lh "${OUT_DIR_ABS}"
