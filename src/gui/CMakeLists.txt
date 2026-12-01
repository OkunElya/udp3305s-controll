find_package(OpenGL REQUIRED)
find_package(Threads REQUIRED)

set(vendor "${PROJECT_SOURCE_DIR}/third_party")
set(GLFW_BUILD_DOCS OFF)
set(GLFW_BUILD_EXAMPLES OFF)
set(GLFW_BUILD_TESTS OFF)
set(GLFW_INSTALL OFF)
set(GLFW_LIBRARY_TYPE STATIC)
add_subdirectory("${vendor}/glfw" "${PROJECT_BINARY_DIR}/glfw" EXCLUDE_FROM_ALL)

set(imgui "${vendor}/imgui")
add_library(udp3305s_imgui STATIC
    "${imgui}/imgui.cpp"
    "${imgui}/imgui_draw.cpp"
    "${imgui}/imgui_tables.cpp"
    "${imgui}/imgui_widgets.cpp"
    "${imgui}/backends/imgui_impl_glfw.cpp"
    "${imgui}/backends/imgui_impl_opengl3.cpp"
)
target_include_directories(udp3305s_imgui SYSTEM PUBLIC "${imgui}" "${imgui}/backends")
target_link_libraries(udp3305s_imgui PUBLIC glfw PRIVATE "${CMAKE_DL_LIBS}")

file(READ "${imgui}/LICENSE.txt" imgui_license)
file(READ "${vendor}/glfw/LICENSE.md" glfw_license)
configure_file(licenses.hpp.in licenses.hpp @ONLY)

add_executable(udp3305s_control main.cpp dashboard.cpp dashboard_state.cpp
    digit_editor.cpp preferences.cpp shortcuts.cpp supply_session.cpp)
target_compile_features(udp3305s_control PRIVATE cxx_std_20)
target_compile_options(udp3305s_control PRIVATE -Wall -Wextra -Wpedantic)
target_include_directories(udp3305s_control PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(udp3305s_control PRIVATE udp3305s_imgui udp3305s OpenGL::GL Threads::Threads)
if(GLFW_BUILD_WAYLAND)
    target_sources(glfw PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/wayland_move.c")
    target_compile_definitions(udp3305s_control PRIVATE UDP3305S_HAVE_WAYLAND_MOVE)
endif()
set_target_properties(udp3305s_control PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")

install(TARGETS udp3305s_control RUNTIME DESTINATION bin COMPONENT prototype)
