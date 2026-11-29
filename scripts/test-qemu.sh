#!/usr/bin/env bash
# End-to-End ESP32-S3 QEMU Full-Image Emulation Test Harness
#
# Boots the merged 8 MB ESP32-S3 flash image (`retromodem_esp_merged.bin`) inside
# Espressif's official QEMU fork (`qemu-system-xtensa -machine esp32s3`) across
# two cold power-on cycles backed by the same emulated MTD SPI flash image:
#
#   1. Bootloader, Partition Table & Dual-Core FreeRTOS Startup:
#      Verifies that the 2nd-stage bootloader maps the application partition cleanly,
#      initializes NVS flash, configures all 14 RS-232/LED GPIOs and UART1, and starts
#      both pinned FreeRTOS tasks (`proto_io` on Core 0 and `dsp_audio` on Core 1)
#      without any Guru Meditation Error, stack overflow, or watchdog reset.
#   2. Emulated UART1 AT Command & Cross-Core DSP Call-Progress Smoke Test:
#      Attaches to QEMU's emulated UART1 over a local TCP socket, sends Hayes init
#      strings (`ATZ`, `ATI0`, `AT&V`, `AT&Z0=...`, `AT+WIFI=...`, `ATS37=5&W0`,
#      `ATS37=10&W1`), and exercises cross-core Core 0 -> Core 1 `audio_cmd_q` +
#      24 kHz DSP rendering (`ATDT 127.0.0.1:23` followed by keypress abort).
#   3. NVS Flash Persistence Verification Across Emulated Reboot:
#      Terminates QEMU and cold-boots a second `qemu-system-xtensa` instance against
#      the same flash image to verify that Profile 0 (`S37:005` / V.22bis), Profile 1
#      (`ATZ1` -> `S37:010` / V.32bis), phonebook slot 0 (`TELEPHONE 0`), and Wi-Fi
#      SSID (`AT+WIFI?`) all persisted in NVS flash.

set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT_DIR="${OUT_DIR:-${PROJECT_ROOT}/dist}"
FIRMWARE_BIN="${FIRMWARE:-${OUT_DIR}/retromodem_esp_merged.bin}"
IMAGE_NAME="${IMAGE_NAME:-retromodem-esp-builder:latest}"

# Build firmware first if the merged flash image does not exist yet
if [[ ! -f "${FIRMWARE_BIN}" ]]; then
    echo "==> Firmware image not found at ${FIRMWARE_BIN}; building now..."
    OUT_DIR="${OUT_DIR}" "${PROJECT_ROOT}/scripts/build-container.sh"
fi

FIRMWARE_DIR="$(cd "$(dirname "${FIRMWARE_BIN}")" && pwd)"
FIRMWARE_FILE="$(basename "${FIRMWARE_BIN}")"
FIRMWARE_ABS="${FIRMWARE_DIR}/${FIRMWARE_FILE}"

# If `qemu-system-xtensa` is not in the current host/container PATH, check standard
# ESP-IDF tool paths or re-exec inside the OCI builder container.
if ! command -v qemu-system-xtensa >/dev/null 2>&1; then
    if [[ -f /opt/esp/idf/export.sh ]]; then
        # Inside `espressif/idf` container before export.sh was sourced
        # shellcheck disable=SC1091
        . /opt/esp/idf/export.sh >/dev/null 2>&1
    fi
fi

if ! command -v qemu-system-xtensa >/dev/null 2>&1; then
    if [[ -z "${OCI_RUNTIME:-}" ]]; then
        if command -v podman >/dev/null 2>&1; then
            OCI_RUNTIME="podman"
        elif command -v docker >/dev/null 2>&1; then
            OCI_RUNTIME="docker"
        else
            echo "Error: 'qemu-system-xtensa' not found in PATH, and neither podman nor docker is available." >&2
            exit 1
        fi
    fi

    if ! "${OCI_RUNTIME}" image inspect "${IMAGE_NAME}" >/dev/null 2>&1; then
        echo "==> Building ${IMAGE_NAME} container image..."
        "${OCI_RUNTIME}" build -f "${PROJECT_ROOT}/Containerfile" -t "${IMAGE_NAME}" "${PROJECT_ROOT}"
    fi

    USER_ARGS=()
    if [[ "${OCI_RUNTIME}" == "podman" ]]; then
        USER_ARGS+=(--userns=keep-id)
    elif [[ "${OCI_RUNTIME}" == "docker" ]]; then
        USER_ARGS+=(--user "$(id -u):$(id -g)")
    fi

    echo "==> Running ESP32-S3 QEMU emulation test suite inside ${OCI_RUNTIME} (${IMAGE_NAME})..."
    exec "${OCI_RUNTIME}" run --rm \
        "${USER_ARGS[@]}" \
        --entrypoint /bin/bash \
        -e HOME=/tmp \
        -v "${PROJECT_ROOT}:/workspace:ro,Z" \
        -v "${FIRMWARE_DIR}:/out:ro,Z" \
        "${IMAGE_NAME}" \
        -c ". /opt/esp/idf/export.sh >/dev/null 2>&1 && FIRMWARE=\"/out/${FIRMWARE_FILE}\" /workspace/scripts/test-qemu.sh"
