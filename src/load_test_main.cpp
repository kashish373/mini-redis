// Measures a running server with many clients: 80% GET and 20% SET on 1,000 keys.
#include <algorithm>
#include <chrono>
#include <exception>
#include <iomanip>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "client.hpp"
#include "parse_number.hpp"

using SteadyClock = std::chrono::steady_clock;

namespace {

struct Worker {
    std::unique_ptr<Client> client;
    std::mt19937 random;
    std::vector<double> latenciesMs;
    std::exception_ptr error;

    void run(std::size_t requests) {
        try {
            latenciesMs.clear();
            latenciesMs.reserve(requests);
            for (std::size_t i = 0; i < requests; ++i) {
                const std::string key = "load:" + std::to_string(random() % 1000);
                const std::string command =
                    random() % 100 < 80 ? "GET " + key : "SET " + key + " value" + std::to_string(i);
                const auto start = SteadyClock::now();
                const std::string reply = client->send(command);
                const std::chrono::duration<double, std::milli> time = SteadyClock::now() - start;
                if (reply.starts_with("ERR")) {
                    throw std::runtime_error(reply);
                }
                latenciesMs.push_back(time.count());
            }
        } catch (...) {
            error = std::current_exception();
        }
    }
};

// Runs every worker at the same time and returns the seconds taken.
double runAll(std::vector<Worker>& workers, std::size_t requests) {
    const auto start = SteadyClock::now();
    std::vector<std::thread> threads;
    for (Worker& worker : workers) {
        threads.emplace_back([&worker, requests] { worker.run(requests); });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    const std::chrono::duration<double> time = SteadyClock::now() - start;
    for (const Worker& worker : workers) {
        if (worker.error) {
            std::rethrow_exception(worker.error);
        }
    }
    return time.count();
}

double percentile(const std::vector<double>& sorted, std::size_t percent) {
    return sorted[(sorted.size() * percent + 99) / 100 - 1];
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const auto port =
            static_cast<std::uint16_t>(argc > 1 ? parseNumber("port", argv[1], 1, 65535) : 6380);
        const std::size_t clients = argc > 2 ? parseNumber("clients", argv[2], 1, 1000) : 50;
        const std::size_t requests = argc > 3 ? parseNumber("requests", argv[3], 1, 1'000'000) : 10'000;

        std::vector<Worker> workers(clients);
        for (std::size_t i = 0; i < clients; ++i) {
            workers[i].client = std::make_unique<Client>(port);
            workers[i].random.seed(static_cast<unsigned>(i));
        }

        runAll(workers, requests / 5 + 1);  // warm-up, not reported
        const double seconds = runAll(workers, requests);

        std::vector<double> latencies;
        for (const Worker& worker : workers) {
            latencies.insert(latencies.end(), worker.latenciesMs.begin(), worker.latenciesMs.end());
        }
        std::sort(latencies.begin(), latencies.end());

        std::cout << std::fixed << std::setprecision(2) << "Clients: " << clients
                  << ", requests: " << latencies.size() << ", errors: 0\n"
                  << "Time: " << seconds << " s, throughput: "
                  << static_cast<long>(static_cast<double>(latencies.size()) / seconds)
                  << " requests/s\n"
                  << std::setprecision(3) << "Latency: p50 " << percentile(latencies, 50) << " ms, p95 "
                  << percentile(latencies, 95) << " ms, p99 " << percentile(latencies, 99) << " ms\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Load test failed: " << e.what() << '\n';
        return 1;
    }
}
