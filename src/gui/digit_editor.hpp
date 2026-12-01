#pragma once

#include <string>

namespace prototype {

enum class Unit { volts, amps };

struct NumberField {
    NumberField(int value, int limit, Unit type) : applied(value), draft(value), maximum(limit), unit(type) {}

    int applied;
    int draft;
    int maximum;
    Unit unit;
};

struct DigitEditor {
    enum class Selection { digit, all, text };

    void select(NumberField& field, int place = 0);
    void select_all(NumberField& field, bool request_focus = false);
    void clear();
    [[nodiscard]] bool has_invalid_text(const NumberField& field) const;
    [[nodiscard]] int selected_place(const NumberField& field) const;

    NumberField* selected = nullptr;
    NumberField* focus_requested = nullptr;
    Selection selection = Selection::digit;
    std::string replacement;
    bool replacement_valid = true;
    int replacement_start = 0;
    int voltage_place = 10;
    int current_place = 1;
    float wheel_remainder = 0.0f;
};

struct NumberEdit {
    bool hovered;
    bool apply;
    bool selected_now;
};

// Draw a fixed-point field at the current cursor position.
NumberEdit edit_number(const char* id, NumberField& field, DigitEditor& editor,
    float width, bool label_hovered, bool interactive);

} // namespace prototype
