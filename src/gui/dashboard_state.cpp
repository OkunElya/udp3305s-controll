#include "dashboard.hpp"

#include "udp3305s/linux_usbtmc.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace prototype {
namespace {

std::array<Channel, 5> demo_channels()
{
    using enum Regulation;
    return {{
        {Output::ch1, "Out1", 5000, 800, 6000, 1000, true, true, constant_voltage, 5.00, 0.120},
        {Output::ch2, "Out2", 3300, 250, 4000, 500, true, false, constant_current, 2.81, 0.250},
        {Output::ch3, "Out3", 1800, 300, 2500, 500, true, false, {}, 1.80, 0.090},
        {Output::parallel, "PAR", 5000, 1500, 6000, 2000, true, true, {}, 5.00, 0.370},
        {Output::series, "SER", 12000, 800, 15000, 1100, true, true, {}, 12.00, 0.240},
    }};
}

template <typename T>
void update_draft(T& draft, T& applied, T value)
{
    if (draft == applied) {
        draft = value;
    }
    applied = value;
}

void update_field(NumberField& field, double value)
{
    const double scaled = std::round(value * 1000.0);
    if (scaled < 0 || scaled > std::numeric_limits<int>::max()) {
        throw std::invalid_argument("Invalid instrument setpoint");
    }
    update_draft(field.draft, field.applied, static_cast<int>(scaled));
}

template <typename T>
std::optional<T> changed(T draft, T applied)
{
    return draft == applied ? std::nullopt : std::optional{draft};
}

} // namespace

Channel::Channel(Output output, const char* label, int volts, int amps, int ovp_limit, int ocp_limit,
    bool ovp_on, bool ocp_on, std::optional<Regulation> mode, double measured_v, double measured_a)
    : id(output), name(label), output_on(mode.has_value()), regulation(mode),
      measured{measured_v, measured_a, measured_v * measured_a},
      voltage(volts, udp3305s::entry_limits(output).millivolts, Unit::volts),
      current_limit(amps, udp3305s::entry_limits(output).milliamps, Unit::amps),
      ovp(ovp_limit, voltage.maximum, Unit::volts), ocp(ocp_limit, current_limit.maximum, Unit::amps),
      ovp_enabled(ovp_on), ocp_enabled(ocp_on)
{
}

std::array<int, 6> Channel::draft() const
{
    return {voltage.draft, current_limit.draft, ovp.draft, ocp.draft, ovp_enabled, ocp_enabled};
}

NumberField& Channel::setting(Setting field)
{
    switch (field) {
        case Setting::voltage: return voltage;
        case Setting::current: return current_limit;
        case Setting::ovp: return ovp;
        case Setting::ocp: return ocp;
    }
    throw std::invalid_argument("Unknown output setting");
}

bool Channel::dirty() const
{
    return draft() != std::array<int, 6>{voltage.applied, current_limit.applied, ovp.applied,
        ocp.applied, applied_ovp_enabled, applied_ocp_enabled};
}

void Channel::apply()
{
    for (auto* field : {&voltage, &current_limit, &ovp, &ocp}) {
        field->applied = field->draft;
    }
    applied_ovp_enabled = ovp_enabled;
    applied_ocp_enabled = ocp_enabled;
    edited_at.reset();
}

void Channel::discard()
{
    for (auto* field : {&voltage, &current_limit, &ovp, &ocp}) {
        field->draft = field->applied;
    }
    ovp_enabled = applied_ovp_enabled;
    ocp_enabled = applied_ocp_enabled;
    edited_at.reset();
}

void Channel::update(const udp3305s::OutputState& state)
{
    output_on = state.enabled;
    regulation = state.regulation;
    measured = state.measured;
    ovp_tripped = state.overvoltage.tripped;
    ocp_tripped = state.overcurrent.tripped;
    update_draft(ovp_enabled, applied_ovp_enabled, state.overvoltage.enabled);
    update_draft(ocp_enabled, applied_ocp_enabled, state.overcurrent.enabled);
    update_field(voltage, state.setpoints.volts);
    update_field(current_limit, state.setpoints.amps);
    update_field(ovp, state.overvoltage.threshold);
    update_field(ocp, state.overcurrent.threshold);
}

Dashboard::Dashboard(Preferences saved) : channels(demo_channels()), preferences(std::move(saved))
{
    demo = preferences.connection == ConnectionPreference::demo;
    if (preferences.connection == ConnectionPreference::usb) {
        (void)submit(Reconnect{preferences.serial});
    }
}

Channel& Dashboard::output(Output target)
{
    return *std::ranges::find(channels, target, &Channel::id);
}

