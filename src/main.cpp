#include "udp3305s/linux_usbtmc.hpp"
#include "udp3305s/power_supply.hpp"

#include <array>
#include <charconv>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using udp3305s::Output;

constexpr std::string_view usage = R"(Usage: udp3305s_cli [--device PATH] COMMAND

  list                          List matching Linux USBTMC device nodes
  status                        Report instrument identity and output state
  set CH1|CH2|CH3 VOLTS AMPS      Apply and verify both setpoints
  output CHANNEL on|off         Set and verify one output
  all-off                       Turn off and verify all controllable outputs
  --help                        Show this help

Setpoint arguments are decimal values in volts and amps.
SER and PARA are accepted for output off in their respective modes.
)";

std::filesystem::path select_device(const std::filesystem::path& requested)
{
    if (!requested.empty()) {
        return requested;
    }
    const auto devices = udp3305s::discover_usb_supplies();
    if (devices.empty()) {
        throw std::runtime_error("No matching USBTMC device found. Check the USB connection and run list.");
    }
    if (devices.size() != 1) {
        throw std::runtime_error("Multiple USBTMC devices found. Run list and choose one with --device.");
    }
    return devices.front();
}

Output parse_output(std::string_view value)
{
    constexpr std::array outputs{Output::ch1, Output::ch2, Output::ch3, Output::series, Output::parallel};
    for (const auto output : outputs) {
        if (value == udp3305s::name(output)) {
            return output;
        }
    }
    throw std::invalid_argument("Unknown channel " + std::string(value));
}

int parse_milliunits(std::string_view value)
{
    const auto bad_value = [&] {
        return std::invalid_argument("Expected a nonnegative decimal with up to 3 decimal places: " +
            std::string(value));
    };
    const auto dot = value.find('.');
    const auto whole = value.substr(0, dot);
    const auto fraction = dot == value.npos ? std::string_view{} : value.substr(dot + 1);
    if ((whole.empty() && fraction.empty()) || fraction.size() > 3) {
        throw bad_value();
    }
    unsigned whole_number = 0;
    if (!whole.empty()) {
        const auto end = whole.data() + whole.size();
        const auto [parsed, error] = std::from_chars(whole.data(), end, whole_number);
        if (error != std::errc{} || parsed != end ||
            whole_number > (std::numeric_limits<int>::max() - 999) / 1000U) {
            throw bad_value();
        }
    }
    int scale = 100;
    auto result = static_cast<int>(whole_number * 1000U);
    for (const auto digit : fraction) {
        if (digit < '0' || digit > '9') {
            throw bad_value();
        }
        result += (digit - '0') * scale;
        scale /= 10;
    }
    return result;
}

bool parse_switch(std::string_view value)
{
    if (value == "on") {
        return true;
    }
    if (value == "off") {
        return false;
    }
    throw std::invalid_argument("Expected on or off");
}

void print_setpoints(const udp3305s::Setpoints& setpoints)
{
    std::cout << std::fixed << std::setprecision(2) << setpoints.volts << " V, "
              << std::setprecision(3) << setpoints.amps << " A";
}

void print_measurement(std::optional<double> value, int precision, std::string_view units)
{
    if (value) {
        std::cout << std::fixed << std::setprecision(precision) << *value << ' ' << units;
    } else {
        std::cout << "unavailable (" << units << ')';
    }
}

void print_protection(const udp3305s::Protection& protection, int precision, std::string_view units)
{
    print_measurement(protection.threshold, precision, units);
    std::cout << (protection.enabled ? " enabled" : " disabled");
    if (protection.tripped) {
        std::cout << ", tripped";
    }
}

void print_state(const udp3305s::Identity& id, const udp3305s::SupplyState& state)
{
    std::cout << id.manufacturer << ' ' << id.model << "  serial " << id.serial
              << "  firmware " << id.firmware << '\n'
              << "Mode " << udp3305s::name(state.mode)
              << "  Overtemperature " << (state.overtemperature ? "tripped" : "clear") << '\n';

    for (const auto& channel : state.outputs) {
        std::cout << "\n" << udp3305s::name(channel.output) << (channel.enabled ? " ON" : " OFF");
        if (channel.regulation) {
            std::cout << (*channel.regulation == udp3305s::Regulation::constant_voltage ? "  CV" : "  CC");
        }
        std::cout << "\n  Setpoints  ";
        print_setpoints(channel.setpoints);
        std::cout << "\n  Measured   ";
        print_measurement(channel.measured.volts, 2, "V");
        std::cout << ", ";
        print_measurement(channel.measured.amps, 3, "A");
        std::cout << ", ";
        print_measurement(channel.measured.watts, 2, "W");
        std::cout << "\n  OVP        ";
        print_protection(channel.overvoltage, 2, "V");
        std::cout << "\n  OCP        ";
        print_protection(channel.overcurrent, 3, "A");
        std::cout << '\n';
    }
}

void run(std::span<const std::string_view> args)
{
    std::filesystem::path requested_device;
    if (!args.empty() && args.front() == "--device") {
        if (args.size() < 3 || args[1].empty()) {
            throw std::invalid_argument("--device requires a path and a command");
        }
        requested_device = args[1];
        args = args.subspan(2);
    }
    if (args.empty() || (args.size() == 1 && args.front() == "--help")) {
        std::cout << usage;
        return;
    }

    const auto command = args.front();
    if (command == "list" && args.size() == 1 && requested_device.empty()) {
        for (const auto& device : udp3305s::discover_usb_supplies()) {
            std::cout << device.string() << '\n';
        }
        return;
    }

    const bool status = command == "status" && args.size() == 1;
    const bool all_off = command == "all-off" && args.size() == 1;
    const bool set = command == "set" && args.size() == 4;
    const bool output = command == "output" && args.size() == 3;
    if (!status && !all_off && !set && !output) {
        throw std::invalid_argument("Invalid command or arguments. See --help.");
    }

    udp3305s::LinuxUsbtmc transport(select_device(requested_device));
    udp3305s::PowerSupply supply(transport);
    if (status) {
        print_state(supply.identity(), supply.read_state());
    } else if (all_off) {
        supply.all_outputs_off();
        std::cout << "All controllable outputs are OFF.\n";
    } else {
        const auto channel = parse_output(args[1]);
        if (set) {
            const auto actual = supply.set_setpoints(
                channel, {parse_milliunits(args[2]), parse_milliunits(args[3])});
            std::cout << udp3305s::name(channel) << " setpoints ";
            print_setpoints(actual);
            std::cout << '\n';
        } else {
            const bool enabled = parse_switch(args[2]);
            supply.set_output(channel, enabled);
            std::cout << udp3305s::name(channel) << (enabled ? " ON\n" : " OFF\n");
        }
    }
}

} // namespace

int main(int argc, char* argv[])
{
    try {
        const std::vector<std::string_view> args(argv + 1, argv + argc);
        run(args);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "udp3305s_cli: " << error.what() << '\n';
        return 1;
    }
}
