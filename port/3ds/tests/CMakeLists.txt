cmake_minimum_required(VERSION 3.16)
project(gtasa-3ds-host-tests C CXX)

enable_testing()
# GCC rejects bare __stdcall outside i386 host targets
if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(i[3-6]86|x86)$")
  add_compile_definitions(__stdcall=)
endif()
# Tests model development builds, where run statistics are on
add_compile_definitions(GTASA_3DS_RUN_REPORTS=1)
add_executable(input_3ds_test input_3ds.cpp ../source/input_3ds.cpp)
set_property(TARGET input_3ds_test PROPERTY CXX_STANDARD 98)
# Include port headers for special-vehicle C-Stick axis filter
target_include_directories(input_3ds_test PRIVATE ../include)
add_test(NAME input_3ds COMMAND input_3ds_test)

add_executable(control_map_3ds_test control_map_3ds.cpp ../source/control_map_3ds.cpp ../source/input_3ds.cpp
  ../source/touch_sticks_3ds.cpp)
set_property(TARGET control_map_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(control_map_3ds_test PRIVATE ../include)
add_test(NAME control_map_3ds COMMAND control_map_3ds_test)

add_executable(input_script_3ds_test input_script_3ds.cpp ../source/input_script_3ds.cpp ../source/fx_fill_3ds.cpp
  ../source/vfx_settings_3ds.cpp ../source/input_3ds.cpp)
set_property(TARGET input_script_3ds_test PROPERTY CXX_STANDARD 98)
target_compile_definitions(input_script_3ds_test PRIVATE GTASA_3DS_TEST_HARNESS=1)
# Include port headers for draw step pass names
target_include_directories(input_script_3ds_test PRIVATE ../include ../source)
add_test(NAME input_script_3ds COMMAND input_script_3ds_test)

add_executable(draw_distance_3ds_test draw_distance_3ds.cpp ../source/draw_distance_3ds.cpp)
set_property(TARGET draw_distance_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(draw_distance_3ds_test PRIVATE ../include)
add_test(NAME draw_distance_3ds COMMAND draw_distance_3ds_test)

add_executable(vehicle_lod_3ds_test vehicle_lod_3ds.cpp ../source/vehicle_lod_3ds.cpp ../source/draw_distance_3ds.cpp)
set_property(TARGET vehicle_lod_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(vehicle_lod_3ds_test PRIVATE ../include)
add_test(NAME vehicle_lod_3ds COMMAND vehicle_lod_3ds_test)

# Verify grass reach distance calculation and default value
add_executable(grass_reach_3ds_test grass_reach_3ds.cpp ../source/grass_reach_3ds.cpp)
set_property(TARGET grass_reach_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(grass_reach_3ds_test PRIVATE ../include ../../../src/RenderWare/include)
add_test(NAME grass_reach_3ds COMMAND grass_reach_3ds_test)

add_executable(view_aspect_3ds_test view_aspect_3ds.cpp ../source/view_aspect_3ds.cpp)
set_property(TARGET view_aspect_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(view_aspect_3ds_test PRIVATE ../include)
add_test(NAME view_aspect_3ds COMMAND view_aspect_3ds_test)

# Verify production S3TC colour table conversion rules
add_executable(dxt_3ds_test dxt_3ds.cpp)
set_property(TARGET dxt_3ds_test PROPERTY CXX_STANDARD 98)
add_test(NAME dxt_3ds COMMAND dxt_3ds_test)

add_executable(fx_fill_3ds_test fx_fill_3ds.cpp ../source/fx_fill_3ds.cpp)
set_property(TARGET fx_fill_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(fx_fill_3ds_test PRIVATE ../include)
add_test(NAME fx_fill_3ds COMMAND fx_fill_3ds_test)

add_executable(repeatable_3ds_test repeatable_3ds.cpp ../source/repeatable_3ds.cpp)
set_property(TARGET repeatable_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(repeatable_3ds_test PRIVATE ../include)
add_test(NAME repeatable_3ds COMMAND repeatable_3ds_test)

# Verify key-based lookups across scanned resource entries
add_executable(lookup_3ds_test lookup_3ds.cpp ../source/lookup_3ds.cpp)
set_property(TARGET lookup_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(lookup_3ds_test PRIVATE ../include)
add_test(NAME lookup_3ds COMMAND lookup_3ds_test)

add_executable(persistence_test
  persistence.cpp
  ../source/control_map_3ds.cpp
  ../source/input_3ds.cpp
  ../source/persistence_3ds.cpp
  ../../linux/platform/settings.cpp
  ../../../src/Game/Core/UserSettings.cpp)
target_compile_definitions(persistence_test PRIVATE PLATFORM_3DS)
target_compile_features(persistence_test PRIVATE cxx_std_98)
target_include_directories(persistence_test PRIVATE ../include ../../linux ../../linux/include ../../../src/Game/Core)
add_test(NAME persistence COMMAND persistence_test)

add_executable(memory_3ds_test memory_3ds.cpp ../source/memory_3ds.cpp ../source/gpu_release_3ds.cpp)
target_compile_features(memory_3ds_test PRIVATE cxx_std_98)
# Wrap allocator symbols to track bases and nested frees
target_compile_definitions(memory_3ds_test PRIVATE
  __real_malloc=hostMalloc __real_calloc=calloc __real_realloc=hostRealloc __real_free=hostFree
  __real_memalign=hostMemalign __real__free_r=hostFreeR)
target_include_directories(memory_3ds_test PRIVATE stubs ../include ../source)
add_test(NAME memory_3ds COMMAND memory_3ds_test)

# Check who gets a retry, a message or NULL after a failed allocation
add_executable(heap_rescue_3ds_test heap_rescue_3ds.cpp ../source/heap_rescue_3ds.cpp)
target_compile_features(heap_rescue_3ds_test PRIVATE cxx_std_98)
target_include_directories(heap_rescue_3ds_test PRIVATE stubs ../include ../source)
add_test(NAME heap_rescue_3ds COMMAND heap_rescue_3ds_test)
add_test(NAME heap_rescue_3ds_worker COMMAND heap_rescue_3ds_test worker)

add_executable(diagnostics_screen_3ds_test diagnostics_screen_3ds.cpp ../source/diagnostics_screen_3ds.cpp)
target_compile_features(diagnostics_screen_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(diagnostics_screen_3ds_test PRIVATE GTASA_3DS_DIAGNOSTICS_SCREEN=1)
target_include_directories(diagnostics_screen_3ds_test PRIVATE stubs ../include ../source ../../linux)
add_test(NAME diagnostics_screen_3ds COMMAND diagnostics_screen_3ds_test)

add_executable(counters_stage_3ds_test
  counters_stage_3ds.cpp ../source/counters_3ds.cpp ../source/coll_split_3ds.cpp ../source/frame_split_3ds.cpp
  ../source/fx_fill_3ds.cpp ../source/audio_stats_3ds.cpp)
target_compile_features(counters_stage_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(counters_stage_3ds_test PRIVATE GTASA_3DS_COUNTERS=1 GTASA_3DS_UPDATE_STAGES=1
                           GTASA_3DS_RENDER_STAGES=1 GTASA_3DS_DIAGNOSTICS_SCREEN=1)
target_include_directories(counters_stage_3ds_test PRIVATE stubs ../include ../source)
add_test(NAME counters_stage_3ds COMMAND counters_stage_3ds_test)

# Check the split of the collision passes
add_executable(coll_split_3ds_test coll_split_3ds.cpp ../source/coll_split_3ds.cpp)
target_compile_features(coll_split_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(coll_split_3ds_test PRIVATE GTASA_3DS_COUNTERS=1 GTASA_3DS_UPDATE_STAGES=1)
target_include_directories(coll_split_3ds_test PRIVATE stubs ../include ../source)
add_test(NAME coll_split_3ds COMMAND coll_split_3ds_test)

# Check the split of the frame matrix syncs
add_executable(frame_split_3ds_test frame_split_3ds.cpp ../source/frame_split_3ds.cpp)
target_compile_features(frame_split_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(frame_split_3ds_test PRIVATE GTASA_3DS_COUNTERS=1 GTASA_3DS_UPDATE_STAGES=1)
target_include_directories(frame_split_3ds_test PRIVATE stubs ../include ../source)
add_test(NAME frame_split_3ds COMMAND frame_split_3ds_test)

# Check the sync of single frame paths against the whole hierarchy's
add_executable(frame_path_3ds_test frame_path_3ds.cpp ../../../src/RenderWare/src/basync.c)
target_compile_features(frame_path_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(frame_path_3ds_test PRIVATE PLATFORM_3DS __int64=long\ long)
target_include_directories(frame_path_3ds_test PRIVATE ../include ../../../src/RenderWare/include)
add_test(NAME frame_path_3ds COMMAND frame_path_3ds_test)

# Run counter stage checks with collision parts and world query split
add_executable(counters_coll_3ds_test
  counters_stage_3ds.cpp ../source/counters_3ds.cpp ../source/coll_split_3ds.cpp ../source/frame_split_3ds.cpp
  ../source/coll_lines_3ds.cpp ../source/fx_fill_3ds.cpp ../source/audio_stats_3ds.cpp)
target_compile_features(counters_coll_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(counters_coll_3ds_test PRIVATE GTASA_3DS_COUNTERS=1 GTASA_3DS_UPDATE_STAGES=1
                           GTASA_3DS_RENDER_STAGES=1 GTASA_3DS_DIAGNOSTICS_SCREEN=1 GTASA_3DS_COLL_PARTS=1)
target_include_directories(counters_coll_3ds_test PRIVATE stubs ../include ../source)
add_test(NAME counters_coll_3ds COMMAND counters_coll_3ds_test)

# Verify tracking of held file system objects
add_executable(fs_objects_3ds_test fs_objects_3ds.cpp ../source/fs_objects_3ds.cpp)
target_compile_features(fs_objects_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(fs_objects_3ds_test PRIVATE GTASA_3DS_COUNTERS=1)
target_include_directories(fs_objects_3ds_test PRIVATE stubs ../include ../source)
add_test(NAME fs_objects_3ds COMMAND fs_objects_3ds_test)

# Verify image directory rejects entries from unopened files
add_executable(directory_3ds_test directory_3ds.cpp ../../../src/Game/Core/Directory.cpp)
target_compile_features(directory_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(directory_3ds_test PRIVATE PLATFORM_3DS __int64=long\ long _stricmp=strcasecmp)
target_compile_options(directory_3ds_test PRIVATE -include strings.h)
target_include_directories(directory_3ds_test PRIVATE ../include ../../../src/Game)
add_test(NAME directory_3ds COMMAND directory_3ds_test)

# Test audio streaming ring headroom, refills, cursor, and starvation
add_executable(audio_stream_3ds_test
  audio_stream_3ds.cpp
  ../../../src/Game/Audio/AEStreamingChannel.cpp
  ../../../src/Game/Audio/AEAudioChannel.cpp
  ../../../src/Game/Audio/AEStreamingDecoder.cpp)
target_compile_features(audio_stream_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(audio_stream_3ds_test PRIVATE PLATFORM_3DS PLATFORM_LINUX NOASM __int64=long\ long)
target_compile_options(audio_stream_3ds_test PRIVATE -Wno-ignored-attributes)
target_include_directories(audio_stream_3ds_test PRIVATE ../include ../../linux/include ../../../src/Game
                           ../../../src/RenderWare/include)
add_test(NAME audio_stream_3ds COMMAND audio_stream_3ds_test)

# Test NDSP output starvation, silent fallback, and replacing every channel at once
find_package(Threads REQUIRED)
add_executable(audio_stats_3ds_test
  audio_stats_3ds.cpp
  ../source/audio_3ds.cpp
  ../source/audio_reverb_3ds.cpp
  ../source/audio_stats_3ds.cpp
  ../../../src/Game/Audio/AESmoothFadeThread.cpp
  ../../../src/Game/Audio/AEStaticChannel_PC.cpp
  ../../../src/Game/Audio/AEStreamingChannel.cpp
  ../../../src/Game/Audio/AEAudioChannel.cpp
  ../../../src/Game/Audio/AEStreamingDecoder.cpp)
target_compile_features(audio_stats_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(audio_stats_3ds_test PRIVATE PLATFORM_3DS PLATFORM_LINUX NOASM __int64=long\ long)
target_compile_options(audio_stats_3ds_test PRIVATE -Wno-ignored-attributes)
target_include_directories(audio_stats_3ds_test PRIVATE stubs ../include ../source ../../linux/include ../../../src/Game
                           ../../../src/RenderWare/include)
target_link_libraries(audio_stats_3ds_test PRIVATE Threads::Threads)
add_test(NAME audio_stats_3ds COMMAND audio_stats_3ds_test)

# Test beat track header cache hits, invalidation, and cleanup
add_executable(beat_cache_3ds_test
  beat_cache_3ds.cpp
  ../../../src/Game/Audio/AEAudioHardwarePC.cpp)
target_compile_features(beat_cache_3ds_test PRIVATE cxx_std_14)
target_compile_definitions(beat_cache_3ds_test PRIVATE PLATFORM_LINUX NOASM GTASA_PORT_NO_EAX)
target_compile_options(beat_cache_3ds_test PRIVATE -Wno-ignored-attributes -funsigned-char
  "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/../../linux/include/gtasa_linux_compat.h"
  "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/../../../src/Game/precompiled.h")
target_include_directories(beat_cache_3ds_test PRIVATE ../../linux/include ../../../src/Game ../../../src
                           ../../../src/RenderWare/include)
add_test(NAME beat_cache_3ds COMMAND beat_cache_3ds_test)

# Test relative directory cache behavior across chdir calls
add_executable(paths_3ds_test paths_3ds.cpp ../source/paths_3ds.cpp)
target_compile_features(paths_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(paths_3ds_test PRIVATE GTASA_3DS_TEST_HARNESS=1)
target_include_directories(paths_3ds_test PRIVATE ../include ../source ../../linux)
add_test(NAME paths_3ds COMMAND paths_3ds_test)

# Test GitHub Releases updater core and atomic 3dsx replacement
add_executable(updater_3ds_test updater_3ds.cpp ../source/updater_core_3ds.cpp ../source/persistence_3ds.cpp)
target_compile_features(updater_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(updater_3ds_test PRIVATE PLATFORM_3DS GTASA_3DS_TEST_HARNESS=1)
target_include_directories(updater_3ds_test PRIVATE ../include ../source ../../linux)
add_test(NAME updater_3ds COMMAND updater_3ds_test)

# Test stopping the updater worker while a lookup or a package write is under way
find_package(Threads REQUIRED)
add_executable(updater_worker_3ds_test updater_worker_3ds.cpp ../source/updater_3ds.cpp ../source/updater_core_3ds.cpp
  ../source/persistence_3ds.cpp)
target_compile_features(updater_worker_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(updater_worker_3ds_test PRIVATE PLATFORM_3DS)
target_include_directories(updater_worker_3ds_test PRIVATE stubs ../include ../source ../../linux)
target_link_libraries(updater_worker_3ds_test PRIVATE Threads::Threads)
add_test(NAME updater_worker_3ds COMMAND updater_worker_3ds_test)

add_executable(diagnostics_3ds_test diagnostics_3ds.cpp ../source/diagnostics_3ds.cpp)
target_compile_features(diagnostics_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(diagnostics_3ds_test PRIVATE GTASA_3DS_LOG_SIZE_LIMIT=32768 GTASA_3DS_TEST_HARNESS=1)
target_include_directories(diagnostics_3ds_test PRIVATE stubs ../include ../source ../../linux)
target_link_libraries(diagnostics_3ds_test PRIVATE ${CMAKE_DL_LIBS})
add_test(NAME diagnostics_3ds COMMAND diagnostics_3ds_test)

# Test Win32 thread emulation behavior on a libctru model
find_package(Threads REQUIRED)
add_executable(win32_threads_3ds_test win32_threads_3ds.cpp ../source/win32_3ds.cpp ../source/threads_3ds.cpp)
target_compile_features(win32_threads_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(win32_threads_3ds_test PRIVATE PLATFORM_3DS)
# WINAPI's __stdcall means nothing on the host
target_compile_options(win32_threads_3ds_test PRIVATE -Wno-ignored-attributes)
target_include_directories(win32_threads_3ds_test PRIVATE stubs ../include ../source ../../linux ../../linux/include)
target_link_libraries(win32_threads_3ds_test PRIVATE Threads::Threads)
add_test(NAME win32_threads_3ds COMMAND win32_threads_3ds_test)

# Test SD reader worker shutdown on a libctru model
add_executable(cdstream_3ds_test cdstream_3ds.cpp ../source/cdstream_3ds.cpp ../source/threads_3ds.cpp ../source/repeatable_3ds.cpp)
target_compile_features(cdstream_3ds_test PRIVATE cxx_std_98)
# The build's forced compat header maps it
target_compile_definitions(cdstream_3ds_test PRIVATE PLATFORM_3DS __int64=long\ long gtasa_fopen=fopen)
target_include_directories(cdstream_3ds_test PRIVATE stubs ../include ../source ../../linux ../../../src/Game)
target_link_libraries(cdstream_3ds_test PRIVATE Threads::Threads)
add_test(NAME cdstream_3ds COMMAND cdstream_3ds_test)

# Test process exit handling with an active worker thread
add_executable(exit_3ds_test exit_3ds.cpp ../source/exit_3ds.cpp)
target_compile_features(exit_3ds_test PRIVATE cxx_std_98)
target_include_directories(exit_3ds_test PRIVATE stubs)
target_link_libraries(exit_3ds_test PRIVATE Threads::Threads)
add_test(NAME exit_3ds COMMAND exit_3ds_test)

add_executable(threads_3ds_test threads_3ds.cpp ../source/threads_3ds.cpp)
target_compile_features(threads_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(threads_3ds_test PRIVATE GTASA_3DS_COUNTERS=1 GTASA_3DS_DIAGNOSTICS_SCREEN=1)
target_include_directories(threads_3ds_test PRIVATE stubs ../include ../source)
add_test(NAME threads_3ds COMMAND threads_3ds_test)
add_test(NAME threads_3ds_marker COMMAND threads_3ds_test marker)

add_executable(skin_queue_3ds_test skin_queue_3ds.cpp ../source/skin_queue_3ds.cpp)
target_compile_features(skin_queue_3ds_test PRIVATE cxx_std_98)
target_include_directories(skin_queue_3ds_test PRIVATE stubs ../source)
find_package(Threads REQUIRED)
target_link_libraries(skin_queue_3ds_test PRIVATE Threads::Threads)
add_test(NAME skin_queue_3ds COMMAND skin_queue_3ds_test)

add_executable(gpu_release_3ds_test gpu_release_3ds.cpp ../source/gpu_release_3ds.cpp)
target_compile_features(gpu_release_3ds_test PRIVATE cxx_std_98)
target_include_directories(gpu_release_3ds_test PRIVATE ../source)
add_test(NAME gpu_release_3ds COMMAND gpu_release_3ds_test)

add_executable(gpu_writer_3ds_test gpu_writer_3ds.cpp)
target_compile_features(gpu_writer_3ds_test PRIVATE cxx_std_98)
target_include_directories(gpu_writer_3ds_test PRIVATE ../source)
add_test(NAME gpu_writer_3ds COMMAND gpu_writer_3ds_test)

# Test world component layout and fixed-attribute vertex words
add_executable(world_layout_3ds_test world_layout_3ds.cpp)
target_compile_features(world_layout_3ds_test PRIVATE cxx_std_98)
target_include_directories(world_layout_3ds_test PRIVATE ../include)
add_test(NAME world_layout_3ds COMMAND world_layout_3ds_test)

# Test far-pass record buffer without 3DS platform types
add_executable(far_records_3ds_test far_records_3ds.cpp)
target_compile_features(far_records_3ds_test PRIVATE cxx_std_98)
target_include_directories(far_records_3ds_test PRIVATE ../source)
add_test(NAME far_records_3ds COMMAND far_records_3ds_test)

# Test local-light math, bounds, and record payload layout
add_executable(local_lights_3ds_test local_lights_3ds.cpp)
set_property(TARGET local_lights_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(local_lights_3ds_test PRIVATE ../source ../../../src/RenderWare/include)
add_test(NAME local_lights_3ds COMMAND local_lights_3ds_test)

# Test Im2D line, polyline, and point primitive expansion
add_executable(im2d_prim_3ds_test im2d_prim_3ds.cpp)
set_property(TARGET im2d_prim_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(im2d_prim_3ds_test PRIVATE ../source ../../../src/RenderWare/include)
add_test(NAME im2d_prim_3ds COMMAND im2d_prim_3ds_test)

# Test Im3D line, polyline, and point view-space quad expansion
add_executable(im3d_lines_3ds_test im3d_lines_3ds.cpp)
set_property(TARGET im3d_lines_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(im3d_lines_3ds_test PRIVATE ../include ../source ../../../src/RenderWare/include)
add_test(NAME im3d_lines_3ds COMMAND im3d_lines_3ds_test)

# Test camera-raster copy layout and rotated UV coordinate remap
add_executable(camera_copy_3ds_test camera_copy_3ds.cpp)
set_property(TARGET camera_copy_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(camera_copy_3ds_test PRIVATE ../source)
add_test(NAME camera_copy_3ds COMMAND camera_copy_3ds_test)

add_executable(gamma_3ds_test gamma_3ds.cpp)
target_compile_features(gamma_3ds_test PRIVATE cxx_std_98)
target_include_directories(gamma_3ds_test PRIVATE ../source)
add_test(NAME gamma_3ds COMMAND gamma_3ds_test)

# Test stereoscopic 3D slider hysteresis and depth clamping
add_executable(stereo_3ds_test stereo_3ds.cpp)
target_compile_features(stereo_3ds_test PRIVATE cxx_std_98)
target_include_directories(stereo_3ds_test PRIVATE ../source)
add_test(NAME stereo_3ds COMMAND stereo_3ds_test)

add_executable(stream_failure_3ds_test stream_failure_3ds.cpp)
target_compile_features(stream_failure_3ds_test PRIVATE cxx_std_98)
target_include_directories(stream_failure_3ds_test PRIVATE ../include ../source)
add_test(NAME stream_failure_3ds COMMAND stream_failure_3ds_test)

# Test frame-time tail histogram buckets and percentile computation
add_executable(frame_tail_3ds_test frame_tail_3ds.cpp)
target_compile_features(frame_tail_3ds_test PRIVATE cxx_std_98)
target_include_directories(frame_tail_3ds_test PRIVATE ../include ../source)
add_test(NAME frame_tail_3ds COMMAND frame_tail_3ds_test)

# Test 4-weight GPU skinning bone-palette splitting logic
add_executable(skin_palette_3ds_test skin_palette_3ds.cpp)
target_compile_features(skin_palette_3ds_test PRIVATE cxx_std_98)
target_include_directories(skin_palette_3ds_test PRIVATE ../include ../source)
add_test(NAME skin_palette_3ds COMMAND skin_palette_3ds_test)

add_executable(heap_split_3ds_test heap_split_3ds.cpp ../source/heap_split_3ds.cpp)
target_compile_features(heap_split_3ds_test PRIVATE cxx_std_98)
target_include_directories(heap_split_3ds_test PRIVATE ../include ../source)
add_test(NAME heap_split_3ds COMMAND heap_split_3ds_test)

# Shared ETC1/geometry cache library compiled with console-matching C++98 float rounding
add_library(gtasa_texcache STATIC
  ../texcache/texcache_convert.cpp
  ../texcache/texcache_pack.cpp
  ../texcache/texcache_generate.cpp
  ../texcache/etc1_fast.cpp
  ../texcache/geocache.cpp
  ../../../thirdparty/rg_etc1/rg_etc1.cpp)
set_property(TARGET gtasa_texcache PROPERTY CXX_STANDARD 98)
if(MSVC)
  target_compile_options(gtasa_texcache PRIVATE /fp:precise)
else()
  target_compile_options(gtasa_texcache PRIVATE -ffp-contract=off)
endif()
target_include_directories(gtasa_texcache PUBLIC ../texcache PRIVATE ../../../thirdparty/rg_etc1)

add_executable(texcache_test texcache.cpp)
target_compile_features(texcache_test PRIVATE cxx_std_98)
target_include_directories(texcache_test PRIVATE ../../../thirdparty/rg_etc1)
target_link_libraries(texcache_test PRIVATE gtasa_texcache)
add_test(NAME texcache COMMAND texcache_test)

# Test geometry cache container packing and lookup operations
add_executable(geocache_test geocache.cpp)
target_compile_features(geocache_test PRIVATE cxx_std_98)
target_link_libraries(geocache_test PRIVATE gtasa_texcache)
add_test(NAME geocache COMMAND geocache_test)

# Test fast ETC1 block texture encoder output
add_executable(etc1_fast_test etc1_fast.cpp)
target_compile_features(etc1_fast_test PRIVATE cxx_std_98)
target_include_directories(etc1_fast_test PRIVATE ../../../thirdparty/rg_etc1)
target_link_libraries(etc1_fast_test PRIVATE gtasa_texcache)
add_test(NAME etc1_fast COMMAND etc1_fast_test)

add_executable(colcache_3ds_test colcache_3ds.cpp ../source/colcache_3ds.cpp)
target_compile_features(colcache_3ds_test PRIVATE cxx_std_98)
target_include_directories(colcache_3ds_test PRIVATE ../include)
target_link_libraries(colcache_3ds_test PRIVATE gtasa_texcache)
add_test(NAME colcache_3ds COMMAND colcache_3ds_test ${CMAKE_CURRENT_BINARY_DIR}/colcache-work)

add_executable(playercache_3ds_test playercache_3ds.cpp ../source/playercache_3ds.cpp ../source/colcache_3ds.cpp)
target_compile_features(playercache_3ds_test PRIVATE cxx_std_98)
target_include_directories(playercache_3ds_test PRIVATE ../include)
target_link_libraries(playercache_3ds_test PRIVATE gtasa_texcache)
add_test(NAME playercache_3ds COMMAND playercache_3ds_test ${CMAKE_CURRENT_BINARY_DIR}/playercache-work)

# Test the console's background player cache writes on a libctru model
add_executable(playercache_worker_3ds_test playercache_worker_3ds.cpp ../source/playercache_3ds.cpp
  ../source/colcache_3ds.cpp)
target_compile_features(playercache_worker_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(playercache_worker_3ds_test PRIVATE __3DS__)
target_include_directories(playercache_worker_3ds_test PRIVATE stubs ../include ../source ../../linux)
target_link_libraries(playercache_worker_3ds_test PRIVATE gtasa_texcache Threads::Threads)
add_test(NAME playercache_worker_3ds
  COMMAND playercache_worker_3ds_test ${CMAKE_CURRENT_BINARY_DIR}/playercache-worker-work)

# Test corona batch state transitions and near-camera depth fade
add_executable(corona_batch_3ds_test corona_batch_3ds.cpp)
set_property(TARGET corona_batch_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(corona_batch_3ds_test PRIVATE ../include)
add_test(NAME corona_batch_3ds COMMAND corona_batch_3ds_test)

# Compare the AI plane heading search with a copy of the game's own search
add_executable(plane_terrain_3ds_test plane_terrain_3ds.cpp)
set_property(TARGET plane_terrain_3ds_test PROPERTY CXX_STANDARD 98)
target_compile_options(plane_terrain_3ds_test PRIVATE -ffp-contract=off)
target_include_directories(plane_terrain_3ds_test PRIVATE ../include)
add_test(NAME plane_terrain_3ds COMMAND plane_terrain_3ds_test)

# Compare the game's sphere against triangle functions with copies of the original ones:
# - They are cut out of their source file, which needs the whole game to compile.
set(COLLISION_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/../../../src/Game/Collision/Collision.cpp)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${COLLISION_SOURCE})
file(READ ${COLLISION_SOURCE} collision_text)
string(FIND "${collision_text}" "#ifdef PLATFORM_3DS\nstatic inline void SpanOf(float a" slice_begin)
string(FIND "${collision_text}" "bool CCollision::TestLineSphere(" slice_end)
if(slice_begin EQUAL -1 OR slice_end LESS slice_begin)
  message(FATAL_ERROR "The sphere against triangle functions were not found in ${COLLISION_SOURCE}")
endif()
math(EXPR slice_length "${slice_end} - ${slice_begin}")
string(SUBSTRING "${collision_text}" ${slice_begin} ${slice_length} collision_text)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/sphere_triangle/sphere_triangle_source.inc "${collision_text}")
add_executable(sphere_triangle_3ds_test sphere_triangle_3ds.cpp ../../../src/Game/Collision/ColTriangle.cpp
  ../../../src/Game/Maths/Vector.cpp)
set_property(TARGET sphere_triangle_3ds_test PROPERTY CXX_STANDARD 98)
target_compile_definitions(sphere_triangle_3ds_test PRIVATE PLATFORM_3DS "__int64=long long")
target_compile_options(sphere_triangle_3ds_test PRIVATE -ffp-contract=off)
target_include_directories(sphere_triangle_3ds_test PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/sphere_triangle ../include
                           ../../../src/Game ../../../src ../../../src/RenderWare/include)
add_test(NAME sphere_triangle_3ds COMMAND sphere_triangle_3ds_test)

# Test HOME Menu suspend quiesce hooks, idempotency, resume ordering, and exit safety
add_executable(suspend_3ds_test suspend_3ds.cpp ../source/suspend_3ds.cpp)
set_property(TARGET suspend_3ds_test PROPERTY CXX_STANDARD 98)
target_compile_definitions(suspend_3ds_test PRIVATE GTASA_3DS_SUSPEND_TEST=1)
target_include_directories(suspend_3ds_test PRIVATE ../include ../source)
add_test(NAME suspend_3ds COMMAND suspend_3ds_test)

# Test water rendering step and pass budget tuning helpers
add_executable(water_tuning_3ds_test water_tuning_3ds.cpp)
set_property(TARGET water_tuning_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(water_tuning_3ds_test PRIVATE ../include)
add_test(NAME water_tuning_3ds COMMAND water_tuning_3ds_test)

# Test save-slot metadata cache helpers for front-end menu loading
add_executable(save_slot_cache_3ds_test save_slot_cache_3ds.cpp)
set_property(TARGET save_slot_cache_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(save_slot_cache_3ds_test PRIVATE ../include)
add_test(NAME save_slot_cache_3ds COMMAND save_slot_cache_3ds_test)

# Test fire point light budget deduplication and burnable-object filter helpers
add_executable(fire_budget_3ds_test fire_budget_3ds.cpp)
set_property(TARGET fire_budget_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(fire_budget_3ds_test PRIVATE ../include)
add_test(NAME fire_budget_3ds COMMAND fire_budget_3ds_test)

# Test water cannon index batching and frame-alternating LOS thinning helpers
add_executable(watercannon_batch_3ds_test watercannon_batch_3ds.cpp)
set_property(TARGET watercannon_batch_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(watercannon_batch_3ds_test PRIVATE ../include)
add_test(NAME watercannon_batch_3ds COMMAND watercannon_batch_3ds_test)

# Test 3DS frame limiter sanitization, cycling, and VBlank interval mapping
add_executable(frame_limit_3ds_test frame_limit_3ds.cpp)
set_property(TARGET frame_limit_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(frame_limit_3ds_test PRIVATE ../include)
add_test(NAME frame_limit_3ds COMMAND frame_limit_3ds_test)

# Test bounded in-place texture refill queue, batch coalescing, and gating
add_executable(texrefill_3ds_test texrefill_3ds.cpp)
set_property(TARGET texrefill_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(texrefill_3ds_test PRIVATE ../include)
add_test(NAME texrefill_3ds COMMAND texrefill_3ds_test)

# Test cutscene pause gating, skip latch across unpause, and focus-loss non-skip
add_executable(cutscene_pause_3ds_test cutscene_pause_3ds.cpp)
set_property(TARGET cutscene_pause_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(cutscene_pause_3ds_test PRIVATE ../include)
add_test(NAME cutscene_pause_3ds COMMAND cutscene_pause_3ds_test)

# Test decoded-texture mip skip, progressive fallback, and pool-demand sizing
add_executable(decoded_tex_3ds_test decoded_tex_3ds.cpp)
set_property(TARGET decoded_tex_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(decoded_tex_3ds_test PRIVATE ../include)
add_test(NAME decoded_tex_3ds COMMAND decoded_tex_3ds_test)

# Test deferred request purge retention, re-request clearing, and speculative read suppression
add_executable(stream_purge_3ds_test stream_purge_3ds.cpp)
set_property(TARGET stream_purge_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(stream_purge_3ds_test PRIVATE ../include)
add_test(NAME stream_purge_3ds COMMAND stream_purge_3ds_test)

# Test grass batching modes, odd strip joins, and default grouped selection
add_executable(grass_3ds_test grass_3ds.cpp)
set_property(TARGET grass_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(grass_3ds_test PRIVATE stubs ../include ../source ../../../src/RenderWare/include)
add_test(NAME grass_3ds COMMAND grass_3ds_test)

# Test aspect-preserving UI typography scales and non-overlapping layout math
add_executable(ui_typography_3ds_test ui_typography_3ds.cpp)
set_property(TARGET ui_typography_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(ui_typography_3ds_test PRIVATE ../include)
add_test(NAME ui_typography_3ds COMMAND ui_typography_3ds_test)

# Verify integer physical-pixel snapping for non-proportional HUD font strings
add_executable(font_snap_3ds_test font_snap_3ds.cpp ../source/view_aspect_3ds.cpp)
set_property(TARGET font_snap_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(font_snap_3ds_test PRIVATE ../include)
add_test(NAME font_snap_3ds COMMAND font_snap_3ds_test)

# Verify the free-aim crosshair cells form a closed ring with its marks
add_executable(crosshair_3ds_test crosshair_3ds.cpp)
set_property(TARGET crosshair_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(crosshair_3ds_test PRIVATE ../include)
add_test(NAME crosshair_3ds COMMAND crosshair_3ds_test)

# Verify 3-tier pixel-exact bitmap font atlas coverage, selection, and quad alignment
add_executable(pixel_font_3ds_test pixel_font_3ds.cpp ../source/pixel_font_3ds.cpp)
set_property(TARGET pixel_font_3ds_test PROPERTY CXX_STANDARD 98)
target_compile_definitions(pixel_font_3ds_test PRIVATE GTASA_3DS_HOST_TEST=1)
target_include_directories(pixel_font_3ds_test PRIVATE ../include ../source)
add_test(NAME pixel_font_3ds COMMAND pixel_font_3ds_test)

# Verify bottom screen map and touch HUD layouts, coordinates, and pointer state
add_executable(bottom_ui_3ds_test bottom_ui_3ds.cpp ../source/bottom_ui_state_3ds.cpp ../source/bottom_pickers_3ds.cpp
  ../source/touch_sticks_3ds.cpp)
set_property(TARGET bottom_ui_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(bottom_ui_3ds_test PRIVATE ../include)
add_test(NAME bottom_ui_3ds COMMAND bottom_ui_3ds_test)

add_executable(touch_sticks_3ds_test touch_sticks_3ds.cpp ../source/touch_sticks_3ds.cpp)
set_property(TARGET touch_sticks_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(touch_sticks_3ds_test PRIVATE ../include)
add_test(NAME touch_sticks_3ds COMMAND touch_sticks_3ds_test)

# Verify radar tile names, DXT1 decoding, 2x upscaling, and the tile budget
add_executable(radar_upscale_3ds_test radar_upscale_3ds.cpp ../source/radar_upscale_3ds.cpp)
set_property(TARGET radar_upscale_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(radar_upscale_3ds_test PRIVATE ../include ../source)
add_test(NAME radar_upscale_3ds COMMAND radar_upscale_3ds_test)

# Verify vector road projection, styling, clipping, and the segment cache
add_executable(radar_roads_3ds_test radar_roads_3ds.cpp ../source/radar_roads_3ds.cpp)
set_property(TARGET radar_roads_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(radar_roads_3ds_test PRIVATE ../include)
add_test(NAME radar_roads_3ds COMMAND radar_roads_3ds_test)

# Verify bottom screen quick weapon and radio picker grids, hit testing, and auto-dismiss rules
add_executable(bottom_pickers_3ds_test bottom_pickers_3ds.cpp ../source/bottom_pickers_3ds.cpp
  ../source/bottom_ui_state_3ds.cpp ../source/touch_sticks_3ds.cpp)
set_property(TARGET bottom_pickers_3ds_test PROPERTY CXX_STANDARD 98)
target_compile_definitions(bottom_pickers_3ds_test PRIVATE GTASA_3DS_HOST_TEST=1)
target_include_directories(bottom_pickers_3ds_test PRIVATE ../include)
add_test(NAME bottom_pickers_3ds COMMAND bottom_pickers_3ds_test)

# Verify pool game detection, touch layouts, cue-tip drive, cue stroke, and pad merging
add_executable(pool_touch_3ds_test pool_touch_3ds.cpp ../source/pool_touch_3ds.cpp ../source/bottom_ui_state_3ds.cpp
  ../source/bottom_pickers_3ds.cpp ../source/touch_sticks_3ds.cpp)
set_property(TARGET pool_touch_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(pool_touch_3ds_test PRIVATE ../include)
add_test(NAME pool_touch_3ds COMMAND pool_touch_3ds_test)

# Verify top-screen 2D super-resolution mode resolution, target sizing, transfer flags, and scissor bounds
add_executable(wide_aa_3ds_test wide_aa_3ds.cpp ../source/vfx_settings_3ds.cpp)
set_property(TARGET wide_aa_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(wide_aa_3ds_test PRIVATE ../include ../source)
add_test(NAME wide_aa_3ds COMMAND wide_aa_3ds_test)

# Verify hot VRAM texture promotion policy, demotion deficit, LRU victim selection, and pending ring
add_executable(vram_tex_cache_3ds_test vram_tex_cache_3ds.cpp)
set_property(TARGET vram_tex_cache_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(vram_tex_cache_3ds_test PRIVATE ../include ../source)
add_test(NAME vram_tex_cache_3ds COMMAND vram_tex_cache_3ds_test)

# Verify intact vehicle panel batching eligibility, material grouping, and transforms
add_executable(vehicle_batch_3ds_test vehicle_batch_3ds.cpp)
set_property(TARGET vehicle_batch_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(vehicle_batch_3ds_test PRIVATE ../include)
add_test(NAME vehicle_batch_3ds COMMAND vehicle_batch_3ds_test)

# Verify audio bank loader handles allocation and stream failures safely
add_executable(bank_loader_3ds_test bank_loader_3ds.cpp ../../../src/Game/Audio/AEPCBankLoader.cpp)
target_compile_features(bank_loader_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(bank_loader_3ds_test PRIVATE PLATFORM_3DS __int64=long\ long)
target_include_directories(bank_loader_3ds_test PRIVATE ../include ../../../src/Game ../../../src/RenderWare/include)
add_test(NAME bank_loader_3ds COMMAND bank_loader_3ds_test)

# Verify stencil shadow culling, caching, and alpha-only high-quality texture selection
add_executable(stencil_shadow_3ds_test stencil_shadow_3ds.cpp)
set_property(TARGET stencil_shadow_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(stencil_shadow_3ds_test PRIVATE ../include)
add_test(NAME stencil_shadow_3ds COMMAND stencil_shadow_3ds_test)

# Verify framebuffer unrotation, wide 2:1 downscaling, and picture files of both screens
add_executable(screen_grab_3ds_test screen_grab_3ds.cpp)
set_property(TARGET screen_grab_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(screen_grab_3ds_test PRIVATE ../source)
add_test(NAME screen_grab_3ds COMMAND screen_grab_3ds_test)

# Verify the sound file's WAV header, block queue order, sample count, and dropped block accounting
add_executable(sound_dump_3ds_test sound_dump_3ds.cpp)
set_property(TARGET sound_dump_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(sound_dump_3ds_test PRIVATE ../include ../source)
add_test(NAME sound_dump_3ds COMMAND sound_dump_3ds_test)

# Verify New 3DS gyroscope filter math, FOV scaling, and refcount-safe power transitions
add_executable(gyro_3ds_test gyro_3ds.cpp ../source/gyro_3ds.cpp)
set_property(TARGET gyro_3ds_test PROPERTY CXX_STANDARD 98)
target_compile_definitions(gyro_3ds_test PRIVATE GTASA_3DS_TEST_HARNESS=1)
target_include_directories(gyro_3ds_test PRIVATE ../include)
add_test(NAME gyro_3ds COMMAND gyro_3ds_test)

# Verify User Track Player MP3 (dr_mp3) and WAV decoders (mono/stereo, chunks, seek, duration)
add_executable(usertracks_3ds_test
  usertracks_3ds.cpp
  ../source/usertracks_mp3_3ds.cpp
  ../source/dr_mp3_impl.c
  ../../../src/Game/Audio/AEWaveDecoder.cpp
  ../../../src/Game/Audio/AEStreamingDecoder.cpp)
target_compile_features(usertracks_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(usertracks_3ds_test PRIVATE PLATFORM_3DS PLATFORM_LINUX GTASA_3DS_HOST_TEST=1 NOASM __int64=long\ long)
target_compile_options(usertracks_3ds_test PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wno-ignored-attributes>)
target_include_directories(usertracks_3ds_test PRIVATE ../include ../../linux/include ../../../src/Game
                           ../../../src/RenderWare/include ../../../thirdparty/dr_mp3)
add_test(NAME usertracks_3ds COMMAND usertracks_3ds_test)

# Verify Cheats bottom-screen keyboard layout, hit-testing, focus navigation, and JamCRC normalization
add_executable(cheat_keyboard_3ds_test cheat_keyboard_3ds.cpp ../source/cheat_keyboard_3ds.cpp)
set_property(TARGET cheat_keyboard_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(cheat_keyboard_3ds_test PRIVATE ../include ../../../src/Game)
add_test(NAME cheat_keyboard_3ds COMMAND cheat_keyboard_3ds_test)

# Verify Core 2 EAX 4.0 lightweight Schroeder/Freeverb wet bus presets, decay, dry bypass, and safety
add_executable(audio_reverb_3ds_test audio_reverb_3ds.cpp ../source/audio_reverb_3ds.cpp)
set_property(TARGET audio_reverb_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(audio_reverb_3ds_test PRIVATE ../include)
add_test(NAME audio_reverb_3ds COMMAND audio_reverb_3ds_test)

# Verify streaming budget pacing, lookahead, hint bucket, and texture-pool hysteresis helpers
add_executable(stream_tuning_3ds_test stream_tuning_3ds.cpp)
set_property(TARGET stream_tuning_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(stream_tuning_3ds_test PRIVATE ../include)
add_test(NAME stream_tuning_3ds COMMAND stream_tuning_3ds_test)

# Verify that the garages' early answer about a car never contradicts their full test
add_executable(garage_reach_3ds_test garage_reach_3ds.cpp)
set_property(TARGET garage_reach_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(garage_reach_3ds_test PRIVATE ../include)
add_test(NAME garage_reach_3ds COMMAND garage_reach_3ds_test)

# Verify that the short triangle lists of moving spheres pick what the full scan picks
add_executable(coll_select_3ds_test coll_select_3ds.cpp)
set_property(TARGET coll_select_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(coll_select_3ds_test PRIVATE ../include)
add_test(NAME coll_select_3ds COMMAND coll_select_3ds_test)

# Verify Ogg Vorbis tracks with large covers and refused allocations under the decoder budget
set(VORBIS_TEST_DIR ../../../thirdparty/libvorbis-1.3.7)
set(OGG_TEST_DIR ../../../thirdparty/libogg-1.3.6)
set(VORBIS_TEST_SOURCES ${OGG_TEST_DIR}/src/bitwise.c ${OGG_TEST_DIR}/src/framing.c)
foreach(unit bitrate block codebook envelope floor0 floor1 info lookup lpc lsp mapping0 mdct psy registry res0
        sharedbook smallft synthesis vorbisfile window)
  list(APPEND VORBIS_TEST_SOURCES ${VORBIS_TEST_DIR}/lib/${unit}.c)
endforeach()
add_library(vorbis_memory_3ds_codec OBJECT ${VORBIS_TEST_SOURCES})
target_compile_definitions(vorbis_memory_3ds_codec PRIVATE PLATFORM_3DS HAVE_ALLOCA_H)
target_compile_options(vorbis_memory_3ds_codec PRIVATE
  "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/wrapped_alloc_3ds.h")
target_include_directories(vorbis_memory_3ds_codec PRIVATE ../include ${OGG_TEST_DIR}/include
                           ${VORBIS_TEST_DIR}/include ${VORBIS_TEST_DIR}/lib)
add_executable(vorbis_memory_3ds_test
  vorbis_memory_3ds.cpp
  ../source/memory_3ds.cpp
  ../source/gpu_release_3ds.cpp
  ../../../src/Game/Audio/AEVorbisDecoder.cpp
  ../../../src/Game/Audio/AEStreamingDecoder.cpp
  $<TARGET_OBJECTS:vorbis_memory_3ds_codec>)
target_compile_features(vorbis_memory_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(vorbis_memory_3ds_test PRIVATE PLATFORM_3DS PLATFORM_LINUX NOASM __int64=long\ long
  __real_malloc=hostMalloc __real_calloc=calloc __real_realloc=hostRealloc __real_free=hostFree
  __real_memalign=hostMemalign __real__free_r=hostFreeR)
target_compile_options(vorbis_memory_3ds_test PRIVATE -Wno-ignored-attributes)
target_include_directories(vorbis_memory_3ds_test PRIVATE stubs ../include ../source ../../linux/include
                           ../../../src/Game ../../../src/RenderWare/include ${OGG_TEST_DIR}/include
                           ${VORBIS_TEST_DIR}/include)
if(NOT APPLE)
  target_link_libraries(vorbis_memory_3ds_test PRIVATE m)
endif()
add_test(NAME vorbis_memory_3ds COMMAND vorbis_memory_3ds_test)
