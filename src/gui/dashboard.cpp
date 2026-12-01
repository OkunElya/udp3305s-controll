#include "dashboard.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string_view>

namespace prototype {
namespace {

constexpr ImVec4 active{0.52f, 0.82f, 0.67f, 1.0f};
constexpr ImVec4 current_limited{0.92f, 0.76f, 0.48f, 1.0f};
constexpr ImVec4 destructive{0.97f, 0.63f, 0.59f, 1.0f};
constexpr ImVec4 invalid_field{0.33f, 0.20f, 0.20f, 1.0f};

int increment(const NumberField& field)
{
    return field.precision == 2 ? 10 : 1;
}

void format_value(char* buffer, std::size_t capacity, int value, int precision)
{
    const auto [end, error] = std::to_chars(
        buffer, buffer + capacity - 1, value / 1000.0, std::chars_format::fixed, precision);
    *(error == std::errc{} ? end : buffer) = '\0';
}

std::optional<int> read_value(std::string_view text, const NumberField& field)
{
    if (text.empty()) {
        return std::nullopt;
    }
    double value = 0.0;
    const auto end = text.data() + text.size();
    const auto [parsed, error] = std::from_chars(text.data(), end, value, std::chars_format::fixed);
    const double milliunits = value * 1000.0;
    if (error != std::errc{} || parsed != end || !std::isfinite(value) ||
        milliunits < 0.0 || milliunits > field.maximum + 0.000001) {
        return std::nullopt;
    }
    const int rounded = static_cast<int>(std::round(milliunits));
    if (std::abs(milliunits - rounded) > 0.000001 || rounded % increment(field) != 0) {
        return std::nullopt;
    }
    return rounded;
}

struct WheelInput {
    NumberField& field;
    float delta;
    bool coarse;
};

int adjust_with_wheel(ImGuiInputTextCallbackData* edit)
{
    auto& wheel = *static_cast<WheelInput*>(edit->UserData);
    wheel.field.wheel_remainder += wheel.delta;
    const int steps = static_cast<int>(wheel.field.wheel_remainder);
    wheel.field.wheel_remainder -= steps;
    if (steps == 0) {
        return 0;
    }
    const auto draft = std::string_view(edit->Buf, static_cast<std::size_t>(edit->BufTextLen));
    const int base = read_value(draft, wheel.field).value_or(wheel.field.applied);
    const int step = increment(wheel.field) * (wheel.coarse ? 10 : 1);
    const int next = std::clamp(base + steps * step, 0, wheel.field.maximum);
    std::array<char, 16> text;
    format_value(text.data(), text.size(), next, wheel.field.precision);
    edit->DeleteChars(0, edit->BufTextLen);
    edit->InsertChars(0, text.data());
    return 0;
}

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

bool number_row(const char* label, const char* unit, NumberField& field, bool* enabled = nullptr)
{
    const auto& style = ImGui::GetStyle();
    const auto row = ImGui::GetCursorScreenPos();
    const float label_width = std::max(ImGui::CalcTextSize("I limit").x,
        ImGui::GetFrameHeight() + style.ItemInnerSpacing.x + ImGui::CalcTextSize("OCP").x);
    ImGui::PushID(label);
    if (enabled == nullptr) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
    } else {
        ImGui::Checkbox(label, enabled);
    }
    ImGui::SameLine();
    const auto cursor = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({row.x + label_width + style.ItemSpacing.x, cursor.y});
    const float width = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(unit).x - style.ItemSpacing.x;
    const auto field_start = ImGui::GetCursorScreenPos();
    const auto field_end = ImVec2(field_start.x + width, field_start.y + ImGui::GetFrameHeight());
    const auto& io = ImGui::GetIO();
    WheelInput wheel{field, ImGui::IsMouseHoveringRect(field_start, field_end) ? io.MouseWheel : 0.0f,
        io.KeyShift};
    const bool invalid = !read_value(field.text.data(), field);
    if (invalid) {
        ImGui::PushStyleColor(ImGuiCol_FrameBg, invalid_field);
    }
    ImGui::SetNextItemWidth(width);
    const bool enter = ImGui::InputText("##value", field.text.data(), field.text.size(),
        ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_AutoSelectAll |
            ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackAlways,
        adjust_with_wheel, &wheel);
    if (invalid) {
        ImGui::PopStyleColor();
    }
    if (!ImGui::IsItemActive()) {
        field.wheel_remainder = 0.0f;
        if (invalid) {
            ImGui::SetItemTooltip("0 to %.*f %s", field.precision, field.maximum / 1000.0, unit);
        } else {
            ImGui::SetItemTooltip("Focus to adjust with the wheel. Hold Shift for 10x steps.");
        }
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", unit);
    ImGui::PopID();
    return enter;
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

void draw_channel(Channel& channel, float width)
{
    const float start = ImGui::GetCursorScreenPos().x;
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(channel.name);
    ImGui::SameLine();
    if (channel.output_on) {
        const auto color = std::string_view(channel.regulation) == "CC" ? current_limited : active;
        ImGui::TextColored(color, "%s", channel.regulation);
    } else {
        ImGui::TextDisabled("OFF");
    }
    same_line_at_right(start, width, button_width("-"));
    if (ImGui::Button("-")) {
        channel.collapsed = true;
    }
    ImGui::SetItemTooltip("Collapse %s", channel.name);

    draw_readings(channel);
    bool apply = number_row("V set", "V", channel.voltage);
    apply |= number_row("I limit", "A", channel.current_limit);

    ImGui::Separator();
    ImGui::TextDisabled("Protection");
    apply |= number_row("OVP", "V", channel.ovp, &channel.ovp_enabled);
    apply |= number_row("OCP", "A", channel.ocp, &channel.ocp_enabled);

    if (channel.output_on) {
        ImGui::PushStyleColor(ImGuiCol_Text, active);
    }
    const bool toggle_output = ImGui::Button(channel.output_on ? "Output ON###output" : "Output OFF###output");
    if (channel.output_on) {
        ImGui::PopStyleColor();
    }
    if (toggle_output) {
        channel.output_on = !channel.output_on;
    }

    const auto voltage = read_value(channel.voltage.text.data(), channel.voltage);
    const auto current = read_value(channel.current_limit.text.data(), channel.current_limit);
    const auto ovp = read_value(channel.ovp.text.data(), channel.ovp);
    const auto ocp = read_value(channel.ocp.text.data(), channel.ocp);
    const bool valid = voltage && current && ovp && ocp;
    const bool changed = voltage != channel.voltage.applied || current != channel.current_limit.applied ||
        ovp != channel.ovp.applied || ocp != channel.ocp.applied ||
        channel.ovp_enabled != channel.applied_ovp_enabled || channel.ocp_enabled != channel.applied_ocp_enabled;
    same_line_at_right(start, width, button_width("Apply"));
    ImGui::BeginDisabled(!valid || !changed);
    apply |= ImGui::Button("Apply");
    ImGui::EndDisabled();
    if (apply && valid && changed) {
        channel.voltage.accept(*voltage);
        channel.current_limit.accept(*current);
        channel.ovp.accept(*ovp);
        channel.ocp.accept(*ocp);
        channel.applied_ovp_enabled = channel.ovp_enabled;
        channel.applied_ocp_enabled = channel.ocp_enabled;
    }
}

void draw_rail(Channel& channel, float width, float height)
{
    std::array<char, 32> label;
    std::snprintf(label.data(), label.size(), ">\n%s\n%s%s###expand", channel.name,
        channel.output_on ? "ON\n" : "OFF", channel.output_on ? channel.regulation : "");
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    if (ImGui::Button(label.data(), {width, height})) {
        channel.collapsed = false;
    }
    ImGui::PopStyleColor();
    ImGui::SetItemTooltip("Expand %s", channel.name);
}

void draw_toolbar(Dashboard& dashboard, bool pin_supported, float width)
{
    const auto& style = ImGui::GetStyle();
    const float start = ImGui::GetCursorScreenPos().x;
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Prototype");
    same_line_at_right(start, width, button_width("Pin") + button_width("All off") + style.ItemSpacing.x);
    ImGui::BeginDisabled(!pin_supported);
    if (dashboard.pinned) {
        ImGui::PushStyleColor(ImGuiCol_Button, style.Colors[ImGuiCol_ButtonActive]);
    }
    const bool pin = ImGui::Button("Pin");
    if (dashboard.pinned) {
        ImGui::PopStyleColor();
    }
    if (pin) {
        dashboard.pinned = !dashboard.pinned;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        if (pin_supported) {
            ImGui::SetTooltip("%s", dashboard.pinned ? "Unpin window" : "Keep window above other windows");
        } else {
            ImGui::SetTooltip("Always on top is available on X11");
        }
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, destructive);
    if (ImGui::Button("All off")) {
        for (auto& channel : dashboard.channels) {
            channel.output_on = false;
        }
    }
    ImGui::PopStyleColor();
}

} // namespace

NumberField::NumberField(int value, int limit, int decimal_places)
    : applied(value), maximum(limit), precision(decimal_places)
{
    accept(value);
}

void NumberField::accept(int value)
{
    applied = value;
    format_value(text.data(), text.size(), value, precision);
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
    style.Colors[ImGuiCol_TableBorderLight] = {0.27f, 0.30f, 0.33f, 1.0f};
    style.Colors[ImGuiCol_Separator] = style.Colors[ImGuiCol_TableBorderLight];
}

ImVec2 draw(Dashboard& dashboard, bool pin_supported)
{
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::Begin("##supply", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse);

    const auto& style = ImGui::GetStyle();
    ImGui::PushFont(nullptr, style.FontSizeBase + 1.0f);
    const float readout_width = ImGui::CalcTextSize("33.00V 5.200A").x;
    const float readout_height = ImGui::GetTextLineHeightWithSpacing();
    ImGui::PopFont();
    ImGui::PushFont(nullptr, style.FontSizeBase - 1.0f);
    const float power_width = ImGui::CalcTextSize("171.60W").x;
    ImGui::PopFont();
    const float channel_width = readout_width + style.ItemSpacing.x + power_width;
    const auto count = dashboard.channels.size();
    const auto expanded = std::ranges::count(dashboard.channels, false, &Channel::collapsed);
    const float dividers = (count - 1) * 2.0f * style.CellPadding.x;
    const float toolbar_width = ImGui::CalcTextSize("Prototype").x + 2.0f * style.ItemSpacing.x +
        button_width("Pin") + button_width("All off");
    const float rail_width = std::max(button_width("CH1"), (toolbar_width - dividers) / count);
    const float width = expanded * channel_width + (count - expanded) * rail_width + dividers;
    const float body_height = expanded > 0
        ? 6.0f * ImGui::GetFrameHeightWithSpacing() + readout_height +
            ImGui::GetTextLineHeightWithSpacing() + style.ItemSpacing.y
        : 4.0f * ImGui::GetTextLineHeightWithSpacing();

    draw_toolbar(dashboard, pin_supported, width);
    ImGui::Separator();
    if (ImGui::BeginTable("channels", static_cast<int>(count),
            ImGuiTableFlags_SizingFixedFit | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_NoPadOuterX,
            {width, body_height})) {
        for (const auto& channel : dashboard.channels) {
            ImGui::TableSetupColumn(channel.name, ImGuiTableColumnFlags_WidthFixed,
                channel.collapsed ? rail_width : channel_width);
        }
        ImGui::TableNextRow();
        for (auto& channel : dashboard.channels) {
            ImGui::TableNextColumn();
            ImGui::PushID(channel.name);
            if (channel.collapsed) {
                draw_rail(channel, rail_width, body_height);
            } else {
                draw_channel(channel, channel_width);
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }

    const ImVec2 size{std::ceil(width + 2.0f * style.WindowPadding.x),
        std::ceil(ImGui::GetCursorPosY() - style.ItemSpacing.y + style.WindowPadding.y)};
    ImGui::End();
    return size;
}

} // namespace prototype
