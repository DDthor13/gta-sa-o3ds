cmake_minimum_required(VERSION 3.16)
project(gtasa-3ds-texcache CXX)

get_filename_component(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../../.. ABSOLUTE)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

if(WIN32)
  add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
endif()

# Shared with the console build: C++98, exact float rounding
add_library(gtasa_texcache STATIC
  ${ROOT}/port/3ds/texcache/texcache_convert.cpp
  ${ROOT}/port/3ds/texcache/texcache_pack.cpp
  ${ROOT}/port/3ds/texcache/texcache_generate.cpp
  ${ROOT}/port/3ds/texcache/etc1_fast.cpp
  ${ROOT}/port/3ds/texcache/geocache.cpp
  ${ROOT}/thirdparty/rg_etc1/rg_etc1.cpp)
set_property(TARGET gtasa_texcache PROPERTY CXX_STANDARD 98)
if(MSVC)
  target_compile_options(gtasa_texcache PRIVATE /fp:precise)
else()
  target_compile_options(gtasa_texcache PRIVATE -ffp-contract=off)
endif()
target_include_directories(gtasa_texcache PUBLIC ${ROOT}/port/3ds/texcache PRIVATE ${ROOT}/thirdparty/rg_etc1)

find_package(Threads REQUIRED)
add_library(gtasa_texcache_host STATIC texcache_host.cpp texcache_ui.cpp)
set_property(TARGET gtasa_texcache_host PROPERTY CXX_STANDARD 17)
target_include_directories(gtasa_texcache_host PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gtasa_texcache_host PUBLIC gtasa_texcache Threads::Threads)
if(WIN32)
  target_link_libraries(gtasa_texcache_host PUBLIC advapi32)
endif()

add_executable(texcache-convert texcache_main.cpp)
set_property(TARGET texcache-convert PROPERTY CXX_STANDARD 17)
target_link_libraries(texcache-convert PRIVATE gtasa_texcache_host)

# Benchmark comparing ETC1 encoders on PC textures
add_executable(etc1-bench etc1_bench.cpp)
set_property(TARGET etc1-bench PROPERTY CXX_STANDARD 17)
target_include_directories(etc1-bench PRIVATE ${ROOT}/thirdparty/rg_etc1)
target_link_libraries(etc1-bench PRIVATE gtasa_texcache_host)
