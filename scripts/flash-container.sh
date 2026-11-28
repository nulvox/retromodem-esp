#!/usr/bin/env bash
# Flash ESP32-S3 Retro Modem firmware using an OCI container (Podman or Docker).
# Automatically detects the USB serial port (or uses $PORT) and builds firmware if ./dist is empty.

set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="${OUT_DIR:-${PROJECT_ROOT}/dist}"
IMAGE_NAME="${IMAGE_NAME:-retromodem-esp-builder:latest}"
BAUD="${BAUD:-460800}"

# 1. Auto-detect OCI runtime
if [[ -z "${OCI_RUNTIME:-}" ]]; then
    if command -v podman >/dev/null 2>&1; then
        OCI_RUNTIME="podman"
    elif command -v docker >/dev/null 2>&1; then
        OCI_RUNTIME="docker"
    else
        echo "Error: Neither 'podman' nor 'docker' was found in PATH." >&2
        echo "Install podman/docker or use 'nix run .#flash' instead." >&2
        exit 1
    fi
fi

# 2. Auto-detect ESP32-S3 serial port if PORT is not set
detect_serial_port() {
    local candidate
    for candidate in /dev/serial/by-id/*Espressif* /dev/ttyACM* /dev/ttyUSB*; do
        if [[ -e "${candidate}" ]]; then
            readlink -f "${candidate}"
            return 0
        fi
    done
    return 1
}

if [[ -z "${PORT:-}" ]]; then
    if ! PORT="$(detect_serial_port)"; then
        echo "Error: Could not auto-detect an ESP32 serial port (/dev/ttyACM* or /dev/ttyUSB*)." >&2
        echo "Plug in your ESP32-S3 and re-run, or specify the port explicitly:" >&2
        echo "  PORT=/dev/ttyACM0 $0" >&2
        exit 1
    fi
fi

if [[ ! -e "${PORT}" ]]; then
    echo "Error: Serial port '${PORT}' does not exist." >&2
    exit 1
fi

# 3. Locate or build the firmware binary
FIRMWARE_BIN="${FIRMWARE:-${OUT_DIR}/retromodem_esp_merged.bin}"
if [[ ! -f "${FIRMWARE_BIN}" ]]; then
    echo "==> No firmware image found at ${FIRMWARE_BIN}; building it now..."
    OUT_DIR="${OUT_DIR}" OCI_RUNTIME="${OCI_RUNTIME}" "${PROJECT_ROOT}/scripts/build-container.sh"
fi

FIRMWARE_DIR="$(cd "$(dirname "${FIRMWARE_BIN}")" && pwd)"
FIRMWARE_FILE="$(basename "${FIRMWARE_BIN}")"

# Use local builder image if present, otherwise use upstream espressif/idf image directly
FLASH_IMAGE="${IMAGE_NAME}"
if ! "${OCI_RUNTIME}" image inspect "${FLASH_IMAGE}" >/dev/null 2>&1; then
    FLASH_IMAGE="docker.io/espressif/idf:v5.3.2"
fi

EXTRA_ARGS=()
if [[ "${OCI_RUNTIME}" == "podman" ]]; then
    EXTRA_ARGS+=(--group-add keep-groups)
else
    EXTRA_ARGS+=(--privileged)
fi

echo "==> Flashing ${FIRMWARE_DIR}/${FIRMWARE_FILE} to ${PORT} @ ${BAUD} baud via ${OCI_RUNTIME}..."
"${OCI_RUNTIME}" run --rm \
    "${EXTRA_ARGS[@]}" \
    --device="${PORT}:${PORT}" \
    -v "${FIRMWARE_DIR}:/out:ro,Z" \
    --entrypoint /bin/bash \
    "${FLASH_IMAGE}" \
    -c ". /opt/esp/idf/export.sh >/dev/null && esptool.py --chip esp32s3 -p '${PORT}' -b '${BAUD}' --before default_reset --after hard_reset write_flash --flash_mode dio --flash_size 8MB --flash_freq 80m 0x0 '/out/${FIRMWARE_FILE}'"

echo "==> Done! Your ESP32-S3 Retro Modem is flashed and ready."
