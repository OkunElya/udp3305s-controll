#pragma once

#include <optional>
#include <string_view>

namespace prototype {

struct Channel;
struct Dashboard;
struct DigitEditor;

enum class Setting { voltage, current, ovp, ocp };

struct ShortcutContext {
    std::string_view output;
    std::string_view field;
};

class Shortcuts {
public:
    void process(Dashboard& dashboard, bool menu_open);
    void reset();
    void lock_changed(const Channel& channel, DigitEditor& editor);
    void select_output(Channel& channel);
    void select_field(Channel& channel, Setting field);
    [[nodiscard]] ShortcutContext context() const;
    [[nodiscard]] bool selected(const Channel& channel) const { return channel_ == &channel; }

private:
    enum class Step { idle, prefix_c, output, channel, voltage, current, protection_kind, use_cp, ovp, ocp };

    bool character(Dashboard& dashboard, char key);
    bool back(Dashboard& dashboard);
    void output_key(Dashboard& dashboard, char key);
    bool channel_key(Dashboard& dashboard, char key);
    void focus_field(Dashboard& dashboard, Setting field);
    void act_on_target(Dashboard& dashboard, char action);

    Step step_ = Step::idle;
    Channel* channel_ = nullptr;
    std::optional<Setting> field_;
    int modifiers_ = 0;
};

} // namespace prototype
