# ESP32-S3 Retro Modem — Unified Build & Test Makefile
#
# Supports three zero-friction workflows:
#   1. Native / Host Tests & DSP WAV Renderer : `make test` / `make wav`
#   2. Nix Flake Build                        : `make nix-test` / `make nix-firmware`
#   3. OCI Container Build (Podman / Docker)  : `make container-build OUT_DIR=./dist`

CC       ?= gcc
CFLAGS   := -std=c11 -Wall -Wextra -Werror -O2 -Icomponents/modem_core/include
CORE_SRC := $(wildcard components/modem_core/src/*.c)
OUT_DIR  ?= $(CURDIR)/dist

# Auto-detect SpanDSP (pkg-config, /usr/include/spandsp.h, or Nix store) for external reference tests
SPANDSP_CFLAGS := $(shell \
	if pkg-config --exists spandsp 2>/dev/null; then \
		echo "-DHAVE_SPANDSP=1 $$(pkg-config --cflags spandsp)"; \
	elif [ -f /usr/include/spandsp.h ]; then \
		echo "-DHAVE_SPANDSP=1"; \
	elif command -v nix >/dev/null 2>&1; then \
		SDEV=$$(nix build nixpkgs\#spandsp.dev --no-link --print-out-paths 2>/dev/null || true); \
		TDEV=$$(nix build nixpkgs\#libtiff.dev --no-link --print-out-paths 2>/dev/null || true); \
		if [ -n "$$SDEV" ] && [ -n "$$TDEV" ]; then \
			echo "-DHAVE_SPANDSP=1 -I$$SDEV/include -I$$TDEV/include"; \
		fi; \
	fi)

SPANDSP_LIBS := $(shell \
	if pkg-config --exists spandsp 2>/dev/null; then \
		pkg-config --libs spandsp; \
	elif [ -f /usr/include/spandsp.h ]; then \
		echo "-lspandsp"; \
	elif command -v nix >/dev/null 2>&1; then \
		SLIB=$$(nix build nixpkgs\#spandsp --no-link --print-out-paths 2>/dev/null || true); \
		if [ -n "$$SLIB" ]; then \
			echo "-L$$SLIB/lib -Wl,-rpath,$$SLIB/lib -lspandsp"; \
		fi; \
	fi)

# Auto-detect Mbed TLS (pkg-config, /usr/include/mbedtls/ssl.h, or Nix store) for TLS host tests
MBEDTLS_CFLAGS := $(shell \
	if pkg-config --exists mbedtls 2>/dev/null; then \
		echo "-DHAVE_MBEDTLS=1 $$(pkg-config --cflags mbedtls)"; \
	elif [ -f /usr/include/mbedtls/ssl.h ]; then \
		echo "-DHAVE_MBEDTLS=1"; \
	elif command -v nix >/dev/null 2>&1; then \
		MDEV=$$(nix build nixpkgs\#mbedtls --no-link --print-out-paths 2>/dev/null || true); \
		if [ -n "$$MDEV" ]; then \
			echo "-DHAVE_MBEDTLS=1 -I$$MDEV/include"; \
		fi; \
	fi)

MBEDTLS_LIBS := $(shell \
	if pkg-config --exists mbedtls 2>/dev/null; then \
		pkg-config --libs mbedtls mbedx509 mbedcrypto; \
	elif [ -f /usr/include/mbedtls/ssl.h ]; then \
		echo "-lmbedtls -lmbedx509 -lmbedcrypto"; \
	elif command -v nix >/dev/null 2>&1; then \
		MLIB=$$(nix build nixpkgs\#mbedtls --no-link --print-out-paths 2>/dev/null || true); \
		if [ -n "$$MLIB" ]; then \
			echo "-L$$MLIB/lib -Wl,-rpath,$$MLIB/lib -lmbedtls -lmbedx509 -lmbedcrypto"; \
		fi; \
	fi)

.PHONY: all test test-sanitize coverage wav enclosure enclosure-verify firmware flash qemu-test nix-test nix-enclosure nix-firmware nix-flash nix-qemu-test container-build container-flash clean

all: test

test: tests/test_modem_core
	./tests/test_modem_core

tests/test_modem_core: $(CORE_SRC) tests/test_modem_core.c
	$(CC) $(CFLAGS) $(SPANDSP_CFLAGS) $(MBEDTLS_CFLAGS) $(CORE_SRC) tests/test_modem_core.c $(SPANDSP_LIBS) $(MBEDTLS_LIBS) -lm -o $@

test-sanitize: $(CORE_SRC) tests/test_modem_core.c
	$(CC) $(CFLAGS) $(SPANDSP_CFLAGS) $(MBEDTLS_CFLAGS) -g -fsanitize=address,undefined -fno-sanitize-recover=all $(CORE_SRC) tests/test_modem_core.c $(SPANDSP_LIBS) $(MBEDTLS_LIBS) -lm -o tests/test_modem_core_san
	./tests/test_modem_core_san
	rm -f tests/test_modem_core_san

coverage:
	./scripts/check-coverage.sh

tools/render_handshake_wav: $(CORE_SRC) tools/render_handshake_wav.c
	$(CC) $(CFLAGS) $(CORE_SRC) tools/render_handshake_wav.c -o $@

wav: tools/render_handshake_wav
	./tools/render_handshake_wav handshake_v34.wav v34 bbs.fozztexx.com:23
	./tools/render_handshake_wav handshake_v32bis.wav v32bis bbs.fozztexx.com:23
	./tools/render_handshake_wav handshake_v22bis.wav v22bis bbs.fozztexx.com:23
	./tools/render_handshake_wav handshake_bell103.wav bell103 bbs.fozztexx.com:23

# Build ESP32-S3 firmware when already inside `nix develop` or an active ESP-IDF shell
firmware: test
	idf.py set-target esp32s3
	idf.py build
	mkdir -p "$(OUT_DIR)"
	cp -f build/retromodem_esp.bin "$(OUT_DIR)/"
	cp -f build/retromodem_esp.elf "$(OUT_DIR)/"
	cp -f build/bootloader/bootloader.bin "$(OUT_DIR)/"
	cp -f build/partition_table/partition-table.bin "$(OUT_DIR)/"
	cp -f build/flash_args "$(OUT_DIR)/"
	(cd build && esptool.py --chip esp32s3 merge_bin --fill-flash-size 8MB -o "$(OUT_DIR)/retromodem_esp_merged.bin" @flash_args)

# Boot the merged 8 MB ESP32-S3 flash image in Espressif's QEMU and verify UART1 AT commands & NVS persistence
qemu-test:
	OUT_DIR="$(OUT_DIR)" ./scripts/test-qemu.sh

# Render 3D-printable OpenSCAD enclosure STLs (DevKit + Jumpers build) & run ground-truth mechanical verification
enclosure: enclosure-verify

enclosure-verify:
	@if command -v openscad >/dev/null 2>&1; then \
		OUT_DIR="$(OUT_DIR)/enclosure" python3 ./scripts/verify-enclosure.py; \
	elif command -v nix-shell >/dev/null 2>&1; then \
		nix-shell -p openscad python3 --run "OUT_DIR='$(OUT_DIR)/enclosure' python3 ./scripts/verify-enclosure.py"; \
	else \
		echo "Error: OpenSCAD not found in PATH and nix-shell unavailable." >&2; \
		exit 1; \
	fi

# Reproducible Nix Flake builds & flashing (no manual toolchain install needed)
nix-test:
	nix build .#host-tools

nix-enclosure:
	nix build .#enclosure-stls

nix-firmware:
	OUT_DIR="$(OUT_DIR)" nix run .#build-firmware

nix-flash:
	OUT_DIR="$(OUT_DIR)" nix run .#flash

nix-qemu-test:
	OUT_DIR="$(OUT_DIR)" nix run .#qemu-test

# OCI-compliant container build & flashing (auto-detects Podman or Docker)
container-build:
	OUT_DIR="$(OUT_DIR)" ./scripts/build-container.sh

container-flash:
	OUT_DIR="$(OUT_DIR)" ./scripts/flash-container.sh

flash: container-flash

clean:
	rm -rf build dist tests/test_modem_core tools/render_handshake_wav *.wav result
