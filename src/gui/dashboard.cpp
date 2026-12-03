#include "dashboard.hpp"
#include "imgui_internal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <span>

namespace prototype {
namespace {

struct Palette {
    ImVec4 active;
    ImVec4 current_limited;
    ImVec4 destructive;
    ImVec4 key_selection;
    ImVec4 selected_channel;
};

constexpr Palette dark{
    {0.52f, 0.82f, 0.67f, 1.0f}, {0.92f, 0.76f, 0.48f, 1.0f}, {0.97f, 0.63f, 0.59f, 1.0f},
    {0.60f, 0.81f, 0.99f, 1.0f}, {0.20f, 0.39f, 0.55f, 1.0f},
};
constexpr Palette light{
    {0.10f, 0.36f, 0.23f, 1.0f}, {0.45f, 0.26f, 0.05f, 1.0f}, {0.67f, 0.18f, 0.14f, 1.0f},
    {0.11f, 0.35f, 0.61f, 1.0f}, {0.67f, 0.81f, 0.93f, 1.0f},
};
constexpr std::array individual_outputs{Output::ch1, Output::ch2, Output::ch3};

struct Widgets {
    const Palette& colors;
    bool pointer_over_control = false;
    bool menu_open = false;

    bool observe()
    {
        const bool hovered = ImGui::IsMouseHoveringRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
        pointer_over_control |= hovered;
        return hovered;
    }

    bool button(const char* label, ImVec2 size = {})
    {
        const bool clicked = ImGui::Button(label, size);
        observe();
        return clicked;
    }

    bool checkbox(const char* id, bool& value)
    {
        const bool clicked = ImGui::Checkbox(id, &value);
        observe();
        return clicked;
    }
};

float button_width(const char* label)
{
    return ImGui::CalcTextSize(label).x + 2.0f * ImGui::GetStyle().FramePadding.x;
}

float lock_width()
{
    return std::ceil(ImGui::GetFontSize() * 0.8f);
}

void draw_lock_at(ImVec2 pos, ImVec4 color, bool locked)
{
    const float size = lock_width();
    const auto ink = ImGui::GetColorU32(color);
    auto* draw = ImGui::GetWindowDrawList();
    const float top = pos.y + size * 0.33f;
    if (locked) {
        draw->PathLineTo({pos.x + size * 0.23f, pos.y + size * 0.72f});
    }
    draw->PathArcTo({pos.x + size * 0.5f, top}, size * 0.27f, IM_PI, 2.0f * IM_PI);
    draw->PathLineTo({pos.x + size * 0.77f, pos.y + size * 0.72f});
    draw->PathStroke(ink, std::max(1.0f, size * 0.10f));
    draw->AddRectFilled({pos.x, pos.y + size * 0.55f},
        {pos.x + size, pos.y + size}, ink, 1.0f);
}

void draw_lock(ImVec4 color)
{
    const auto pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy({lock_width(), ImGui::GetFrameHeight()});
    draw_lock_at({pos.x, pos.y + std::floor((ImGui::GetFrameHeight() - lock_width()) * 0.5f)}, color, true);
}

float lock_travel()
{
    return std::ceil(lock_width() * 1.25f);
}

float lock_slider_width()
{
    return lock_width() + lock_travel() + 2.0f * ImGui::GetStyle().ItemInnerSpacing.x;
}

bool draw_lock_slider(Widgets& ui, Dashboard& dashboard, Channel& channel)
{
    const float height = ImGui::GetFrameHeight();
    const float travel = lock_travel();
    const auto start = ImGui::GetCursorScreenPos();
    const bool interactive = dashboard.can_control() && !ui.menu_open;
    ImGui::BeginDisabled(!interactive);
    ImGui::InvisibleButton("##lock-slide", {lock_slider_width(), height});
    ui.observe();
    const bool held = interactive && ImGui::IsItemActive();
    const bool hovered = interactive && ImGui::IsItemHovered();
    const float delta = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0f).x;
    const bool released = ImGui::IsItemDeactivated() && ImGui::IsMouseReleased(ImGuiMouseButton_Left);
    if (interactive && released && ImGui::IsWindowFocused() && !ImGui::GetIO().AppFocusLost &&
        (channel.locked ? -delta : delta) >= travel * 0.8f) {
        dashboard.toggle_lock(channel);
    }

