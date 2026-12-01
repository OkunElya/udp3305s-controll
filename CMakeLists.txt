cmake_minimum_required(VERSION 3.20)
project(udp3305s_control LANGUAGES CXX)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "The instrument transport currently requires Linux USBTMC")
endif()

add_library(udp3305s STATIC
    src/linux_usbtmc.cpp
    src/power_supply.cpp
)
target_include_directories(udp3305s PUBLIC include)
target_compile_features(udp3305s PUBLIC cxx_std_20)
target_compile_options(udp3305s PRIVATE -Wall -Wextra -Wpedantic)

add_executable(udp3305s_cli src/main.cpp)
target_link_libraries(udp3305s_cli PRIVATE udp3305s)
target_compile_options(udp3305s_cli PRIVATE -Wall -Wextra -Wpedantic)

install(TARGETS udp3305s_cli RUNTIME DESTINATION bin)

option(UDP3305S_BUILD_GUI "Build the desktop prototype" ON)
if(UDP3305S_BUILD_GUI)
    add_subdirectory(src/gui)
endif()

include(CTest)
if(BUILD_TESTING)
    add_executable(udp3305s_tests tests/power_supply_tests.cpp)
    target_link_libraries(udp3305s_tests PRIVATE udp3305s)
    target_compile_options(udp3305s_tests PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME supply_protocol COMMAND udp3305s_tests)
endif()
