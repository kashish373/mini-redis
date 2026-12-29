#include <pthread.h>

#include <csignal>
#include <iostream>
#include <string>

#include "parse_number.hpp"
#include "server.hpp"

namespace {

ServerConfig readOptions(int argc, char** argv) {
    ServerConfig config;
    for (int i = 1; i < argc; i += 2) {
        const std::string option = argv[i];
        if (i + 1 == argc) {
            throw std::invalid_argument("missing value for " + option);
        }
        const std::string value = argv[i + 1];
        if (option == "--port") {
            config.port = static_cast<std::uint16_t>(parseNumber(option, value, 0, 65535));
        } else if (option == "--capacity") {
            config.capacity = parseNumber(option, value, 1, 10'000'000);
        } else if (option == "--max-clients") {
            config.maxClients = parseNumber(option, value, 1, 1000);
        } else if (option == "--file") {
            config.snapshot = value;
        } else {
            throw std::invalid_argument("unknown option " + option);
        }
    }
    return config;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        // Block these signals before any thread starts, then wait for one below.
        // This lets us shut down normally instead of inside a signal handler.
        sigset_t stopSignals;
        sigemptyset(&stopSignals);
        sigaddset(&stopSignals, SIGINT);
        sigaddset(&stopSignals, SIGTERM);
        pthread_sigmask(SIG_BLOCK, &stopSignals, nullptr);

        Server server(readOptions(argc, argv));
        server.start();
        std::cout << "MiniRedis is running on port " << server.port() << ". Press Ctrl+C to stop."
                  << std::endl;

        int signal = 0;
        sigwait(&stopSignals, &signal);
        std::cout << "Saving and stopping..." << std::endl;
        server.stop();
        return 0;
    } catch (const std::invalid_argument& e) {
        std::cerr << e.what() << "\nOptions: --port N  --capacity N  --max-clients N  --file PATH\n";
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "Could not start: " << e.what() << '\n';
        return 1;
    }
}
