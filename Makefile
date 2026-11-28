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

.PHONY: all test test-sanitize coverage wav firmware flash nix-test nix-firmware nix-flash container-build container-flash clean

all: test

test: tests/test_modem_core
	./tests/test_modem_core

tests/test_modem_core: $(CORE_SRC) tests/test_modem_core.c
	$(CC) $(CFLAGS) $(CORE_SRC) tests/test_modem_core.c -lm -o $@

test-sanitize: $(CORE_SRC) tests/test_modem_core.c
	$(CC) $(CFLAGS) -g -fsanitize=address,undefined -fno-sanitize-recover=all $(CORE_SRC) tests/test_modem_core.c -lm -o tests/test_modem_core_san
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
	(cd build && esptool.py --chip esp32s3 merge_bin -o "$(OUT_DIR)/retromodem_esp_merged.bin" @flash_args)

# Reproducible Nix Flake builds & flashing (no manual toolchain install needed)
nix-test:
	nix build .#host-tools

nix-firmware:
	OUT_DIR="$(OUT_DIR)" nix run .#build-firmware

nix-flash:
	OUT_DIR="$(OUT_DIR)" nix run .#flash

# OCI-compliant container build & flashing (auto-detects Podman or Docker)
container-build:
	OUT_DIR="$(OUT_DIR)" ./scripts/build-container.sh

container-flash:
	OUT_DIR="$(OUT_DIR)" ./scripts/flash-container.sh

flash: container-flash

clean:
	rm -rf build dist tests/test_modem_core tools/render_handshake_wav *.wav result