fi

echo "==> Starting ESP32-S3 QEMU Full-Image Emulation Verification..."
echo "    QEMU binary : $(command -v qemu-system-xtensa)"
echo "    Flash image : ${FIRMWARE_ABS}"

python3 - "${FIRMWARE_ABS}" <<'PYEOF'
import os
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import time

firmware_src = sys.argv[1]
FLASH_SIZE_8MB = 8 * 1024 * 1024

FATAL_PATTERNS = [
    "Guru Meditation Error",
    "abort() was called",
    "Task watchdog got triggered",
    "stack overflow",
    "Stack canary watchpoint triggered",
    "LoadProhibited",
    "StoreProhibited",
    "InstrFetchProhibited",
    "IllegalInstruction",
    "CORRUPT HEAP",
    "assert failed:",
]


def fail(msg, boot_log=""):
    sys.stderr.write(f"\n[QEMU-TEST FAIL] {msg}\n")
    if boot_log:
        sys.stderr.write("--- QEMU UART0 Console Log ---\n")
        sys.stderr.write(boot_log)
        sys.stderr.write("\n------------------------------\n")
    sys.exit(1)


def find_free_tcp_port():
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def check_console_log(boot_log, phase_name):
    for pat in FATAL_PATTERNS:
        if pat in boot_log:
            fail(f"{phase_name}: Fatal runtime panic detected ('{pat}')", boot_log)

    required_boot_markers = [
        "ESP-IDF v",
        "Partition Table:",
        "nvs",
        "Calling app_main()",
        "wifi_init:",
        "Core 0: DCE Protocol & Serial Task started",
        "Core 1: 24 kHz ITU-T DSP Synthesizer started",
    ]
    for marker in required_boot_markers:
        if marker not in boot_log:
            fail(f"{phase_name}: Missing expected boot marker '{marker}'", boot_log)


def send_at_expect(sock, cmd_str, expected_substrings, timeout_sec=4.0):
    sock.sendall((cmd_str + "\r").encode("ascii"))
    buf = b""
    deadline = time.monotonic() + timeout_sec
    while time.monotonic() < deadline:
        try:
            chunk = sock.recv(4096)
            if not chunk:
                break
            buf += chunk
            text = buf.decode("latin1", errors="replace")
            if all(exp in text for exp in expected_substrings):
                return text
        except socket.timeout:
            pass
    text = buf.decode("latin1", errors="replace")
    fail(
        f"UART1 AT command '{cmd_str}' timed out waiting for {expected_substrings}.\n"
        f"Received: {text!r}"
    )


def boot_and_run(flash_path, phase_name, interaction_fn):
    uart1_port = find_free_tcp_port()
    cmd = [
        "qemu-system-xtensa",
        "-nographic",
        "-machine",
        "esp32s3",
        "-drive",
        f"file={flash_path},if=mtd,format=raw",
        "-serial",
        "mon:stdio",
        "-serial",
        f"tcp:127.0.0.1:{uart1_port},server,nowait",
    ]

    proc = subprocess.Popen(
        cmd,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )

    try:
        # Wait for QEMU to bind the UART1 TCP socket and boot into FreeRTOS tasks
        sock = None
        deadline = time.monotonic() + 8.0
        while time.monotonic() < deadline:
            if proc.poll() is not None:
                out, _ = proc.communicate(timeout=3)
                fail(f"{phase_name}: QEMU exited prematurely with code {proc.returncode}", out)
            try:
                sock = socket.create_connection(("127.0.0.1", uart1_port), timeout=0.5)
                break
            except OSError:
                time.sleep(0.1)

        if sock is None:
            proc.terminate()
            out, _ = proc.communicate(timeout=3)
            fail(f"{phase_name}: Could not connect to QEMU UART1 TCP socket", out)

        sock.settimeout(0.25)
        # Allow 2nd-stage bootloader + app_main() to finish initializing UART1
        time.sleep(1.5)
        interaction_fn(sock)
        sock.close()
    finally:
        if proc.poll() is None:
            proc.terminate()
        try:
            boot_log, _ = proc.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
            boot_log, _ = proc.communicate()

    check_console_log(boot_log, phase_name)
    return boot_log


