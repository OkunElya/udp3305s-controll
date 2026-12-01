#pragma once

#include <string>
#include <string_view>

namespace udp3305s {

// One owner serializes calls for the lifetime of a connection. Commands omit
// the line ending. A query returns one complete response without its ending.
class ScpiTransport {
public:
    virtual ~ScpiTransport() = default;
    virtual void write(std::string_view command) = 0;
    [[nodiscard]] virtual std::string query(std::string_view command) = 0;
};

} // namespace udp3305s