    ImVec4 ink = channel.locked ? ui.colors.current_limited : ImGui::GetStyleColorVec4(ImGuiCol_Text);
    if (hovered || held) {
        const auto track = ImGui::GetColorU32({0.91f, 0.92f, 0.94f, 1.0f});
        ImGui::GetWindowDrawList()->AddRectFilled({start.x, start.y + 1.0f},
            {start.x + lock_slider_width(), start.y + height - 1.0f}, track, height * 0.5f);
        ink = {0.0f, 0.0f, 0.0f, 1.0f};
    } else if (!channel.locked) {
        ink.w *= 0.28f;
    }
    const float offset = std::clamp((channel.locked ? travel : 0.0f) + (held ? delta : 0.0f), 0.0f, travel);
    draw_lock_at({start.x + ImGui::GetStyle().ItemInnerSpacing.x + offset,
                     start.y + std::floor((height - lock_width()) * 0.5f)},
        ink, channel.locked && !held);
    ImGui::EndDisabled();
    if (!held) {
        ImGui::SetItemTooltip(channel.locked ? "Slide left to unlock %s" : "Slide right to lock %s", channel.name);
    }
    return held;
}

void same_line_at_right(float row_start, float row_width, float item_width)
{
    ImGui::SameLine();
    const auto cursor = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({std::max(cursor.x, row_start + row_width - item_width), cursor.y});
}

bool number_row(Widgets& ui, Dashboard& dashboard, Channel& channel, Setting setting,
    const char* label, const char* unit, bool* enabled = nullptr)
{
    auto& editor = dashboard.editor;
    auto& field = channel.setting(setting);
    const bool interactive = dashboard.can_control() && !ui.menu_open && !channel.locked;
    const auto& style = ImGui::GetStyle();
    const auto row = ImGui::GetCursorScreenPos();
    const float label_width = std::max(ImGui::CalcTextSize("I limit").x,
        ImGui::GetFrameHeight() + style.ItemInnerSpacing.x + ImGui::CalcTextSize("OCP").x);
    ImGui::PushID(label);
    ImGui::BeginDisabled(!interactive);
    if (enabled != nullptr) {
        bool value = dashboard.has_state() && *enabled;
        if (ui.checkbox("##enabled", value)) {
            *enabled = value;
        }
        ImGui::SameLine(0, style.ItemInnerSpacing.x);
    }

    const auto label_pos = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##label", {ImGui::CalcTextSize(label).x, ImGui::GetFrameHeight()});
    const bool label_hovered = ui.observe();
    ImGui::GetWindowDrawList()->AddText({label_pos.x, label_pos.y + style.FramePadding.y},
        ImGui::GetColorU32(ImGuiCol_Text), label);
    const bool clicked_label = interactive && ImGui::IsItemClicked();
    if (clicked_label) {
        editor.select(field);
        ImGui::SetKeyboardFocusHere();
    }

    ImGui::SameLine();
    const auto cursor = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({row.x + label_width + style.ItemSpacing.x, cursor.y});
    const float width = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(unit).x - style.ItemSpacing.x;
    bool apply = false;
    if (dashboard.has_state()) {
        const auto edit = edit_number("##value", field, editor, width, label_hovered, interactive);
        ui.pointer_over_control |= edit.hovered;
        if (clicked_label || edit.selected_now) {
            dashboard.shortcuts.select_field(channel, setting);
        }
        apply = edit.apply;
    } else {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("--");
        ImGui::SameLine(0, 0);
        ImGui::Dummy({width - ImGui::CalcTextSize("--").x, ImGui::GetFrameHeight()});
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("%s", unit);
    ImGui::PopID();
    return apply;
}

std::array<char, 32> measurement(std::optional<double> value, const char* format, const char* missing)
{
    std::array<char, 32> text{};
    if (value) {
        std::snprintf(text.data(), text.size(), format, *value);
    } else {
        std::snprintf(text.data(), text.size(), "%s", missing);
    }
    return text;
}

void draw_readings(const Dashboard& dashboard, const Channel& channel)
{
    auto reading = dashboard.has_state() ? channel.measured : udp3305s::Measurements{};
    if (dashboard.demo && !channel.output_on) {
        reading = {0.0, 0.0, 0.0};
    }
    const auto voltage = measurement(reading.volts, "%.2fV", "--.--V");
    const auto current = measurement(reading.amps, "%.3fA", "-.---A");
    const auto power = measurement(reading.watts, "%.2fW", "--.--W");
    const float base_size = ImGui::GetStyle().FontSizeBase;
    ImGui::PushFont(nullptr, base_size + 1.0f);
    ImGui::Text("%s %s", voltage.data(), current.data());
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::PushFont(nullptr, base_size - 1.0f);
    ImGui::TextDisabled("%s", power.data());
    ImGui::PopFont();
}

bool segment(Widgets& ui, const char* label, bool selected)
{
    if (selected) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    }
    const bool clicked = ui.button(label);
    if (selected) {
        ImGui::PopStyleColor();
    }
    return clicked;
}

void draw_regulation(const Palette& colors, Regulation regulation, bool show_selection, float segment_width)
{
    const auto start = ImGui::GetCursorScreenPos();
    const float height = ImGui::GetFrameHeight();
    ImGui::Dummy({2.0f * segment_width, height});

    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(start, {start.x + 2.0f * segment_width, start.y + height},
        ImGui::GetColorU32(ImGuiCol_FrameBg));
    if (show_selection) {
        const float selected_x = start.x + (regulation == Regulation::constant_current ? segment_width : 0.0f);
        draw->AddRectFilled({selected_x, start.y}, {selected_x + segment_width, start.y + height},
            ImGui::GetColorU32(ImGuiCol_ButtonActive));
    }

    for (const auto mode : {Regulation::constant_voltage, Regulation::constant_current}) {
        const bool cv = mode == Regulation::constant_voltage;
        const char* label = cv ? "CV" : "CC";
        const auto text_size = ImGui::CalcTextSize(label);
        const ImVec2 text_pos{
            start.x + (cv ? 0.0f : segment_width) + std::floor((segment_width - text_size.x) / 2.0f),
            start.y + std::floor((height - text_size.y) / 2.0f)};
        const auto color = show_selection && regulation == mode
            ? ImGui::GetColorU32(cv ? colors.active : colors.current_limited)
            : ImGui::GetColorU32(ImGuiCol_Text);
        draw->AddText(text_pos, color, label);
    }
}

float advance_auto_apply(Dashboard& dashboard, Channel& channel, double now, bool blocked)
{
    if (blocked || !channel.auto_apply || !channel.dirty() || !channel.edited_at) {
        return 0.0f;
    }
    const double elapsed = now - *channel.edited_at;
    const double delay = dashboard.preferences.auto_apply_delay_seconds;
    if (elapsed >= delay) {
        dashboard.apply(channel);
        return 0.0f;
    }
    return static_cast<float>(elapsed / delay);
}

void draw_auto_apply(Widgets& ui, Dashboard& dashboard, Channel& channel, double now, bool blocked)
{
    if (ui.checkbox("##auto-apply", channel.auto_apply)) {
        channel.edited_at = now;
    }
    ImGui::SetItemTooltip("Auto-apply after %.1f s without edits", dashboard.preferences.auto_apply_delay_seconds);
    const float progress = advance_auto_apply(dashboard, channel, now, blocked);
    if (progress > 0.0f) {
        const auto min = ImGui::GetItemRectMin();
        const auto max = ImGui::GetItemRectMax();
        const float inset = 2.0f;
        const ImVec4 fill{0.55f, 0.80f, 0.98f, 0.48f};
        const float fill_top = max.y - inset - progress * (max.y - min.y - 2.0f * inset);
        ImGui::GetWindowDrawList()->AddRectFilled({min.x + inset, fill_top},
            {max.x - inset, max.y - inset}, ImGui::GetColorU32(fill));
    }
}

bool invalid_draft(const Channel& channel, const DigitEditor& editor)
{
    return editor.has_invalid_text(channel.voltage) || editor.has_invalid_text(channel.current_limit) ||
        editor.has_invalid_text(channel.ovp) || editor.has_invalid_text(channel.ocp);
}

void draw_channel(Widgets& ui, Dashboard& dashboard, Channel& channel, float width, double now)
{
    auto& editor = dashboard.editor;
    const auto before = channel.draft();
    const auto start = ImGui::GetCursorScreenPos();
    const auto& style = ImGui::GetStyle();
    ImGui::AlignTextToFramePadding();
    if (dashboard.shortcuts.selected(channel)) {
        const auto text_width = ImGui::CalcTextSize(channel.name).x;
        const float side_padding = style.FramePadding.x;
        ImGui::GetWindowDrawList()->AddRectFilled({start.x - 2.0f, start.y},
            {start.x + text_width + side_padding, start.y + ImGui::GetFrameHeight()},
            ImGui::GetColorU32(ui.colors.selected_channel), style.FrameRounding);
    }
    ImGui::TextUnformatted(channel.name);
    ImGui::SameLine();
    const bool lock_held = draw_lock_slider(ui, dashboard, channel);
    const float segment_width = std::ceil(std::max(button_width("CV"), button_width("CC")));
    same_line_at_right(start.x, width, 2.0f * segment_width + style.ItemSpacing.x + button_width("-"));
    const bool show_regulation = dashboard.has_state() && channel.output_on &&
        (dashboard.demo || channel.regulation.has_value());
    draw_regulation(ui.colors, channel.regulation.value_or(Regulation::constant_voltage),
        show_regulation, segment_width);
    ImGui::SameLine();
    if (ui.button("-")) {
        channel.collapsed = true;
    }
    ImGui::SetItemTooltip("Collapse %s", channel.name);

    draw_readings(dashboard, channel);
    bool apply = number_row(ui, dashboard, channel, Setting::voltage, "V set", "V");
    apply |= number_row(ui, dashboard, channel, Setting::current, "I limit", "A");
    ImGui::Separator();
    ImGui::TextDisabled("Protection");
    if (dashboard.has_state() && (channel.ovp_tripped || channel.ocp_tripped)) {
        ImGui::SameLine();
        ImGui::TextColored(ui.colors.destructive, "%s tripped",
            channel.ovp_tripped && channel.ocp_tripped ? "OVP+OCP" : channel.ovp_tripped ? "OVP" : "OCP");
    }
    apply |= number_row(ui, dashboard, channel, Setting::ovp, "OVP", "V", &channel.ovp_enabled);
    apply |= number_row(ui, dashboard, channel, Setting::ocp, "OCP", "A", &channel.ocp_enabled);

    if (before != channel.draft()) {
        channel.edited_at = now;
    }
    const bool enabled = dashboard.has_state() && channel.output_on;
    ImGui::BeginDisabled(!dashboard.can_control() || channel.locked);
    if (enabled) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui.colors.active);
    }
    if (ui.button(!dashboard.has_state() ? "Output --###output" : enabled ? "Output ON###output" : "Output OFF###output")) {
        dashboard.switch_output(channel, !enabled);
    }
    if (enabled) {
        ImGui::PopStyleColor();
    }
    ImGui::EndDisabled();

    const bool blocked = !dashboard.can_control() || channel.locked || lock_held || invalid_draft(channel, editor);
    same_line_at_right(start.x, width, ImGui::GetFrameHeight() + style.ItemSpacing.x + button_width("Apply"));
    ImGui::BeginDisabled(!dashboard.can_control() || channel.locked);
    draw_auto_apply(ui, dashboard, channel, now, blocked);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(blocked || !dashboard.can_control() || !channel.dirty());
    apply |= ui.button("Apply");
    ImGui::EndDisabled();
    if (apply && !blocked && channel.dirty()) {
        dashboard.apply(channel);
    }
}

