#include "connection.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <cerrno>
#include <system_error>

#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;
#endif

Connection::Connection(int socket, std::size_t maxLineLength, int timeoutSeconds)
    : socket_(socket), maxLineLength_(maxLineLength) {
    const int on = 1;
    // Send small replies at once instead of waiting to fill a packet.
    setsockopt(socket_, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
#ifdef SO_NOSIGPIPE
    // Writing to a closed socket should return an error, not kill the program.
    setsockopt(socket_, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
    timeval timeout{};
    timeout.tv_sec = timeoutSeconds;
    setsockopt(socket_, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(socket_, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
}

Connection::~Connection() { close(socket_); }

int Connection::connectToLocalhost(std::uint16_t port) {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        throw std::system_error(errno, std::generic_category(), "socket");
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
        const int error = errno;
        close(fd);
        throw std::system_error(error, std::generic_category(), "connect");
    }
    return fd;
}

Connection::ReadResult Connection::readLine(std::string& line) {
    std::size_t searchFrom = 0;
    while (true) {
        // TCP is a stream: one recv may hold half a line or several lines.
        const std::size_t newline = buffer_.find('\n', searchFrom);
        if (newline != std::string::npos) {
            if (newline > maxLineLength_) {
                return ReadResult::TooLong;
            }
            line = buffer_.substr(0, newline);
            buffer_.erase(0, newline + 1);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            return ReadResult::Line;
        }
        if (buffer_.size() > maxLineLength_) {
            return ReadResult::TooLong;
        }
        searchFrom = buffer_.size();

        char chunk[4096];
        const ssize_t received = recv(socket_, chunk, sizeof(chunk), 0);
        if (received > 0) {
            buffer_.append(chunk, static_cast<std::size_t>(received));
        } else if (received == 0 || errno != EINTR) {
            return ReadResult::Closed;  // disconnected, timed out or failed
        }
    }
}

bool Connection::sendLine(const std::string& line) {
    const std::string data = line + '\n';
    std::size_t sent = 0;
    while (sent < data.size()) {
        // send() may accept only part of the data, so keep going until it is all sent.
        const ssize_t count = send(socket_, data.data() + sent, data.size() - sent, kSendFlags);
        if (count > 0) {
            sent += static_cast<std::size_t>(count);
        } else if (errno != EINTR) {
            return false;
        }
    }
    return true;
}
