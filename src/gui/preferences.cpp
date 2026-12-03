#include "preferences.hpp"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <system_error>
#include <utility>

#include <pwd.h>
#include <unistd.h>

namespace prototype {
namespace {

std::optional<Preferences> read_preferences(const std::filesystem::path& path)
{
    Preferences result;
    std::ifstream input(path);
    input.imbue(std::locale::classic());
    std::string format, theme, connection;
    if (!(input >> format >> theme >> connection >> std::quoted(result.serial)) ||
        (format != "udp3305s-settings-v1" && format != "udp3305s-settings-v2") ||
        (theme != "dark" && theme != "light")) {
        return std::nullopt;
    }

    result.theme = theme == "light" ? Theme::light : Theme::dark;
    if (connection == "usb" && !result.serial.empty()) {
        result.connection = ConnectionPreference::usb;
    } else if (connection == "demo") {
        result.connection = ConnectionPreference::demo;
    } else if (connection != "disconnected") {
        return std::nullopt;
    }
    if (format == "udp3305s-settings-v2") {
        int auto_connect;
        if (!(input >> auto_connect) || (auto_connect != 0 && auto_connect != 1)) {
            return std::nullopt;
        }
        result.auto_connect = auto_connect == 1;
    }
    for (auto& color : result.channel_tints) {
        for (auto& component : color) {
            if (!(input >> component) || !std::isfinite(component) || component < 0.0f || component > 1.0f) {
                return std::nullopt;
            }
        }
    }
    // Keep the existing fields readable by older versions.
    std::string setting;
    float delay;
    if (input >> setting && setting == "auto_apply_delay_seconds" && input >> delay &&
        delay >= minimum_auto_apply_delay_seconds && delay <= maximum_auto_apply_delay_seconds) {
        result.auto_apply_delay_seconds = delay;
    }
    return result;
}

} // namespace

std::filesystem::path preferences_path()
{
    namespace fs = std::filesystem;
    if (const char* data = std::getenv("XDG_DATA_HOME"); data && fs::path(data).is_absolute()) {
        return fs::path(data) / "udp3305s_control" / "settings";
    }

    fs::path home;
    if (const char* path = std::getenv("HOME"); path && fs::path(path).is_absolute()) {
        home = path;
    } else if (const auto* account = ::getpwuid(::getuid()); account && fs::path(account->pw_dir).is_absolute()) {
        home = account->pw_dir;
    } else {
        return {};
    }
    return home / ".local" / "share" / "udp3305s_control" / "settings";
}

LoadedPreferences load_preferences(const std::filesystem::path& path)
{
    if (path.empty()) {
        return {};
    }
    if (auto saved = read_preferences(path)) {
        return {std::move(*saved)};
    }

    std::error_code error;
    if (!std::filesystem::exists(path, error) && !error) {
        const auto executable = std::filesystem::read_symlink("/proc/self/exe", error);
        if (!error) {
            if (auto legacy = read_preferences(executable.parent_path() / "udp3305s_control.settings")) {
                return {std::move(*legacy), true};
            }
        }
    }
    return {};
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
    data << "udp3305s-settings-v2\n" << (preferences.theme == Theme::light ? "light" : "dark")
         << '\n' << connection << ' ' << std::quoted(preferences.serial) << '\n'
         << (preferences.auto_connect ? 1 : 0) << '\n'
         << std::setprecision(std::numeric_limits<float>::max_digits10);
    for (const auto& color : preferences.channel_tints) {
        data << color[0] << ' ' << color[1] << ' ' << color[2] << ' ' << color[3] << '\n';
    }
    data << "auto_apply_delay_seconds " << preferences.auto_apply_delay_seconds << '\n';
    const auto contents = data.str();
    std::filesystem::create_directories(path.parent_path());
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
