#include "supply_session.hpp"

#include "udp3305s/linux_usbtmc.hpp"

#include <chrono>
#include <memory>
#include <type_traits>
#include <utility>

namespace prototype {
namespace {

using udp3305s::PowerSupply;
using Clock = std::chrono::steady_clock;
constexpr auto poll_interval = std::chrono::milliseconds{300};

bool changes_connection(const SupplyCommand& command)
{
    return std::holds_alternative<Connect>(command) || std::holds_alternative<Reconnect>(command) ||
        std::holds_alternative<Disconnect>(command);
}

void operate(PowerSupply& supply, const ApplySettings& command)
{
    supply.configure(command.output, command.settings);
}

void operate(PowerSupply& supply, const SwitchOutput& command)
{
    supply.set_output(command.output, command.enabled);
}

void operate(PowerSupply& supply, SwitchAll command)
{
    switch (command) {
        case SwitchAll::on: supply.all_outputs_on(); break;
        case SwitchAll::off: supply.all_outputs_off(); break;
        case SwitchAll::toggle: supply.toggle_all_outputs(); break;
    }
}

void operate(PowerSupply& supply, const SwitchOutputs& command)
{
    supply.switch_outputs(command.targets, command.action);
}

void operate(PowerSupply& supply, udp3305s::SupplyMode mode)
{
    supply.set_mode(mode);
}

} // namespace

SupplySession::SupplySession() : worker_([this](std::stop_token stop) { run(stop); }) {}
SupplySession::~SupplySession() = default;

SessionState SupplySession::state() const
{
    const std::lock_guard lock(mutex_);
    return state_;
}

bool SupplySession::submit(SupplyCommand command)
{
    const std::lock_guard lock(mutex_);
    if (state_.busy || (!state_.reading && !changes_connection(command))) {
        return false;
    }
    if (changes_connection(command)) {
        state_.reading.reset();
        state_.identity.reset();
        state_.device.clear();
    }
    state_.busy = true;
    state_.error.clear();
    pending_ = std::move(command);
    wake_.notify_one();
    return true;
}

void SupplySession::run(std::stop_token stop)
{
    std::unique_ptr<udp3305s::LinuxUsbtmc> transport;
    std::unique_ptr<PowerSupply> supply;
    std::filesystem::path device;
    auto next_poll = Clock::now();

    const auto close = [&] {
        supply.reset();
        transport.reset();
        device.clear();
    };
    const auto connect = [&](const std::filesystem::path& path) {
        close();
        transport = std::make_unique<udp3305s::LinuxUsbtmc>(path);
        supply = std::make_unique<PowerSupply>(*transport);
        device = path;
    };
    const auto reconnect = [&](const std::string& serial) {
        std::string detail;
        for (const auto& path : udp3305s::discover_usb_supplies()) {
            try {
                connect(path);
                if (supply->identity().serial == serial) {
                    return;
                }
            } catch (const std::exception& failure) {
                detail = failure.what();
            }
            close();
        }
        std::string message = "Saved supply " + serial + " is unavailable.";
        if (!detail.empty()) {
            message += " " + detail;
        }
        throw udp3305s::ProtocolError(message);
    };

    while (!stop.stop_requested()) {
        std::optional<SupplyCommand> command;
        {
            std::unique_lock lock(mutex_);
            const auto ready = [&] { return pending_.has_value(); };
            if (supply) {
                wake_.wait_until(lock, stop, next_poll, ready);
            } else {
                wake_.wait(lock, stop, ready);
            }
            if (stop.stop_requested()) {
                break;
            }
            command = std::exchange(pending_, std::nullopt);
        }

        std::string error;
        if (command) {
            try {
                std::visit([&](const auto& action) {
                    using Action = std::remove_cvref_t<decltype(action)>;
                    if constexpr (std::is_same_v<Action, Connect>) {
                        connect(action.device);
                    } else if constexpr (std::is_same_v<Action, Reconnect>) {
                        reconnect(action.serial);
                    } else if constexpr (std::is_same_v<Action, Disconnect>) {
                        close();
                    } else {
                        operate(*supply, action);
                    }
                }, *command);
            } catch (const std::exception& failure) {
                error = failure.what();
                if (!supply) {
                    close();
                }
            }
        }

        // Refresh after each operation, including rejected or partially applied writes.
        // A failed refresh invalidates the displayed state and cancels any queued action.
        std::optional<udp3305s::SupplyState> reading;
        if (supply) {
            try {
                reading = supply->read_state();
            } catch (const std::exception& failure) {
                if (error.empty()) {
                    error = failure.what();
                }
                close();
            }
        }

        const std::lock_guard lock(mutex_);
        next_poll = Clock::now() + poll_interval;
        if (!command && pending_ && changes_connection(*pending_)) {
            continue;
        }
        state_.reading = std::move(reading);
        state_.device = device;
        if (supply) {
            state_.identity = supply->identity();
        } else {
            state_.identity.reset();
            pending_.reset();
        }
        if (command || !supply) {
            state_.busy = false;
        }
        if (!error.empty()) {
            state_.error = std::move(error);
        }
    }
}

} // namespace prototype
