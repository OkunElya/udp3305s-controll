// Compile with the pinned GLFW target for access to its Wayland protocol objects.
#include "internal.h"
#include "xdg-shell-client-protocol.h"

void udp3305s_wayland_move(GLFWwindow* handle)
{
    _GLFWwindow* window = (_GLFWwindow*) handle;
    if (_glfw.wl.pointerFocus != window || !_glfw.wl.seat ||
        glfwGetMouseButton(handle, GLFW_MOUSE_BUTTON_LEFT) != GLFW_PRESS)
    {
        return;
    }

    struct xdg_toplevel* toplevel = window->wl.xdg.toplevel;
    if (window->wl.libdecor.frame)
    {
        toplevel = libdecor_frame_get_xdg_toplevel(window->wl.libdecor.frame);
    }
    if (toplevel)
    {
        xdg_toplevel_move(toplevel, _glfw.wl.seat, _glfw.wl.serial);
    }
}
