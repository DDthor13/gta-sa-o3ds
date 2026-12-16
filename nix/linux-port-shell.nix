# The Linux port's build (port/linux, docs/linux-port.md): an i686 environment, so the compiler, glibc and the
# libraries are all 32-bit and pkg-config finds them. On the nixpkgs devenv.lock pins, as nix/ci-shell.nix; apart from
# devenv.nix, which the matching build uses and which this leaves as it is. The dependencies are the ones the user
# approved for the port (2026-11-30), as system packages, none copied into the tree.
#
#   nix-shell nix/linux-port-shell.nix --run 'cmake -S port/linux -B build/linux && cmake --build build/linux'
#
# Elsewhere, the same packages by their distribution's names are in docs/linux-port.md#dependencies.
#
# --arg withXvfb true adds a virtual X display and the X tools port/linux/tools/xvfb-check.py runs the SDL2 build with
# (Xvfb, xdotool, xwininfo, xprop): for testing only, the game doesn't use them.
#
# --arg x64 true is the x86-64 build instead (#4659, the macOS port's first step: docs/linux-port.md#x86-64): the same
# packages in their 64-bit builds, and CMake configured with -DGTASA_PORT_ARCH=x86_64 in a build folder of its own
#   nix-shell nix/linux-port-shell.nix --arg x64 true --run 'cmake -S port/linux -B build/linux64 -DGTASA_PORT_ARCH=x86_64 && cmake --build build/linux64'
#
# --arg arm64 true is the aarch64 cross build (#4660, Apple Silicon's architecture: docs/linux-port.md#arm64): clang and
# lld of the build machine with --target=aarch64-linux-gnu, on a sysroot of nixpkgs' native aarch64-linux glibc and gcc
# runtime, and the same approved packages in their aarch64-linux builds, all from the binary cache (pkgsCross would
# build them from source); qemu-user (qemu-aarch64) runs the result, as a test tool only
#   nix-shell nix/linux-port-shell.nix --arg arm64 true --run 'cmake -S port/linux -B build/linux-arm64 \
#     -DCMAKE_TOOLCHAIN_FILE=$PWD/port/linux/cmake/aarch64-linux-gnu.cmake && cmake --build build/linux-arm64'
{ pkgs ? import (builtins.fetchTarball {
    url = "https://github.com/cachix/devenv-nixpkgs/archive/760b85220489f69855e6df78a6d1dad5873f8bf6.tar.gz";
    sha256 = "sha256-4AdYH2HoD21mys5lk9NoDcM2Z7iPeEUjxJeGE3Pw278=";
  }) { }, withXvfb ? false, x64 ? false, arm64 ? false }:

