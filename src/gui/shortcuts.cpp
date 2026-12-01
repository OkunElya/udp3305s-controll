#include "shortcuts.hpp"

#include "dashboard.hpp"
#include "imgui_internal.h"

namespace prototype {
namespace {

bool is_action(char key)
{
    return key == 'E' || key == 'D' || key == 'T';
}

bool next_state(bool present, char action)
{
    return action == 'E' || (action == 'T' && !present);
}

std::string_view field_label(Setting field)
{
    switch (field) {
        case Setting::voltage: return "Voltage";
        case Setting::current: return "Current";
        case Setting::ovp: return "OVP";
        case Setting::ocp: return "OCP";
    }
    return {};
}

void leave_field(DigitEditor& editor)
{
    editor.clear();
    const auto& gui = *ImGui::GetCurrentContext();
    ImGui::SetNavID(0, ImGuiNavLayer_Main, gui.CurrentFocusScopeId, ImRect{});
}

void consume_activate_key(ImGuiKey key)
{
    ImGui::SetKeyOwner(key, ImGui::GetID("##key-sequence"), ImGuiInputFlags_LockThisFrame);
    auto& context = *ImGui::GetCurrentContext();
    context.NavActivateId = context.NavActivateDownId = context.NavActivatePressedId = 0;
}

} // namespace

void Shortcuts::reset()
{
    step_ = Step::idle;
    channel_ = nullptr;
    field_.reset();
}

void Shortcuts::lock_changed(const Channel& channel, DigitEditor& editor)
{
    if (channel_ == &channel) {
        field_.reset();
        step_ = Step::channel;
        leave_field(editor);
    }
}

void Shortcuts::select_field(Channel& channel, Setting field)
{
    channel_ = &channel;
    field_ = field;
    step_ = Step::idle;
}

void Shortcuts::select_output(Channel& channel)
{
    channel_ = &channel;
    channel.collapsed = false;
    field_.reset();
    step_ = Step::channel;
}

ShortcutContext Shortcuts::context() const
{
    if (step_ == Step::prefix_c) {
        return {"C", {}};
    }
    if (step_ == Step::output) {
        return {"Ch", {}};
    }
    if (channel_ == nullptr) {
        return {};
    }
    if (step_ == Step::protection_kind) {
        return {channel_->shortcut_name(), "Protection"};
    }
    if (step_ == Step::use_cp) {
        return {channel_->shortcut_name(), "Use CP"};
    }
    return {channel_->shortcut_name(), field_ ? field_label(*field_) : std::string_view{}};
}

void Shortcuts::focus_field(Dashboard& dashboard, Setting field)
{
    if (channel_->reject_locked()) {
        return;
    }
    field_ = field;
    channel_->collapsed = false;
    dashboard.editor.select_all(channel_->setting(field), true);
}

void Shortcuts::output_key(Dashboard& dashboard, char key)
{
    Output target;
    switch (key) {
        case '1': target = Output::ch1; break;
        case '2': target = Output::ch2; break;
        case '3': target = Output::ch3; break;
        case 'P': target = Output::parallel; break;
        case 'S': target = Output::series; break;
        default: return;
    }

    if (target != Output::ch3 && !dashboard.request_mode(target == Output::parallel ? Mode::parallel :
            target == Output::series ? Mode::series : Mode::independent, target)) {
        step_ = Step::idle;
        return;
    }
    if (channel_) {
        channel_->lock_notice_until = 0.0;
    }
    select_output(dashboard.output(target));

    leave_field(dashboard.editor);
}

bool Shortcuts::channel_key(Dashboard& dashboard, char key)
{
    if (key == 'V') {
        focus_field(dashboard, Setting::voltage);
        step_ = Step::voltage;
        return true;
    }
    if (key == 'P') {
        step_ = Step::protection_kind;
        return true;
    }
    return false;
}

void Shortcuts::act_on_target(Dashboard& dashboard, char action)
{
    step_ = Step::idle;
    if (channel_->reject_locked()) {
        return;
    }
    if (field_ == Setting::ovp || field_ == Setting::ocp) {
        auto& enabled = field_ == Setting::ovp ? channel_->ovp_enabled : channel_->ocp_enabled;
        const bool next = next_state(enabled, action);
        if (next != enabled) {
            enabled = next;
            channel_->edited_at = ImGui::GetTime();
        }
    } else {
        dashboard.switch_output(*channel_, next_state(channel_->output_on, action));
    }
}

bool Shortcuts::character(Dashboard& dashboard, char key)
{
    if (step_ == Step::use_cp) {
        step_ = Step::idle;
        if (is_action(key) || (key >= '0' && key <= '9') || key == '.') {
            return true;
        }
    }
    if (step_ == Step::output) {
        output_key(dashboard, key);
        return true;
    }
    if (step_ == Step::protection_kind) {
        if (key == 'C') {
            if (dashboard.mode == Mode::parallel) {
                step_ = Step::use_cp;
                field_.reset();
                leave_field(dashboard.editor);
            } else {
                focus_field(dashboard, Setting::ocp);
                step_ = Step::ocp;
            }
        }
        return true;
    }
    if (step_ == Step::prefix_c || step_ == Step::current) {
        if (key == 'H') {
            step_ = Step::output;
            return true;
        }
        if (step_ == Step::prefix_c) {
            return true;
        }
    }
    if (key == 'P' && (step_ == Step::voltage || step_ == Step::current)) {
        const bool voltage = step_ == Step::voltage;
        focus_field(dashboard, voltage ? Setting::ovp : Setting::ocp);
        step_ = voltage ? Step::ovp : Step::ocp;
        return true;
    }
    if (key == 'C') {
        if (channel_) {
            focus_field(dashboard, Setting::current);
            step_ = Step::current;
        } else {
            step_ = Step::prefix_c;
        }
        return true;
    }
    if (channel_ && channel_key(dashboard, key)) {
        return true;
    }
    if (is_action(key)) {
        if (channel_) {
            act_on_target(dashboard, key);
        } else {
            dashboard.switch_all(key == 'E' ? SwitchAll::on : key == 'D' ? SwitchAll::off : SwitchAll::toggle);
            step_ = Step::idle;
        }
        return true;
    }
    const bool consume = step_ == Step::channel || (channel_ && channel_->locked);
    step_ = Step::idle;
    return consume;
}

bool Shortcuts::back(Dashboard& dashboard)
{
    if (step_ == Step::output) {
        step_ = channel_ ? Step::current : Step::prefix_c;
        return true;
    }
    if (step_ == Step::prefix_c) {
        step_ = Step::idle;
        return true;
    }
    if (!channel_) {
        return false;
    }
    if (step_ == Step::protection_kind || step_ == Step::use_cp) {
        step_ = Step::channel;
        field_.reset();
        leave_field(dashboard.editor);
    } else if (field_) {
        auto& field = channel_->setting(*field_);
        const bool was_editing = dashboard.editor.selected == &field;
        leave_field(dashboard.editor);
        if (was_editing) {
            field.draft = field.applied;
        }
        if (*field_ == Setting::ovp) {
            focus_field(dashboard, Setting::voltage);
            step_ = Step::voltage;
        } else if (*field_ == Setting::ocp) {
            focus_field(dashboard, Setting::current);
            step_ = Step::current;
        } else {
            field_.reset();
            step_ = Step::channel;
        }
    } else {
        reset();
        leave_field(dashboard.editor);
    }
    return true;
}

void Shortcuts::process(Dashboard& dashboard, bool menu_open)
{
    constexpr int command_modifier_mask = ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiMod_Super;
    constexpr int tracked_modifiers = command_modifier_mask | ImGuiMod_Shift;
    auto& io = ImGui::GetIO();
    if (io.AppFocusLost || menu_open || !ImGui::IsWindowFocused() || !dashboard.can_control()) {
        step_ = Step::idle;
        modifiers_ = io.KeyMods & tracked_modifiers;
        return;
    }
    const auto protection_selected = [&] { return step_ == Step::ovp || step_ == Step::ocp; };
    const auto toggle_selected = [&] { return step_ == Step::channel || step_ == Step::use_cp || protection_selected(); };
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || (protection_selected() && io.MouseWheel != 0.0f)) {
        step_ = Step::idle;
    }

