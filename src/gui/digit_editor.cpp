#include "digit_editor.hpp"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <string_view>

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

constexpr std::size_t text_capacity = 24;
using Selection = DigitEditor::Selection;

void update_replacement(NumberField& field, DigitEditor& editor)
{
    const auto text = std::string_view(editor.replacement);
    editor.replacement_valid = false;
    if (text.empty()) {
        return;
    }

    double value = 0.0;
    const auto end = text.data() + text.size();
    const auto [parsed, error] = std::from_chars(text.data(), end, value, std::chars_format::fixed);
    const double scaled = value * 1000.0;
    if (error != std::errc{} || parsed != end || !std::isfinite(scaled) ||
        scaled < 0.0 || scaled > field.maximum + 0.000001) {
        return;
    }
    const int rounded = static_cast<int>(std::round(scaled));
    if (std::abs(scaled - rounded) <= 0.000001 && rounded % lowest_place(field) == 0) {
        field.draft = rounded;
        editor.replacement_valid = true;
    }
}

void paste(NumberField& field, DigitEditor& editor)
{
    const auto* clipboard = ImGui::GetClipboardText();
    if (clipboard == nullptr) {
        return;
    }
    auto text = std::string_view(clipboard);
    const auto first = text.find_first_not_of(" \t\r\n");
    const auto last = text.find_last_not_of(" \t\r\n");
    if (first == text.npos || last - first + 1 > text_capacity) {
        return;
    }
    text = text.substr(first, last - first + 1);
    if (editor.selection == Selection::digit || editor.replacement_valid) {
        editor.replacement_start = field.draft;
    }
    editor.selection = Selection::text;
    editor.replacement = text;
    update_replacement(field, editor);
}

bool edit_from_keyboard(NumberField& field, DigitEditor& editor)
{
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_A)) {
        editor.select_all(field);
        return false;
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C)) {
        const NumberText number(field);
        ImGui::SetClipboardText(editor.selection == Selection::digit ? number.text.data() :
            editor.replacement.c_str());
        return false;
    }
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V)) {
        paste(field, editor);
        return false;
    }

    const auto& io = ImGui::GetIO();
    if (io.KeyCtrl || io.KeyAlt || io.KeySuper) {
        return false;
    }
    int place = editor.selected_place(field);
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) {
        editor.select(field, std::min(place * 10, highest_place(field)));
    }
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) {
        editor.select(field, std::max(place / 10, lowest_place(field)));
    }
    place = editor.selected_place(field);
    if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
        editor.select(field, place);
        step_value(field, place, 1);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
        editor.select(field, place);
        step_value(field, place, -1);
    }

    for (const ImWchar character : io.InputQueueCharacters) {
        const bool numeral = character >= '0' && character <= '9';
        if (editor.selection == Selection::digit && numeral) {
            const int previous = field.draft / place % 10;
            step_value(field, place, character - '0' - previous);
        } else if (editor.selection != Selection::digit && (numeral || character == '.')) {
            if (editor.selection == Selection::all) {
                editor.replacement.clear();
                editor.selection = Selection::text;
            }
            if (editor.replacement.size() < text_capacity) {
                editor.replacement += static_cast<char>(character);
                update_replacement(field, editor);
            }
        }
    }
    if (editor.selection != Selection::digit && ImGui::IsKeyPressed(ImGuiKey_Backspace)) {
        if (editor.selection == Selection::all) {
            editor.replacement.clear();
            editor.selection = Selection::text;
        } else if (!editor.replacement.empty()) {
            editor.replacement.pop_back();
        }
        update_replacement(field, editor);
    }
    const bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
        ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false);
    if (enter && !editor.has_invalid_text(field)) {
        editor.select(field, place);
        return true;
    }
    return false;
}

} // namespace

void DigitEditor::select(NumberField& field, int place)
{
    if (selected != &field || (place != 0 && selected_place(field) != place)) {
        wheel_remainder = 0.0f;
    }
    if (selected != &field || place != 0) {
        if (selected != nullptr && has_invalid_text(*selected)) {
            selected->draft = replacement_start;
        }
        selection = Selection::digit;
    }
    selected = &field;
    if (place != 0) {
        (field.unit == Unit::volts ? voltage_place : current_place) = place;
    }
}

void DigitEditor::select_all(NumberField& field, bool request_focus)
{
    select(field);
    if (selection == Selection::digit) {
        replacement = NumberText(field).text.data();
        replacement_valid = true;
    }
    if (replacement_valid) {
        replacement_start = field.draft;
    }
    selection = Selection::all;
    if (request_focus) {
        focus_requested = &field;
    }
}

void DigitEditor::clear()
{
    if (selected != nullptr && has_invalid_text(*selected)) {
        selected->draft = replacement_start;
    }
    selected = nullptr;
    focus_requested = nullptr;
    selection = Selection::digit;
    wheel_remainder = 0.0f;
}

