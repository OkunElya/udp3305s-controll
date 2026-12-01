#pragma once

#include "udp3305s/power_supply.hpp"

#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <variant>
#include <vector>

namespace prototype {

struct Connect { std::filesystem::path device; };
struct Reconnect { std::string serial; };
struct Disconnect {};
struct ApplySettings { udp3305s::Output output; udp3305s::OutputSettingsRequest settings; };
struct SwitchOutput { udp3305s::Output output; bool enabled; };
using SwitchAll = udp3305s::OutputAction;
struct SwitchOutputs { std::vector<udp3305s::Output> targets; SwitchAll action; };
using SupplyCommand = std::variant<Connect, Reconnect, Disconnect, ApplySettings, SwitchOutput,
    SwitchAll, SwitchOutputs, udp3305s::SupplyMode>;

struct SessionState {
    std::optional<udp3305s::Identity> identity;
    std::optional<udp3305s::SupplyState> reading;
    std::filesystem::path device;
    std::string error;
    bool busy = false;
};

class SupplySession {
public:
    SupplySession();
    ~SupplySession();

    [[nodiscard]] SessionState state() const;
    [[nodiscard]] bool submit(SupplyCommand command);

private:
    void run(std::stop_token stop);

    mutable std::mutex mutex_;
    std::condition_variable_any wake_;
    std::optional<SupplyCommand> pending_;
    SessionState state_;
    std::jthread worker_;
};

} // namespace prototype
