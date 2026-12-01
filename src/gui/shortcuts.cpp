#include "shortcuts.hpp"

#include "dashboard.hpp"
#include "imgui_internal.h"

#include <algorithm>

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

void act_on_outputs(Dashboard& dashboard, char action)
{
    const auto visible = dashboard.visible_outputs();
    const bool any_on = std::ranges::any_of(visible, [](const Channel* channel) {
        return channel != nullptr && channel->output_on;
    });
    if (next_state(any_on, action)) {
        for (auto* channel : visible) {
            if (channel != nullptr) {
                channel->output_on = true;
            }
        }
    } else {
        dashboard.all_off();
    }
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

void Shortcuts::select_field(Channel& channel, Setting field)
{
    channel_ = &channel;
    field_ = field;
    step_ = Step::idle;
}

ShortcutContext Shortcuts::context() const
{
    if (step_ == Step::output) {
        return {"Output", {}};
    }
    if (channel_ == nullptr) {
        return {};
    }
    if (step_ == Step::protection_kind) {
        return {channel_->name, "Protection"};
    }
    return {channel_->name, field_ ? field_label(*field_) : std::string_view{}};
}

void Shortcuts::focus_field(Dashboard& dashboard, Setting field)
{
    field_ = field;
    channel_->collapsed = false;
    dashboard.editor.select_all(channel_->setting(field), true);
}

bool Shortcuts::output_key(Dashboard& dashboard, char key)
{
    Output target;
    switch (key) {
        case '1': target = Output::ch1; break;
        case '2': target = Output::ch2; break;
        case '3': target = Output::ch3; break;
        case 'P': target = Output::parallel; break;
        case 'S': target = Output::series; break;
        default: return false;
    }

    if (target != Output::ch3) {
        dashboard.set_mode(target == Output::parallel ? Mode::parallel :
            target == Output::series ? Mode::series : Mode::independent);
    }
    channel_ = &dashboard.output(target);
    channel_->collapsed = false;
    field_.reset();
    step_ = Step::channel;

    // Moving the output selection leaves the old numeric field.
    dashboard.editor.clear();
    auto& gui = *ImGui::GetCurrentContext();
    ImGui::SetNavID(0, ImGuiNavLayer_Main, gui.CurrentFocusScopeId, ImRect{});
    return true;
}

bool Shortcuts::channel_key(Dashboard& dashboard, char key)
{
    if (key == 'V' || key == 'C') {
        focus_field(dashboard, key == 'V' ? Setting::voltage : Setting::current);
        step_ = Step::idle;
        return true;
    }
    if (key == 'P') {
        step_ = Step::protection_kind;
        return true;
    }
    return false;
}

void Shortcuts::act_on_target(char action)
{
    if (step_ == Step::channel) {
        channel_->output_on = next_state(channel_->output_on, action);
    } else {
        auto& enabled = step_ == Step::ovp ? channel_->ovp_enabled : channel_->ocp_enabled;
        const bool next = next_state(enabled, action);
        if (next != enabled) {
            enabled = next;
            channel_->edited_at = ImGui::GetTime();
        }
    }
    step_ = Step::idle;
}

bool Shortcuts::character(Dashboard& dashboard, char key)
{
    if (key == 'O') {
        step_ = Step::output;
        return true;
    }
    switch (step_) {
        case Step::idle:
            if (is_action(key)) {
                act_on_outputs(dashboard, key);
                return true;
            }
            return channel_ != nullptr && channel_key(dashboard, key);

        case Step::output:
            if (output_key(dashboard, key)) {
                return true;
            }
            break;

        case Step::channel:
            if (channel_key(dashboard, key)) {
                return true;
            }
            [[fallthrough]];

        case Step::ovp:
        case Step::ocp:
            if (is_action(key) || key == ' ') {
                act_on_target(key == ' ' ? 'T' : key);
                if (key == ' ') {
                    consume_activate_key(ImGuiKey_Space);
                }
                return true;
            }
            if ((step_ == Step::ovp || step_ == Step::ocp) &&
                ((key >= '0' && key <= '9') || key == '.')) {
                step_ = Step::idle;
                return false;
            }
            break;

        case Step::protection_kind:
            if (key == 'V' || key == 'C') {
                step_ = key == 'V' ? Step::ovp : Step::ocp;
                focus_field(dashboard, key == 'V' ? Setting::ovp : Setting::ocp);
                return true;
            }
            break;
    }
    step_ = Step::idle;
    return true;
}

void Shortcuts::process(Dashboard& dashboard)
{
    auto& io = ImGui::GetIO();
    if (!ImGui::IsWindowFocused()) {
        return;
    }
    if ((step_ == Step::ovp || step_ == Step::ocp) &&
        (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V) || io.MouseWheel != 0.0f ||
            ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_RightArrow) ||
            ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_DownArrow))) {
        step_ = Step::idle;
    }
    if (io.KeyCtrl || io.KeyAlt || io.KeySuper) {
        return;
    }
    if (step_ != Step::idle && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        step_ = Step::idle;
    }
    if (step_ != Step::idle && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        ImGui::SetKeyOwner(ImGuiKey_Escape, ImGui::GetID("##key-sequence"), ImGuiInputFlags_LockThisFrame);
        step_ = Step::idle;
        return;
    }

    int remaining = 0;
    for (const ImWchar text : io.InputQueueCharacters) {
        const auto key = static_cast<char>(text >= 'a' && text <= 'z' ? text - 'a' + 'A' : text);
        if (text <= 127 && is_action(key)) {
            const auto mapped = static_cast<ImGuiKey>(ImGuiKey_A + key - 'A');
            if (ImGui::IsKeyDown(mapped) && !ImGui::IsKeyPressed(mapped, false)) {
                continue;
            }
        }
        if (text > 127 || !character(dashboard, key)) {
            io.InputQueueCharacters[remaining++] = text;
        }
    }
    io.InputQueueCharacters.resize(remaining);

    if (step_ == Step::channel || step_ == Step::ovp || step_ == Step::ocp) {
        for (const auto key : {ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Space}) {
            if (ImGui::IsKeyPressed(key, false)) {
                consume_activate_key(key);
                act_on_target('T');
                break;
            }
            ImGui::SetKeyOwner(key, ImGui::GetID("##key-sequence"));
        }
    }
}

} // namespace prototype
