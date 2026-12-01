#pragma once

#include "udp3305s/scpi_transport.hpp"

#include <chrono>
#include <filesystem>
#include <vector>

namespace udp3305s {

// Discover nodes for the UNI-T USB interface. Confirm the model over SCPI
// before using any device-specific commands.
[[nodiscard]] std::vector<std::filesystem::path> discover_usb_supplies();

class LinuxUsbtmc final : public ScpiTransport {
public:
    explicit LinuxUsbtmc(
        std::filesystem::path device,
        std::chrono::milliseconds timeout = std::chrono::milliseconds{1500});
    ~LinuxUsbtmc() override;

    LinuxUsbtmc(const LinuxUsbtmc&) = delete;
    LinuxUsbtmc& operator=(const LinuxUsbtmc&) = delete;

    void write(std::string_view command) override;
    [[nodiscard]] std::string query(std::string_view command) override;

private:
    void close() noexcept;
    [[noreturn]] void fail_io(std::string_view operation, std::string_view command, int error);
    [[noreturn]] void fail_frame(std::string_view command, std::string_view reason);

    std::filesystem::path device_;
    int fd_ = -1;
};

} // namespace udp3305s