void draw_rail(Widgets& ui, Dashboard& dashboard, Channel& channel, float width, float height, double now)
{
    const auto start = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({start.x + std::floor((width - lock_slider_width()) * 0.5f), start.y});
    const bool lock_held = draw_lock_slider(ui, dashboard, channel);
    advance_auto_apply(dashboard, channel, now,
        !dashboard.can_control() || channel.locked || lock_held || invalid_draft(channel, dashboard.editor));
    std::array<char, 32> label;
    const bool on = dashboard.has_state() && channel.output_on;
    const char* regulation = channel.regulation == Regulation::constant_current ? "CC" : "CV";
    std::snprintf(label.data(), label.size(), ">\n%s\n%s%s###expand", channel.name,
        !dashboard.has_state() ? "--" : on ? "ON\n" : "OFF", on ? regulation : "");
    ImGui::PushStyleColor(ImGuiCol_Button, dashboard.shortcuts.selected(channel) ?
        ui.colors.selected_channel : ImVec4(0, 0, 0, 0));
    if (ui.button(label.data(), {width, height - ImGui::GetFrameHeightWithSpacing()})) {
        channel.collapsed = false;
    }
    ImGui::PopStyleColor();
    ImGui::SetItemTooltip("Expand %s", channel.name);
}

struct ModeChoice {
    Mode mode;
    const char* label;
    const char* description;
};

