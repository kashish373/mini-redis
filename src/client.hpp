#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>

#include "connection.hpp"

// Sends one command at a time and waits for the reply.
class Client {
public:
    explicit Client(std::uint16_t port)
        : connection_(Connection::connectToLocalhost(port), kMaxReplyLength, kTimeoutSeconds) {}

    std::string send(const std::string& command) {
        if (!connection_.sendLine(command)) {
            throw std::runtime_error("the server closed the connection");
        }
        return readReply();
    }

    std::string readReply() {
        std::string reply;
        if (connection_.readLine(reply) != Connection::ReadResult::Line) {
            throw std::runtime_error("the server closed the connection");
        }
        return reply;
    }

private:
    static constexpr std::size_t kMaxReplyLength = 128 * 1024 * 1024;  // KEYS can be long
    static constexpr int kTimeoutSeconds = 10;

    Connection connection_;
};
