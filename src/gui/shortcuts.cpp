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

void act_on_outputs(Dashboard& dashboard, std::span<Channel* const> visible, char action)
{
    const bool any_on = std::ranges::any_of(visible, [](const Channel* channel) {
        return channel->output_on;
    });
    if (next_state(any_on, action)) {
        for (auto* channel : visible) {
            channel->output_on = true;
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
    keys_.clear();
    show_until_ = 0.0;
}

std::string_view Shortcuts::display() const
{
    if (step_ != Step::idle || ImGui::GetTime() < show_until_) {
        return keys_;
    }
    return {};
}

void Shortcuts::complete()
{
    step_ = Step::idle;
    show_until_ = ImGui::GetTime() + 1.5;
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
    complete();
}

bool Shortcuts::character(Dashboard& dashboard, std::span<Channel* const> visible, char key)
{
    switch (step_) {
        case Step::idle:
            if (key == 'C') {
                keys_ = "C";
                step_ = Step::channel_number;
                return true;
            }
            if (is_action(key)) {
                keys_ = key;
                act_on_outputs(dashboard, visible, key);
                complete();
                return true;
            }
            return false;

        case Step::channel_number:
            if (key >= '1' && key <= '3') {
                channel_ = &dashboard.channel_for_key(key - '1');
                channel_->collapsed = false;
                keys_ += key;
                step_ = Step::channel;
                return true;
            }
            break;

        case Step::channel:
            if (key == 'V' || key == 'C') {
                keys_ += key;
                dashboard.editor.select_all(key == 'V' ? channel_->voltage : channel_->current_limit, true);
                complete();
                return true;
            }
            if (key == 'P') {
                keys_ += key;
                step_ = Step::protection_kind;
                return true;
            }
            [[fallthrough]];

        case Step::ovp:
        case Step::ocp:
            if (is_action(key) || key == ' ') {
                if (key != ' ') {
                    keys_ += key;
                }
                act_on_target(key == ' ' ? 'T' : key);
                if (key == ' ') {
                    consume_activate_key(ImGuiKey_Space);
                }
                return true;
            }
            if ((step_ == Step::ovp || step_ == Step::ocp) &&
                ((key >= '0' && key <= '9') || key == '.')) {
                complete();
                return false;
            }
            break;

        case Step::protection_kind:
            if (key == 'V' || key == 'C') {
                keys_ += key;
                step_ = key == 'V' ? Step::ovp : Step::ocp;
                dashboard.editor.select_all(key == 'V' ? channel_->ovp : channel_->ocp, true);
                return true;
            }
            break;
    }
    if (key == 'C' && step_ != Step::channel_number) {
        keys_ = "C";
        step_ = Step::channel_number;
    } else {
        reset();
    }
    return true;
}

void Shortcuts::process(Dashboard& dashboard, std::span<Channel* const> visible)
{
    auto& io = ImGui::GetIO();
    if (!ImGui::IsWindowFocused()) {
        return;
    }
    if ((step_ == Step::ovp || step_ == Step::ocp) &&
        (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V) || io.MouseWheel != 0.0f ||
            ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_RightArrow) ||
            ImGui::IsKeyPressed(ImGuiKey_UpArrow) || ImGui::IsKeyPressed(ImGuiKey_DownArrow))) {
        complete();
    }
    if (io.KeyCtrl || io.KeyAlt || io.KeySuper) {
        return;
    }
    if (step_ != Step::idle && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        reset();
    }
    if (step_ != Step::idle && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        ImGui::SetKeyOwner(ImGuiKey_Escape, ImGui::GetID("##key-sequence"), ImGuiInputFlags_LockThisFrame);
        reset();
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
        if (text > 127 || !character(dashboard, visible, key)) {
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
