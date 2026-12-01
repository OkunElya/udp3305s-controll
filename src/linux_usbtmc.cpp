#include "udp3305s/linux_usbtmc.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <linux/usb/tmc.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace udp3305s {
namespace {

constexpr std::size_t max_command_bytes = 255;
constexpr std::size_t max_response_bytes = 4096;

std::string read_attribute(const std::filesystem::path& path)
{
    std::ifstream file(path);
    std::string value;
    file >> value;
    return value;
}

bool printable_scpi(char character)
{
    return character >= ' ' && character <= '~';
}

} // namespace

std::vector<std::filesystem::path> discover_usb_supplies()
{
    namespace fs = std::filesystem;
    const fs::path usb_class = "/sys/class/usbmisc";
    std::error_code error;
    const fs::directory_iterator entries(usb_class, error);
    if (error == std::errc::no_such_file_or_directory) {
        return {};
    }
    if (error) {
        throw fs::filesystem_error("Enumerate USBTMC devices", usb_class, error);
    }

    std::vector<fs::path> devices;
    for (const auto& entry : entries) {
        const auto name = entry.path().filename();
        if (!name.native().starts_with("usbtmc")) {
            continue;
        }

        const auto interface = fs::canonical(entry.path() / "device", error);
        if (error) {
            continue; // The device may have disappeared during enumeration.
        }
        const auto usb_device = interface.parent_path();
        if (read_attribute(usb_device / "idVendor") == "0483" &&
            read_attribute(usb_device / "idProduct") == "5740") {
            const auto node = fs::path("/dev") / name;
            if (fs::is_character_file(node, error)) {
                devices.push_back(node);
            }
        }
    }
    std::ranges::sort(devices);
    return devices;
}

LinuxUsbtmc::LinuxUsbtmc(std::filesystem::path device, std::chrono::milliseconds timeout)
    : device_(std::move(device))
{
    if (timeout.count() < 1 || timeout.count() > std::numeric_limits<std::uint32_t>::max()) {
        throw std::invalid_argument("USBTMC timeout must be a positive 32-bit millisecond value");
    }

    fd_ = ::open(device_.c_str(), O_RDWR | O_CLOEXEC | O_NOCTTY);
    if (fd_ == -1) {
        throw std::system_error(errno, std::generic_category(), "Open " + device_.string());
    }

    try {
        // Cooperative exclusion covers complete SCPI transactions across processes.
        if (::flock(fd_, LOCK_EX | LOCK_NB) == -1) {
            throw std::system_error(errno, std::generic_category(), "Lock " + device_.string());
        }
        auto milliseconds = static_cast<std::uint32_t>(timeout.count());
        if (::ioctl(fd_, USBTMC_IOCTL_SET_TIMEOUT, &milliseconds) == -1) {
            throw std::system_error(
                errno, std::generic_category(), "Set USBTMC timeout on " + device_.string());
        }
    } catch (...) {
        close();
        throw;
    }
}

LinuxUsbtmc::~LinuxUsbtmc()
{
    close();
}

void LinuxUsbtmc::close() noexcept
{
    if (fd_ != -1) {
        ::close(std::exchange(fd_, -1));
    }
}

void LinuxUsbtmc::write(std::string_view command)
{
    if (fd_ == -1) {
        throw std::runtime_error("USBTMC session is closed. Open a new connection to read the device.");
    }
    if (command.empty() || command.size() > max_command_bytes ||
        !std::ranges::all_of(command, printable_scpi) || command.find(';') != command.npos) {
        throw std::invalid_argument("Expected one printable ASCII SCPI command");
    }

    std::string frame(command);
    frame += '\n';
    const auto count = ::write(fd_, frame.data(), frame.size());
    if (count == -1) {
        fail_io("Write", command, errno);
    }
    // Each write is a USBTMC message. A short write has an ambiguous outcome.
    if (static_cast<std::size_t>(count) != frame.size()) {
        fail_frame(command, "short USBTMC write");
    }
}

std::string LinuxUsbtmc::query(std::string_view command)
{
    write(command);
    std::array<char, max_response_bytes> buffer;
    const auto count = ::read(fd_, buffer.data(), buffer.size());
    if (count == -1) {
        fail_io("Read response to", command, errno);
    }
    if (count == 0 || static_cast<std::size_t>(count) == buffer.size() ||
        buffer[static_cast<std::size_t>(count) - 1] != '\n') {
        fail_frame(command, "missing or oversized SCPI response");
    }

    std::string_view response(buffer.data(), static_cast<std::size_t>(count) - 1);
    if (response.ends_with('\r')) {
        response.remove_suffix(1);
    }
    if (response.empty() || !std::ranges::all_of(response, [](char character) {
            return printable_scpi(character) || character == '\t';
        })) {
        fail_frame(command, "invalid SCPI response line");
    }
    return std::string(response);
}

void LinuxUsbtmc::fail_io(std::string_view operation, std::string_view command, int error)
{
    close();
    throw std::system_error(error, std::generic_category(),
        std::string(operation) + " " + std::string(command) + " on " + device_.string() +
            " (session closed)");
}

void LinuxUsbtmc::fail_frame(std::string_view command, std::string_view reason)
{
    close();
    throw std::runtime_error("SCPI " + std::string(command) + " on " + device_.string() +
        ": " + std::string(reason) + " (session closed)");
}

} // namespace udp3305s
