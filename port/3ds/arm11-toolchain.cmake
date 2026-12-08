cmake_minimum_required(VERSION 3.16)

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR armv6k)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

if(NOT DEFINED ENV{DEVKITARM})
  message(FATAL_ERROR "DEVKITARM must name the devkitARM installation")
endif()
set(CMAKE_C_COMPILER "$ENV{DEVKITARM}/bin/arm-none-eabi-gcc" CACHE FILEPATH "ARM11 C compiler")
set(CMAKE_CXX_COMPILER "$ENV{DEVKITARM}/bin/arm-none-eabi-g++" CACHE FILEPATH "ARM11 C++ compiler")
set(CMAKE_AR "$ENV{DEVKITARM}/bin/arm-none-eabi-ar" CACHE FILEPATH "ARM11 archiver")
set(CMAKE_RANLIB "$ENV{DEVKITARM}/bin/arm-none-eabi-ranlib" CACHE FILEPATH "ARM11 archive indexer")

set(GTASA_ARM11_OPTIONS "-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -mword-relocations" CACHE STRING "ARM11 code generation options")
set(CMAKE_C_FLAGS_INIT "${GTASA_ARM11_OPTIONS}")
set(CMAKE_CXX_FLAGS_INIT "${GTASA_ARM11_OPTIONS}")
set(CMAKE_EXE_LINKER_FLAGS_INIT "-specs=3dsx.specs")
