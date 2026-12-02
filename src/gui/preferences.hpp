#pragma once

#include <array>
#include <filesystem>
#include <string>

namespace prototype {

enum class Theme { dark, light };
enum class ConnectionPreference { disconnected, demo, usb };

struct Preferences {
    Theme theme = Theme::dark;
    ConnectionPreference connection = ConnectionPreference::disconnected;
    std::string serial;
    bool auto_connect = true;
    std::array<std::array<float, 4>, 3> channel_tints{{
        {0.0f, 1.0f, 1.0f, 0.08f},
        {1.0f, 1.0f, 0.0f, 0.08f},
        {1.0f, 0.0f, 1.0f, 0.08f},
    }};

    bool operator==(const Preferences&) const = default;
};

struct LoadedPreferences {
    Preferences value;
    bool migrated = false;
};

[[nodiscard]] std::filesystem::path preferences_path();
[[nodiscard]] LoadedPreferences load_preferences(const std::filesystem::path& path);
void save_preferences(const std::filesystem::path& path, const Preferences& preferences);

} // namespace prototype
