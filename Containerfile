# syntax=docker/dockerfile:1
# OCI-Compliant Build Container for ESP32-S3 Retro Modem
# Works with Podman (`podman build` / `podman run`) and Docker (`docker build` / `docker run`).
#
# Volume Mounts:
#   /workspace : Project source tree (read-write or read-only with /tmp build dir)
#   /out       : Host output directory receiving flashable firmware artifacts

FROM docker.io/espressif/idf:v5.3.2

LABEL org.opencontainers.image.title="retromodem-esp-builder" \
      org.opencontainers.image.description="ESP-IDF v5.3.2 ESP32-S3 build environment for RetroModem-ESP" \
      org.opencontainers.image.source="https://github.com/nulvox/retromodem-esp"

# Verify Espressif's qemu-xtensa emulator is present in the builder image
RUN . /opt/esp/idf/export.sh >/dev/null && \
    (command -v qemu-system-xtensa >/dev/null 2>&1 || python3 /opt/esp/idf/tools/idf_tools.py install qemu-xtensa)

WORKDIR /workspace
VOLUME ["/workspace", "/out"]

# Default entrypoint exports ESP-IDF environment and builds firmware + copies artifacts to /out
ENTRYPOINT ["/bin/bash", "-c", "\
    set -euo pipefail && \
    . /opt/esp/idf/export.sh >/dev/null && \
    BUILD_DIR=\"${BUILD_DIR:-/tmp/retromodem-build}\" && \
    OUT_DIR=\"${OUT_DIR:-/out}\" && \
    echo '[Container] Running host core unit tests...' && \
    gcc -std=c11 -Wall -Wextra -Werror -O2 \
        -Icomponents/modem_core/include \
        components/modem_core/src/*.c \
        tests/test_modem_core.c \
        -lm -o /tmp/test_modem_core && \
    /tmp/test_modem_core && \
    echo '[Container] Building ESP32-S3 firmware via idf.py...' && \
    idf.py -B \"${BUILD_DIR}\" -D SDKCONFIG=\"${BUILD_DIR}/sdkconfig\" set-target esp32s3 && \
    idf.py -B \"${BUILD_DIR}\" -D SDKCONFIG=\"${BUILD_DIR}/sdkconfig\" build && \
    mkdir -p \"${OUT_DIR}\" && \
    cp -f \"${BUILD_DIR}/retromodem_esp.bin\" \"${OUT_DIR}/\" && \
    cp -f \"${BUILD_DIR}/retromodem_esp.elf\" \"${OUT_DIR}/\" && \
    cp -f \"${BUILD_DIR}/bootloader/bootloader.bin\" \"${OUT_DIR}/\" && \
    cp -f \"${BUILD_DIR}/partition_table/partition-table.bin\" \"${OUT_DIR}/\" && \
    cp -f \"${BUILD_DIR}/flash_args\" \"${OUT_DIR}/\" && \
    (cd \"${BUILD_DIR}\" && esptool.py --chip esp32s3 merge_bin \
        --fill-flash-size 8MB \
        -o \"${OUT_DIR}/retromodem_esp_merged.bin\" \
        @flash_args) && \
    echo \"[Container] Artifacts exported to ${OUT_DIR}:\" && \
    ls -lh \"${OUT_DIR}\" \
"]
