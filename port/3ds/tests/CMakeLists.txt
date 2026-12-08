cmake_minimum_required(VERSION 3.16)
project(gtasa-3ds-host-tests CXX)

enable_testing()
add_executable(input_3ds_test input_3ds.cpp ../source/input_3ds.cpp)
set_property(TARGET input_3ds_test PROPERTY CXX_STANDARD 98)
add_test(NAME input_3ds COMMAND input_3ds_test)