constexpr ModeChoice choices[] = {
    {Mode::independent, "IND", "Independent outputs"},
    {Mode::parallel, "PAR", "Out1 and Out2 in parallel"},
    {Mode::series, "SER", "Out1 and Out2 in series"},
};

float context_width(ShortcutContext context)
{
    if (context.output.empty()) {
        return 0.0f;
    }
    float width = ImGui::CalcTextSize(
        context.output.data(), context.output.data() + context.output.size()).x;
    width += ImGui::CalcTextSize(context.field.empty() ? " -" : " - ").x;
    if (!context.field.empty()) {
        width += ImGui::CalcTextSize(context.field.data(), context.field.data() + context.field.size()).x;
    }
    return width;
}

float toolbar_width(ShortcutContext context, const Dashboard& dashboard, double now)
{
    const auto& style = ImGui::GetStyle();
    float width = button_width("IND") + button_width("PAR") + button_width("SER") +
        button_width("Menu Error v") +
        button_width("Pin") + button_width("All off") +
        button_width("X") + (context.output.empty() ? 4.0f : 5.0f) * style.ItemSpacing.x + context_width(context);
    for (const auto& channel : dashboard.channels) {
        if (channel.lock_notice_until > now) {
            const auto name = channel.shortcut_name();
            width += ImGui::CalcTextSize(name.data(), name.data() + name.size()).x +
                lock_width() + style.ItemInnerSpacing.x + style.ItemSpacing.x;
        }
    }
    return width;
}

