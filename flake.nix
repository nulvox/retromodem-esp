{
  description = "ESP32-S3 Retro Modem — Authentic ITU-T / Bell DSP & Hayes DCE Firmware";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    esp-dev = {
      url = "github:mirrexagon/nixpkgs-esp-dev";
      inputs.nixpkgs.follows = "nixpkgs";
    };
  };

  outputs = { self, nixpkgs, esp-dev }:
    let
      supportedSystems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = nixpkgs.lib.genAttrs supportedSystems;
    in
    {
      packages = forAllSystems (system:
        let
          pkgs = import nixpkgs {
            inherit system;
            overlays = [ esp-dev.overlays.default ];
          };

          # Portable host C unit test runner & 24 kHz WAV handshake renderer
          host-tools = pkgs.stdenv.mkDerivation {
            pname = "retromodem-host-tools";
            version = "0.1.0";
            src = ./.;

            buildInputs = [
              pkgs.spandsp
              pkgs.libtiff
              pkgs.mbedtls
            ];

            buildPhase = ''
              runHook preBuild
              $CC -std=c11 -Wall -Wextra -Werror -O2 -DHAVE_SPANDSP=1 -DHAVE_MBEDTLS=1 \
                -Icomponents/modem_core/include \
                components/modem_core/src/*.c \
                tests/test_modem_core.c \
                -lspandsp -lmbedtls -lmbedx509 -lmbedcrypto -lm -o test_modem_core

              $CC -std=c11 -Wall -Wextra -Werror -O2 \
                -Icomponents/modem_core/include \
                components/modem_core/src/*.c \
                tools/render_handshake_wav.c \
                -o render_handshake_wav
              runHook postBuild
            '';

            doCheck = true;
            checkPhase = ''
              runHook preCheck
              ./test_modem_core
              ./render_handshake_wav handshake_v34.wav v34 bbs.fozztexx.com:23
              runHook postCheck
            '';

            installPhase = ''
              runHook preInstall
              mkdir -p $out/bin $out/share/retromodem
              cp test_modem_core $out/bin/retromodem-test
              cp render_handshake_wav $out/bin/retromodem-render-wav
              cp handshake_v34.wav $out/share/retromodem/
              runHook postInstall
            '';
          };

          # Helper script to build ESP32-S3 firmware into ./dist using Nix-provided ESP-IDF
          firmware-builder = pkgs.writeShellApplication {
            name = "retromodem-build-firmware";
            runtimeInputs = [
              pkgs.esp-idf-esp32s3
              pkgs.cmake
              pkgs.ninja
              pkgs.gcc
            ];
            text = ''
              set -euo pipefail
              OUT_DIR="''${OUT_DIR:-$PWD/dist}"
              BUILD_DIR="''${BUILD_DIR:-$PWD/build}"
              echo "==> Running host unit tests..."
              gcc -std=c11 -Wall -Wextra -Werror -O2 \
                -Icomponents/modem_core/include \
                components/modem_core/src/*.c \
                tests/test_modem_core.c \
                -lm -o /tmp/test_modem_core
              /tmp/test_modem_core

              echo "==> Building ESP32-S3 firmware via Nix ESP-IDF..."
              idf.py -B "$BUILD_DIR" set-target esp32s3
              idf.py -B "$BUILD_DIR" build

              mkdir -p "$OUT_DIR"
              cp -f "$BUILD_DIR/retromodem_esp.bin" "$OUT_DIR/"
              cp -f "$BUILD_DIR/retromodem_esp.elf" "$OUT_DIR/"
              cp -f "$BUILD_DIR/bootloader/bootloader.bin" "$OUT_DIR/"
              cp -f "$BUILD_DIR/partition_table/partition-table.bin" "$OUT_DIR/"
              cp -f "$BUILD_DIR/flash_args" "$OUT_DIR/"
              (cd "$BUILD_DIR" && esptool.py --chip esp32s3 merge_bin \
                --fill-flash-size 8MB \
                -o "$OUT_DIR/retromodem_esp_merged.bin" \
                @flash_args)
              echo "==> Artifacts written to $OUT_DIR:"
              ls -lh "$OUT_DIR"
            '';
          };

          # Helper script to boot the merged 8 MB ESP32-S3 image in Espressif's QEMU fork
          qemu-tester = pkgs.writeShellApplication {
            name = "retromodem-qemu-test";
            runtimeInputs = [
              pkgs.qemu-esp32
              pkgs.python3
              pkgs.coreutils
            ];
            text = ''
              set -euo pipefail
              OUT_DIR="''${OUT_DIR:-$PWD/dist}"
              FIRMWARE_BIN="''${FIRMWARE:-$OUT_DIR/retromodem_esp_merged.bin}"
              if [[ ! -f "$FIRMWARE_BIN" ]]; then
                echo "==> No firmware binary found at $FIRMWARE_BIN; building now..."
                OUT_DIR="$OUT_DIR" "${firmware-builder}/bin/retromodem-build-firmware"
              fi
              FIRMWARE="$FIRMWARE_BIN" ./scripts/test-qemu.sh
            '';
          };

          # Helper script to flash an ESP32-S3 (uses pre-built release binary or builds if missing)
          firmware-flasher = pkgs.writeShellApplication {
            name = "retromodem-flash";
            runtimeInputs = [
              pkgs.esptool
              pkgs.coreutils
            ];
            text = ''
              set -euo pipefail
              OUT_DIR="''${OUT_DIR:-$PWD/dist}"
              FIRMWARE_BIN="''${FIRMWARE:-$OUT_DIR/retromodem_esp_merged.bin}"
              BAUD="''${BAUD:-460800}"

              if [[ ! -f "$FIRMWARE_BIN" ]]; then
                echo "==> No firmware binary found at $FIRMWARE_BIN; building now..."
                OUT_DIR="$OUT_DIR" "${firmware-builder}/bin/retromodem-build-firmware"
              fi

              if [[ -z "''${PORT:-}" ]]; then
                for candidate in /dev/serial/by-id/*Espressif* /dev/ttyACM* /dev/ttyUSB*; do
                  if [[ -e "$candidate" ]]; then
                    PORT="$(readlink -f "$candidate")"
                    break
                  fi
                done
              fi

              if [[ -z "''${PORT:-}" || ! -e "''${PORT:-}" ]]; then
                echo "Error: Could not auto-detect ESP32-S3 USB serial port." >&2
                echo "Plug in the board or pass PORT=/dev/ttyACM0 nix run .#flash" >&2
                exit 1
              fi

              echo "==> Flashing $FIRMWARE_BIN to $PORT @ $BAUD baud..."
              esptool.py --chip esp32s3 -p "$PORT" -b "$BAUD" \
                --before default_reset --after hard_reset \
                write_flash --flash_mode dio --flash_size 8MB --flash_freq 80m \
                0x0 "$FIRMWARE_BIN"
              echo "==> Done! Your ESP32-S3 Retro Modem is flashed and ready."
            '';
          };
          # Deterministic 3D-printable OpenSCAD enclosure STLs & ground-truth mechanical verification
          enclosure-stls = pkgs.stdenv.mkDerivation {
            pname = "retromodem-enclosure-stls";
            version = "0.1.0";
            src = ./.;

            nativeBuildInputs = [
              pkgs.openscad
              pkgs.python3
            ];

            buildPhase = ''
              runHook preBuild
              mkdir -p $out/share/retromodem/enclosure
              OUT_DIR="$out/share/retromodem/enclosure" python3 scripts/verify-enclosure.py
              cp hardware/enclosure/*.scad $out/share/retromodem/enclosure/
              cp hardware/enclosure/bom_devkit_jumpers.csv $out/share/retromodem/enclosure/
              runHook postBuild
            '';

            dontInstall = true;
          };
        in
        {
          default = host-tools;
          inherit host-tools firmware-builder firmware-flasher qemu-tester enclosure-stls;
        });

      checks = forAllSystems (system: {
        unit-tests = self.packages.${system}.host-tools;
        enclosure-verify = self.packages.${system}.enclosure-stls;
      });

      apps = forAllSystems (system: {
        build-firmware = {
          type = "app";
          program = "${self.packages.${system}.firmware-builder}/bin/retromodem-build-firmware";
        };
        flash = {
          type = "app";
          program = "${self.packages.${system}.firmware-flasher}/bin/retromodem-flash";
        };
        qemu-test = {
          type = "app";
          program = "${self.packages.${system}.qemu-tester}/bin/retromodem-qemu-test";
        };
      });

      devShells = forAllSystems (system:
        let
          pkgs = import nixpkgs {
            inherit system;
            overlays = [ esp-dev.overlays.default ];
          };
        in
        {
          # Full ESP-IDF ESP32-S3 development shell (`nix develop`)
          default = pkgs.mkShell {
            name = "retromodem-esp32s3-dev";
            buildInputs = [
              pkgs.esp-idf-esp32s3
              pkgs.qemu-esp32
              pkgs.cmake
              pkgs.ninja
              pkgs.gcc
              pkgs.gnumake
              pkgs.spandsp
              pkgs.libtiff
              pkgs.mbedtls
              pkgs.pkg-config
              pkgs.picocom
              pkgs.python3
              pkgs.openscad
            ];
            shellHook = ''
              echo "ESP32-S3 Retro Modem Dev Shell (ESP-IDF ready)"
              echo "  - Run 'make test'            for host DSP & protocol unit tests"
              echo "  - Run 'make wav'             to render sample ITU-T handshake WAVs"
              echo "  - Run 'make nix-firmware'    to build ESP32-S3 firmware to ./dist"
              echo "  - Run 'make qemu-test'       to run ESP32-S3 QEMU full-image emulation tests"
              echo "  - Run 'make nix-flash'       to flash the ESP32-S3 over USB"
              echo "  - Run 'make container-build' to build in OCI container (Podman/Docker)"
              echo "  - Run 'make container-flash' to flash via OCI container (Podman/Docker)"
            '';
          };

          # Fast, lightweight host-only shell (`nix develop .#host`)
          host = pkgs.mkShell {
            name = "retromodem-host-dev";
            buildInputs = [
              pkgs.gcc
              pkgs.gnumake
              pkgs.spandsp
              pkgs.libtiff
              pkgs.mbedtls
              pkgs.pkg-config
              pkgs.python3
              pkgs.openscad
            ];
          };
        });
    };
}
