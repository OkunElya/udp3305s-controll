#include "dashboard.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <span>
#include <stdexcept>

namespace prototype {
namespace {

constexpr ImVec4 active{0.52f, 0.82f, 0.67f, 1.0f};
constexpr ImVec4 current_limited{0.92f, 0.76f, 0.48f, 1.0f};
constexpr ImVec4 destructive{0.97f, 0.63f, 0.59f, 1.0f};
constexpr ImVec4 key_selection{0.60f, 0.81f, 0.99f, 1.0f};
constexpr ImVec4 selected_channel{0.20f, 0.39f, 0.55f, 1.0f};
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

bool number_row(Widgets& ui, Dashboard& dashboard, Channel& channel, Setting setting,
    const char* label, const char* unit, bool* enabled = nullptr)
{
    auto& editor = dashboard.editor;
    auto& field = channel.setting(setting);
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
    const bool clicked_label = ImGui::IsItemClicked();
    if (clicked_label) {
        editor.select(field);
        ImGui::SetKeyboardFocusHere();
    }

    ImGui::SameLine();
    const auto cursor = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({row.x + label_width + style.ItemSpacing.x, cursor.y});
    const float width = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(unit).x - style.ItemSpacing.x;
    const auto edit = edit_number("##value", field, editor, width, label_hovered);
    ui.pointer_over_control |= edit.hovered;
    if (clicked_label || edit.selected_now) {
        dashboard.shortcuts.select_field(channel, setting);
    }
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

void draw_regulation(Regulation regulation, float segment_width)
{
    const auto start = ImGui::GetCursorScreenPos();
    const float height = ImGui::GetFrameHeight();
    ImGui::Dummy({2.0f * segment_width, height});

    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(start, {start.x + 2.0f * segment_width, start.y + height},
        ImGui::GetColorU32(ImGuiCol_FrameBg));
    const float selected_x = start.x + (regulation == Regulation::cc ? segment_width : 0.0f);
    draw->AddRectFilled({selected_x, start.y}, {selected_x + segment_width, start.y + height},
        ImGui::GetColorU32(ImGuiCol_ButtonActive));

    for (const auto mode : {Regulation::cv, Regulation::cc}) {
        const bool cv = mode == Regulation::cv;
        const char* label = cv ? "CV" : "CC";
        const auto text_size = ImGui::CalcTextSize(label);
        const ImVec2 text_pos{
            start.x + (cv ? 0.0f : segment_width) + std::floor((segment_width - text_size.x) / 2.0f),
            start.y + std::floor((height - text_size.y) / 2.0f)};
        const auto color = regulation == mode
            ? ImGui::GetColorU32(cv ? active : current_limited)
            : ImGui::GetColorU32(ImGuiCol_Text);
        draw->AddText(text_pos, color, label);
    }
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
    const auto start = ImGui::GetCursorScreenPos();
    const auto& style = ImGui::GetStyle();
    ImGui::AlignTextToFramePadding();
    if (dashboard.shortcuts.selected(channel)) {
        const auto text_width = ImGui::CalcTextSize(channel.name).x;
        const float side_padding = style.FramePadding.x;
        ImGui::GetWindowDrawList()->AddRectFilled({start.x - 2.0f, start.y},
            {start.x + text_width + side_padding, start.y + ImGui::GetFrameHeight()},
            ImGui::GetColorU32(selected_channel), style.FrameRounding);
    }
    ImGui::TextUnformatted(channel.name);
    const float segment_width = std::ceil(std::max(button_width("CV"), button_width("CC")));
    same_line_at_right(start.x, width, 2.0f * segment_width + style.ItemSpacing.x + button_width("-"));
    draw_regulation(channel.regulation, segment_width);
    ImGui::SameLine();
    if (ui.button("-")) {
        channel.collapsed = true;
    }
    ImGui::SetItemTooltip("Collapse %s", channel.name);

    draw_readings(channel);
    bool apply = number_row(ui, dashboard, channel, Setting::voltage, "V set", "V");
    apply |= number_row(ui, dashboard, channel, Setting::current, "I limit", "A");
    ImGui::Separator();
    ImGui::TextDisabled("Protection");
    apply |= number_row(ui, dashboard, channel, Setting::ovp, "OVP", "V", &channel.ovp_enabled);
    apply |= number_row(ui, dashboard, channel, Setting::ocp, "OCP", "A", &channel.ocp_enabled);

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
    same_line_at_right(start.x, width, ImGui::GetFrameHeight() + style.ItemSpacing.x + button_width("Apply"));
    draw_auto_apply(ui, channel, now, blocked);
    ImGui::SameLine();
    ImGui::BeginDisabled(blocked || !channel.dirty());
    apply |= ui.button("Apply");
    ImGui::EndDisabled();
    if (apply && !blocked && channel.dirty()) {
        channel.apply();
    }
}

void draw_rail(Widgets& ui, Dashboard& dashboard, Channel& channel, float width, float height, double now)
{
    advance_auto_apply(channel, now, invalid_draft(channel, dashboard.editor));
    std::array<char, 32> label;
    const char* regulation = channel.regulation == Regulation::cv ? "CV" : "CC";
    std::snprintf(label.data(), label.size(), ">\n%s\n%s%s###expand", channel.name,
        channel.output_on ? "ON\n" : "OFF", channel.output_on ? regulation : "");
    ImGui::PushStyleColor(ImGuiCol_Button, dashboard.shortcuts.selected(channel) ?
        selected_channel : ImVec4(0, 0, 0, 0));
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
    {Mode::independent, "IND", "Independent outputs"},
    {Mode::parallel, "PAR", "Out1 and Out2 in parallel"},
    {Mode::series, "SER", "Out1 and Out2 in series"},
};

float context_width(ShortcutContext context)
{
    if (context.output.empty()) {
        return ImGui::CalcTextSize("Demo").x;
    }
    float width = ImGui::CalcTextSize(
        context.output.data(), context.output.data() + context.output.size()).x;
    width += ImGui::CalcTextSize(context.field.empty() ? " -" : " - ").x;
    if (!context.field.empty()) {
        width += ImGui::CalcTextSize(context.field.data(), context.field.data() + context.field.size()).x;
    }
    return width;
}

float toolbar_width(ShortcutContext context)
{
    const auto& style = ImGui::GetStyle();
    return button_width("IND") + button_width("PAR") + button_width("SER") +
        button_width("Pin") + button_width("All off") +
        button_width("X") + 4.0f * style.ItemSpacing.x + context_width(context);
}

void draw_context(ShortcutContext context)
{
    if (context.output.empty()) {
        ImGui::TextDisabled("Demo");
        return;
    }
    if (context.output.size() == 4 && context.output.starts_with("Out")) {
        ImGui::TextUnformatted("Out");
        ImGui::SameLine(0, 0.0f);
        ImGui::TextColored(key_selection, "%c", context.output.back());
    } else {
        ImGui::TextColored(key_selection, "%.*s", static_cast<int>(context.output.size()), context.output.data());
    }
    ImGui::SameLine(0, 0.0f);
    if (context.field.empty()) {
        ImGui::TextDisabled(" -");
    } else {
        ImGui::Text(" - %.*s", static_cast<int>(context.field.size()), context.field.data());
    }
}

bool draw_toolbar(Widgets& ui, Dashboard& dashboard, bool pin_supported, float width)
{
    const auto& style = ImGui::GetStyle();
    const float start = ImGui::GetCursorScreenPos().x;
    for (const auto& choice : choices) {
        if (choice.mode != Mode::independent) {
            ImGui::SameLine(0, 0.0f);
        }
        if (segment(ui, choice.label, dashboard.mode == choice.mode)) {
            dashboard.set_mode(choice.mode);
        }
        ImGui::SetItemTooltip("%s", choice.description);
    }
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    draw_context(dashboard.shortcuts.context());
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

Channel& Dashboard::output(Output target)
{
    return channels[static_cast<std::size_t>(target)];
}

std::array<Channel*, 3> Dashboard::visible_outputs()
{
    if (mode == Mode::independent) {
        return {&output(Output::ch1), &output(Output::ch2), &output(Output::ch3)};
    }
    return {&output(mode == Mode::parallel ? Output::parallel : Output::series), &output(Output::ch3), nullptr};
}

void Dashboard::set_mode(Mode next)
{
    if (mode == next) {
        return;
    }
    mode = next;
    shortcuts.reset();
    editor.clear();
    for (auto& channel : channels) {
        channel.edited_at.reset();
    }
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

NumberField& Channel::setting(Setting field)
{
    switch (field) {
        case Setting::voltage: return voltage;
        case Setting::current: return current_limit;
        case Setting::ovp: return ovp;
        case Setting::ocp: return ocp;
    }
    throw std::invalid_argument("Unknown prototype setting");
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

    dashboard.shortcuts.process(dashboard);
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
    const float toolbar = toolbar_width(dashboard.shortcuts.context());
    const float rail_width = std::max(button_width("Out1"),
        (toolbar - dividers - expanded * channel_width) / std::max(1.0f, float(count - expanded)));
    const float width = std::max(toolbar,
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
                draw_rail(ui, dashboard, *channel, rail_width, body_height, ImGui::GetTime());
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
