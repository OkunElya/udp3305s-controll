#pragma once

#include "digit_editor.hpp"
#include "imgui.h"
#include "shortcuts.hpp"

#include <array>
#include <optional>

namespace prototype {

enum class Regulation { cv, cc };
enum class Mode { independent, parallel, series };
enum class Output { ch1, ch2, ch3, parallel, series };

struct Channel {
    const char* name;
    bool output_on;
    Regulation regulation;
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
    bool auto_apply = false;
    std::optional<double> edited_at = std::nullopt;

    [[nodiscard]] std::array<int, 6> draft() const;
    [[nodiscard]] bool dirty() const;
    [[nodiscard]] NumberField& setting(Setting field);
    void apply();
};

struct Dashboard {
    Dashboard() = default;
    Dashboard(const Dashboard&) = delete;
    Dashboard& operator=(const Dashboard&) = delete;

    std::array<Channel, 5> channels{{
        {"Out1", true, Regulation::cv, 5.00, 0.120, {5000, 33000, Unit::volts}, {800, 5200, Unit::amps},
            {6000, 33000, Unit::volts}, {1000, 5200, Unit::amps}, true, true},
        {"Out2", true, Regulation::cc, 2.81, 0.250, {3300, 33000, Unit::volts}, {250, 5200, Unit::amps},
            {4000, 33000, Unit::volts}, {500, 5200, Unit::amps}, true, false},
        {"Out3", false, Regulation::cv, 1.80, 0.090, {1800, 6000, Unit::volts}, {300, 3000, Unit::amps},
            {2500, 6000, Unit::volts}, {500, 3000, Unit::amps}, true, false},
        {"PAR", false, Regulation::cv, 5.00, 0.370, {5000, 33000, Unit::volts}, {1500, 10400, Unit::amps},
            {6000, 33000, Unit::volts}, {2000, 10400, Unit::amps}, true, true},
        {"SER", false, Regulation::cv, 12.00, 0.240, {12000, 66000, Unit::volts}, {800, 5200, Unit::amps},
            {15000, 66000, Unit::volts}, {1100, 5200, Unit::amps}, true, true},
    }};
    [[nodiscard]] Channel& output(Output target);
    [[nodiscard]] std::array<Channel*, 3> visible_outputs();
    void set_mode(Mode next);
    void all_off();

    DigitEditor editor;
    Shortcuts shortcuts;
    Mode mode = Mode::independent;
    bool pinned = false;
};

struct DrawResult {
    ImVec2 size;
    bool start_drag;
    bool close;
};

void set_compact_style();
[[nodiscard]] DrawResult draw(Dashboard& dashboard, bool pin_supported);

} // namespace prototype
