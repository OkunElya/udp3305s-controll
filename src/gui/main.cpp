#include "dashboard.hpp"
#include "licenses.hpp"

#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"

#include <GLFW/glfw3.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <string_view>

#ifdef UDP3305S_HAVE_WAYLAND_MOVE
extern "C" void udp3305s_wayland_move(GLFWwindow* window);
#endif

namespace {

void report_glfw_error(int code, const char* description)
{
    std::fprintf(stderr, "GLFW error %d: %s\n", code, description);
}

class WindowDrag {
public:
    void update(GLFWwindow* window, bool started)
    {
#ifdef UDP3305S_HAVE_WAYLAND_MOVE
        if (glfwGetPlatform() == GLFW_PLATFORM_WAYLAND) {
            if (started) {
                udp3305s_wayland_move(window);
            }
            return;
        }
#endif
        if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) != GLFW_PRESS) {
            active_ = false;
            return;
        }
        if (started) {
            glfwGetCursorPos(window, &anchor_x_, &anchor_y_);
            active_ = true;
        }
        if (active_) {
            double cursor_x = 0.0;
            double cursor_y = 0.0;
            glfwGetCursorPos(window, &cursor_x, &cursor_y);
            const int dx = static_cast<int>(std::lround(cursor_x - anchor_x_));
            const int dy = static_cast<int>(std::lround(cursor_y - anchor_y_));
            if (dx != 0 || dy != 0) {
                int x = 0;
                int y = 0;
                glfwGetWindowPos(window, &x, &y);
                glfwSetWindowPos(window, x + dx, y + dy);
            }
        }
    }

private:
    double anchor_x_ = 0.0;
    double anchor_y_ = 0.0;
    bool active_ = false;
};

void run(GLFWwindow* window)
{
    using Clock = std::chrono::steady_clock;
    const auto settings_path = prototype::preferences_path();
    auto [latest, migrated] = prototype::load_preferences(settings_path);
    auto dashboard = prototype::Dashboard{latest};
    prototype::set_theme(latest.theme);
    std::optional<Clock::time_point> save_at;
    if (migrated) {
        save_at = Clock::now();
    }
    if (settings_path.empty()) {
        std::fputs("Could not locate the user data directory for settings.\n", stderr);
    }
    const auto save = [&] {
        try {
            if (!settings_path.empty()) {
                prototype::save_preferences(settings_path, latest);
            }
        } catch (const std::exception& failure) {
            std::fprintf(stderr, "%s\n", failure.what());
        }
        save_at.reset();
    };
    WindowDrag drag;
    const bool pin_supported = glfwGetPlatform() == GLFW_PLATFORM_X11;
    bool pinned = false;
    bool shown = false;

    while (!glfwWindowShouldClose(window)) {
        glfwPollEvents();
        if (glfwGetWindowAttrib(window, GLFW_ICONIFIED)) {
            glfwWaitEventsTimeout(0.1);
            continue;
        }

        dashboard.synchronize();
        const auto theme = dashboard.preferences.theme;
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        const auto frame = prototype::draw(dashboard, pin_supported);
        drag.update(window, frame.start_drag);
        if (frame.close) {
            glfwSetWindowShouldClose(window, GLFW_TRUE);
        }
        ImGui::Render();

        const auto background = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(window, &width, &height);
        glViewport(0, 0, width, height);
        glClearColor(background.x, background.y, background.z, background.w);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window);

        int window_width = 0;
        int window_height = 0;
        glfwGetWindowSize(window, &window_width, &window_height);
        const int desired_width = static_cast<int>(frame.size.x);
        const int desired_height = static_cast<int>(frame.size.y);
        if (window_width != desired_width || window_height != desired_height) {
            glfwSetWindowSize(window, desired_width, desired_height);
        }
        if (!shown) {
            glfwShowWindow(window);
            shown = true;
        }
        if (pinned != dashboard.pinned) {
            pinned = dashboard.pinned;
            glfwSetWindowAttrib(window, GLFW_FLOATING, pinned ? GLFW_TRUE : GLFW_FALSE);
        }
        if (theme != dashboard.preferences.theme) {
            prototype::set_theme(dashboard.preferences.theme);
        }
        if (latest != dashboard.preferences) {
            latest = dashboard.preferences;
            save_at = Clock::now() + std::chrono::milliseconds{350};
        }
        if (save_at && Clock::now() >= *save_at) {
            save();
        }
        glfwWaitEventsTimeout(1.0 / 60.0);
    }
    if (save_at) {
        save();
    }
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc == 2 && std::string_view(argv[1]) == "--licenses") {
        std::fputs(third_party_licenses, stdout);
        return 0;
    }
    if (argc != 1) {
        std::fputs("Usage: udp3305s_control [--licenses]\n", stderr);
        return 1;
    }

    glfwSetErrorCallback(report_glfw_error);
    if (!glfwInit()) {
        return 1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
    glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    auto* window = glfwCreateWindow(580, 252, "UDP3305S-E", nullptr, nullptr);
    if (window == nullptr) {
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.Fonts->AddFontDefaultVector();
    prototype::set_compact_style();

    const bool platform_ready = ImGui_ImplGlfw_InitForOpenGL(window, true);
    const bool renderer_ready = platform_ready && ImGui_ImplOpenGL3_Init("#version 130");
    if (renderer_ready) {
        const float window_scale = ImGui_ImplGlfw_GetContentScaleForWindow(window);
        const float scale = window_scale > 0.0f ? window_scale : 1.0f;
        ImGui::GetStyle().ScaleAllSizes(scale);
        ImGui::GetStyle().FontScaleDpi = scale;
        run(window);
        ImGui_ImplOpenGL3_Shutdown();
    } else {
        std::fputs("Could not initialize the desktop rendering backend.\n", stderr);
    }
    if (platform_ready) {
        ImGui_ImplGlfw_Shutdown();
    }
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return renderer_ready ? 0 : 1;
}
