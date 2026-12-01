#pragma once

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
    void select(NumberField& field, int place = 0);
    [[nodiscard]] int selected_place(const NumberField& field) const;

    NumberField* selected = nullptr;
    int voltage_place = 10;
    int current_place = 1;
    float wheel_remainder = 0.0f;
};

struct NumberEdit {
    bool hovered;
    bool apply;
};

// Draw a fixed-point field at the current cursor position.
NumberEdit edit_number(const char* id, NumberField& field, DigitEditor& editor,
    float width, bool label_hovered);

} // namespace prototype
