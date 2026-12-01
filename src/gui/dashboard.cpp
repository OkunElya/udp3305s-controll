#include "dashboard.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <span>

namespace prototype {
namespace {

constexpr ImVec4 active{0.52f, 0.82f, 0.67f, 1.0f};
constexpr ImVec4 current_limited{0.92f, 0.76f, 0.48f, 1.0f};
constexpr ImVec4 destructive{0.97f, 0.63f, 0.59f, 1.0f};
constexpr ImVec4 key_selection{0.60f, 0.81f, 0.99f, 1.0f};
constexpr double auto_apply_seconds = 2.0;

struct Widgets {
    bool pointer_over_control = false;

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

void same_line_at_right(float row_start, float row_width, float item_width)
{
    ImGui::SameLine();
    const auto cursor = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({std::max(cursor.x, row_start + row_width - item_width), cursor.y});
}

bool number_row(Widgets& ui, DigitEditor& editor, const char* label, const char* unit,
    NumberField& field, bool* enabled = nullptr)
{
    const auto& style = ImGui::GetStyle();
    const auto row = ImGui::GetCursorScreenPos();
    const float label_width = std::max(ImGui::CalcTextSize("I limit").x,
        ImGui::GetFrameHeight() + style.ItemInnerSpacing.x + ImGui::CalcTextSize("OCP").x);
    ImGui::PushID(label);
    if (enabled != nullptr) {
        ui.checkbox("##enabled", *enabled);
        ImGui::SameLine(0, style.ItemInnerSpacing.x);
    }

    const auto label_pos = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##label", {ImGui::CalcTextSize(label).x, ImGui::GetFrameHeight()});
    const bool label_hovered = ui.observe();
    ImGui::GetWindowDrawList()->AddText({label_pos.x, label_pos.y + style.FramePadding.y},
        ImGui::GetColorU32(ImGuiCol_Text), label);
    if (ImGui::IsItemClicked()) {
        editor.select(field);
        ImGui::SetKeyboardFocusHere();
    }

    ImGui::SameLine();
    const auto cursor = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({row.x + label_width + style.ItemSpacing.x, cursor.y});
    const float width = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(unit).x - style.ItemSpacing.x;
    const auto edit = edit_number("##value", field, editor, width, label_hovered);
    ui.pointer_over_control |= edit.hovered;
    ImGui::SameLine();
    ImGui::TextDisabled("%s", unit);
    ImGui::PopID();
    return edit.apply;
}

void draw_readings(const Channel& channel)
{
    const double voltage = channel.output_on ? channel.measured_volts : 0.0;
    const double current = channel.output_on ? channel.measured_amps : 0.0;
    const float base_size = ImGui::GetStyle().FontSizeBase;
    ImGui::PushFont(nullptr, base_size + 1.0f);
    ImGui::Text("%.2fV %.3fA", voltage, current);
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::PushFont(nullptr, base_size - 1.0f);
    ImGui::TextDisabled("%.2fW", voltage * current);
    ImGui::PopFont();
}

bool segment(Widgets& ui, const char* label, bool selected, ImVec2 size = {})
{
    if (selected) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    }
    const bool clicked = ui.button(label, size);
    if (selected) {
        ImGui::PopStyleColor();
    }
    return clicked;
}

void draw_regulation(Widgets& ui, Channel& channel)
{
    const float side = ImGui::GetFrameHeight();
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 0.0f);
    for (const auto mode : {Regulation::cv, Regulation::cc}) {
        const bool cv = mode == Regulation::cv;
        const bool selected = channel.regulation == mode;
        if (selected) {
            ImGui::PushStyleColor(ImGuiCol_Text, cv ? active : current_limited);
        }
        const bool clicked = segment(ui, cv ? "CV" : "CC", selected, {side, side});
        if (selected) {
            ImGui::PopStyleColor();
        }
        if (clicked) {
            channel.regulation = mode;
        }
        ImGui::SetItemTooltip(cv ? "Simulate constant voltage" : "Simulate constant current");
        if (cv) {
            ImGui::SameLine(0, 0.0f);
        }
    }
    ImGui::PopStyleVar();
}

float advance_auto_apply(Channel& channel, double now, bool blocked = false)
{
    if (blocked || !channel.auto_apply || !channel.dirty()) {
        channel.edited_at.reset();
        return 0.0f;
    }
    if (!channel.edited_at) {
        channel.edited_at = now;
    }
    const double elapsed = now - *channel.edited_at;
    if (elapsed >= auto_apply_seconds) {
        channel.apply();
        return 0.0f;
    }
    return static_cast<float>(elapsed / auto_apply_seconds);
}

void draw_auto_apply(Widgets& ui, Channel& channel, double now, bool blocked)
{
    if (ui.checkbox("##auto-apply", channel.auto_apply)) {
        channel.edited_at.reset();
    }
    ImGui::SetItemTooltip("Auto-apply after 2 seconds without edits");
    const float progress = advance_auto_apply(channel, now, blocked);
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
    const float start = ImGui::GetCursorScreenPos().x;
    const auto& style = ImGui::GetStyle();
    ImGui::AlignTextToFramePadding();
    if (dashboard.shortcuts.selected(channel)) {
        ImGui::TextColored(key_selection, "%s", channel.name);
    } else {
        ImGui::TextUnformatted(channel.name);
    }
    same_line_at_right(start, width, 2.0f * ImGui::GetFrameHeight() + style.ItemSpacing.x + button_width("-"));
    draw_regulation(ui, channel);
    ImGui::SameLine();
    if (ui.button("-")) {
        channel.collapsed = true;
    }
    ImGui::SetItemTooltip("Collapse %s", channel.name);

    draw_readings(channel);
    bool apply = number_row(ui, editor, "V set", "V", channel.voltage);
    apply |= number_row(ui, editor, "I limit", "A", channel.current_limit);
    ImGui::Separator();
    ImGui::TextDisabled("Protection");
    apply |= number_row(ui, editor, "OVP", "V", channel.ovp, &channel.ovp_enabled);
    apply |= number_row(ui, editor, "OCP", "A", channel.ocp, &channel.ocp_enabled);

    if (before != channel.draft()) {
        channel.edited_at = now;
    }
    if (channel.output_on) {
        ImGui::PushStyleColor(ImGuiCol_Text, active);
    }
    const bool toggle = ui.button(channel.output_on ? "Output ON###output" : "Output OFF###output");
    if (channel.output_on) {
        ImGui::PopStyleColor();
    }
    if (toggle) {
        channel.output_on = !channel.output_on;
    }

    const bool blocked = invalid_draft(channel, editor);
    same_line_at_right(start, width, ImGui::GetFrameHeight() + style.ItemSpacing.x + button_width("Apply"));
    draw_auto_apply(ui, channel, now, blocked);
    ImGui::SameLine();
    ImGui::BeginDisabled(blocked || !channel.dirty());
    apply |= ui.button("Apply");
    ImGui::EndDisabled();
    if (apply && !blocked && channel.dirty()) {
        channel.apply();
    }
}

void draw_rail(Widgets& ui, const DigitEditor& editor, Channel& channel, float width, float height, double now)
{
    advance_auto_apply(channel, now, invalid_draft(channel, editor));
    std::array<char, 32> label;
    const char* regulation = channel.regulation == Regulation::cv ? "CV" : "CC";
    std::snprintf(label.data(), label.size(), ">\n%s\n%s%s###expand", channel.name,
        channel.output_on ? "ON\n" : "OFF", channel.output_on ? regulation : "");
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    if (ui.button(label.data(), {width, height})) {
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
    {Mode::independent, "IND", "Independent channels"},
    {Mode::parallel, "PAR", "CH1 and CH2 in parallel"},
    {Mode::series, "SER", "CH1 and CH2 in series"},
};

float toolbar_width()
{
    const auto& style = ImGui::GetStyle();
    return button_width("IND") + button_width("PAR") + button_width("SER") +
        ImGui::CalcTextSize("Demo").x + button_width("Pin") + button_width("All off") +
        button_width("X") + ImGui::CalcTextSize("C1PVD").x + 5.0f * style.ItemSpacing.x;
}

bool draw_toolbar(Widgets& ui, Dashboard& dashboard, bool pin_supported, float width)
{
    const auto& style = ImGui::GetStyle();
    const float start = ImGui::GetCursorScreenPos().x;
    for (const auto& choice : choices) {
        if (choice.mode != Mode::independent) {
            ImGui::SameLine(0, 0.0f);
        }
        if (segment(ui, choice.label, dashboard.mode == choice.mode) && dashboard.mode != choice.mode) {
            dashboard.mode = choice.mode;
            dashboard.shortcuts.reset();
            for (auto& channel : dashboard.channels) {
                channel.edited_at.reset();
            }
        }
        ImGui::SetItemTooltip("%s", choice.description);
    }
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Demo");
    const auto keys = dashboard.shortcuts.display();
    if (!keys.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(key_selection, "%.*s", static_cast<int>(keys.size()), keys.data());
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
    ImGui::PushStyleColor(ImGuiCol_Text, destructive);
    if (ui.button("All off")) {
        dashboard.all_off();
    }
    ImGui::PopStyleColor();
    ImGui::SameLine();
    const bool close = ui.button("X");
    ImGui::SetItemTooltip("Close");
    return close;
}

} // namespace

Channel& Dashboard::channel_for_key(int index)
{
    if (index >= 2 || mode == Mode::independent) {
        return channels[index];
    }
    return channels[mode == Mode::parallel ? 3 : 4];
}

void Dashboard::all_off()
{
    for (auto& channel : channels) {
        channel.output_on = false;
    }
}

std::array<int, 6> Channel::draft() const
{
    return {voltage.draft, current_limit.draft, ovp.draft, ocp.draft, ovp_enabled, ocp_enabled};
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

void set_compact_style()
{
    ImGui::StyleColorsDark();
    auto& style = ImGui::GetStyle();
    style.FontSizeBase = 14.0f;
    style.WindowPadding = {7, 6};
    style.FramePadding = {5, 3};
    style.ItemSpacing = {5, 4};
    style.ItemInnerSpacing = {4, 4};
    style.CellPadding = {5, 0};
    style.WindowBorderSize = 0.0f;
    style.FrameRounding = 2.0f;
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

    std::array<Channel*, 3> visible{&dashboard.channel_for_key(0), &dashboard.channel_for_key(1),
        &dashboard.channel_for_key(2)};
    std::size_t count = visible.size();
    if (dashboard.mode != Mode::independent) {
        visible = {visible[0], visible[2], nullptr};
        count = 2;
    }
    const auto channels = std::span(visible).first(count);
    dashboard.shortcuts.process(dashboard, channels);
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
    const float rail_width = std::max(button_width("CH1"),
        (toolbar_width() - dividers - expanded * channel_width) / std::max(1.0f, float(count - expanded)));
    const float width = std::max(toolbar_width(),
        expanded * channel_width + (count - expanded) * rail_width + dividers);
    const float body_height = expanded > 0
        ? 6.0f * ImGui::GetFrameHeightWithSpacing() + readout_height +
            ImGui::GetTextLineHeightWithSpacing() + style.ItemSpacing.y
        : 4.0f * ImGui::GetTextLineHeightWithSpacing();

    Widgets ui;
    const bool close = draw_toolbar(ui, dashboard, pin_supported, width);
    ImGui::Separator();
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
            ImGui::PushID(channel->name);
            if (channel->collapsed) {
                draw_rail(ui, dashboard.editor, *channel, rail_width, body_height, ImGui::GetTime());
            } else {
                draw_channel(ui, dashboard, *channel, channel_width, ImGui::GetTime());
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    const bool start_drag = ImGui::IsWindowHovered() && !ui.pointer_over_control &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    const ImVec2 size{std::ceil(width + 2.0f * style.WindowPadding.x),
        std::ceil(ImGui::GetCursorPosY() - style.ItemSpacing.y + style.WindowPadding.y)};
    dashboard.editor.focus_requested = nullptr;
    ImGui::End();
    return {size, start_drag, close};
}

} // namespace prototype