    // Keep press events in order with the text they generate. Command letters
    // use key events because the typed characters depend on the input language.
    io.InputQueueCharacters.resize(0);
    for (const auto& event : ImGui::GetCurrentContext()->InputEventsTrail) {
        if (!dashboard.can_control()) {
            modifiers_ = io.KeyMods & tracked_modifiers;
            break;
        }
        if (event.Type == ImGuiInputEventType_Focus && !event.AppFocused.Focused) {
            step_ = Step::idle;
            modifiers_ = 0;
        } else if (event.Type == ImGuiInputEventType_Text) {
            const auto text = event.Text.Char;
            if ((modifiers_ & command_modifier_mask) == 0 && ((text >= '0' && text <= '9') || text == '.') &&
                !character(dashboard, static_cast<char>(text))) {
                io.InputQueueCharacters.push_back(static_cast<ImWchar>(text));
            }
        } else if (event.Type == ImGuiInputEventType_Key) {
            const auto key = event.Key.Key;
            if (key == ImGuiMod_Ctrl || key == ImGuiMod_Alt || key == ImGuiMod_Super || key == ImGuiMod_Shift) {
                if (event.Key.Down) {
                    modifiers_ |= key;
                } else {
                    modifiers_ &= ~key;
                }
            } else if (event.Key.Down) {
                const int command_modifiers = modifiers_ & command_modifier_mask;
                if (protection_selected() && ((command_modifiers == ImGuiMod_Ctrl && key == ImGuiKey_V) ||
                    (command_modifiers == 0 && (key == ImGuiKey_LeftArrow || key == ImGuiKey_RightArrow ||
                        key == ImGuiKey_UpArrow || key == ImGuiKey_DownArrow)))) {
                    step_ = Step::idle;
                }
                if (command_modifiers != 0) {
                    continue;
                }
                if (key == ImGuiKey_L && (modifiers_ & ImGuiMod_Shift) && channel_ && step_ != Step::output) {
                    dashboard.toggle_lock(*channel_);
                } else if (key >= ImGuiKey_A && key <= ImGuiKey_Z) {
                    character(dashboard, static_cast<char>('A' + key - ImGuiKey_A));
                } else if (key == ImGuiKey_Escape && back(dashboard)) {
                    ImGui::SetKeyOwner(key, ImGui::GetID("##key-sequence"), ImGuiInputFlags_LockThisFrame);
                    io.InputQueueCharacters.resize(0);
                } else if (toggle_selected() &&
                    (key == ImGuiKey_Enter || key == ImGuiKey_KeypadEnter || key == ImGuiKey_Space)) {
                    consume_activate_key(key);
                    if (step_ == Step::use_cp) {
                        step_ = Step::idle;
                    } else {
                        act_on_target(dashboard, 'T');
                    }
                }
            }
        }
    }

    if (toggle_selected()) {
        for (const auto key : {ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Space}) {
            ImGui::SetKeyOwner(key, ImGui::GetID("##key-sequence"));
        }
    }
}

} // namespace prototype
