#pragma once

#include "udp3305s/scpi_transport.hpp"

#include <chrono>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace udp3305s {

enum class Output { ch1 = 1, ch2 = 2, ch3 = 3, series = 5, parallel = 6 };
enum class SupplyMode { independent, series, parallel };
enum class Regulation { constant_voltage, constant_current };

[[nodiscard]] std::string_view name(Output output);
[[nodiscard]] std::string_view name(SupplyMode mode);

struct Identity {
    std::string manufacturer;
    std::string model;
    std::string serial;
    std::string firmware;
};

struct SetpointRequest {
    int millivolts;
    int milliamps;
};

struct Setpoints {
    double volts;
    double amps;
};

struct Measurements {
    std::optional<double> volts;
    std::optional<double> amps;
    std::optional<double> watts;
};

struct Protection {
    double threshold;
    bool enabled;
    bool tripped;
};

struct OutputState {
    Output output;
    Setpoints setpoints;
    bool enabled;
    std::optional<Regulation> regulation;
    Measurements measured;
    Protection overvoltage;
    Protection overcurrent;
};

struct SupplyState {
    SupplyMode mode;
    std::vector<OutputState> outputs;
    bool overtemperature;
    std::chrono::steady_clock::time_point sampled_at;
};

class ProtocolError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Synchronous, with one owner of the transport for a full instrument operation.
// Constructing and taking a snapshot send only queries.
class PowerSupply {
public:
    explicit PowerSupply(ScpiTransport& transport);
    PowerSupply(const PowerSupply&) = delete;
    PowerSupply& operator=(const PowerSupply&) = delete;

    [[nodiscard]] const Identity& identity() const noexcept { return identity_; }
    [[nodiscard]] SupplyState read_state();
    [[nodiscard]] Setpoints set_setpoints(Output output, SetpointRequest request);
    void set_output(Output output, bool enabled);
    void all_outputs_off();

private:
    [[nodiscard]] SupplyMode read_mode();
    [[nodiscard]] Setpoints read_setpoints(Output output);
    [[nodiscard]] bool read_output_enabled(Output output);
    [[nodiscard]] OutputState read_output(Output output);
    void verify_mode(SupplyMode expected);

    ScpiTransport& transport_;
    Identity identity_;
};

} // namespace udp3305s
