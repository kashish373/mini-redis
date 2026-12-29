#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// Owns one TCP socket and sends or receives text lines on it.
class Connection {
public:
    enum class ReadResult { Line, Closed, TooLong };

    // Takes ownership of an open socket.
    Connection(int socket, std::size_t maxLineLength, int timeoutSeconds);
    ~Connection();

    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;

    // Connects to a server on this computer. Throws std::system_error on failure.
    static int connectToLocalhost(std::uint16_t port);

    // Reads up to the next newline. The length limit stops one client using up all memory.
    ReadResult readLine(std::string& line);

    // Returns false if the other side has gone.
    bool sendLine(const std::string& line);

private:
    int socket_;
    std::size_t maxLineLength_;
    std::string buffer_;  // bytes received but not yet returned as a line
};
