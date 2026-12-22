cmake_minimum_required(VERSION 3.16)
project(gtasa-3ds-reusable C CXX ASM)

option(GTASA_3DS_DIAGNOSTICS_SCREEN "Show bottom-screen diagnostics in test builds" ON)
option(GTASA_3DS_COUNTERS "Report frame cost counters in test builds" ON)
option(GTASA_3DS_RUN_REPORTS "Write periodic run statistics to the log" ON)
set(GTASA_3DS_TEST_HARNESS_DEFAULT OFF)
if(GTASA_3DS_DIAGNOSTICS_SCREEN OR GTASA_3DS_COUNTERS)
  set(GTASA_3DS_TEST_HARNESS_DEFAULT ON)
endif()
option(GTASA_3DS_TEST_HARNESS "Enable scripted test harness, A/B switches, and benchmarks" ${GTASA_3DS_TEST_HARNESS_DEFAULT})
option(GTASA_3DS_LOCAL_3DSX "Also write a 3DSX without the test harness, for local emulator runs only" OFF)
# The harness, the counters and the screen dump deliver their lines as run reports.
if(NOT GTASA_3DS_RUN_REPORTS AND (GTASA_3DS_TEST_HARNESS OR GTASA_3DS_COUNTERS OR GTASA_3DS_DIAGNOSTICS_SCREEN))
  message(FATAL_ERROR "GTASA_3DS_RUN_REPORTS=OFF requires GTASA_3DS_TEST_HARNESS, GTASA_3DS_COUNTERS and GTASA_3DS_DIAGNOSTICS_SCREEN to be OFF")
endif()
# Requires GTASA_3DS_COUNTERS to be enabled.
option(GTASA_3DS_UPDATE_STAGES "Time the game update per subsystem in test builds" ON)
# Requires GTASA_3DS_UPDATE_STAGES to be enabled.
option(GTASA_3DS_VIS_PARTS "Time render-list decisions in test builds" OFF)
# Requires GTASA_3DS_UPDATE_STAGES to be enabled.
option(GTASA_3DS_COLL_PARTS "Time collision callers and parts in test builds" OFF)
# Requires GTASA_3DS_COLL_PARTS to be enabled.
option(GTASA_3DS_COLL_CHECK "Run the full sphere test the triangle pre-test skips" OFF)
# Requires GTASA_3DS_UPDATE_STAGES to be enabled.
option(GTASA_3DS_PED_ROOT_CHECK "Compare the pedestrian root sync shortcut with the full sync" OFF)
# Requires GTASA_3DS_UPDATE_STAGES to be enabled.
option(GTASA_3DS_COLL_AB "Run the old collision code on odd frames and compare" OFF)
# Requires GTASA_3DS_UPDATE_STAGES to be enabled.
option(GTASA_3DS_UPDATE_PARTS "Time the update stages in finer parts in test builds" OFF)
# Requires GTASA_3DS_COUNTERS and GTASA_3DS_TEST_HARNESS to be enabled.
option(GTASA_3DS_GARAGE_CHECK "Run the full garage test that the reach test skips" OFF)
# Not combined with GTASA_3DS_COLL_CHECK.
option(GTASA_3DS_COLL_SELECT "Pick collision triangles from short lists kept per mover and model" ON)
# Requires GTASA_3DS_UPDATE_STAGES and GTASA_3DS_TEST_HARNESS to be enabled; includes GTASA_3DS_COLL_SELECT.
option(GTASA_3DS_COLL_SELECT_CHECK "Compare the short list's triangles with the full scan's" OFF)
# Requires GTASA_3DS_COUNTERS to be enabled.
option(GTASA_3DS_RENDER_STAGES "Time the render part of the frame per stage in test builds" ON)
# Requires GTASA_3DS_RENDER_STAGES to be enabled.
option(GTASA_3DS_ENTITY_PARTS "Time map model entities in parts in test builds" OFF)
set(GTASA_3DS_TEST_GRANT_MIB 0 CACHE STRING "Test builds: pretend the memory grant is this many MiB; 0 is off")
set(GTASA_3DS_RENDER_DEBUG 0 CACHE STRING "Test builds: world colour debug mode (render_3ds.cpp); 0 is off")

# Optional code generation overrides, both disabled by default:
# - optimization flag is appended after the build type flags so it takes precedence
# - LTO applies across all project units, excluding external libctru and citro3d archives
set(GTASA_3DS_OPT_LEVEL "" CACHE STRING "Test builds: optimisation level such as O3 for every unit; empty keeps the build type's")
option(GTASA_3DS_LTO "Test builds: link-time optimisation of every unit built here" OFF)
set(GTASA_3DS_LTO_JOBS 8 CACHE STRING "Link-time optimisation partitions built at once")
if(GTASA_3DS_OPT_LEVEL)
  add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:-${GTASA_3DS_OPT_LEVEL}>)
endif()
if(GTASA_3DS_LTO)
  add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:-flto=${GTASA_3DS_LTO_JOBS}>)
  # Pass matching optimisation and codegen flags to the LTO linker driver.
  if(GTASA_3DS_OPT_LEVEL)
    add_link_options(-flto=${GTASA_3DS_LTO_JOBS} -${GTASA_3DS_OPT_LEVEL})
  else()
    add_link_options(-flto=${GTASA_3DS_LTO_JOBS} -O2)
  endif()
  add_link_options(-fno-strict-aliasing -fno-math-errno -fno-trapping-math -fno-short-enums
                   -ffp-contract=off -Werror=odr -Werror=lto-type-mismatch)
endif()