void draw_context(ShortcutContext context, const Palette& colors)
{
    if (context.output.size() == 3 && context.output.starts_with("Ch")) {
        ImGui::TextUnformatted("Ch");
        ImGui::SameLine(0, 0.0f);
        ImGui::TextColored(colors.key_selection, "%c", context.output.back());
    } else {
        ImGui::TextColored(colors.key_selection, "%.*s", static_cast<int>(context.output.size()), context.output.data());
    }
    ImGui::SameLine(0, 0.0f);
    if (context.field.empty()) {
        ImGui::TextDisabled(" -");
    } else {
        ImGui::Text(" - %.*s", static_cast<int>(context.field.size()), context.field.data());
    }
}

void draw_theme_menu(Dashboard& dashboard)
{
    if (ImGui::BeginMenu("Theme")) {
        if (ImGui::MenuItem("Dark", nullptr, dashboard.preferences.theme == Theme::dark)) {
            dashboard.preferences.theme = Theme::dark;
        }
        if (ImGui::MenuItem("Light", nullptr, dashboard.preferences.theme == Theme::light)) {
            dashboard.preferences.theme = Theme::light;
        }
        ImGui::EndMenu();
    }
}

void draw_connection_menu(Dashboard& dashboard)
{
    const auto& state = dashboard.connection;
    if (!ImGui::BeginMenu("Connection", !state.busy)) {
        return;
    }
    if (!dashboard.discovery_error.empty()) {
        ImGui::TextUnformatted(dashboard.discovery_error.c_str());
    } else if (dashboard.devices.empty()) {
        ImGui::TextDisabled("No USBTMC supply found");
    }
    for (const auto& device : dashboard.devices) {
        const bool connected = state.reading && state.device == device;
        if (ImGui::MenuItem(device.c_str(), nullptr, connected) && !connected) {
            dashboard.connect(device);
            break;
        }
    }
    if (ImGui::Selectable("Refresh devices", false, ImGuiSelectableFlags_NoAutoClosePopups)) {
        dashboard.scan_devices();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Disconnect", nullptr, false, state.reading.has_value() || !state.error.empty())) {
        dashboard.disconnect(false);
    }
    if (ImGui::MenuItem("Demo", nullptr, dashboard.demo) && !dashboard.demo) {
        dashboard.disconnect(true);
    }
    ImGui::Separator();
    ImGui::Checkbox("Auto-connect on startup", &dashboard.preferences.auto_connect);
    ImGui::SetItemTooltip("Reconnect to the last USB supply by serial number");
    ImGui::EndMenu();
}

