cmake_minimum_required(VERSION 3.16)
project(gtasa-3ds-host-tests CXX)

enable_testing()
add_executable(input_3ds_test input_3ds.cpp ../source/input_3ds.cpp)
set_property(TARGET input_3ds_test PROPERTY CXX_STANDARD 98)
add_test(NAME input_3ds COMMAND input_3ds_test)

add_executable(persistence_test
  persistence.cpp
  ../source/persistence_3ds.cpp
  ../../linux/platform/settings.cpp)
target_compile_definitions(persistence_test PRIVATE PLATFORM_3DS)
target_compile_features(persistence_test PRIVATE cxx_std_98)
target_include_directories(persistence_test PRIVATE ../../linux ../../linux/include)
add_test(NAME persistence COMMAND persistence_test)
