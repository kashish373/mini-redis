#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

#include "command_processor.hpp"
#include "snapshot_file.hpp"
#include "store.hpp"
#include "thread_pool.hpp"

struct ServerConfig {
    std::uint16_t port = 6380;  // 0 lets the system pick a free port
    std::size_t capacity = 10'000;
    std::size_t maxClients = 64;
    std::filesystem::path snapshot = "data/miniredis.snapshot";
};

// Accepts TCP connections and gives each client one thread from a limited pool.
// A background thread removes expired keys and saves snapshots.
class Server {
public:
    static constexpr std::size_t kMaxLineLength = 8192;

    explicit Server(ServerConfig config);
    ~Server();

    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // Loads the snapshot and starts listening. Throws if either fails.
    void start();

    // Disconnects everyone, joins all threads, then saves the final data.
    void stop();

    std::uint16_t port() const { return port_; }

private:
    void listenOnLocalhost();
    void acceptClients();
    void serve(int socket);
    void doBackgroundWork();
    void save();

    ServerConfig config_;
    Store store_;
    CommandProcessor processor_;
    SnapshotFile snapshotFile_;

    int listener_ = -1;
    std::uint16_t port_ = 0;
    std::atomic<bool> running_ = false;

    std::mutex clientsMutex_;
    std::set<int> clients_;  // open client sockets, so stop() can disconnect them

    std::mutex backgroundMutex_;
    std::condition_variable wakeBackground_;

    std::unique_ptr<ThreadPool> pool_;
    std::thread acceptThread_;
    std::thread backgroundThread_;
};
