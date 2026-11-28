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

            buildPhase = ''
              runHook preBuild
              $CC -std=c11 -Wall -Wextra -Werror -O2 \
                -Icomponents/modem_core/include \
                components/modem_core/src/*.c \
                tests/test_modem_core.c \
                -o test_modem_core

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
                -o /tmp/test_modem_core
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
              esptool.py --chip esp32s3 merge_bin \
                -o "$OUT_DIR/retromodem_esp_merged.bin" \
                @"$BUILD_DIR/flash_args"
              echo "==> Artifacts written to $OUT_DIR:"
              ls -lh "$OUT_DIR"
            '';
          };
        in
        {
          default = host-tools;
          inherit host-tools firmware-builder;
        });

      checks = forAllSystems (system: {
        unit-tests = self.packages.${system}.host-tools;
      });

      apps = forAllSystems (system: {
        build-firmware = {
          type = "app";
          program = "${self.packages.${system}.firmware-builder}/bin/retromodem-build-firmware";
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
              pkgs.cmake
              pkgs.ninja
              pkgs.gcc
              pkgs.gnumake
              pkgs.picocom
              pkgs.python3
            ];
            shellHook = ''
              echo "ESP32-S3 Retro Modem Dev Shell (ESP-IDF ready)"
              echo "  - Run 'make test'            for host DSP & protocol unit tests"
              echo "  - Run 'make wav'             to render sample ITU-T handshake WAVs"
              echo "  - Run 'make nix-firmware'    to build ESP32-S3 firmware to ./dist"
              echo "  - Run 'make container-build' to build in OCI container (Podman/Docker)"
            '';
          };

          # Fast, lightweight host-only shell (`nix develop .#host`)
          host = pkgs.mkShell {
            name = "retromodem-host-dev";
            buildInputs = [
              pkgs.gcc
              pkgs.gnumake
            ];
          };
        });
    };
}
