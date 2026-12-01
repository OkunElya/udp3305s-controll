#include "udp3305s/power_supply.hpp"

#include <array>
#include <deque>
#include <initializer_list>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace {

using namespace udp3305s;
constexpr std::string_view identity = "Uni-Trend Technology,UDP3305S-E,TEST,2.00";

void require(bool condition, std::string_view message)
{
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

template <typename Exception, typename Operation>
void expect_error(Operation operation, std::string_view message)
{
    try {
        operation();
    } catch (const Exception& error) {
        require(std::string_view(error.what()).find(message) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("Expected failure: " + std::string(message));
}

struct Exchange {
    std::string_view command;
    std::optional<std::string_view> response = std::nullopt;
};

class ScriptedTransport final : public ScpiTransport {
public:
    ScriptedTransport(std::initializer_list<Exchange> exchanges) : pending_(exchanges) {}

    void write(std::string_view command) override
    {
        require(!next(command).has_value(), "Expected a query");
    }

    std::string query(std::string_view command) override
    {
        const auto response = next(command);
        require(response.has_value(), "Expected a write");
        if (*response == "<timeout>") {
            throw std::system_error(std::make_error_code(std::errc::timed_out), "Simulated USB read");
        }
        return std::string(*response);
    }

    void verify_complete() const { require(pending_.empty(), "Script has unused SCPI exchanges"); }

private:
    std::optional<std::string_view> next(std::string_view command)
    {
        require(!pending_.empty(), "Unexpected SCPI command: " + std::string(command));
        const auto exchange = pending_.front();
        pending_.pop_front();
        require(command == exchange.command, "Expected " + std::string(exchange.command) +
            ", got " + std::string(command));
        return exchange.response;
    }

    std::deque<Exchange> pending_;
};

void verifies_identity_before_using_model_commands()
{
    ScriptedTransport transport{{"*IDN?", "Uni-Trend Technology,UDP3305C,TEST,1.00"}};
    expect_error<ProtocolError>([&] { PowerSupply supply(transport); }, "Expected UDP3305S-E");
    transport.verify_complete();
}

void reports_only_active_outputs_and_preserves_readback()
{
    ScriptedTransport transport{
        {"*IDN?", identity}, {":SOUR:MODE?", "SER"}, {":STAT:QUES:COND?", "16"},
        {":SOUR5:VOLT?", "66.10"}, {":SOUR5:CURR?", "2.000"}, {":OUTP:STAT? SER", "ON"},
        {":OUTP:CVCC? SER", "CC"}, {":MEAS:ALL? SER", "3.300E+001,+0.010,*"},
        {":STAT:QUES:INST:ISUM5:COND?", "12"}, {":OUTP:OVP:VAL? SER", "60.00"},
        {":OUTP:OVP:STAT? SER", "1"}, {":OUTP:OCP:VAL? SER", "2.000"}, {":OUTP:OCP:STAT? SER", "0"},
        {":SOUR3:VOLT?", "5.00"}, {":SOUR3:CURR?", "1.000"}, {":OUTP:STAT? CH3", "OFF"},
        {":MEAS:ALL? CH3", "0.00,0.000,0.00"}, {":STAT:QUES:INST:ISUM3:COND?", "0"},
        {":OUTP:OVP:VAL? CH3", "6.00"}, {":OUTP:OVP:STAT? CH3", "OFF"},
        {":OUTP:OCP:VAL? CH3", "3.000"}, {":OUTP:OCP:STAT? CH3", "OFF"},
        {":SOUR:MODE?", "SER"}
    };
    PowerSupply supply(transport);
    const auto state = supply.read_state();
    require(supply.identity().firmware == "2.00", "Firmware was not parsed");
    require(state.mode == SupplyMode::series && state.outputs.size() == 2, "Wrong mode or output count");
    const auto& series = state.outputs.front();
    require(series.output == Output::series && series.setpoints.volts == 66.10,
        "Series setpoint should preserve device readback");
    require(series.enabled && series.regulation == Regulation::constant_current,
        "Series output or regulation state is invalid");
    require(series.measured.volts == 33.0 && series.measured.amps == 0.01 && !series.measured.watts,
        "Measurements were parsed incorrectly");
    require(state.overtemperature && series.overvoltage.tripped && series.overcurrent.tripped,
        "Protection condition bits were not decoded");
    require(series.overvoltage.enabled && !series.overcurrent.enabled, "Wrong protection enable flags");
    require(state.outputs.back().output == Output::ch3 && !state.outputs.back().regulation,
        "An off output should show no CV/CC state");
    transport.verify_complete();
}

void validates_limits_before_writing_and_verifies_readback()
{
    ScriptedTransport transport{
        {"*IDN?", identity}, {":SOUR:MODE?", "NORMAL"}, {":APPL CH2,33.00,5.200"},
        {":SOUR2:VOLT?", "33.00"}, {":SOUR2:CURR?", "5.200"}, {":SOUR:MODE?", "NORMAL"}
    };
    PowerSupply supply(transport);
    const auto set = [&](SetpointRequest request) { (void)supply.set_setpoints(Output::ch2, request); };
    expect_error<std::invalid_argument>([&] { set({33010, 5200}); }, "0–33.00 V");
    expect_error<std::invalid_argument>([&] { set({33000, 5201}); }, "0–5.200 A");
    expect_error<std::invalid_argument>([&] { set({32999, 5200}); }, "0.01 V steps");
    const auto actual = supply.set_setpoints(Output::ch2, {33000, 5200});
    require(actual.volts == 33.0 && actual.amps == 5.2, "Wrong setpoint readback");
    transport.verify_complete();
}

void reports_partial_applies_and_propagates_timeouts()
{
    ScriptedTransport mismatch{
        {"*IDN?", identity}, {":SOUR:MODE?", "NORMAL"}, {":APPL CH1,3.30,0.100"},
        {":SOUR1:VOLT?", "3.30"}, {":SOUR1:CURR?", "5.200"}, {":SOUR:MODE?", "NORMAL"}
    };
    PowerSupply supply(mismatch);
    expect_error<ProtocolError>([&] { (void)supply.set_setpoints(Output::ch1, {3300, 100}); },
        "5.200000 A");
    mismatch.verify_complete();

    ScriptedTransport lost_link{
        {"*IDN?", identity}, {":SOUR:MODE?", "NORMAL"}, {":APPL CH1,3.30,0.100"},
        {":SOUR1:VOLT?", "<timeout>"}
    };
    PowerSupply disconnected(lost_link);
    expect_error<std::system_error>([&] { (void)disconnected.set_setpoints(Output::ch1, {3300, 100}); },
        "Simulated USB read");
    lost_link.verify_complete();
}

void checks_output_mode_and_off_confirmation()
{
    ScriptedTransport independent{
        {"*IDN?", identity}, {":SOUR:MODE?", "NORMAL"},
        {":SOUR1:VOLT?", "1.20"}, {":SOUR1:CURR?", "0.100"}, {":SOUR:MODE?", "NORMAL"},
        {":OUTP:STAT CH1,ON"}, {":OUTP:STAT? CH1", "ON"}, {":SOUR:MODE?", "NORMAL"}
    };
    PowerSupply supply(independent);
    supply.set_output(Output::ch1, true);
    independent.verify_complete();

    ScriptedTransport parallel{
        {"*IDN?", identity}, {":SOUR:MODE?", "PARA"},
        {":OUTP:STAT ALL,OFF"}, {":SOUR:MODE?", "PARA"},
        {":OUTP:STAT? PARA", "ON"}, {":OUTP:STAT? CH3", "OFF"}, {":SOUR:MODE?", "PARA"}
    };
    PowerSupply coupled(parallel);
    expect_error<std::invalid_argument>([&] { coupled.set_output(Output::ch1, true); }, "unavailable");
    expect_error<ProtocolError>([&] { coupled.all_outputs_off(); }, "still enabled after all-off: PARA");
    parallel.verify_complete();
}

void verifies_coupled_settings_without_rewriting_untouched_values()
{
    ScriptedTransport transport{
        {"*IDN?", identity}, {":SOUR:MODE?", "PARA"},
        {":OUTP:OVP:VAL PARA,32.50"}, {":OUTP:OVP:VAL? PARA", "32.50"},
        {":OUTP:OVP:STAT PARA,ON"}, {":OUTP:OVP:STAT? PARA", "ON"},
        {":SOUR6:CURR 10.400"}, {":SOUR6:VOLT?", "31.00"},
        {":SOUR6:CURR?", "10.400"}, {":SOUR:MODE?", "PARA"}
    };
    PowerSupply supply(transport);
    OutputSettingsRequest request{std::nullopt, 10400, {33010, true}, {}};
    expect_error<std::invalid_argument>([&] { supply.configure(Output::parallel, request); }, "threshold");
    request.overvoltage.threshold = 32500;
    supply.configure(Output::parallel, request);
    transport.verify_complete();
}

void blocks_mode_changes_while_an_output_is_on()
{
    ScriptedTransport transport{
        {"*IDN?", identity}, {":SOUR:MODE?", "SER"},
        {":OUTP:STAT? SER", "OFF"}, {":OUTP:STAT? CH3", "ON"}
    };
    PowerSupply supply(transport);
    expect_error<std::invalid_argument>([&] { supply.set_mode(SupplyMode::parallel); }, "all outputs off");
    transport.verify_complete();
}

void toggles_only_the_requested_outputs()
{
    ScriptedTransport transport{
        {"*IDN?", identity}, {":SOUR:MODE?", "NORM"},
        {":OUTP:STAT? CH1", "OFF"}, {":OUTP:STAT? CH3", "ON"}, {":SOUR:MODE?", "NORM"},
        {":OUTP:STAT CH1,OFF"}, {":OUTP:STAT CH3,OFF"},
        {":OUTP:STAT? CH1", "OFF"}, {":OUTP:STAT? CH3", "OFF"}, {":SOUR:MODE?", "NORM"}
    };
    PowerSupply supply(transport);
    const std::array targets{Output::ch1, Output::ch3};
    supply.switch_outputs(targets, OutputAction::toggle);
    transport.verify_complete();
}

} // namespace

int main()
{
    try {
        verifies_identity_before_using_model_commands();
        reports_only_active_outputs_and_preserves_readback();
        validates_limits_before_writing_and_verifies_readback();
        reports_partial_applies_and_propagates_timeouts();
        checks_output_mode_and_off_confirmation();
        verifies_coupled_settings_without_rewriting_untouched_values();
        blocks_mode_changes_while_an_output_is_on();
        toggles_only_the_requested_outputs();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