with tempfile.TemporaryDirectory(prefix="retromodem-qemu-") as tmpdir:
    flash_img = os.path.join(tmpdir, "flash_8mb.bin")
    shutil.copyfile(firmware_src, flash_img)

    actual_size = os.path.getsize(flash_img)
    if actual_size != FLASH_SIZE_8MB:
        fail(f"Expected 8 MB merged flash image ({FLASH_SIZE_8MB} bytes), got {actual_size} bytes")

    print(" [1/2] Cold Boot #1: Verifying bootloader, dual-core startup, AT commands, cross-core DSP & NVS writes...")

    def phase1_checks(sock):
        # 1. Reset & verify basic Hayes AT responsiveness on UART1
        send_at_expect(sock, "ATZ", ["ATZ", "OK"])

        # 2. Verify product identification strings
        send_at_expect(
            sock,
            "ATI0I3",
            [
                "ESP32-S3 USRobotics/Hayes RetroModem 56000",
                "RetroModem-ESP v1.0.0 (24kHz ITU-T DSP Engine)",
                "OK",
            ],
        )

        # 3. Verify factory default active profile dump (S37=13 / V.34 33600 bps)
        send_at_expect(
            sock,
            "AT&V",
            [
                "ACTIVE PROFILE:",
                "E1 Q0 V1 X4 L2 M1 &C1 &D2 &K3 &S0 $NET=1 $LISTEN=23 $BAUD=115200",
                "S37:013 (ITU-T V.34 (33.6k) @ 33600 bps)",
                "OK",
            ],
        )

        # 3b. Verify Win95/OS2 Data Class, DTE Baud rate, Dual-Port Mux & TLS commands (Issues #4, #6, #8, #9)
        send_at_expect(sock, "AT+FCLASS=?", ["0", "OK"])
        send_at_expect(sock, "AT#CLS=?", ["0", "OK"])
        send_at_expect(sock, "AT$BAUD=38400$BAUD?", ["38400", "OK"])
        send_at_expect(sock, "AT$BAUD=115200", ["OK"])
        send_at_expect(sock, "AT$PORT?", ["AUTO", "OK"])
        send_at_expect(sock, "AT$PORT=RS232$PORT?", ["RS232", "OK"])
        send_at_expect(sock, "AT$PORT=AUTO$PORT?", ["AUTO", "OK"])
        send_at_expect(sock, "AT$TLS=1$TLSVFY=1$TLS?$TLSVFY?", ["1", "OK"])
        send_at_expect(sock, "AT$TLS=0$TLSVFY=0$TLS?$TLSVFY?", ["0", "OK"])

        # 4. Exercise Core 0 -> Core 1 audio_cmd_q + 24 kHz DSP rendering + GDMA buffer preloading:
        #    (a) ATH1 off-hook relay click + continuous dial tone -> ATH0 on-hook
        send_at_expect(sock, "ATH1", ["OK"])
        time.sleep(0.10)
        send_at_expect(sock, "ATH0", ["OK"])
        #    (b) ATDT & ATDTS outbound DTMF dialing sequence -> keypress abort -> NO CARRIER
        sock.sendall(b"ATDT 127.0.0.1:23\r")
        time.sleep(0.15)
        send_at_expect(sock, " ", ["NO CARRIER"])
        sock.sendall(b"ATDTS 127.0.0.1:992\r")
        time.sleep(0.15)
        send_at_expect(sock, " ", ["NO CARRIER"])

        # 5. Persist phonebook slots 0..9, Wi-Fi credentials, Profile 0 (V.22bis 2400), and Profile 1 (V.32bis 14400) to NVS
        send_at_expect(sock, "AT&Z0=bbs.fozztexx.com:23", ["OK"])
        send_at_expect(sock, "AT&Z9=particlesbbs.dyndns.org:6400", ["OK"])
        send_at_expect(sock, 'AT+WIFI="RetroNet","Hunter2"', ["OK"])
        send_at_expect(sock, "ATS37=5&W0", ["OK"])
        send_at_expect(sock, "ATS37=10&W1", ["OK"])
        send_at_expect(
            sock,
            "AT&V",
            [
                "S37:010 (ITU-T V.32bis @ 14400 bps)",
                "TELEPHONE 0: bbs.fozztexx.com:23",
                "TELEPHONE 9: particlesbbs.dyndns.org:6400",
                "OK",
            ],
        )

    boot_and_run(flash_img, "Boot #1", phase1_checks)

    print(" [2/2] Cold Boot #2: Verifying NVS flash persistence across emulated ESP32-S3 power cycle...")

    def phase2_checks(sock):
        # 1. Verify Profile 0 (S37=5 / V.22bis 2400 bps) and Phonebook Slots 0 & 9 auto-loaded from NVS on boot
        send_at_expect(
            sock,
            "AT&V",
            [
                "S37:005 (ITU-T V.22bis @ 2400 bps)",
                "TELEPHONE 0: bbs.fozztexx.com:23",
                "TELEPHONE 9: particlesbbs.dyndns.org:6400",
                "OK",
            ],
        )

        # 2. Verify Wi-Fi SSID persisted in NVS
        send_at_expect(
            sock,
            "AT+WIFI?",
            ['SSID: "RetroNet"', "OK"],
        )

        # 3. Verify Profile 1 (S37=10 / V.32bis 14400 bps) loads from NVS via ATZ1
        send_at_expect(sock, "ATZ1", ["OK"])
        send_at_expect(
            sock,
            "ATS37?",
            ["010", "OK"],
        )

        # 4. Verify ATZ0 restores Profile 0 (S37=5) from NVS
        send_at_expect(sock, "ATZ0", ["OK"])
        send_at_expect(
            sock,
            "ATS37?",
            ["005", "OK"],
        )

    boot_and_run(flash_img, "Boot #2", phase2_checks)

print("=== PASSED: ESP32-S3 QEMU full-image emulation & NVS persistence verified ===")
PYEOF