let
  # the target's package set: i686 (the default), or the build machine's own x86-64 one
  target = if x64 then pkgs else pkgs.pkgsi686Linux;
  # the approved packages (2026-11-30): the window and input, GLES 2.0 through EGL (phase 2), OpenAL (phase 3), Vorbis
  # for PC's streams, FFmpeg for the movies (phase 5)
  approved = set: with set; [ SDL2 libGL libglvnd mesa openal libogg libvorbis ffmpeg ];
  # the Vulkan renderer's (#4687, the user's OK of 2026-12-01 in #4683): the loader and its headers, and shaderc
  # (glslang's compiler), loaded at run time for a shader the precompiled SPIR-V table lacks (#5663: a build whose
  # shader code changed before tools/vkspirv.py ran; the build itself doesn't need it); mesa (above) has lavapipe, the software Vulkan driver the tests run
  # on (VK_DRIVER_FILES, set below). Not the validation layers (not approved). The aarch64 shell has them too (#4719)
  vulkan = set: with set; [ vulkan-loader vulkan-headers shaderc ];
  # on PATH only, never as build inputs: xorg-server propagates the build machine's (x86-64) libglvnd, whose
  # libGLESv2 the i686 build would then find first (pkg-config, NIX_LDFLAGS) and fail to link ("file in wrong
  # format"; found in #4848)
  xvfbPath = pkgs.lib.optionalString withXvfb ''
    export PATH=${pkgs.lib.makeBinPath [ pkgs.xorg-server pkgs.xdotool pkgs.xwininfo pkgs.xprop ]}:$PATH
  '';

  # aarch64: nixpkgs' native aarch64-linux set, which the binary cache holds, as the target's libraries
  aarch64 = import pkgs.path { system = "aarch64-linux"; };
  # the sysroot clang's Linux driver expects: glibc's headers and libraries and gcc's (crtbegin.o, libgcc, libstdc++ and
  # its headers) in one tree, with /usr pointing at itself
  aarch64Sysroot = pkgs.symlinkJoin {
    name = "gtasa-aarch64-sysroot";
    paths = with aarch64; [ glibc glibc.dev stdenv.cc.cc stdenv.cc.cc.lib ];
    # glibc's linker scripts (libc.so, libm.so) name its libraries by their store paths, which lld looks for inside the
    # sysroot: they name them from the sysroot's root instead
    postBuild = ''
      ln -s . $out/usr
      for f in $out/lib/*.so; do
        if [ -L "$f" ] && grep -q GROUP "$f" 2>/dev/null; then
          sed "s#${aarch64.glibc}##g" "$f" > "$f.script" && rm "$f" && mv "$f.script" "$f"
        fi
      done
    '';
  };
  arm64Shell = pkgs.mkShellNoCC {
    # llvm: llvm-nm and llvm-objcopy, which read aarch64 objects (CMake's CMAKE_NM and CMAKE_OBJCOPY; the render queue
    # backends' symbol prefixes needed them until they moved into the source, #4719)
    nativeBuildInputs = [ pkgs.cmake pkgs.gnumake pkgs.pkg-config pkgs.python3 pkgs.llvmPackages.clang-unwrapped pkgs.lld
                          pkgs.llvmPackages.llvm pkgs.qemu-user ];
    GTASA_AARCH64_SYSROOT = aarch64Sysroot;
    # the libraries' pkg-config folders, and those of what they require (each dev output's propagated inputs), as the
    # only ones pkg-config reads: none of the build machine's
    shellHook = ''
      seen=" "
      walk() {
        for p in "$@"; do
          case "$seen" in *" $p "*) continue;; esac
          seen="$seen$p "
          [ -f "$p/nix-support/propagated-build-inputs" ] && walk $(cat "$p/nix-support/propagated-build-inputs")
        done
      }
      walk ${pkgs.lib.concatMapStringsSep " " (p: "${pkgs.lib.getDev p}") (approved aarch64 ++ vulkan aarch64)}
      PKG_CONFIG_LIBDIR=
      for p in $seen; do
        for d in "$p/lib/pkgconfig" "$p/share/pkgconfig"; do
          [ -d "$d" ] && PKG_CONFIG_LIBDIR="$PKG_CONFIG_LIBDIR''${PKG_CONFIG_LIBDIR:+:}$d"
        done
      done
      export PKG_CONFIG_LIBDIR
      unset PKG_CONFIG_PATH seen
    '' + xvfbPath;
  };
in
if arm64 then arm64Shell else
# clang, as the port's compiler (gcc refuses TaskSeekEntity.h's templates: docs/linux-port.md)
target.mkShell.override { stdenv = target.clangStdenv; } {
  # the tools run on the build machine
  nativeBuildInputs = with pkgs; [ cmake pkg-config python3 ];
  # the target's (i686 or x86-64) libraries
  buildInputs = approved target ++ vulkan target;
  # lavapipe, Mesa's software Vulkan, as the Vulkan renderer's driver in tests (GTASA_PORT_RENDERER=vulkan). On a GPU,
  # the same folder's ICD for it (radeon_icd for RADV): the distribution's own may not load into this exe (#4848;
  # docs/linux-port.md#vulkan)
  shellHook = ''
    export VK_DRIVER_FILES=${target.mesa}/share/vulkan/icd.d/lvp_icd.${if x64 then "x86_64" else "i686"}.json
  '' + xvfbPath;
}
