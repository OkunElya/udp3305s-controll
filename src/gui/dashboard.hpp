#pragma once

#include "digit_editor.hpp"
#include "imgui.h"
#include "preferences.hpp"
#include "shortcuts.hpp"
#include "supply_session.hpp"

#include <array>
#include <optional>

namespace prototype {

using Mode = udp3305s::SupplyMode;
using Output = udp3305s::Output;
using Regulation = udp3305s::Regulation;

struct Channel {
    Channel(Output output, const char* label, int volts, int amps, int ovp_limit, int ocp_limit,
        bool ovp_on, bool ocp_on, std::optional<Regulation> mode, double measured_v, double measured_a);

    Output id;
    const char* name;
    bool output_on;
    std::optional<Regulation> regulation;
    udp3305s::Measurements measured;
    NumberField voltage;
    NumberField current_limit;
    NumberField ovp;
    NumberField ocp;
    bool ovp_enabled;
    bool ocp_enabled;
    bool collapsed = false;
    bool applied_ovp_enabled = ovp_enabled;
    bool applied_ocp_enabled = ocp_enabled;
    bool ovp_tripped = false;
    bool ocp_tripped = false;
    bool auto_apply = false;
    bool locked = false;
    double lock_notice_until = 0.0;
    std::optional<double> edited_at = std::nullopt;

    [[nodiscard]] std::string_view shortcut_name() const;
    [[nodiscard]] bool reject_locked();
    [[nodiscard]] std::array<int, 6> draft() const;
    [[nodiscard]] bool dirty() const;
    [[nodiscard]] NumberField& setting(Setting field);
    void apply();
    void discard();
    void update(const udp3305s::OutputState& state);
};

struct Dashboard {
    explicit Dashboard(Preferences preferences);
    Dashboard(const Dashboard&) = delete;
    Dashboard& operator=(const Dashboard&) = delete;

    std::array<Channel, 5> channels;
    [[nodiscard]] Channel& output(Output target);
    [[nodiscard]] std::array<Channel*, 3> visible_outputs();
    [[nodiscard]] bool has_state() const { return demo || connection.reading.has_value(); }
    [[nodiscard]] bool can_control() const { return has_state() && !connection.busy; }
    void synchronize();
    void scan_devices();
    void connect(const std::filesystem::path& device);
    void disconnect(bool use_demo);
    [[nodiscard]] bool request_mode(Mode next, std::optional<Output> select = {});
    void switch_output(Channel& channel, bool enabled);
    void switch_all(SwitchAll action);
    void toggle_lock(Channel& channel);
    void apply(Channel& channel);

    DigitEditor editor;
    Shortcuts shortcuts;
    Mode mode = Mode::independent;
    Preferences preferences;
    SessionState connection;
    std::vector<std::filesystem::path> devices;
    std::string discovery_error;
    bool demo = false;
    bool pinned = false;

private:
    bool submit(SupplyCommand command);
    void reset_selection();
    void reset_edits();
    SupplySession session_;
    std::optional<Output> select_after_mode_change_;
};

struct DrawResult {
    ImVec2 size;
    bool start_drag;
    bool close;
};

void set_compact_style();
void set_theme(Theme theme);
[[nodiscard]] DrawResult draw(Dashboard& dashboard, bool pin_supported);

} // namespace prototype