bool DigitEditor::has_invalid_text(const NumberField& field) const
{
    return selected == &field && selection != Selection::digit && !replacement_valid;
}

int DigitEditor::selected_place(const NumberField& field) const
{
    const int place = field.unit == Unit::volts ? voltage_place : current_place;
    return std::clamp(place, lowest_place(field), highest_place(field));
}

NumberEdit edit_number(const char* id, NumberField& field, DigitEditor& editor,
    float width, bool label_hovered, bool interactive)
{
    const auto& style = ImGui::GetStyle();
    const bool requested = interactive && editor.focus_requested == &field;
    if (requested) {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::InvisibleButton(id, {width, ImGui::GetFrameHeight()}, ImGuiButtonFlags_EnableNav);
    const auto lower = ImGui::GetItemRectMin();
    const auto upper = ImGui::GetItemRectMax();
    const ImVec2 origin{lower.x + style.FramePadding.x, lower.y + style.FramePadding.y};
    const bool hovered = ImGui::IsMouseHoveringRect(lower, upper);
    const bool clicked = interactive && ImGui::IsItemClicked();
    const bool newly_focused = interactive && editor.focus_requested == nullptr && ImGui::IsItemFocused() &&
        editor.selected != &field;
    if (clicked) {
        const NumberText number(field);
        const int digit = number.digit_at(ImGui::GetIO().MousePos.x - origin.x);
        editor.select(field, digit < 0 ? 0 : number.place_at(digit));
    } else if (interactive && editor.focus_requested == nullptr && ImGui::IsItemFocused()) {
        editor.select(field);
    }

    const bool selected = editor.selected == &field;
    const bool focused = requested || (editor.focus_requested == nullptr && ImGui::IsItemFocused());
    bool apply = false;
    if (selected && interactive) {
        if (hovered || label_hovered || (focused && ImGui::IsWindowHovered())) {
            editor.wheel_remainder += ImGui::GetIO().MouseWheel;
            const int steps = static_cast<int>(editor.wheel_remainder);
            editor.wheel_remainder -= steps;
            if (steps != 0) {
                const int place = editor.selected_place(field);
                editor.select(field, place);
                step_value(field, place, steps);
            }
        }
        if (focused) {
            // Keep the arrows within the editor while Tab still navigates between controls.
            for (const ImGuiKey key : {ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow,
                     ImGuiKey_DownArrow}) {
                ImGui::SetKeyOwner(key, ImGui::GetItemID());
            }
            apply = edit_from_keyboard(field, editor);
        }
    }

    auto* draw = ImGui::GetWindowDrawList();
    const auto base = ImGui::GetStyleColorVec4(ImGuiCol_FrameBg);
    const auto background = editor.has_invalid_text(field)
        ? ImGui::GetColorU32(ImVec4(base.x * 0.8f + 0.2f, base.y * 0.8f, base.z * 0.8f, 1.0f))
        : ImGui::GetColorU32(selected ? ImGuiCol_FrameBgActive :
            hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg);
    draw->AddRectFilled(lower, upper, background, style.FrameRounding);
    const NumberText number(field);
    const bool whole = selected && editor.selection != Selection::digit;
    const char* text = whole ? editor.replacement.c_str() : number.text.data();
    const float text_width = ImGui::CalcTextSize(text).x;
    const float available = width - 2.0f * style.FramePadding.x;
    const float text_x = origin.x - std::max(0.0f, text_width - available);
    draw->PushClipRect(lower, upper, true);
    float selection_start = text_x;
    float selection_end = text_x;
    if (whole && editor.selection == Selection::all) {
        selection_end += text_width;
    } else if (whole && focused) {
        draw->AddLine({text_x + text_width, origin.y},
            {text_x + text_width, origin.y + ImGui::GetFontSize()}, ImGui::GetColorU32(ImGuiCol_Text));
    } else if (selected && editor.selection == Selection::digit) {
        const int digit = number.index_of(editor.selected_place(field));
        selection_start += number.digit_x(digit);
        selection_end += number.digit_x(digit + 1);
    }
    if (selection_end > selection_start) {
        draw->AddRectFilled({selection_start, origin.y - 1.0f},
            {selection_end, origin.y + ImGui::GetFontSize() + 1.0f},
            ImGui::GetColorU32(ImGuiCol_TextSelectedBg), 1.0f);
    }
    draw->AddText({text_x, origin.y}, ImGui::GetColorU32(ImGuiCol_Text), text);
    if (selection_end > selection_start) {
        draw->PushClipRect({selection_start, lower.y}, {selection_end, upper.y}, true);
        draw->AddText({text_x, origin.y}, ImGui::GetColorU32({1.0f, 1.0f, 1.0f, 1.0f}), text);
        draw->PopClipRect();
    }
    draw->PopClipRect();
    if (!selected) {
        ImGui::SetItemTooltip("Click a digit, then use the wheel to adjust it.");
    }
    return {hovered, apply, clicked || newly_focused};
}

} // namespace prototype
