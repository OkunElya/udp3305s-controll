#include "digit_editor.hpp"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <array>

namespace prototype {
namespace {

int highest_place(const NumberField& field)
{
    return field.maximum >= 10000 ? 10000 : 1000;
}

int lowest_place(const NumberField& field)
{
    return field.unit == Unit::volts ? 10 : 1;
}

struct NumberText {
    explicit NumberText(const NumberField& field)
        : whole_digits(highest_place(field) == 10000 ? 2 : 1)
    {
        const int precision = field.unit == Unit::volts ? 2 : 3;
        last_digit = whole_digits + precision;
        int place = highest_place(field);
        for (int i = 0; i <= last_digit; ++i) {
            if (i == whole_digits) {
                text[i] = '.';
            } else {
                text[i] = static_cast<char>('0' + field.draft / place % 10);
                place /= 10;
            }
        }
    }

    int digit_at(float x) const
    {
        if (x < 0.0f || x >= ImGui::CalcTextSize(text.data()).x) {
            return -1;
        }
        for (int digit = 0; digit < last_digit; ++digit) {
            if (x < digit_x(digit + 1)) {
                return digit == whole_digits ? digit + 1 : digit;
            }
        }
        return last_digit;
    }

    float digit_x(int digit) const
    {
        return ImGui::CalcTextSize(text.data(), text.data() + digit).x;
    }

    int index_of(int place) const
    {
        int index = whole_digits - 1;
        for (int p = 1000; p < place; p *= 10) {
            --index;
        }
        if (place < 1000) {
            index = whole_digits + 1;
            for (int p = 100; p > place; p /= 10) {
                ++index;
            }
        }
        return index;
    }

    int place_at(int digit) const
    {
        int place = whole_digits == 2 ? 10000 : 1000;
        for (int i = 0; i < digit; ++i) {
            if (i != whole_digits) {
                place /= 10;
            }
        }
        return place;
    }

    std::array<char, 12> text{};
    int whole_digits;
    int last_digit;
};

void step_value(NumberField& field, int place, int steps)
{
    field.draft = static_cast<int>(std::clamp(
        field.draft + static_cast<long long>(place) * steps, 0LL, static_cast<long long>(field.maximum)));
}

bool edit_from_keyboard(NumberField& field, DigitEditor& editor)
{
    int place = editor.selected_place(field);
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
        editor.select(field, std::min(place * 10, highest_place(field)));
    }
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
        editor.select(field, std::max(place / 10, lowest_place(field)));
    }
    place = editor.selected_place(field);
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
        step_value(field, place, 1);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
        step_value(field, place, -1);
    }
    for (int digit = 0; digit <= 9; ++digit) {
        if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_0 + digit), false) ||
            ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_Keypad0 + digit), false)) {
            const int previous = field.draft / place % 10;
            step_value(field, place, digit - previous);
            break;
        }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        field.draft = field.applied;
    }
    return ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
}

} // namespace

void DigitEditor::select(NumberField& field, int place)
{
    if (selected != &field || (place != 0 && selected_place(field) != place)) {
        wheel_remainder = 0.0f;
    }
    selected = &field;
    if (place != 0) {
        (field.unit == Unit::volts ? voltage_place : current_place) = place;
    }
}

int DigitEditor::selected_place(const NumberField& field) const
{
    const int place = field.unit == Unit::volts ? voltage_place : current_place;
    return std::clamp(place, lowest_place(field), highest_place(field));
}

NumberEdit edit_number(const char* id, NumberField& field, DigitEditor& editor,
    float width, bool label_hovered)
{
    const auto& style = ImGui::GetStyle();
    ImGui::InvisibleButton(id, {width, ImGui::GetFrameHeight()}, ImGuiButtonFlags_EnableNav);
    const auto lower = ImGui::GetItemRectMin();
    const auto upper = ImGui::GetItemRectMax();
    const ImVec2 origin{lower.x + style.FramePadding.x, lower.y + style.FramePadding.y};
    const bool hovered = ImGui::IsMouseHoveringRect(lower, upper);
    if (ImGui::IsItemClicked()) {
        const NumberText number(field);
        const int digit = number.digit_at(ImGui::GetIO().MousePos.x - origin.x);
        editor.select(field, digit < 0 ? 0 : number.place_at(digit));
    } else if (ImGui::IsItemFocused()) {
        editor.select(field);
    }

    const bool selected = editor.selected == &field;
    bool apply = false;
    if (selected) {
        if (hovered || label_hovered) {
            editor.wheel_remainder += ImGui::GetIO().MouseWheel;
            const int steps = static_cast<int>(editor.wheel_remainder);
            editor.wheel_remainder -= steps;
            step_value(field, editor.selected_place(field), steps);
        }
        if (ImGui::IsItemFocused()) {
            // Keep the arrows within the editor while Tab still navigates between controls.
            for (const ImGuiKey key : {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow,
                     ImGuiKey_DownArrow, ImGuiKey_Escape}) {
                ImGui::SetKeyOwner(key, ImGui::GetItemID());
            }
            apply = edit_from_keyboard(field, editor);
        }
    }

    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(lower, upper, ImGui::GetColorU32(
        selected ? ImGuiCol_FrameBgActive : hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg),
        style.FrameRounding);
    const NumberText number(field);
    if (selected) {
        const int digit = number.index_of(editor.selected_place(field));
        draw->AddRectFilled({origin.x + number.digit_x(digit), origin.y - 1.0f},
            {origin.x + number.digit_x(digit + 1), origin.y + ImGui::GetFontSize() + 1.0f},
            ImGui::GetColorU32(ImGuiCol_TextSelectedBg), 1.0f);
    }
    draw->AddText(origin, ImGui::GetColorU32(ImGuiCol_Text), number.text.data());
    if (!selected) {
        ImGui::SetItemTooltip("Click a digit, then use the wheel to adjust it.");
    }
    return {hovered, apply};
}

} // namespace prototype