void draw_settings(Dashboard& dashboard)
{
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({21.0f * ImGui::GetFontSize(), 0.0f});
    if (!ImGui::BeginPopupModal("Settings", nullptr,
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }

    auto& preferences = dashboard.preferences;
    ImGui::SetNextItemWidth(10.0f * ImGui::GetFontSize());
    ImGui::SliderFloat("Auto-apply delay", &preferences.auto_apply_delay_seconds,
        minimum_auto_apply_delay_seconds, maximum_auto_apply_delay_seconds, "%.1f s",
        ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
    ImGui::SeparatorText("Channel colors");
    for (std::size_t index = 0; index < individual_outputs.size(); ++index) {
        const auto& channel = dashboard.output(individual_outputs[index]);
        ImGui::SetNextItemWidth(16.7f * ImGui::GetFontSize());
        ImGui::ColorEdit4(channel.name, preferences.channel_tints[index].data(),
            ImGuiColorEditFlags_DisplayRGB | ImGuiColorEditFlags_Uint8 | ImGuiColorEditFlags_NoColorMarkers |
            ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf);
    }
    ImGui::Spacing();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - button_width("Done"));
    if (ImGui::Button("Done")) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

bool handle_menu_escape()
{
    const auto& gui = *ImGui::GetCurrentContext();
    if (gui.OpenPopupStack.empty()) {
        return false;
    }
    const auto owner = ImGui::GetID("##menu-escape");
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, ImGuiInputFlags_None, owner)) {
        ImGui::ClosePopupToLevel(gui.OpenPopupStack.Size - 1, true);
        // Keep a stationary mouse from reopening the submenu we just left.
        ImGui::SetNavCursorVisibleAfterMove();
    }
    return true;
}

void draw_menu(Widgets& ui, Dashboard& dashboard)
{
    const auto& state = dashboard.connection;
    const char* label = "Menu v###menu";
    if (state.busy) {
        label = "Menu Busy v###menu";
    } else if (state.reading) {
        label = "Menu USB v###menu";
        ImGui::PushStyleColor(ImGuiCol_Text, ui.colors.active);
    } else if (dashboard.demo) {
        label = "Menu Demo v###menu";
    } else if (!state.error.empty()) {
        label = "Menu Error v###menu";
    }
    const bool open = ui.button(label, {button_width("Menu Error v"), 0});
    if (state.reading && !state.busy) {
        ImGui::PopStyleColor();
    }
    if (state.identity) {
        ImGui::SetItemTooltip("%s (%s)\nSerial %s · firmware %s", state.identity->model.c_str(),
            state.device.c_str(), state.identity->serial.c_str(), state.identity->firmware.c_str());
    } else if (!dashboard.demo) {
        ImGui::SetItemTooltip("%s", state.busy ? "Waiting for instrument" : "Supply disconnected");
    }
    if (open) {
        dashboard.scan_devices();
        ImGui::OpenPopup("##toolbar-menu");
    }
    bool open_settings = false;
    if (ImGui::BeginPopup("##toolbar-menu")) {
        draw_theme_menu(dashboard);
        draw_connection_menu(dashboard);
        open_settings = ImGui::MenuItem("Settings");
        ImGui::EndPopup();
    }
    if (open_settings) {
        ImGui::OpenPopup("Settings");
    }
    ui.menu_open |= ImGui::IsPopupOpen("##toolbar-menu") || ImGui::IsPopupOpen("Settings");
}