get_filename_component(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(GTASA_RW_INCLUDE "${ROOT}/src/RenderWare/include")
include(${ROOT}/port/linux/platform-units.cmake)
list(REMOVE_ITEM GTASA_PLATFORM_UNITS ${GTASA_AUDIO_DEVICE_UNITS} src/Game/Audio/AEUserRadioTrackManager.cpp)

file(GLOB_RECURSE GAME_SOURCES RELATIVE ${ROOT} CONFIGURE_DEPENDS ${ROOT}/src/Game/*.cpp ${ROOT}/src/Game/*.c)
list(REMOVE_ITEM GAME_SOURCES src/Game/win/PadDevices.cpp)
file(GLOB_RECURSE RW_SOURCES RELATIVE ${ROOT} CONFIGURE_DEPENDS ${ROOT}/src/RenderWare/*.c)
foreach(list GAME_SOURCES RW_SOURCES)
  set(kept)
  foreach(source ${${list}})
    list(FIND GTASA_PLATFORM_UNITS ${source} index)
    if(index EQUAL -1)
      list(APPEND kept ${ROOT}/${source})
    endif()
  endforeach()
  set(${list} ${kept})
endforeach()

set(PORT_INCLUDE ${CMAKE_CURRENT_SOURCE_DIR}/include)
set(LINUX_INCLUDE ${ROOT}/port/linux/include)
add_library(gtasa_3ds_flags INTERFACE)
target_compile_definitions(gtasa_3ds_flags INTERFACE PLATFORM_LINUX PLATFORM_3DS NOASM __3DS__)
if(GTASA_3DS_DIAGNOSTICS_SCREEN)
  target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_DIAGNOSTICS_SCREEN=1)
endif()
if(GTASA_3DS_RUN_REPORTS)
  target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_RUN_REPORTS=1)
endif()
if(GTASA_3DS_TEST_HARNESS)
  target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_TEST_HARNESS=1)
endif()
if((GTASA_3DS_COLL_SELECT OR GTASA_3DS_COLL_SELECT_CHECK) AND NOT GTASA_3DS_COLL_CHECK)
  target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_COLL_SELECT=1)
endif()
if(GTASA_3DS_COUNTERS)
  target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_COUNTERS=1)
  if(GTASA_3DS_GARAGE_CHECK AND GTASA_3DS_TEST_HARNESS)
    target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_GARAGE_CHECK=1)
  endif()
  if(GTASA_3DS_UPDATE_STAGES)
    target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_UPDATE_STAGES=1)
    if(GTASA_3DS_COLL_SELECT_CHECK AND GTASA_3DS_TEST_HARNESS AND NOT GTASA_3DS_COLL_CHECK)
      target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_COLL_SELECT_CHECK=1)
    endif()
    if(GTASA_3DS_VIS_PARTS)
      target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_VIS_PARTS=1)
    endif()
    if(GTASA_3DS_PED_ROOT_CHECK)
      target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_PED_ROOT_CHECK=1)
    endif()
    if(GTASA_3DS_COLL_AB)
      target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_COLL_AB=1)
    endif()
    if(GTASA_3DS_COLL_PARTS)
      target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_COLL_PARTS=1)
      if(GTASA_3DS_COLL_CHECK)
        target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_COLL_CHECK=1)
      endif()
    endif()
    if(GTASA_3DS_UPDATE_PARTS)
      target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_UPDATE_PARTS=1)
    endif()
  endif()
  if(GTASA_3DS_RENDER_STAGES)
    target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_RENDER_STAGES=1)
    if(GTASA_3DS_ENTITY_PARTS)
      target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_ENTITY_PARTS=1)
    endif()
  endif()
endif()
if(GTASA_3DS_TEST_GRANT_MIB GREATER 0)
  math(EXPR GTASA_3DS_TEST_GRANT_BYTES "${GTASA_3DS_TEST_GRANT_MIB} * 1048576")
  target_compile_definitions(gtasa_3ds_flags INTERFACE GTASA_3DS_TEST_GRANT_BYTES=${GTASA_3DS_TEST_GRANT_BYTES}u)
endif()
target_compile_options(gtasa_3ds_flags INTERFACE
  -fno-strict-aliasing -fno-math-errno -fno-trapping-math -ffp-contract=off -fno-short-enums
  -fsigned-char -ffunction-sections -fdata-sections -Wno-format-security
  "SHELL:-isystem ${PORT_INCLUDE}" "SHELL:-isystem ${LINUX_INCLUDE}"
  "SHELL:-include ${PORT_INCLUDE}/gtasa_3ds_compat.h"
  $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++98 -fno-exceptions -fno-rtti -Wno-narrowing>
  $<$<COMPILE_LANGUAGE:C>:-std=gnu99>)
target_include_directories(gtasa_3ds_flags INTERFACE ${ROOT}/src)
target_include_directories(gtasa_3ds_flags SYSTEM INTERFACE ${GTASA_RW_INCLUDE}
                           ${ROOT}/thirdparty/libogg-1.3.6/include ${ROOT}/thirdparty/libvorbis-1.3.7/include
                           $ENV{DEVKITPRO}/libctru/include)

function(gtasa_quote_folders)
  foreach(source ${ARGN})
    get_filename_component(folder ${source} DIRECTORY)
    set_property(SOURCE ${source} APPEND PROPERTY COMPILE_OPTIONS "-iquote${folder}")
  endforeach()
endfunction()
gtasa_quote_folders(${GAME_SOURCES} ${RW_SOURCES})

set(GAME_CXX_OPTIONS -funsigned-char -include ${ROOT}/src/Game/precompiled.h)
foreach(source ${GAME_SOURCES})
  if(source MATCHES "\\.cpp$")
    set_property(SOURCE ${source} APPEND PROPERTY COMPILE_OPTIONS ${GAME_CXX_OPTIONS})
  else()
    set_property(SOURCE ${source} APPEND PROPERTY COMPILE_OPTIONS -funsigned-char)
  endif()
endforeach()

add_library(gtasa_game OBJECT ${GAME_SOURCES})
target_link_libraries(gtasa_game PRIVATE gtasa_3ds_flags)
add_library(gtasa_renderware OBJECT ${RW_SOURCES})
target_link_libraries(gtasa_renderware PRIVATE gtasa_3ds_flags)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(THIRDPARTY_OUT ${CMAKE_CURRENT_BINARY_DIR}/thirdparty)
execute_process(COMMAND ${Python3_EXECUTABLE} ${ROOT}/port/linux/tools/thirdparty.py ${THIRDPARTY_OUT}
                RESULT_VARIABLE thirdparty_result)
if(NOT thirdparty_result EQUAL 0)
  message(FATAL_ERROR "thirdparty preparation failed (${thirdparty_result})")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ROOT}/port/linux/tools/thirdparty.py
             ${ROOT}/port/linux/thirdparty/pngrwreal.h)
file(GLOB JPEG_SOURCES ${THIRDPARTY_OUT}/jpeg-6b/j*.c)
list(FILTER JPEG_SOURCES EXCLUDE REGEX "/(jmemansi|jmemdos|jmemmac|jmemname|jmemnobs)\\.c$")
file(GLOB ZLIB_SOURCES ${THIRDPARTY_OUT}/zlib-1.1.3/*.c)
file(GLOB PNG_SOURCES ${THIRDPARTY_OUT}/libpng-1.0.12/png*.c)
set_source_files_properties(${JPEG_SOURCES} PROPERTIES COMPILE_OPTIONS "-funsigned-char")
add_library(gtasa_thirdparty OBJECT ${JPEG_SOURCES} ${ZLIB_SOURCES} ${PNG_SOURCES})
target_link_libraries(gtasa_thirdparty PRIVATE gtasa_3ds_flags)
target_include_directories(gtasa_thirdparty PRIVATE ${THIRDPARTY_OUT}/zlib-1.1.3)
target_compile_definitions(gtasa_thirdparty PRIVATE PNG_USER_MEM_SUPPORTED PNG_NO_STDIO PNG_NO_PROGRESSIVE_READ PNG_NO_WRITE_tIME)
target_compile_options(gtasa_thirdparty PRIVATE -w)
target_include_directories(gtasa_game BEFORE PRIVATE ${THIRDPARTY_OUT}/jpeg-6b)
target_compile_definitions(gtasa_game PRIVATE GTASA_PORT_IJG_JPEGLIB)

set(OGG_DIR ${ROOT}/thirdparty/libogg-1.3.6)
add_library(gtasa_ogg OBJECT ${OGG_DIR}/src/bitwise.c ${OGG_DIR}/src/framing.c)
target_link_libraries(gtasa_ogg PRIVATE gtasa_3ds_flags)

set(VORBIS_DIR ${ROOT}/thirdparty/libvorbis-1.3.7)
set(VORBIS_SOURCES
  ${VORBIS_DIR}/lib/bitrate.c
  ${VORBIS_DIR}/lib/block.c
  ${VORBIS_DIR}/lib/codebook.c
  ${VORBIS_DIR}/lib/envelope.c
  ${VORBIS_DIR}/lib/floor0.c
  ${VORBIS_DIR}/lib/floor1.c
  ${VORBIS_DIR}/lib/info.c
  ${VORBIS_DIR}/lib/lookup.c
  ${VORBIS_DIR}/lib/lpc.c
  ${VORBIS_DIR}/lib/lsp.c
  ${VORBIS_DIR}/lib/mapping0.c
  ${VORBIS_DIR}/lib/mdct.c
  ${VORBIS_DIR}/lib/psy.c
  ${VORBIS_DIR}/lib/registry.c
  ${VORBIS_DIR}/lib/res0.c
  ${VORBIS_DIR}/lib/sharedbook.c
  ${VORBIS_DIR}/lib/smallft.c
  ${VORBIS_DIR}/lib/synthesis.c
  ${VORBIS_DIR}/lib/vorbisfile.c
  ${VORBIS_DIR}/lib/window.c)
add_library(gtasa_vorbis OBJECT ${VORBIS_SOURCES})
target_link_libraries(gtasa_vorbis PRIVATE gtasa_3ds_flags)
target_include_directories(gtasa_vorbis PRIVATE ${VORBIS_DIR}/lib)
target_compile_definitions(gtasa_vorbis PRIVATE HAVE_ALLOCA_H)

add_library(gtasa_mp3 OBJECT source/dr_mp3_impl.c)
target_link_libraries(gtasa_mp3 PRIVATE gtasa_3ds_flags)
target_include_directories(gtasa_mp3 PRIVATE ${ROOT}/thirdparty/dr_mp3)

# Unified shader binary entries:
# - 0: Im2D, 1: world, 2: kept grass, 3: world_apart, 4: world_short, 5: per-fragment ped lighting
set(SHADER_SOURCES
  ${CMAKE_CURRENT_SOURCE_DIR}/shaders/im2d.v.pica
  ${CMAKE_CURRENT_SOURCE_DIR}/shaders/world.v.pica
  ${CMAKE_CURRENT_SOURCE_DIR}/shaders/grass.v.pica
  ${CMAKE_CURRENT_SOURCE_DIR}/shaders/world_apart.v.pica
  ${CMAKE_CURRENT_SOURCE_DIR}/shaders/world_short.v.pica
  ${CMAKE_CURRENT_SOURCE_DIR}/shaders/ped.v.pica)
set(SHADER_SHBIN ${CMAKE_CURRENT_BINARY_DIR}/shaders.shbin)
set(SHADER_ASM ${CMAKE_CURRENT_BINARY_DIR}/shaders_shbin.s)
set(SHADER_HEADER ${CMAKE_CURRENT_BINARY_DIR}/shaders_shbin.h)
add_custom_command(
  OUTPUT ${SHADER_SHBIN} ${SHADER_ASM} ${SHADER_HEADER}
  COMMAND $ENV{DEVKITPRO}/tools/bin/picasso -o ${SHADER_SHBIN} ${SHADER_SOURCES}
  COMMAND /bin/sh -c "\"$ENV{DEVKITPRO}/tools/bin/bin2s\" -a 4 -H \"${SHADER_HEADER}\" \"${SHADER_SHBIN}\" > \"${SHADER_ASM}\""
  DEPENDS ${SHADER_SOURCES}
  VERBATIM)
add_library(gtasa_3ds_shaders OBJECT ${SHADER_ASM})
set_target_properties(gtasa_3ds_shaders PROPERTIES LINKER_LANGUAGE C)

# Dedicated GPU skinning shader binary:
# - entry 0: vertex-lit and unlit/shadow skinning; entry 1: per-fragment ped lighting
set(SKIN_SHADER_SOURCES
  ${CMAKE_CURRENT_SOURCE_DIR}/shaders/skin_world.v.pica
  ${CMAKE_CURRENT_SOURCE_DIR}/shaders/skin_ped.v.pica)
set(SKIN_SHADER_SHBIN ${CMAKE_CURRENT_BINARY_DIR}/skin_shaders.shbin)
set(SKIN_SHADER_ASM ${CMAKE_CURRENT_BINARY_DIR}/skin_shaders_shbin.s)
set(SKIN_SHADER_HEADER ${CMAKE_CURRENT_BINARY_DIR}/skin_shaders_shbin.h)
add_custom_command(
  OUTPUT ${SKIN_SHADER_SHBIN} ${SKIN_SHADER_ASM} ${SKIN_SHADER_HEADER}
  COMMAND $ENV{DEVKITPRO}/tools/bin/picasso -o ${SKIN_SHADER_SHBIN} ${SKIN_SHADER_SOURCES}
  COMMAND /bin/sh -c "\"$ENV{DEVKITPRO}/tools/bin/bin2s\" -a 4 -H \"${SKIN_SHADER_HEADER}\" \"${SKIN_SHADER_SHBIN}\" > \"${SKIN_SHADER_ASM}\""
  DEPENDS ${SKIN_SHADER_SOURCES}
  VERBATIM)
add_library(gtasa_3ds_skin_shaders OBJECT ${SKIN_SHADER_ASM})
set_target_properties(gtasa_3ds_skin_shaders PROPERTIES LINKER_LANGUAGE C)

# Embed bundled OpenDSP firmware via bin2s for consoles without dspfirm.cdc.
set(OPENDSP_CDC ${ROOT}/thirdparty/opendsp/opendsp.cdc)
set(OPENDSP_ASM ${CMAKE_CURRENT_BINARY_DIR}/opendsp_cdc.s)
set(OPENDSP_HEADER ${CMAKE_CURRENT_BINARY_DIR}/opendsp_cdc.h)
add_custom_command(
  OUTPUT ${OPENDSP_ASM} ${OPENDSP_HEADER}
  COMMAND /bin/sh -c "\"$ENV{DEVKITPRO}/tools/bin/bin2s\" -a 4 -H \"${OPENDSP_HEADER}\" \"${OPENDSP_CDC}\" > \"${OPENDSP_ASM}\""
  DEPENDS ${OPENDSP_CDC}
  VERBATIM)
add_library(gtasa_3ds_opendsp OBJECT ${OPENDSP_ASM})
set_target_properties(gtasa_3ds_opendsp PROPERTIES LINKER_LANGUAGE C)

add_library(gtasa_3ds_startup OBJECT source/main_stack.S)
target_include_directories(gtasa_3ds_startup PRIVATE $ENV{DEVKITPRO}/libctru/include)
set_target_properties(gtasa_3ds_startup PROPERTIES LINKER_LANGUAGE C)

set(LINUX_PORT ${ROOT}/port/linux)
set(PLATFORM_GAME_SOURCES
  source/osw_3ds.cpp
  source/input_3ds.cpp
  source/control_map_3ds.cpp
  source/paths_3ds.cpp
  source/win32_3ds.cpp
  source/persistence_3ds.cpp
  source/text_3ds.cpp
  source/cdstream_3ds.cpp
  source/audio_3ds.cpp
  source/audio_reverb_3ds.cpp
  source/diagnostics_3ds.cpp
  source/diagnostics_screen_3ds.cpp
  source/memory_3ds.cpp
  source/heap_split_3ds.cpp
  source/heap_grant_3ds.cpp
  source/heap_rescue_3ds.cpp
  source/exit_3ds.cpp
  source/render_3ds.cpp
  source/render_far_3ds.cpp
  source/render_textures_3ds.cpp
  source/radar_tiles_3ds.cpp
  source/render_post_3ds.cpp
  source/render_rw_device_3ds.cpp
  source/pipeline_3ds.cpp
  source/vehicle_panel_batch_3ds.cpp
  source/geocache_build_3ds.cpp
  source/pipes_3ds.cpp
  source/skin_3ds.cpp
  source/skin_queue_3ds.cpp
  source/grass_3ds.cpp
  source/texcache_reader_3ds.cpp
  source/texcache_generate_3ds.cpp
  source/progress_screen_3ds.cpp
  source/bottom_ui_3ds.cpp
  source/crosshair_3ds.cpp
  source/frontend_3ds.cpp
  source/pool_ui_3ds.cpp
  source/vehicle_pipe_3ds.cpp
  source/matfx_3ds.cpp
  source/car_pipe_3ds.cpp
  ${LINUX_PORT}/platform/aliases.cpp
  ${LINUX_PORT}/platform/settings.cpp
  source/usertracks_mp3_3ds.cpp)
if(GTASA_3DS_TEST_HARNESS)
  list(APPEND PLATFORM_GAME_SOURCES
    source/test_harness_3ds.cpp
    source/input_script_3ds.cpp)
endif()
# Shared with the host converter, built as plain C++98 without game compatibility headers.
add_library(gtasa_texcache OBJECT
  ${CMAKE_CURRENT_SOURCE_DIR}/texcache/texcache_convert.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/texcache/texcache_pack.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/texcache/texcache_generate.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/texcache/etc1_fast.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/texcache/geocache.cpp
  ${ROOT}/thirdparty/rg_etc1/rg_etc1.cpp)
target_compile_options(gtasa_texcache PRIVATE -std=gnu++98 -fno-exceptions -fno-rtti -fno-math-errno
  -fno-trapping-math -ffp-contract=off -fno-short-enums -ffunction-sections -fdata-sections)
target_include_directories(gtasa_texcache PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/texcache ${ROOT}/thirdparty/rg_etc1)

set(PLATFORM_OPTIONAL_SOURCES)
if(GTASA_3DS_COUNTERS)
  list(APPEND PLATFORM_OPTIONAL_SOURCES source/counters_3ds.cpp source/coll_split_3ds.cpp
       source/frame_split_3ds.cpp)
endif()
if(GTASA_3DS_TEST_HARNESS)
  list(APPEND PLATFORM_OPTIONAL_SOURCES source/etc1_bench_3ds.cpp source/shot_writer_3ds.cpp
    source/sound_dump_3ds.cpp)
endif()

add_library(gtasa_platform OBJECT
  ${PLATFORM_GAME_SOURCES}
  ${PLATFORM_OPTIONAL_SOURCES}
  source/early_screen_3ds.cpp
  source/bottom_pickers_3ds.cpp
  source/bottom_ui_state_3ds.cpp
  source/touch_sticks_3ds.cpp
  source/pool_touch_3ds.cpp
  source/cheat_keyboard_3ds.cpp
  source/audio_stats_3ds.cpp
  source/updater_core_3ds.cpp
  source/updater_3ds.cpp
  source/updater_net_3ds.c
  source/gpu_release_3ds.cpp
  source/gamma_3ds.cpp
  source/gyro_3ds.cpp
  source/suspend_3ds.cpp
  source/stream_failure_3ds.cpp
  source/coll_lines_3ds.cpp
  source/threads_3ds.cpp
  source/draw_distance_3ds.cpp
  source/vehicle_lod_3ds.cpp
  source/grass_reach_3ds.cpp
  source/pixel_font_3ds.cpp
  source/radar_upscale_3ds.cpp
  source/radar_roads_3ds.cpp
  source/view_aspect_3ds.cpp
  source/vfx_settings_3ds.cpp
  source/fx_fill_3ds.cpp
  source/repeatable_3ds.cpp
  source/colcache_3ds.cpp
  source/playercache_3ds.cpp
  source/geocache_3ds.cpp
  source/startup_3ds.cpp
  source/fs_objects_3ds.cpp
  source/lookup_3ds.cpp
  source/ctru_abi_3ds.c
  ${LINUX_PORT}/platform/crt.c
  ${LINUX_PORT}/stubs/movie_null.cpp
  ${LINUX_PORT}/stubs/render_null.cpp)
target_link_libraries(gtasa_platform PRIVATE gtasa_3ds_flags)
target_include_directories(gtasa_platform PRIVATE ${ROOT}/src/Game ${ROOT}/src/RenderWare ${LINUX_PORT}
                           ${CMAKE_CURRENT_BINARY_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/texcache
                           ${ROOT}/thirdparty/rg_etc1 ${ROOT}/thirdparty/dr_mp3)
add_dependencies(gtasa_platform gtasa_3ds_shaders gtasa_3ds_skin_shaders gtasa_3ds_opendsp)
# Custom title artwork options stamp custom branding into the build metadata header.
set(GTASA_GAME_DATA_DIR "" CACHE PATH "PC 1.0 game data folder for custom CIA icon, banner, and audio extraction")
set(GTASA_TITLE_ART_DIR "" CACHE PATH "Folder with the builder's own icon.png, banner.png and banner.wav")
set(GTASA_CIA_ICON_FILE "" CACHE FILEPATH "Custom icon PNG override for CIA packaging")
set(GTASA_CIA_BANNER_FILE "" CACHE FILEPATH "Custom banner PNG override for CIA packaging")
set(GTASA_CIA_AUDIO_FILE "" CACHE FILEPATH "Custom banner WAV override for CIA packaging")
set(GTASA_3DS_CUSTOM_BRANDING_VAL 0)
if(NOT "${GTASA_GAME_DATA_DIR}" STREQUAL ""
   OR NOT "${GTASA_TITLE_ART_DIR}" STREQUAL ""
   OR NOT "${GTASA_CIA_ICON_FILE}" STREQUAL ""
   OR NOT "${GTASA_CIA_BANNER_FILE}" STREQUAL ""
   OR NOT "${GTASA_CIA_AUDIO_FILE}" STREQUAL "")
  set(GTASA_3DS_CUSTOM_BRANDING_VAL 1)
endif()
add_custom_target(gtasa_3ds_build_id
  COMMAND ${CMAKE_COMMAND} -DROOT=${ROOT} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/build_id_3ds.h
          -DGTASA_3DS_CUSTOM_BRANDING=${GTASA_3DS_CUSTOM_BRANDING_VAL}
          -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/build-id.cmake
  BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/build_id_3ds.h
  VERBATIM)
add_dependencies(gtasa_platform gtasa_3ds_build_id)
set_property(SOURCE ${PLATFORM_GAME_SOURCES} APPEND PROPERTY COMPILE_OPTIONS ${GAME_CXX_OPTIONS})
# libctru's enum sizes for its struct layouts; keep outside LTO across the enum ABI boundary.
set_property(SOURCE source/ctru_abi_3ds.c APPEND PROPERTY COMPILE_OPTIONS -fshort-enums -fno-lto)
# Match Mbed TLS portlib short-enum ABI and keep outside LTO across the enum boundary.
set_property(SOURCE source/updater_net_3ds.c APPEND PROPERTY COMPILE_OPTIONS -fshort-enums -fno-lto
             -isystem $ENV{DEVKITPRO}/portlibs/3ds/include)
if(GTASA_3DS_RENDER_DEBUG GREATER 0)
  set_property(SOURCE source/render_3ds.cpp source/render_far_3ds.cpp source/render_textures_3ds.cpp
               source/render_post_3ds.cpp source/render_rw_device_3ds.cpp
               APPEND PROPERTY COMPILE_DEFINITIONS
               GTASA_3DS_RENDER_DEBUG=${GTASA_3DS_RENDER_DEBUG})
endif()

# Verify libctru bit-fields lay out identically under both short and 32-bit enum views:
# - compiles the probe both ways and compares emitted bytes on every build
separate_arguments(GTASA_ABI_ARM_OPTIONS UNIX_COMMAND "${GTASA_ARM11_OPTIONS}")
set(GTASA_ABI_PROBE ${CMAKE_CURRENT_SOURCE_DIR}/source/ctru_abi_probe_3ds.c)
set(GTASA_ABI_COMPILE ${CMAKE_C_COMPILER} ${GTASA_ABI_ARM_OPTIONS} -std=gnu99 -fsigned-char -D__3DS__
                      -I$ENV{DEVKITPRO}/libctru/include)
add_custom_target(gtasa_3ds_abi_check ALL
  COMMAND ${GTASA_ABI_COMPILE} -fshort-enums -c ${GTASA_ABI_PROBE} -o ctru_abi_probe_lib.o
  COMMAND ${GTASA_ABI_COMPILE} -fno-short-enums -c ${GTASA_ABI_PROBE} -o ctru_abi_probe_port.o
  COMMAND ${CMAKE_OBJCOPY} -O binary -j .abiprobe ctru_abi_probe_lib.o ctru_abi_probe_lib.bin
  COMMAND ${CMAKE_OBJCOPY} -O binary -j .abiprobe ctru_abi_probe_port.o ctru_abi_probe_port.bin
  COMMAND ${CMAKE_COMMAND} -E compare_files ctru_abi_probe_lib.bin ctru_abi_probe_port.bin
  WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
  COMMENT "Comparing libctru bit-field layout under both enum sizes"
  VERBATIM)

add_executable(gtasa-3ds-link
  $<TARGET_OBJECTS:gtasa_game>
  $<TARGET_OBJECTS:gtasa_renderware>
  $<TARGET_OBJECTS:gtasa_thirdparty>
  $<TARGET_OBJECTS:gtasa_ogg>
  $<TARGET_OBJECTS:gtasa_vorbis>
  $<TARGET_OBJECTS:gtasa_mp3>
  $<TARGET_OBJECTS:gtasa_platform>
  $<TARGET_OBJECTS:gtasa_texcache>
  $<TARGET_OBJECTS:gtasa_3ds_shaders>
  $<TARGET_OBJECTS:gtasa_3ds_skin_shaders>
  $<TARGET_OBJECTS:gtasa_3ds_opendsp>
  $<TARGET_OBJECTS:gtasa_3ds_startup>)
set_target_properties(gtasa-3ds-link PROPERTIES LINKER_LANGUAGE CXX SUFFIX ".elf")
add_dependencies(gtasa-3ds-link gtasa_3ds_abi_check)
# Wrap allocator functions and newlib _free_r to track wrapped heap allocations safely.
target_link_options(gtasa-3ds-link PRIVATE -Wl,--no-undefined -Wl,--gc-sections -Wl,--no-enum-size-warning
  -Wl,-Map,gtasa-3ds-link.map
  -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc -Wl,--wrap=free -Wl,--wrap=memalign
  -Wl,--wrap=_free_r
  -Wl,--wrap=GX_ProcessCommandList)
# Wrap libctru SDMC filesystem calls to measure card I/O during startup.
if(GTASA_3DS_COUNTERS)
  target_link_options(gtasa-3ds-link PRIVATE
    -Wl,--wrap=FSFILE_Read -Wl,--wrap=FSFILE_Write -Wl,--wrap=FSUSER_OpenFile -Wl,--wrap=FSFILE_Close
    -Wl,--wrap=FSFILE_GetSize -Wl,--wrap=FSUSER_OpenDirectory -Wl,--wrap=FSDIR_Read -Wl,--wrap=FSDIR_Close)
endif()
target_link_directories(gtasa-3ds-link PRIVATE $ENV{DEVKITPRO}/libctru/lib $ENV{DEVKITPRO}/portlibs/3ds/lib)
target_link_libraries(gtasa-3ds-link PRIVATE mbedtls mbedx509 mbedcrypto citro3d ctru m)
# Resolve title icon, banner, and audio: file overrides > art folder > game data > stock.
if(NOT "${GTASA_GAME_DATA_DIR}" STREQUAL "" AND NOT IS_DIRECTORY "${GTASA_GAME_DATA_DIR}")
  message(FATAL_ERROR "GTASA_GAME_DATA_DIR does not exist: ${GTASA_GAME_DATA_DIR}")
endif()
if(NOT "${GTASA_TITLE_ART_DIR}" STREQUAL "" AND NOT IS_DIRECTORY "${GTASA_TITLE_ART_DIR}")
  message(FATAL_ERROR "GTASA_TITLE_ART_DIR does not exist: ${GTASA_TITLE_ART_DIR}")
endif()
if(NOT "${GTASA_CIA_ICON_FILE}" STREQUAL "" AND NOT EXISTS "${GTASA_CIA_ICON_FILE}")
  message(FATAL_ERROR "GTASA_CIA_ICON_FILE does not exist: ${GTASA_CIA_ICON_FILE}")
endif()
if(NOT "${GTASA_CIA_BANNER_FILE}" STREQUAL "" AND NOT EXISTS "${GTASA_CIA_BANNER_FILE}")
  message(FATAL_ERROR "GTASA_CIA_BANNER_FILE does not exist: ${GTASA_CIA_BANNER_FILE}")
endif()
if(NOT "${GTASA_CIA_AUDIO_FILE}" STREQUAL "" AND NOT EXISTS "${GTASA_CIA_AUDIO_FILE}")
  message(FATAL_ERROR "GTASA_CIA_AUDIO_FILE does not exist: ${GTASA_CIA_AUDIO_FILE}")
endif()

set(GTASA_GAME_ART_OUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/game-art)
set(GTASA_EXTRACT_TARGETS "")
set(GTASA_EXTRACT_OUTPUTS "")
set(GTASA_EXTRACT_ARGS "")
set(GTASA_EXTRACT_DEPENDS "")
set(GTASA_EXTRACT_ICON OFF)
set(GTASA_EXTRACT_BANNER_OR_AUDIO OFF)

set(GTASA_CIA_ICON ${CMAKE_CURRENT_SOURCE_DIR}/packaging/icon.png)
if(NOT "${GTASA_CIA_ICON_FILE}" STREQUAL "")
  list(APPEND GTASA_EXTRACT_TARGETS icon)
  list(APPEND GTASA_EXTRACT_OUTPUTS ${GTASA_GAME_ART_OUT_DIR}/icon.png)
  list(APPEND GTASA_EXTRACT_ARGS --icon-override "${GTASA_CIA_ICON_FILE}")
  list(APPEND GTASA_EXTRACT_DEPENDS "${GTASA_CIA_ICON_FILE}")
  set(GTASA_CIA_ICON ${GTASA_GAME_ART_OUT_DIR}/icon.png)
  set(GTASA_EXTRACT_ICON ON)
  message(STATUS "Title icon from GTASA_CIA_ICON_FILE")
elseif(NOT "${GTASA_TITLE_ART_DIR}" STREQUAL "" AND EXISTS "${GTASA_TITLE_ART_DIR}/icon.png")
  set(GTASA_CIA_ICON ${GTASA_TITLE_ART_DIR}/icon.png)
  message(STATUS "Title icon from GTASA_TITLE_ART_DIR")
elseif(NOT "${GTASA_GAME_DATA_DIR}" STREQUAL "")
  list(APPEND GTASA_EXTRACT_TARGETS icon)
  list(APPEND GTASA_EXTRACT_OUTPUTS ${GTASA_GAME_ART_OUT_DIR}/icon.png)
  set(GTASA_CIA_ICON ${GTASA_GAME_ART_OUT_DIR}/icon.png)
  set(GTASA_EXTRACT_ICON ON)
  message(STATUS "Title icon from GTASA_GAME_DATA_DIR")
endif()

set(GTASA_BANNER_CUSTOM OFF)
set(GTASA_BANNER_IMAGE ${CMAKE_CURRENT_SOURCE_DIR}/packaging/banner.png)
if(NOT "${GTASA_CIA_BANNER_FILE}" STREQUAL "")
  list(APPEND GTASA_EXTRACT_TARGETS banner)
  list(APPEND GTASA_EXTRACT_OUTPUTS ${GTASA_GAME_ART_OUT_DIR}/banner.png)
  list(APPEND GTASA_EXTRACT_ARGS --banner-override "${GTASA_CIA_BANNER_FILE}")
  list(APPEND GTASA_EXTRACT_DEPENDS "${GTASA_CIA_BANNER_FILE}")
  set(GTASA_BANNER_IMAGE ${GTASA_GAME_ART_OUT_DIR}/banner.png)
  set(GTASA_BANNER_CUSTOM ON)
  set(GTASA_EXTRACT_BANNER_OR_AUDIO ON)
  message(STATUS "Title banner image from GTASA_CIA_BANNER_FILE")
elseif(NOT "${GTASA_TITLE_ART_DIR}" STREQUAL "" AND EXISTS "${GTASA_TITLE_ART_DIR}/banner.png")
  set(GTASA_BANNER_IMAGE ${GTASA_TITLE_ART_DIR}/banner.png)
  set(GTASA_BANNER_CUSTOM ON)
  message(STATUS "Title banner image from GTASA_TITLE_ART_DIR")
elseif(NOT "${GTASA_GAME_DATA_DIR}" STREQUAL "")
  list(APPEND GTASA_EXTRACT_TARGETS banner)
  list(APPEND GTASA_EXTRACT_OUTPUTS ${GTASA_GAME_ART_OUT_DIR}/banner.png)
  set(GTASA_BANNER_IMAGE ${GTASA_GAME_ART_OUT_DIR}/banner.png)
  set(GTASA_BANNER_CUSTOM ON)
  set(GTASA_EXTRACT_BANNER_OR_AUDIO ON)
  message(STATUS "Title banner image from GTASA_GAME_DATA_DIR")
endif()

set(GTASA_BANNER_SOUND ${CMAKE_CURRENT_SOURCE_DIR}/packaging/banner.wav)
if(NOT "${GTASA_CIA_AUDIO_FILE}" STREQUAL "")
  list(APPEND GTASA_EXTRACT_TARGETS audio)
  list(APPEND GTASA_EXTRACT_OUTPUTS ${GTASA_GAME_ART_OUT_DIR}/banner.wav)
  list(APPEND GTASA_EXTRACT_ARGS --audio-override "${GTASA_CIA_AUDIO_FILE}")
  list(APPEND GTASA_EXTRACT_DEPENDS "${GTASA_CIA_AUDIO_FILE}")
  set(GTASA_BANNER_SOUND ${GTASA_GAME_ART_OUT_DIR}/banner.wav)
  set(GTASA_BANNER_CUSTOM ON)
  set(GTASA_EXTRACT_BANNER_OR_AUDIO ON)
  message(STATUS "Title banner audio from GTASA_CIA_AUDIO_FILE")
elseif(NOT "${GTASA_TITLE_ART_DIR}" STREQUAL "" AND EXISTS "${GTASA_TITLE_ART_DIR}/banner.wav")
  set(GTASA_BANNER_SOUND ${GTASA_TITLE_ART_DIR}/banner.wav)
  set(GTASA_BANNER_CUSTOM ON)
  message(STATUS "Title banner audio from GTASA_TITLE_ART_DIR")
elseif(NOT "${GTASA_GAME_DATA_DIR}" STREQUAL "")
  list(APPEND GTASA_EXTRACT_TARGETS audio)
  list(APPEND GTASA_EXTRACT_OUTPUTS ${GTASA_GAME_ART_OUT_DIR}/banner.wav)
  set(GTASA_BANNER_SOUND ${GTASA_GAME_ART_OUT_DIR}/banner.wav)
  set(GTASA_BANNER_CUSTOM ON)
  set(GTASA_EXTRACT_BANNER_OR_AUDIO ON)
  message(STATUS "Title banner audio from GTASA_GAME_DATA_DIR")
endif()

if(GTASA_EXTRACT_TARGETS)
  # Track active art options in a stamp file so option changes re-run extraction.
  set(GTASA_GAME_ART_STAMP ${CMAKE_CURRENT_BINARY_DIR}/game-art-config.stamp)
  set(GTASA_GAME_ART_STAMP_CONTENT
      "game_dir=${GTASA_GAME_DATA_DIR}\ntitle_art_dir=${GTASA_TITLE_ART_DIR}\nicon=${GTASA_CIA_ICON_FILE}\nbanner=${GTASA_CIA_BANNER_FILE}\naudio=${GTASA_CIA_AUDIO_FILE}\ntargets=${GTASA_EXTRACT_TARGETS}\n")
  set(GTASA_GAME_ART_STAMP_OLD "")
  if(EXISTS "${GTASA_GAME_ART_STAMP}")
    file(READ "${GTASA_GAME_ART_STAMP}" GTASA_GAME_ART_STAMP_OLD)
  endif()
  if(NOT "${GTASA_GAME_ART_STAMP_OLD}" STREQUAL "${GTASA_GAME_ART_STAMP_CONTENT}")
    file(WRITE "${GTASA_GAME_ART_STAMP}" "${GTASA_GAME_ART_STAMP_CONTENT}")
  endif()
  string(JOIN "," GTASA_EXTRACT_ONLY ${GTASA_EXTRACT_TARGETS})
  if(NOT "${GTASA_GAME_DATA_DIR}" STREQUAL "")
    list(APPEND GTASA_EXTRACT_ARGS --game-dir "${GTASA_GAME_DATA_DIR}")
  endif()
  add_custom_command(OUTPUT ${GTASA_EXTRACT_OUTPUTS}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/extract-game-art.py
      --out-dir ${GTASA_GAME_ART_OUT_DIR}
      --only ${GTASA_EXTRACT_ONLY}
      ${GTASA_EXTRACT_ARGS}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/extract-game-art.py
      ${CMAKE_CURRENT_SOURCE_DIR}/tools/title-art.py
      ${GTASA_EXTRACT_DEPENDS}
      ${GTASA_GAME_ART_STAMP}
    COMMENT "Extracting 3DS title artwork and banner audio"
    VERBATIM)
  add_custom_target(gtasa_3ds_game_art DEPENDS ${GTASA_EXTRACT_OUTPUTS})
endif()

find_program(GTASA_SMDHTOOL_EXECUTABLE NAMES smdhtool HINTS $ENV{DEVKITPRO}/tools/bin)
if(GTASA_SMDHTOOL_EXECUTABLE)
  add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gtasa-3ds-link.smdh
    COMMAND ${GTASA_SMDHTOOL_EXECUTABLE} --create "GTA San Andreas" "GTA San Andreas for New Nintendo 3DS"
      "Community port" ${GTASA_CIA_ICON} ${CMAKE_CURRENT_BINARY_DIR}/gtasa-3ds-link.smdh
    DEPENDS ${GTASA_CIA_ICON}
    VERBATIM)
  add_custom_target(gtasa_3ds_smdh DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/gtasa-3ds-link.smdh)
  if(GTASA_EXTRACT_ICON)
    add_dependencies(gtasa_3ds_smdh gtasa_3ds_game_art)
  endif()
  add_dependencies(gtasa-3ds-link gtasa_3ds_smdh)
endif()
if(GTASA_3DS_TEST_HARNESS OR GTASA_3DS_LOCAL_3DSX)
  # The 3DSX serves local emulator runs; published packages contain only the CIA.
  if(GTASA_SMDHTOOL_EXECUTABLE)
    add_custom_command(TARGET gtasa-3ds-link POST_BUILD
      COMMAND $ENV{DEVKITPRO}/tools/bin/3dsxtool $<TARGET_FILE:gtasa-3ds-link> ${CMAKE_CURRENT_BINARY_DIR}/gtasa-3ds-link.3dsx
        --smdh=${CMAKE_CURRENT_BINARY_DIR}/gtasa-3ds-link.smdh
      VERBATIM)
  else()
    add_custom_command(TARGET gtasa-3ds-link POST_BUILD
      COMMAND $ENV{DEVKITPRO}/tools/bin/3dsxtool $<TARGET_FILE:gtasa-3ds-link> ${CMAKE_CURRENT_BINARY_DIR}/gtasa-3ds-link.3dsx
      VERBATIM)
  endif()
endif()

set(GTASA_CIA_RSF ${CMAKE_CURRENT_SOURCE_DIR}/packaging/container.rsf)
# Title banner defaults to packaging/banner.bnr unless banner art or audio is customized.
set(GTASA_CIA_BANNER ${CMAKE_CURRENT_SOURCE_DIR}/packaging/banner.bnr)
if(GTASA_BANNER_CUSTOM)
  set(GTASA_CIA_BANNER ${CMAKE_CURRENT_BINARY_DIR}/gtasa-3ds-link.bnr)
  add_custom_command(OUTPUT ${GTASA_CIA_BANNER}
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/banner_3d.py
      --image ${GTASA_BANNER_IMAGE}
      --audio ${GTASA_BANNER_SOUND}
      --out ${GTASA_CIA_BANNER}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/banner_3d.py
      ${GTASA_BANNER_IMAGE}
      ${GTASA_BANNER_SOUND}
    COMMENT "Building 3D rotating 3DS title banner"
    VERBATIM)
  add_custom_target(gtasa_3ds_banner DEPENDS ${GTASA_CIA_BANNER})
  if(GTASA_EXTRACT_BANNER_OR_AUDIO)
    add_dependencies(gtasa_3ds_banner gtasa_3ds_game_art)
  endif()
endif()
# Title ids avoid the reference ports (0x2F60-0x2F62, 0xF5A35, 0xF5A37).
set(GTASA_CIA_UNIQUE_ID 0xF8A5A)
set_property(SOURCE source/osw_3ds.cpp APPEND PROPERTY COMPILE_DEFINITIONS
             GTASA_3DS_CIA_UNIQUE_ID=${GTASA_CIA_UNIQUE_ID})
set(GTASA_CIA_PRODUCT_CODE CTR-P-SA3D)
# Derive monotonic CIA TMD version above legacy 2.0.0 from port/3ds/VERSION.
set(GTASA_VERSION_FILE ${CMAKE_CURRENT_SOURCE_DIR}/VERSION)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${GTASA_VERSION_FILE})
file(READ ${GTASA_VERSION_FILE} GTASA_VERSION_RAW)
string(STRIP "${GTASA_VERSION_RAW}" GTASA_VERSION_STR)
if(NOT GTASA_VERSION_STR MATCHES "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)([-+].*)?$")
  message(FATAL_ERROR "port/3ds/VERSION must be SemVer MAJOR.MINOR.PATCH, got '${GTASA_VERSION_STR}'")
endif()
set(GTASA_SEMVER_MAJOR ${CMAKE_MATCH_1})
set(GTASA_SEMVER_MINOR ${CMAKE_MATCH_2})
set(GTASA_SEMVER_PATCH ${CMAKE_MATCH_3})
# Map SemVer major/minor into CIA TMD major (leaving minor=0 because makerom v0.19.0 drops minor).
math(EXPR GTASA_CIA_MAJOR "2 + (${GTASA_SEMVER_MAJOR} * 10) + ${GTASA_SEMVER_MINOR}")
set(GTASA_CIA_MINOR 0)
set(GTASA_CIA_VERSION_MICRO "" CACHE STRING "Optional CIA TMD micro version override (0..15) for local icon-cache refreshes")
if(NOT "${GTASA_CIA_VERSION_MICRO}" STREQUAL "")
  if(NOT GTASA_CIA_VERSION_MICRO MATCHES "^(0|[1-9][0-9]*)$")
    message(FATAL_ERROR "GTASA_CIA_VERSION_MICRO must be an integer in 0..15, got '${GTASA_CIA_VERSION_MICRO}'")
  endif()
  set(GTASA_CIA_MICRO ${GTASA_CIA_VERSION_MICRO})
else()
  set(GTASA_CIA_MICRO ${GTASA_SEMVER_PATCH})
endif()
if(GTASA_CIA_MAJOR LESS 0 OR GTASA_CIA_MAJOR GREATER 63)
  message(FATAL_ERROR "CIA TMD major version ${GTASA_CIA_MAJOR} is outside 0..63")
endif()
if(GTASA_CIA_MINOR LESS 0 OR GTASA_CIA_MINOR GREATER 63)
  message(FATAL_ERROR "CIA TMD minor version ${GTASA_CIA_MINOR} is outside 0..63")
endif()
if(GTASA_CIA_MICRO LESS 0 OR GTASA_CIA_MICRO GREATER 15)
  message(FATAL_ERROR "CIA TMD micro version ${GTASA_CIA_MICRO} is outside 0..15")
endif()
math(EXPR GTASA_CIA_VERSION_U16 "(${GTASA_CIA_MAJOR} * 1024) + (${GTASA_CIA_MINOR} * 16) + ${GTASA_CIA_MICRO}")
find_program(GTASA_MAKEROM_EXECUTABLE NAMES makerom HINTS $ENV{DEVKITPRO}/tools/bin)
if(GTASA_MAKEROM_EXECUTABLE AND GTASA_SMDHTOOL_EXECUTABLE)
  add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/gtasa-3ds-link.cia
    COMMAND ${GTASA_MAKEROM_EXECUTABLE} -f cia
      -o ${CMAKE_CURRENT_BINARY_DIR}/gtasa-3ds-link.cia
      -rsf ${GTASA_CIA_RSF} -target t -elf $<TARGET_FILE:gtasa-3ds-link>
      -icon ${CMAKE_CURRENT_BINARY_DIR}/gtasa-3ds-link.smdh
      -banner ${GTASA_CIA_BANNER}
      -ver ${GTASA_CIA_VERSION_U16}
      -DAPP_TITLE=GTASA3DS -DAPP_PRODUCT_CODE=${GTASA_CIA_PRODUCT_CODE} -DAPP_UNIQUE_ID=${GTASA_CIA_UNIQUE_ID}
    DEPENDS gtasa-3ds-link ${GTASA_CIA_RSF} ${CMAKE_CURRENT_BINARY_DIR}/gtasa-3ds-link.smdh ${GTASA_CIA_BANNER}
    VERBATIM)
  add_custom_target(gtasa-3ds-cia DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/gtasa-3ds-link.cia)
  if(TARGET gtasa_3ds_banner)
    add_dependencies(gtasa-3ds-cia gtasa_3ds_banner)
  endif()
else()
  message(STATUS "makerom or smdhtool not found; gtasa-3ds-cia target unavailable")
endif()

list(LENGTH GAME_SOURCES GAME_COUNT)
list(LENGTH RW_SOURCES RW_COUNT)
list(LENGTH JPEG_SOURCES JPEG_COUNT)
list(LENGTH ZLIB_SOURCES ZLIB_COUNT)
list(LENGTH PNG_SOURCES PNG_COUNT)
message(STATUS "3DS reusable units: game=${GAME_COUNT}, RenderWare=${RW_COUNT}")
message(STATUS "3DS third-party units: jpeg=${JPEG_COUNT}, zlib=${ZLIB_COUNT}, png=${PNG_COUNT}, ogg=2, vorbis=20")
message(STATUS "3DS CIA TMD version: ${GTASA_CIA_MAJOR}.${GTASA_CIA_MINOR}.${GTASA_CIA_MICRO} (${GTASA_CIA_VERSION_U16}, from VERSION ${GTASA_VERSION_STR}), custom_branding=${GTASA_3DS_CUSTOM_BRANDING_VAL}")
