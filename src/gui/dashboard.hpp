#pragma once

#include "imgui.h"

#include <array>

namespace prototype {

struct NumberField {
    NumberField(int value, int maximum, int precision);
    void accept(int value);

    int applied;
    int maximum;
    int precision;
    std::array<char, 16> text{};
    float wheel_remainder = 0.0f;
};

struct Channel {
    const char* name;
    bool output_on;
    const char* regulation;
    double measured_volts;
    double measured_amps;
    NumberField voltage;
    NumberField current_limit;
    NumberField ovp;
    NumberField ocp;
    bool ovp_enabled;
    bool ocp_enabled;
    bool collapsed = false;
    bool applied_ovp_enabled = ovp_enabled;
    bool applied_ocp_enabled = ocp_enabled;
};

struct Dashboard {
    std::array<Channel, 3> channels{{
        {"CH1", true, "CV", 5.00, 0.120, {5000, 33000, 2}, {800, 5200, 3},
            {6000, 33000, 2}, {1000, 5200, 3}, true, true},
        {"CH2", true, "CC", 2.81, 0.250, {3300, 33000, 2}, {250, 5200, 3},
            {4000, 33000, 2}, {500, 5200, 3}, true, false},
        {"CH3", false, "CV", 1.80, 0.090, {1800, 6000, 2}, {300, 3000, 3},
            {2500, 6000, 2}, {500, 3000, 3}, true, false},
    }};
    bool pinned = false;
};

void set_compact_style();
[[nodiscard]] ImVec2 draw(Dashboard& dashboard, bool pin_supported);

} // namespace prototype