bool draw_toolbar(Widgets& ui, Dashboard& dashboard, bool pin_supported, float width)
{
    const auto& style = ImGui::GetStyle();
    const float start = ImGui::GetCursorScreenPos().x;
    for (const auto& choice : choices) {
        if (choice.mode != Mode::independent) {
            ImGui::SameLine(0, 0.0f);
        }
        ImGui::BeginDisabled(!dashboard.can_control());
        if (segment(ui, choice.label, dashboard.has_state() && dashboard.mode == choice.mode)) {
            (void)dashboard.request_mode(choice.mode);
        }
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("%s", choice.description);
    }
    ImGui::SameLine();
    draw_menu(ui, dashboard);
    const auto context = dashboard.shortcuts.context();
    if (!context.output.empty()) {
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        draw_context(context, ui.colors);
    }
    for (const auto& channel : dashboard.channels) {
        if (channel.lock_notice_until > ImGui::GetTime()) {
            const auto name = channel.shortcut_name();
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(ui.colors.current_limited, "%.*s", static_cast<int>(name.size()), name.data());
            ImGui::SameLine(0, style.ItemInnerSpacing.x);
            draw_lock(ui.colors.current_limited);
        }
    }
    same_line_at_right(start, width, button_width("Pin") + button_width("All off") +
        button_width("X") + 2.0f * style.ItemSpacing.x);

    ImGui::BeginDisabled(!pin_supported);
    if (segment(ui, "Pin", dashboard.pinned)) {
        dashboard.pinned = !dashboard.pinned;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", pin_supported
            ? (dashboard.pinned ? "Unpin window" : "Keep window above other windows")
            : "Always on top is available on X11");
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!dashboard.can_control());
    ImGui::PushStyleColor(ImGuiCol_Text, ui.colors.destructive);
    if (ui.button("All off")) {
        dashboard.switch_all(SwitchAll::off);
    }
    ImGui::PopStyleColor();
    ImGui::EndDisabled();
    ImGui::SameLine();
    const bool close = ui.button("X");
    ImGui::SetItemTooltip("Close");
    return close;
}

} // namespace

void set_compact_style()
{
    auto& style = ImGui::GetStyle();
    style.FontSizeBase = 14.0f;
    style.WindowPadding = {7, 6};
    style.FramePadding = {5, 3};
    style.ItemSpacing = {5, 4};
    style.ItemInnerSpacing = {4, 4};
    style.CellPadding = {5, 0};
    style.WindowBorderSize = 0.0f;
    style.FrameRounding = 2.0f;
    set_theme(Theme::dark);
}

void set_theme(Theme theme)
{
    auto& style = ImGui::GetStyle();
    if (theme == Theme::light) {
        ImGui::StyleColorsLight();
        style.Colors[ImGuiCol_WindowBg] = {0.96f, 0.97f, 0.98f, 1.0f};
        style.Colors[ImGuiCol_FrameBg] = {0.88f, 0.90f, 0.92f, 1.0f};
        style.Colors[ImGuiCol_Button] = {0.84f, 0.88f, 0.92f, 1.0f};
        style.Colors[ImGuiCol_ButtonActive] = {0.65f, 0.79f, 0.92f, 1.0f};
        style.Colors[ImGuiCol_TextDisabled] = {0.34f, 0.38f, 0.42f, 1.0f};
        style.Colors[ImGuiCol_TextSelectedBg] = {0.09f, 0.28f, 0.54f, 1.0f};
        return;
    }
    ImGui::StyleColorsDark();
    style.Colors[ImGuiCol_WindowBg] = {0.09f, 0.10f, 0.11f, 1.0f};
    style.Colors[ImGuiCol_FrameBg] = {0.16f, 0.18f, 0.20f, 1.0f};
    style.Colors[ImGuiCol_FrameBgHovered] = {0.21f, 0.24f, 0.27f, 1.0f};
    style.Colors[ImGuiCol_FrameBgActive] = {0.22f, 0.26f, 0.31f, 1.0f};
    style.Colors[ImGuiCol_Button] = {0.18f, 0.20f, 0.22f, 1.0f};
    style.Colors[ImGuiCol_ButtonHovered] = {0.26f, 0.29f, 0.32f, 1.0f};
    style.Colors[ImGuiCol_ButtonActive] = {0.28f, 0.35f, 0.41f, 1.0f};
    style.Colors[ImGuiCol_TextDisabled] = {0.65f, 0.68f, 0.72f, 1.0f};
    style.Colors[ImGuiCol_TextSelectedBg] = {0.24f, 0.46f, 0.68f, 1.0f};
    style.Colors[ImGuiCol_TableBorderLight] = {0.27f, 0.30f, 0.33f, 1.0f};
    style.Colors[ImGuiCol_Separator] = style.Colors[ImGuiCol_TableBorderLight];
}

