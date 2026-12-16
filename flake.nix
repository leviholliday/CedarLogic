{
  description = "CedarLogic - digital logic simulator";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      inherit (nixpkgs) lib;
      forAll =
        f:
        lib.genAttrs [ "x86_64-linux" "aarch64-linux" ] (
          system:
          f (
            import nixpkgs {
              inherit system;
              overlays = [ self.overlays.default ];
            }
          )
        );
    in
    {
      overlays.default = final: _prev: {
        cedarlogic = final.callPackage (
          {
            stdenv,
            lib,
            cmake,
            pkg-config,
            wrapGAppsHook3,
            gtk3,
            cairo,
            pango,
            fontconfig,
            freetype,
            glib,
            openssl,
            curl,
          }:
          stdenv.mkDerivation {
            pname = "cedarlogic";
            # One source for the version: linux/CMakeLists.txt's project() line,
            # which the release bumps anyway.
            version =
              let
                line = lib.findFirst (
                  l: lib.hasPrefix "project(CedarLogicNative VERSION " l
                ) (throw "flake.nix: no project(CedarLogicNative VERSION ...) in linux/CMakeLists.txt") (
                  lib.splitString "\n" (builtins.readFile ./linux/CMakeLists.txt)
                );
              in
              builtins.head (builtins.match "project\\(CedarLogicNative VERSION ([0-9.]+) .*" line);

            # allowlist: only what linux/CMakeLists.txt reads, so edits to the
            # flake, windows/, docs/ etc. don't rebuild the app
            src = lib.fileset.toSource {
              root = ./.;
              fileset = lib.fileset.unions [
                ./linux
                ./src
                ./logic
                ./format
                ./include
                ./update-signing
                ./res
                ./mac/CedarCore
                ./mac/App/LaunchIcon.png
              ];
            };

            # linux/ is its own CMake project and reads ../src, ../logic, ../mac
            cmakeDir = "../linux";
            cmakeFlags = [ "-DCL_BUILD_TOOLS=OFF" ];

            strictDeps = true;
            nativeBuildInputs = [
              cmake
              pkg-config
              wrapGAppsHook3
            ];
            buildInputs = [
              gtk3
              cairo
              pango
              fontconfig
              freetype
              glib
              openssl
            ];

            # sync and feedback shell out to curl
            preFixup = ''
              gappsWrapperArgs+=(--prefix PATH : ${lib.makeBinPath [ curl ]})
            '';

            meta = {
              description = "Digital logic simulator for educational use";
              homepage = "https://github.com/leviholliday/CedarLogic";
              license = lib.licenses.gpl3Only;
              platforms = lib.platforms.linux;
              mainProgram = "cedarlogic"; # linux/CMakeLists.txt: OUTPUT_NAME cedarlogic
            };
          }
        ) { };
      };

      packages = forAll (pkgs: {
        inherit (pkgs) cedarlogic;
        default = pkgs.cedarlogic;
      });

      apps = forAll (pkgs: {
        default = {
          type = "app";
          program = lib.getExe pkgs.cedarlogic;
        };
      });

      devShells = forAll (pkgs: {
        default = pkgs.mkShell {
          inputsFrom = [ pkgs.cedarlogic ];
          packages = with pkgs; [
            gdb
            valgrind
            clang-tools
            go-task
            gh
          ];
        };
      });

      formatter = forAll (pkgs: pkgs.nixfmt);
    };
}
