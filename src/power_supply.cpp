#include "udp3305s/power_supply.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <span>

namespace udp3305s {
namespace {

constexpr unsigned overtemperature_mask = 1U << 4;
constexpr unsigned overvoltage_mask = 1U << 2;
constexpr unsigned overcurrent_mask = 1U << 3;

std::string_view trim(std::string_view value)
{
    const auto first = value.find_first_not_of(" \t");
    if (first == value.npos) {
        return {};
    }
    return value.substr(first, value.find_last_not_of(" \t") - first + 1);
}

ProtocolError unexpected_response(std::string_view command, std::string_view response)
{
    return ProtocolError("Unexpected response to " + std::string(command) + ": " +
        std::string(response));
}

template <std::size_t count>
std::array<std::string_view, count> fields(std::string_view command, std::string_view response)
{
    std::array<std::string_view, count> result;
    auto remaining = response;
    for (std::size_t index = 0; index < count; ++index) {
        const auto separator = remaining.find(',');
        const bool last_field = index + 1 == count;
        if (last_field != (separator == remaining.npos)) {
            throw unexpected_response(command, response);
        }
        result[index] = trim(remaining.substr(0, separator));
        if (result[index].empty()) {
            throw unexpected_response(command, response);
        }
        if (!last_field) {
            remaining.remove_prefix(separator + 1);
        }
    }
    return result;
}

template <typename Number>
Number parse_number(std::string_view command, std::string_view response)
{
    const auto text = trim(response);
    if (text.empty()) {
        throw unexpected_response(command, response);
    }
    // from_chars accepts an exponent sign, but rejects a leading plus sign.
    const auto value = text.starts_with('+') ? text.substr(1) : text;
    Number number{};
    const auto end = value.data() + value.size();
    const auto [parsed, error] = std::from_chars(value.data(), end, number);
    if (error != std::errc{} || parsed != end || !std::isfinite(number)) {
        throw unexpected_response(command, response);
    }
    return number;
}

std::optional<double> parse_measurement(std::string_view command, std::string_view value)
{
    if (value == "*") {
        return std::nullopt;
    }
    return parse_number<double>(command, value);
}

bool query_switch(ScpiTransport& transport, std::string_view command)
{
    const auto response = transport.query(command);
    const auto value = trim(response);
    if (value == "ON" || value == "1") {
        return true;
    }
    if (value == "OFF" || value == "0") {
        return false;
    }
    throw unexpected_response(command, response);
}

Identity identify(ScpiTransport& transport)
{
    constexpr auto command = "*IDN?";
    const auto response = transport.query(command);
    const auto id = fields<4>(command, response);
    if (id[1] != "UDP3305S-E") {
        throw ProtocolError("Expected UDP3305S-E, found " + std::string(id[1]));
    }
    return {std::string(id[0]), std::string(id[1]), std::string(id[2]), std::string(id[3])};
}

std::span<const Output> active_outputs(SupplyMode mode)
{
    static constexpr std::array independent{Output::ch1, Output::ch2, Output::ch3};
    static constexpr std::array series{Output::series, Output::ch3};
    static constexpr std::array parallel{Output::parallel, Output::ch3};
    switch (mode) {
        case SupplyMode::independent: return independent;
        case SupplyMode::series: return series;
        case SupplyMode::parallel: return parallel;
    }
    throw std::invalid_argument("Unknown supply mode");
}

void require_active(Output output, SupplyMode mode)
{
    const auto available = active_outputs(mode);
    if (std::ranges::find(available, output) == available.end()) {
        throw std::invalid_argument(std::string(name(output)) + " is unavailable in " +
            std::string(name(mode)) + " mode");
    }
}

SetpointRequest maximum_setpoints(Output output)
{
    switch (output) {
        case Output::ch1:
        case Output::ch2: return {33000, 5200};
        case Output::ch3: return {6000, 3000};
        case Output::series:
        case Output::parallel:
            throw std::invalid_argument("Combined-output limits are pending bench verification");
    }
    throw std::invalid_argument("Unknown output");
}

std::string format_thousandths(int value, std::size_t digits)
{
    const auto fraction = std::to_string(1000 + value % 1000).substr(1, digits);
    return std::to_string(value / 1000) + "." + fraction;
}

bool matches(double actual, int scaled_request)
{
    return std::abs(actual - scaled_request / 1000.0) < 0.000001;
}

} // namespace

std::string_view name(Output output)
{
    switch (output) {
        case Output::ch1: return "CH1";
        case Output::ch2: return "CH2";
        case Output::ch3: return "CH3";
        case Output::series: return "SER";
        case Output::parallel: return "PARA";
    }
    throw std::invalid_argument("Unknown output");
}

std::string_view name(SupplyMode mode)
{
    switch (mode) {
        case SupplyMode::independent: return "independent";
        case SupplyMode::series: return "series";
        case SupplyMode::parallel: return "parallel";
    }
    throw std::invalid_argument("Unknown supply mode");
}

PowerSupply::PowerSupply(ScpiTransport& transport)
    : transport_(transport), identity_(identify(transport))
{
}

SupplyMode PowerSupply::read_mode()
{
    constexpr auto command = ":SOUR:MODE?";
    const auto response = transport_.query(command);
    const auto mode = trim(response);
    if (mode == "NORMAL" || mode == "NORM") {
        return SupplyMode::independent;
    }
    if (mode == "SER") {
        return SupplyMode::series;
    }
    if (mode == "PARA") {
        return SupplyMode::parallel;
    }
    throw unexpected_response(command, response);
}

Setpoints PowerSupply::read_setpoints(Output output)
{
    const auto source = ":SOUR" + std::to_string(static_cast<int>(output));
    const auto voltage = source + ":VOLT?";
    const auto current = source + ":CURR?";
    return {parse_number<double>(voltage, transport_.query(voltage)),
            parse_number<double>(current, transport_.query(current))};
}

bool PowerSupply::read_output_enabled(Output output)
{
    return query_switch(transport_, ":OUTP:STAT? " + std::string(name(output)));
}

OutputState PowerSupply::read_output(Output output)
{
    const auto channel = std::string(name(output));
    const auto setpoints = read_setpoints(output);
    const bool enabled = read_output_enabled(output);
    std::optional<Regulation> regulation;
    if (enabled) {
        const auto command = ":OUTP:CVCC? " + channel;
        const auto response = transport_.query(command);
        if (trim(response) == "CV") {
            regulation = Regulation::constant_voltage;
        } else if (trim(response) == "CC") {
            regulation = Regulation::constant_current;
        } else {
            throw unexpected_response(command, response);
        }
    }

    const auto measure = ":MEAS:ALL? " + channel;
    const auto response = transport_.query(measure);
    const auto measured = fields<3>(measure, response);
    const auto condition = ":STAT:QUES:INST:ISUM" + std::to_string(static_cast<int>(output)) + ":COND?";
    const auto flags = parse_number<unsigned>(condition, transport_.query(condition));
    const auto ovp = ":OUTP:OVP:VAL? " + channel;
    const auto ocp = ":OUTP:OCP:VAL? " + channel;

    return {
        output, setpoints, enabled, regulation,
        {parse_measurement(measure, measured[0]), parse_measurement(measure, measured[1]),
            parse_measurement(measure, measured[2])},
        {parse_number<double>(ovp, transport_.query(ovp)),
            query_switch(transport_, ":OUTP:OVP:STAT? " + channel), (flags & overvoltage_mask) != 0},
        {parse_number<double>(ocp, transport_.query(ocp)),
            query_switch(transport_, ":OUTP:OCP:STAT? " + channel), (flags & overcurrent_mask) != 0}
    };
}

void PowerSupply::verify_mode(SupplyMode expected)
{
    if (read_mode() != expected) {
        throw ProtocolError("Supply mode changed during the operation. Read the device state again.");
    }
}

SupplyState PowerSupply::read_state()
{
    const auto mode = read_mode();
    constexpr auto condition = ":STAT:QUES:COND?";
    const auto flags = parse_number<unsigned>(condition, transport_.query(condition));
    SupplyState state{mode, {}, (flags & overtemperature_mask) != 0, {}};
    for (const auto output : active_outputs(mode)) {
        state.outputs.push_back(read_output(output));
    }
    verify_mode(mode);
    state.sampled_at = std::chrono::steady_clock::now();
    return state;
}

Setpoints PowerSupply::set_setpoints(Output output, SetpointRequest request)
{
    const auto maximum = maximum_setpoints(output);
    if (request.millivolts < 0 || request.millivolts > maximum.millivolts ||
        request.milliamps < 0 || request.milliamps > maximum.milliamps ||
        request.millivolts % 10 != 0) {
        throw std::invalid_argument("Use 0–" + format_thousandths(maximum.millivolts, 2) +
            " V in 0.01 V steps and 0–" + format_thousandths(maximum.milliamps, 3) +
            " A in 0.001 A steps for " + std::string(name(output)));
    }

    const auto mode = read_mode();
    require_active(output, mode);
    transport_.write(":APPL " + std::string(name(output)) + "," +
        format_thousandths(request.millivolts, 2) + "," + format_thousandths(request.milliamps, 3));
    const auto actual = read_setpoints(output);
    verify_mode(mode);
    if (!matches(actual.volts, request.millivolts) || !matches(actual.amps, request.milliamps)) {
        throw ProtocolError(std::string(name(output)) + " setpoint readback is " +
            std::to_string(actual.volts) + " V and " + std::to_string(actual.amps) +
            " A. The requested settings were not fully applied.");
    }
    return actual;
}

void PowerSupply::set_output(Output output, bool enabled)
{
    const auto mode = read_mode();
    require_active(output, mode);
    if (enabled) {
        const auto maximum = maximum_setpoints(output);
        const auto programmed = read_setpoints(output);
        if (programmed.volts < 0 || programmed.volts > maximum.millivolts / 1000.0 ||
            programmed.amps < 0 || programmed.amps > maximum.milliamps / 1000.0) {
            throw std::invalid_argument("The programmed setpoints are outside the configured limits");
        }
        verify_mode(mode);
    }

    transport_.write(":OUTP:STAT " + std::string(name(output)) + (enabled ? ",ON" : ",OFF"));
    const bool actual = read_output_enabled(output);
    verify_mode(mode);
    if (actual != enabled) {
        throw ProtocolError(std::string(name(output)) + " reported " + (actual ? "ON" : "OFF") +
            " after requesting " + (enabled ? "ON" : "OFF"));
    }
}

void PowerSupply::all_outputs_off()
{
    transport_.write(":OUTP:STAT ALL,OFF");
    const auto mode = read_mode();
    std::string still_enabled;
    for (const auto output : active_outputs(mode)) {
        if (read_output_enabled(output)) {
            still_enabled += " ";
            still_enabled += name(output);
        }
    }
    verify_mode(mode);
    if (!still_enabled.empty()) {
        throw ProtocolError("Outputs still enabled after all-off:" + still_enabled);
    }
}

} // namespace udp3305s
