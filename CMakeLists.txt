cmake_minimum_required(VERSION 3.20)
project(udp3305s_control LANGUAGES CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "The instrument transport currently requires Linux USBTMC")
endif()

add_library(udp3305s STATIC
    src/linux_usbtmc.cpp
    src/power_supply.cpp
)
target_include_directories(udp3305s PUBLIC include)
target_compile_features(udp3305s PUBLIC cxx_std_20)
set_target_properties(udp3305s PROPERTIES CXX_EXTENSIONS OFF)
target_compile_options(udp3305s PRIVATE -Wall -Wextra -Wpedantic)
