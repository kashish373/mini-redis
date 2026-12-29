#include "server.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <iostream>
#include <system_error>

#include "connection.hpp"

namespace {

constexpr int kIdleTimeoutSeconds = 5 * 60;
constexpr int kSaveEverySeconds = 30;
constexpr int kPollMilliseconds = 200;

[[noreturn]] void throwSystemError(const char* what) {
    throw std::system_error(errno, std::generic_category(), what);
}

}  // namespace

Server::Server(ServerConfig config)
    : config_(std::move(config)),
      store_(config_.capacity),
      processor_(store_),
      snapshotFile_(config_.snapshot) {}

Server::~Server() {
    stop();
    if (listener_ >= 0) {
        close(listener_);
    }
}

void Server::start() {
    store_.restore(snapshotFile_.load());
    listenOnLocalhost();
    pool_ = std::make_unique<ThreadPool>(config_.maxClients);
    running_ = true;
    acceptThread_ = std::thread([this] { acceptClients(); });
    backgroundThread_ = std::thread([this] { doBackgroundWork(); });
}

void Server::listenOnLocalhost() {
    listener_ = socket(AF_INET, SOCK_STREAM, 0);
    if (listener_ < 0) {
        throwSystemError("socket");
    }
    const int on = 1;
    setsockopt(listener_, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(config_.port);
    // There is no password, so only programs on this computer may connect.
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(listener_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
        throwSystemError("bind");
    }
    if (listen(listener_, SOMAXCONN) < 0) {
        throwSystemError("listen");
    }

    socklen_t length = sizeof(address);
    if (getsockname(listener_, reinterpret_cast<sockaddr*>(&address), &length) < 0) {
        throwSystemError("getsockname");
    }
    port_ = ntohs(address.sin_port);
}

void Server::acceptClients() {
    while (running_) {
        // poll() with a timeout lets this loop notice that the server is stopping.
        pollfd waiting{listener_, POLLIN, 0};
        if (poll(&waiting, 1, kPollMilliseconds) <= 0) {
            continue;
        }
        const int client = accept(listener_, nullptr, nullptr);
        if (client < 0) {
            continue;
        }
        {
            std::lock_guard lock(clientsMutex_);
            clients_.insert(client);
        }
        if (!pool_->trySubmit([this, client] { serve(client); })) {
            {
                std::lock_guard lock(clientsMutex_);
                clients_.erase(client);
            }
            Connection(client, kMaxLineLength, 1).sendLine("ERR too many clients");
        }
    }
}

void Server::serve(int socket) {
    Connection connection(socket, kMaxLineLength, kIdleTimeoutSeconds);
    std::string line;
    while (running_) {
        const Connection::ReadResult result = connection.readLine(line);
        if (result == Connection::ReadResult::TooLong) {
            connection.sendLine("ERR line is longer than " + std::to_string(kMaxLineLength) + " bytes");
            break;
        }
        if (result == Connection::ReadResult::Closed) {
            break;
        }
        const std::string reply = processor_.process(line);
        if (!connection.sendLine(reply) || reply == CommandProcessor::kGoodbye) {
            break;
        }
    }
    // Forget the socket before it is closed, so stop() never touches a reused number.
    std::lock_guard lock(clientsMutex_);
    clients_.erase(socket);
}

void Server::doBackgroundWork() {
    int seconds = 0;
    std::unique_lock lock(backgroundMutex_);
    while (!wakeBackground_.wait_for(lock, std::chrono::seconds(1), [this] { return !running_; })) {
        store_.removeExpired();
        if (++seconds % kSaveEverySeconds == 0) {
            save();
        }
    }
}

void Server::save() {
    try {
        snapshotFile_.save(store_.snapshot());
    } catch (const std::exception& e) {
        std::cerr << "Could not save snapshot: " << e.what() << '\n';
    }
}

void Server::stop() {
    {
        std::lock_guard lock(backgroundMutex_);
        if (!running_) {
            return;
        }
        running_ = false;
    }
    wakeBackground_.notify_all();
    acceptThread_.join();
    backgroundThread_.join();
    {
        // shutdown() wakes up any thread that is waiting in recv().
        std::lock_guard lock(clientsMutex_);
        for (int client : clients_) {
            shutdown(client, SHUT_RDWR);
        }
    }
    pool_->stop();
    save();
}
