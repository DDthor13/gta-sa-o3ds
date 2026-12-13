cmake_minimum_required(VERSION 3.16)
project(gtasa-3ds-host-tests CXX)

enable_testing()
# task-41: GCC rejects bare __stdcall outside i386
if(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(i[3-6]86|x86)$")
  add_compile_definitions(__stdcall=)
endif()
add_executable(input_3ds_test input_3ds.cpp ../source/input_3ds.cpp)
set_property(TARGET input_3ds_test PROPERTY CXX_STANDARD 98)
# task-65: special-vehicle C-Stick axis filter header
target_include_directories(input_3ds_test PRIVATE ../include)
add_test(NAME input_3ds COMMAND input_3ds_test)

add_executable(input_script_3ds_test input_script_3ds.cpp ../source/input_script_3ds.cpp ../source/fx_fill_3ds.cpp
  ../source/vfx_settings_3ds.cpp)
set_property(TARGET input_script_3ds_test PROPERTY CXX_STANDARD 98)
# task-6.100: the draw step's pass names
target_include_directories(input_script_3ds_test PRIVATE ../include)
add_test(NAME input_script_3ds COMMAND input_script_3ds_test)

add_executable(draw_distance_3ds_test draw_distance_3ds.cpp ../source/draw_distance_3ds.cpp)
set_property(TARGET draw_distance_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(draw_distance_3ds_test PRIVATE ../include)
add_test(NAME draw_distance_3ds COMMAND draw_distance_3ds_test)

add_executable(vehicle_lod_3ds_test vehicle_lod_3ds.cpp ../source/vehicle_lod_3ds.cpp ../source/draw_distance_3ds.cpp)
set_property(TARGET vehicle_lod_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(vehicle_lod_3ds_test PRIVATE ../include)
add_test(NAME vehicle_lod_3ds COMMAND vehicle_lod_3ds_test)

# task-6.120: the grass reach and its default
add_executable(grass_reach_3ds_test grass_reach_3ds.cpp ../source/grass_reach_3ds.cpp)
set_property(TARGET grass_reach_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(grass_reach_3ds_test PRIVATE ../include ../../../src/RenderWare/include)
add_test(NAME grass_reach_3ds COMMAND grass_reach_3ds_test)

add_executable(view_aspect_3ds_test view_aspect_3ds.cpp ../source/view_aspect_3ds.cpp)
set_property(TARGET view_aspect_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(view_aspect_3ds_test PRIVATE ../include)
add_test(NAME view_aspect_3ds COMMAND view_aspect_3ds_test)

# task-6.5: production S3TC colour table rules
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

# task-6.103: lookups by key, the scans' results
add_executable(lookup_3ds_test lookup_3ds.cpp ../source/lookup_3ds.cpp)
set_property(TARGET lookup_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(lookup_3ds_test PRIVATE ../include)
add_test(NAME lookup_3ds COMMAND lookup_3ds_test)

add_executable(persistence_test
  persistence.cpp
  ../source/persistence_3ds.cpp
  ../../linux/platform/settings.cpp)
target_compile_definitions(persistence_test PRIVATE PLATFORM_3DS)
target_compile_features(persistence_test PRIVATE cxx_std_98)
target_include_directories(persistence_test PRIVATE ../../linux ../../linux/include)
add_test(NAME persistence COMMAND persistence_test)

add_executable(memory_3ds_test memory_3ds.cpp ../source/memory_3ds.cpp ../source/gpu_release_3ds.cpp)
target_compile_features(memory_3ds_test PRIVATE cxx_std_98)
# task-6.67: track real base pointers and nested _free_r
target_compile_definitions(memory_3ds_test PRIVATE
  __real_malloc=hostMalloc __real_calloc=calloc __real_realloc=hostRealloc __real_free=hostFree
  __real_memalign=hostMemalign __real__free_r=hostFreeR)
target_include_directories(memory_3ds_test PRIVATE stubs ../include ../source)
add_test(NAME memory_3ds COMMAND memory_3ds_test)

add_executable(diagnostics_screen_3ds_test diagnostics_screen_3ds.cpp ../source/diagnostics_screen_3ds.cpp)
target_compile_features(diagnostics_screen_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(diagnostics_screen_3ds_test PRIVATE GTASA_3DS_DIAGNOSTICS_SCREEN=1)
target_include_directories(diagnostics_screen_3ds_test PRIVATE stubs ../include ../source ../../linux)
add_test(NAME diagnostics_screen_3ds COMMAND diagnostics_screen_3ds_test)

add_executable(counters_stage_3ds_test
  counters_stage_3ds.cpp ../source/counters_3ds.cpp ../source/fx_fill_3ds.cpp ../source/audio_stats_3ds.cpp)
target_compile_features(counters_stage_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(counters_stage_3ds_test PRIVATE GTASA_3DS_COUNTERS=1 GTASA_3DS_UPDATE_STAGES=1
                           GTASA_3DS_RENDER_STAGES=1 GTASA_3DS_DIAGNOSTICS_SCREEN=1)
target_include_directories(counters_stage_3ds_test PRIVATE stubs ../include ../source)
add_test(NAME counters_stage_3ds COMMAND counters_stage_3ds_test)

# task-6.81: the same checks with the collision parts
# task-6.88: with the world query split
add_executable(counters_coll_3ds_test
  counters_stage_3ds.cpp ../source/counters_3ds.cpp ../source/coll_lines_3ds.cpp ../source/fx_fill_3ds.cpp
  ../source/audio_stats_3ds.cpp)
target_compile_features(counters_coll_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(counters_coll_3ds_test PRIVATE GTASA_3DS_COUNTERS=1 GTASA_3DS_UPDATE_STAGES=1
                           GTASA_3DS_RENDER_STAGES=1 GTASA_3DS_DIAGNOSTICS_SCREEN=1 GTASA_3DS_COLL_PARTS=1)
target_include_directories(counters_coll_3ds_test PRIVATE stubs ../include ../source)
add_test(NAME counters_coll_3ds COMMAND counters_coll_3ds_test)

# task-8.60: held file system objects
add_executable(fs_objects_3ds_test fs_objects_3ds.cpp ../source/fs_objects_3ds.cpp)
target_compile_features(fs_objects_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(fs_objects_3ds_test PRIVATE GTASA_3DS_COUNTERS=1)
target_include_directories(fs_objects_3ds_test PRIVATE stubs ../include ../source)
add_test(NAME fs_objects_3ds COMMAND fs_objects_3ds_test)

# task-8.60: no image directory from an unopened file
add_executable(directory_3ds_test directory_3ds.cpp ../../../src/Game/Core/Directory.cpp)
target_compile_features(directory_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(directory_3ds_test PRIVATE PLATFORM_3DS __int64=long\ long _stricmp=strcasecmp)
target_compile_options(directory_3ds_test PRIVATE -include strings.h)
target_include_directories(directory_3ds_test PRIVATE ../include ../../../src/Game)
add_test(NAME directory_3ds COMMAND directory_3ds_test)

# task-7.5: streaming ring headroom, refills, cursor and starvation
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

# task-7.6: NDSP output starvation, stream starvation and silent fallback
find_package(Threads REQUIRED)
add_executable(audio_stats_3ds_test
  audio_stats_3ds.cpp
  ../source/audio_3ds.cpp
  ../source/audio_stats_3ds.cpp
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

# task-59: beat track header cache hits, invalidation and Terminate cleanup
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

# task-42: relative directory cache across chdir
add_executable(paths_3ds_test paths_3ds.cpp ../source/paths_3ds.cpp)
target_compile_features(paths_3ds_test PRIVATE cxx_std_98)
target_include_directories(paths_3ds_test PRIVATE ../include ../source ../../linux)
add_test(NAME paths_3ds COMMAND paths_3ds_test)

# task-43: GitHub Releases updater core and atomic 3dsx replace
add_executable(updater_3ds_test updater_3ds.cpp ../source/updater_core_3ds.cpp ../source/persistence_3ds.cpp)
target_compile_features(updater_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(updater_3ds_test PRIVATE PLATFORM_3DS)
target_include_directories(updater_3ds_test PRIVATE ../include ../source ../../linux)
add_test(NAME updater_3ds COMMAND updater_3ds_test)

add_executable(diagnostics_3ds_test diagnostics_3ds.cpp ../source/diagnostics_3ds.cpp)
target_compile_features(diagnostics_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(diagnostics_3ds_test PRIVATE GTASA_3DS_LOG_SIZE_LIMIT=32768)
target_include_directories(diagnostics_3ds_test PRIVATE stubs ../include ../source ../../linux)
add_test(NAME diagnostics_3ds COMMAND diagnostics_3ds_test)

# task-6.63: the Win32 thread emulation on a libctru model
find_package(Threads REQUIRED)
add_executable(win32_threads_3ds_test win32_threads_3ds.cpp ../source/win32_3ds.cpp ../source/threads_3ds.cpp)
target_compile_features(win32_threads_3ds_test PRIVATE cxx_std_98)
target_compile_definitions(win32_threads_3ds_test PRIVATE PLATFORM_3DS)
# WINAPI's __stdcall means nothing on the host
target_compile_options(win32_threads_3ds_test PRIVATE -Wno-ignored-attributes)
target_include_directories(win32_threads_3ds_test PRIVATE stubs ../include ../source ../../linux ../../linux/include)
target_link_libraries(win32_threads_3ds_test PRIVATE Threads::Threads)
add_test(NAME win32_threads_3ds COMMAND win32_threads_3ds_test)

# task-6.66: the SD reader's shutdown on a libctru model
add_executable(cdstream_3ds_test cdstream_3ds.cpp ../source/cdstream_3ds.cpp ../source/threads_3ds.cpp ../source/repeatable_3ds.cpp)
target_compile_features(cdstream_3ds_test PRIVATE cxx_std_98)
# The build's forced compat header maps it
target_compile_definitions(cdstream_3ds_test PRIVATE PLATFORM_3DS __int64=long\ long gtasa_fopen=fopen)
target_include_directories(cdstream_3ds_test PRIVATE stubs ../include ../source ../../linux ../../../src/Game)
target_link_libraries(cdstream_3ds_test PRIVATE Threads::Threads)
add_test(NAME cdstream_3ds COMMAND cdstream_3ds_test)

# task-6.66: the process end with a running worker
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

# task-6.126: world component and fixed-attribute words
add_executable(world_layout_3ds_test world_layout_3ds.cpp)
target_compile_features(world_layout_3ds_test PRIVATE cxx_std_98)
target_include_directories(world_layout_3ds_test PRIVATE ../include)
add_test(NAME world_layout_3ds COMMAND world_layout_3ds_test)

# task-8.65: far-pass record buffer, no 3DS types
add_executable(far_records_3ds_test far_records_3ds.cpp)
target_compile_features(far_records_3ds_test PRIVATE cxx_std_98)
target_include_directories(far_records_3ds_test PRIVATE ../source)
add_test(NAME far_records_3ds COMMAND far_records_3ds_test)

# task-6.19: local-light math, bounds and record payloads
add_executable(local_lights_3ds_test local_lights_3ds.cpp)
set_property(TARGET local_lights_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(local_lights_3ds_test PRIVATE ../source ../../../src/RenderWare/include)
add_test(NAME local_lights_3ds COMMAND local_lights_3ds_test)

# task-6.15: Im2D line, polyline and point expansion
add_executable(im2d_prim_3ds_test im2d_prim_3ds.cpp)
set_property(TARGET im2d_prim_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(im2d_prim_3ds_test PRIVATE ../source ../../../src/RenderWare/include)
add_test(NAME im2d_prim_3ds COMMAND im2d_prim_3ds_test)

# task-60: Im3D line, polyline and point view-space quad expansion
add_executable(im3d_lines_3ds_test im3d_lines_3ds.cpp)
set_property(TARGET im3d_lines_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(im3d_lines_3ds_test PRIVATE ../include ../../../src/RenderWare/include)
add_test(NAME im3d_lines_3ds COMMAND im3d_lines_3ds_test)

# task-6.22: camera-raster copy layout and rotated UV remap
add_executable(camera_copy_3ds_test camera_copy_3ds.cpp)
set_property(TARGET camera_copy_3ds_test PROPERTY CXX_STANDARD 98)
target_include_directories(camera_copy_3ds_test PRIVATE ../source)
add_test(NAME camera_copy_3ds COMMAND camera_copy_3ds_test)

add_executable(gamma_3ds_test gamma_3ds.cpp)
target_compile_features(gamma_3ds_test PRIVATE cxx_std_98)
target_include_directories(gamma_3ds_test PRIVATE ../source)
add_test(NAME gamma_3ds COMMAND gamma_3ds_test)

# task-55: stereoscopic 3D slider hysteresis and clamping
add_executable(stereo_3ds_test stereo_3ds.cpp)
target_compile_features(stereo_3ds_test PRIVATE cxx_std_98)
target_include_directories(stereo_3ds_test PRIVATE ../source)
add_test(NAME stereo_3ds COMMAND stereo_3ds_test)

add_executable(stream_failure_3ds_test stream_failure_3ds.cpp)
target_compile_features(stream_failure_3ds_test PRIVATE cxx_std_98)
target_include_directories(stream_failure_3ds_test PRIVATE ../include)
add_test(NAME stream_failure_3ds COMMAND stream_failure_3ds_test)

# task-63: frame-time tail histogram buckets and percentiles
add_executable(frame_tail_3ds_test frame_tail_3ds.cpp)
target_compile_features(frame_tail_3ds_test PRIVATE cxx_std_98)
target_include_directories(frame_tail_3ds_test PRIVATE ../include)
add_test(NAME frame_tail_3ds COMMAND frame_tail_3ds_test)

# task-64: 4-weight GPU skinning bone-palette splitter
add_executable(skin_palette_3ds_test skin_palette_3ds.cpp)
target_compile_features(skin_palette_3ds_test PRIVATE cxx_std_98)
target_include_directories(skin_palette_3ds_test PRIVATE ../include)
add_test(NAME skin_palette_3ds COMMAND skin_palette_3ds_test)

add_executable(heap_split_3ds_test heap_split_3ds.cpp ../source/heap_split_3ds.cpp)
target_compile_features(heap_split_3ds_test PRIVATE cxx_std_98)
target_include_directories(heap_split_3ds_test PRIVATE ../include ../source)
add_test(NAME heap_split_3ds COMMAND heap_split_3ds_test)

add_subdirectory(../tools/texcache texcache)
add_executable(texcache_test texcache.cpp)
target_compile_features(texcache_test PRIVATE cxx_std_98)
target_include_directories(texcache_test PRIVATE ../../../thirdparty/rg_etc1)
target_link_libraries(texcache_test PRIVATE gtasa_texcache)
add_test(NAME texcache COMMAND texcache_test)

# task-6.57: geometry cache container
add_executable(geocache_test geocache.cpp)
target_compile_features(geocache_test PRIVATE cxx_std_98)
target_link_libraries(geocache_test PRIVATE gtasa_texcache)
add_test(NAME geocache COMMAND geocache_test)

# task-6.86: fast ETC1 encoder
add_executable(etc1_fast_test etc1_fast.cpp)
target_compile_features(etc1_fast_test PRIVATE cxx_std_98)
target_include_directories(etc1_fast_test PRIVATE ../../../thirdparty/rg_etc1)
target_link_libraries(etc1_fast_test PRIVATE gtasa_texcache)
add_test(NAME etc1_fast COMMAND etc1_fast_test)

add_executable(texcache_tool_test texcache_tool.cpp)
set_property(TARGET texcache_tool_test PROPERTY CXX_STANDARD 17)
target_link_libraries(texcache_tool_test PRIVATE gtasa_texcache_host)
add_test(NAME texcache_tool COMMAND texcache_tool_test ${CMAKE_CURRENT_BINARY_DIR}/texcache-tool-work)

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
