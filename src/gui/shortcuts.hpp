#pragma once

#include <span>
#include <string>
#include <string_view>

namespace prototype {

struct Channel;
struct Dashboard;

class Shortcuts {
public:
    void process(Dashboard& dashboard, std::span<Channel* const> visible);
    void reset();
    [[nodiscard]] std::string_view display() const;
    [[nodiscard]] bool selected(const Channel& channel) const { return channel_ == &channel; }

private:
    enum class Step { idle, channel_number, channel, protection_kind, ovp, ocp };

    bool character(Dashboard& dashboard, std::span<Channel* const> visible, char key);
    void act_on_target(char action);
    void complete();

    Step step_ = Step::idle;
    Channel* channel_ = nullptr;
    std::string keys_;
    double show_until_ = 0.0;
};

} // namespace prototype