std::array<Channel*, 3> Dashboard::visible_outputs()
{
    if (mode == Mode::independent) {
        return {&output(Output::ch1), &output(Output::ch2), &output(Output::ch3)};
    }
    return {&output(mode == Mode::parallel ? Output::parallel : Output::series), &output(Output::ch3), nullptr};
}

void Dashboard::reset_selection()
{
    shortcuts.reset();
    editor.clear();
    for (auto& channel : channels) {
        channel.edited_at.reset();
    }
}

void Dashboard::reset_edits()
{
    reset_selection();
    for (auto& channel : channels) {
        channel.discard();
    }
}

void Dashboard::synchronize()
{
    auto next = session_.state();
    if (next.reading && (!connection.reading || next.reading->sampled_at != connection.reading->sampled_at)) {
        const auto& reading = *next.reading;
        if (!connection.reading) {
            reset_edits();
        } else if (reading.mode != mode) {
            reset_selection();
        }
        mode = reading.mode;
        const auto* selected = editor.selected;
        const int before = selected ? selected->draft : 0;
        for (const auto& state : reading.outputs) {
            output(state.output).update(state);
        }
        if (selected && editor.selection == DigitEditor::Selection::all && before != selected->draft) {
            editor.select_all(*editor.selected);
        }
    } else if (!next.reading && connection.reading) {
        reset_edits();
    }
    if (select_after_mode_change_ && !next.busy) {
        if (next.reading && next.error.empty()) {
            shortcuts.select_output(output(*select_after_mode_change_));
        }
        select_after_mode_change_.reset();
    }
    if (next.identity) {
        preferences.connection = ConnectionPreference::usb;
        preferences.serial = next.identity->serial;
    }
    connection = std::move(next);
}

bool Dashboard::submit(SupplyCommand command)
{
    if (!session_.submit(std::move(command))) {
        return false;
    }
    connection.busy = true;
    connection.error.clear();
    return true;
}

void Dashboard::scan_devices()
{
    try {
        devices = udp3305s::discover_usb_supplies();
        discovery_error.clear();
    } catch (const std::exception& failure) {
        devices.clear();
        discovery_error = failure.what();
    }
}

void Dashboard::connect(const std::filesystem::path& path)
{
    if (submit(Connect{path})) {
        demo = false;
        connection.reading.reset();
        connection.identity.reset();
        reset_edits();
        for (auto& channel : channels) {
            channel.auto_apply = false;
        }
    }
}

void Dashboard::disconnect(bool use_demo)
{
    if (submit(Disconnect{})) {
        demo = use_demo;
        preferences.connection = demo ? ConnectionPreference::demo : ConnectionPreference::disconnected;
        preferences.serial.clear();
        connection.reading.reset();
        connection.identity.reset();
        mode = Mode::independent;
        reset_edits();
        if (demo) {
            channels = demo_channels();
        }
    }
}

bool Dashboard::request_mode(Mode next, std::optional<Output> select)
{
    if (!can_control()) {
        return false;
    }
    if (mode == next) {
        return true;
    }
    if (demo) {
        mode = next;
        reset_selection();
        return true;
    }
    if (submit(next)) {
        select_after_mode_change_ = select;
    }
    return false;
}

void Dashboard::switch_output(Channel& channel, bool enabled)
{
    if (!can_control()) {
        return;
    }
    if (demo) {
        channel.output_on = enabled;
    } else {
        (void)submit(SwitchOutput{channel.id, enabled});
    }
}

void Dashboard::switch_all(SwitchAll action)
{
    if (!can_control()) {
        return;
    }
    if (!demo) {
        (void)submit(action);
        return;
    }
    const auto visible = visible_outputs();
    const bool any_on = std::ranges::any_of(visible, [](const Channel* channel) {
        return channel && channel->output_on;
    });
    const bool on = action == SwitchAll::on || (action == SwitchAll::toggle && !any_on);
    for (auto& channel : channels) {
        channel.output_on = on && std::ranges::find(visible, &channel) != visible.end();
    }
}

void Dashboard::apply(Channel& channel)
{
    if (!can_control() || !channel.dirty()) {
        return;
    }
    if (demo) {
        channel.apply();
        return;
    }
    const udp3305s::OutputSettingsRequest settings{
        changed(channel.voltage.draft, channel.voltage.applied),
        changed(channel.current_limit.draft, channel.current_limit.applied),
        {changed(channel.ovp.draft, channel.ovp.applied), changed(channel.ovp_enabled, channel.applied_ovp_enabled)},
        {changed(channel.ocp.draft, channel.ocp.applied), changed(channel.ocp_enabled, channel.applied_ocp_enabled)},
    };
    if (submit(ApplySettings{channel.id, settings})) {
        channel.edited_at.reset();
    }
}

} // namespace prototype
