# The Linux port's aarch64 cross build (#4660, the macOS port's arm64 step: docs/linux-port.md#arm64): clang and lld of
# the build machine targeting aarch64-linux-gnu. The sysroot is GTASA_AARCH64_SYSROOT's (nix/linux-port-shell.nix's
# --arg arm64 true sets it), or CMake's -DGTASA_AARCH64_SYSROOT=, or none (a distribution's own aarch64 cross
# toolchain, whose clang finds /usr/aarch64-linux-gnu by itself). pkg-config must list only aarch64 libraries
# (PKG_CONFIG_LIBDIR: the nix shell sets it; elsewhere PKG_CONFIG_LIBDIR=/usr/lib/aarch64-linux-gnu/pkgconfig).
#   cmake -S port/linux -B build/linux-arm64 -DCMAKE_TOOLCHAIN_FILE=$PWD/port/linux/cmake/aarch64-linux-gnu.cmake
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(GTASA_PORT_ARCH aarch64 CACHE STRING "The target: i386, x86_64 or aarch64")

set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_C_COMPILER_TARGET aarch64-linux-gnu)
set(CMAKE_CXX_COMPILER_TARGET aarch64-linux-gnu)

if(NOT GTASA_AARCH64_SYSROOT AND DEFINED ENV{GTASA_AARCH64_SYSROOT})
  set(GTASA_AARCH64_SYSROOT "$ENV{GTASA_AARCH64_SYSROOT}")
endif()
set(GTASA_AARCH64_SYSROOT "${GTASA_AARCH64_SYSROOT}" CACHE PATH "The aarch64 sysroot (glibc, gcc's runtime)")
# --sysroot as a flag and not CMAKE_SYSROOT: FindPkgConfig would put CMAKE_SYSROOT in front of the libraries' own
# absolute paths (the nix store's)
if(GTASA_AARCH64_SYSROOT)
  set(GTASA_SYSROOT_FLAG "--sysroot=${GTASA_AARCH64_SYSROOT}")
endif()
set(CMAKE_C_FLAGS_INIT "${GTASA_SYSROOT_FLAG}")
set(CMAKE_CXX_FLAGS_INIT "${GTASA_SYSROOT_FLAG}")
# the dynamic linker named outright: nixpkgs' clang leaves it out (its wrapper adds the store's), and an executable with
# no PT_INTERP doesn't start
set(CMAKE_EXE_LINKER_FLAGS_INIT "${GTASA_SYSROOT_FLAG} -fuse-ld=lld -Wl,--dynamic-linker=/lib/ld-linux-aarch64.so.1")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "${GTASA_SYSROOT_FLAG} -fuse-ld=lld")

# nm and objcopy that read aarch64 objects (the render queue backends' symbol renames needed them until those moved
# into the source): LLVM's (the nix shell's), else a distribution's cross binutils; the build machine's own take only
# its own (#4719)
find_program(CMAKE_NM NAMES llvm-nm aarch64-linux-gnu-nm)
find_program(CMAKE_OBJCOPY NAMES llvm-objcopy aarch64-linux-gnu-objcopy)

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