DrawResult draw(Dashboard& dashboard, bool pin_supported)
{
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::Begin("##supply", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse);

    const bool menu_open = handle_menu_escape();
    dashboard.shortcuts.process(dashboard, menu_open);
    const auto visible = dashboard.visible_outputs();
    const std::size_t count = visible.back() != nullptr ? visible.size() : visible.size() - 1;
    const auto channels = std::span(visible).first(count);
    const auto expanded = std::ranges::count_if(channels, [](const Channel* channel) { return !channel->collapsed; });
    const auto& style = ImGui::GetStyle();
    ImGui::PushFont(nullptr, style.FontSizeBase + 1.0f);
    const float readout_width = ImGui::CalcTextSize("33.00V 10.400A").x;
    const float readout_height = ImGui::GetTextLineHeightWithSpacing();
    ImGui::PopFont();
    ImGui::PushFont(nullptr, style.FontSizeBase - 1.0f);
    const float power_width = ImGui::CalcTextSize("343.20W").x;
    ImGui::PopFont();
    const float actions_width = button_width("Output OFF") + ImGui::GetFrameHeight() +
        button_width("Apply") + 2.0f * style.ItemSpacing.x;
    const float channel_width = std::max(readout_width + style.ItemSpacing.x + power_width, actions_width);
    const float dividers = (count - 1) * 2.0f * style.CellPadding.x;
    const float toolbar = toolbar_width(dashboard.shortcuts.context(), dashboard, ImGui::GetTime());
    const float rail_width = std::max(std::max(button_width("Out1"), lock_slider_width()),
        (toolbar - dividers - expanded * channel_width) / std::max(1.0f, float(count - expanded)));
    const float width = std::max(toolbar,
        expanded * channel_width + (count - expanded) * rail_width + dividers);
    const float body_height = expanded > 0
        ? 6.0f * ImGui::GetFrameHeightWithSpacing() + readout_height +
            ImGui::GetTextLineHeightWithSpacing() + style.ItemSpacing.y
        : ImGui::GetFrameHeightWithSpacing() + 4.0f * ImGui::GetTextLineHeightWithSpacing();

    Widgets ui{dashboard.preferences.theme == Theme::dark ? dark : light, false, menu_open};
    const bool close = draw_toolbar(ui, dashboard, pin_supported, width);
    const bool settings_open = ImGui::IsPopupOpen("Settings");
    const double now = ImGui::GetTime();
    if (settings_open) {
        // Give pending edits the full delay after leaving Settings.
        for (auto& channel : dashboard.channels) {
            if (channel.edited_at) {
                channel.edited_at = now;
            }
        }
    }
    ImGui::Separator();
    if (!dashboard.connection.error.empty() && !dashboard.demo) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui.colors.destructive);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
        ImGui::TextUnformatted(dashboard.connection.error.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    if (dashboard.connection.reading && dashboard.connection.reading->overtemperature) {
        ImGui::TextColored(ui.colors.destructive, "Overtemperature");
    }
    if (ImGui::BeginTable("channels", static_cast<int>(count),
            ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_NoPadOuterX,
            {width, body_height})) {
        for (const auto* channel : channels) {
            ImGui::TableSetupColumn(channel->name, ImGuiTableColumnFlags_WidthFixed,
                channel->collapsed ? rail_width : channel_width);
        }
        ImGui::TableNextRow();
        for (auto* channel : channels) {
            ImGui::TableNextColumn();
            const auto tint = std::ranges::find(individual_outputs, channel->id);
            if (tint != individual_outputs.end()) {
                const auto& color = dashboard.preferences.channel_tints[tint - individual_outputs.begin()];
                ImGui::TableSetBgColor(ImGuiTableBgTarget_CellBg,
                    ImGui::GetColorU32({color[0], color[1], color[2], color[3]}));
            }
            ImGui::PushID(channel->name);
            if (channel->collapsed) {
                draw_rail(ui, dashboard, *channel, rail_width, body_height, now);
            } else {
                draw_channel(ui, dashboard, *channel, channel_width, now);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    const bool start_drag = ImGui::IsWindowHovered() && !ui.pointer_over_control &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    ImVec2 size{std::ceil(width + 2.0f * style.WindowPadding.x),
        std::ceil(ImGui::GetCursorPosY() - style.ItemSpacing.y + style.WindowPadding.y)};
    if (settings_open) {
        const float settings_height = 8.0f * ImGui::GetFrameHeightWithSpacing() + 2.0f * style.WindowPadding.y;
        size.y = std::max(size.y, std::ceil(settings_height));
        draw_settings(dashboard);
    }
    if (ui.menu_open) {
        ImGui::SetKeyOwner(ImGuiKey_Escape, ImGui::GetID("##menu-escape"));
    }
    dashboard.editor.focus_requested = nullptr;
    ImGui::End();
    return {size, start_drag, close};
}

} // namespace prototype
