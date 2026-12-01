#include "preferences.hpp"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <system_error>

#include <unistd.h>

namespace prototype {

std::filesystem::path preferences_path()
{
    const auto executable = std::filesystem::read_symlink("/proc/self/exe");
    return executable.parent_path() / "udp3305s_control.settings";
}

Preferences load_preferences(const std::filesystem::path& path)
{
    Preferences result;
    std::ifstream input(path);
    input.imbue(std::locale::classic());
    std::string format, theme, connection;
    if (!(input >> format >> theme >> connection >> std::quoted(result.serial)) ||
        format != "udp3305s-settings-v1" || (theme != "dark" && theme != "light")) {
        return {};
    }

    result.theme = theme == "light" ? Theme::light : Theme::dark;
    if (connection == "usb" && !result.serial.empty()) {
        result.connection = ConnectionPreference::usb;
    } else if (connection == "demo") {
        result.connection = ConnectionPreference::demo;
    } else if (connection != "disconnected") {
        return {};
    }
    for (auto& color : result.channel_tints) {
        for (auto& component : color) {
            if (!(input >> component) || !std::isfinite(component) || component < 0.0f || component > 1.0f) {
                return {};
            }
        }
    }
    return result;
}

void save_preferences(const std::filesystem::path& path, const Preferences& preferences)
{
    const char* connection = "disconnected";
    if (preferences.connection == ConnectionPreference::usb) {
        connection = "usb";
    } else if (preferences.connection == ConnectionPreference::demo) {
        connection = "demo";
    }
    std::ostringstream data;
    data.imbue(std::locale::classic());
    data << "udp3305s-settings-v1\n" << (preferences.theme == Theme::light ? "light" : "dark")
         << '\n' << connection << ' ' << std::quoted(preferences.serial) << '\n'
         << std::setprecision(std::numeric_limits<float>::max_digits10);
    for (const auto& color : preferences.channel_tints) {
        data << color[0] << ' ' << color[1] << ' ' << color[2] << ' ' << color[3] << '\n';
    }
    const auto contents = data.str();
    auto temporary = path.string() + ".XXXXXX";
    const int fd = ::mkstemp(temporary.data());
    if (fd < 0) {
        throw std::system_error(errno, std::generic_category(), "Create settings file");
    }
    if (std::FILE* file = ::fdopen(fd, "wb")) {
        const auto written = std::fwrite(contents.data(), 1, contents.size(), file);
        const int close_result = std::fclose(file);
        if (written == contents.size() && close_result == 0) {
            if (::rename(temporary.c_str(), path.c_str()) == 0) {
                return;
            }
        }
    } else {
        ::close(fd);
    }
    const int error = errno;
    ::unlink(temporary.c_str());
    throw std::system_error(error, std::generic_category(), "Save settings");
}

} // namespace prototype
