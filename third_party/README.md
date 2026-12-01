# Vendored desktop dependencies

The GUI build uses local copies of the following releases.

| Library | Release | Archive SHA-256 |
| --- | --- | --- |
| Dear ImGui | [v1.92.9b](https://github.com/ocornut/imgui/releases/tag/v1.92.9b) | `21d8a0a565e85dce943e375db00812c2f3f0ab21f3f0f7964e364a63422d7f99` |
| GLFW | [3.4](https://github.com/glfw/glfw/releases/tag/3.4) | `c038d34200234d071fae9345bc455e4a8f2f544ab60150765d7704e08f3dac01` |

The Dear ImGui directory contains the core sources and the GLFW and OpenGL 3 backends. The GLFW directory contains the library sources, CMake files, headers and Wayland protocol definitions. The included sources are unchanged from the release archives.

See [Dear ImGui’s license](imgui/LICENSE.txt) and [GLFW’s license](glfw/LICENSE.md).
