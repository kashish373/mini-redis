// A small test program with no extra libraries: each TEST registers itself, main runs them all.
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <list>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "client.hpp"
#include "command_processor.hpp"
#include "lru_cache.hpp"
#include "server.hpp"
#include "snapshot_file.hpp"
#include "store.hpp"

namespace fs = std::filesystem;

struct Test {
    const char* name;
    std::function<void()> run;
};

std::vector<Test>& allTests() {
    static std::vector<Test> tests;
    return tests;
}

struct RegisterTest {
    RegisterTest(const char* name, std::function<void()> run) { allTests().push_back({name, run}); }
};

#define TEST(name)                                     \
    static void name();                                \
    static const RegisterTest register_##name(#name, name); \
    static void name()

template <typename A, typename B>
void checkEqual(const A& actual, const B& expected, int line) {
    if (!(actual == expected)) {
        std::ostringstream message;
        message << "line " << line << ": got [" << actual << "], expected [" << expected << "]";
        throw std::runtime_error(message.str());
    }
}

#define EQUAL(actual, expected) checkEqual((actual), (expected), __LINE__)
#define CHECK(condition) checkEqual(static_cast<bool>(condition), true, __LINE__)

template <typename Action>
bool throws(Action action) {
    try {
        action();
        return false;
    } catch (const std::exception&) {
        return true;
    }
}

// A new empty folder that is deleted at the end of the test.
struct TempFolder {
    fs::path path;
    TempFolder() {
        std::string pattern = (fs::temp_directory_path() / "miniredis-test-XXXXXX").string();
        if (mkdtemp(pattern.data()) == nullptr) {
            throw std::runtime_error("could not create a temporary folder");
        }
        path = pattern;
    }
    ~TempFolder() { fs::remove_all(path); }
};

ServerConfig testConfig(const TempFolder& folder, std::size_t maxClients = 64) {
    ServerConfig config;
    config.port = 0;
    config.capacity = 1000;
    config.maxClients = maxClients;
    config.snapshot = folder.path / "test.snapshot";
    return config;
}

std::string keysInOrder(const LruCache<std::string, int>& cache) {
    std::string keys;
    for (const auto& [key, value] : cache.itemsOldestFirst()) {
        keys += key;
    }
    return keys;
}

// ---------- LRU cache ----------

TEST(lru_evicts_the_least_recently_used_key) {
    LruCache<std::string, int> cache(2);
    cache.put("a", 1);
    cache.put("b", 2);
    CHECK(cache.get("a") != nullptr);  // "b" is now the oldest
    CHECK(cache.put("c", 3));
    CHECK(cache.peek("b") == nullptr);
    EQUAL(keysInOrder(cache), "ac");
}

TEST(lru_update_moves_key_to_front_without_eviction) {
    LruCache<std::string, int> cache(2);
    cache.put("a", 1);
    cache.put("b", 2);
    CHECK(!cache.put("a", 10));
    EQUAL(*cache.peek("a"), 10);
    EQUAL(keysInOrder(cache), "ba");
}

TEST(lru_peek_does_not_change_order) {
    LruCache<std::string, int> cache(2);
    cache.put("a", 1);
    cache.put("b", 2);
    cache.peek("a");
    EQUAL(keysInOrder(cache), "ab");
}

TEST(lru_works_with_capacity_one_and_rejects_zero) {
    LruCache<std::string, int> cache(1);
    cache.put("a", 1);
    cache.put("b", 2);
    EQUAL(keysInOrder(cache), "b");
    CHECK(cache.remove("b"));
    CHECK(!cache.remove("b"));
    EQUAL(cache.size(), 0u);
    CHECK(throws([] { LruCache<std::string, int> bad(0); }));
}

TEST(lru_matches_a_simple_list_model_for_random_operations) {
    LruCache<int, int> cache(8);
    std::list<std::pair<int, int>> model;  // oldest first
    std::mt19937 random(42);
    for (int step = 0; step < 20'000; ++step) {
        const int key = static_cast<int>(random() % 20);
        auto found = std::find_if(model.begin(), model.end(), [key](auto& item) { return item.first == key; });
        const unsigned action = random() % 3;
        if (action == 0) {
            if (found != model.end()) model.erase(found);
            else if (model.size() == 8) model.pop_front();
            model.emplace_back(key, step);
            cache.put(key, step);
        } else if (action == 1) {
            const int* value = cache.get(key);
            EQUAL(value != nullptr, found != model.end());
            if (value != nullptr) {
                EQUAL(*value, found->second);
                model.splice(model.end(), model, found);
            }
        } else {
            EQUAL(cache.remove(key), found != model.end());
            if (found != model.end()) model.erase(found);
        }
        const auto items = cache.itemsOldestFirst();
        CHECK(std::equal(items.begin(), items.end(), model.begin(), model.end()));
    }
}

// ---------- Store ----------

TEST(store_expires_keys_exactly_on_time) {
    std::int64_t now = 1000;
    Store store(10, [&now] { return now; });
    store.set("otp", "1234");
    EQUAL(store.ttl("otp"), Store::kNoExpiry);
    CHECK(store.expire("otp", 5));
    EQUAL(store.ttl("otp"), 5);
    now += 4999;
    EQUAL(store.ttl("otp"), 1);
    CHECK(store.exists("otp"));
    now += 1;
    CHECK(!store.get("otp").has_value());
    EQUAL(store.ttl("otp"), Store::kNoKey);
    EQUAL(store.stats().expired, 1u);
}

TEST(store_set_clears_old_expiry) {
    std::int64_t now = 0;
    Store store(10, [&now] { return now; });
    store.set("a", "1");
    store.expire("a", 1);
    store.set("a", "2");
    now += 5000;
    EQUAL(store.get("a").value_or("missing"), "2");
}

TEST(store_expire_handles_missing_keys_and_zero) {
    Store store(10);
    CHECK(!store.expire("missing", 10));
    store.set("a", "1");
    CHECK(store.expire("a", 0));
    CHECK(!store.exists("a"));
}

TEST(store_cleanup_removes_only_expired_keys) {
    std::int64_t now = 0;
    Store store(10, [&now] { return now; });
    store.set("short", "1");
    store.set("long", "1");
    store.set("forever", "1");
    store.expire("short", 1);
    store.expire("long", 100);
    now = 1000;
    EQUAL(store.keys().size(), 2u);
    EQUAL(store.stats().keys, 3u);  // still in memory until the cleanup runs
    EQUAL(store.removeExpired(), 1u);
    EQUAL(store.stats().keys, 2u);
}

TEST(store_counts_hits_misses_and_evictions) {
    Store store(1);
    store.set("a", "1");
    store.get("a");
    store.get("nope");
    store.set("b", "2");
    const Stats stats = store.stats();
    EQUAL(stats.hits, 1u);
    EQUAL(stats.misses, 1u);
    EQUAL(stats.evictions, 1u);
}

TEST(store_stays_correct_when_many_threads_use_it) {
    Store store(100);
    std::atomic<int> wrong = 0;
    std::vector<std::thread> threads;
    for (int id = 0; id < 8; ++id) {
        threads.emplace_back([&store, &wrong, id] {
            for (int i = 0; i < 3000; ++i) {
                const std::string key = "k" + std::to_string((i * 7 + id) % 200);
                store.set(key, "value-of-" + key);
                const auto value = store.get(key);
                if (value && *value != "value-of-" + key) ++wrong;
                if (i % 50 == 0) store.removeExpired();
            }
        });
    }
    for (auto& thread : threads) thread.join();
    EQUAL(wrong.load(), 0);
    EQUAL(store.stats().keys, 100u);
}

// ---------- Commands ----------

TEST(commands_give_the_documented_replies) {
    Store store(10);
    CommandProcessor commands(store);
    EQUAL(commands.process("SET name Kashish"), "OK");
    EQUAL(commands.process("get name"), "VALUE Kashish");
    EQUAL(commands.process("GET missing"), "NIL");
    EQUAL(commands.process("EXISTS name"), "INT 1");
    EQUAL(commands.process("TTL name"), "INT -1");
    EQUAL(commands.process("EXPIRE name 60"), "INT 1");
    EQUAL(commands.process("TTL name"), "INT 60");
    EQUAL(commands.process("KEYS"), "KEYS 1 name");
    EQUAL(commands.process("DEL name"), "INT 1");
    EQUAL(commands.process("DEL name"), "INT 0");
    EQUAL(commands.process("TTL name"), "INT -2");
    EQUAL(commands.process("KEYS"), "KEYS 0");
    EQUAL(commands.process("STATS"), "STATS keys=0 capacity=10 hits=1 misses=1 evictions=0 expired=0");
    EQUAL(commands.process("QUIT"), "BYE");
}

TEST(commands_keep_spaces_and_unicode_in_values) {
    Store store(10);
    CommandProcessor commands(store);
    commands.process("  SET  greeting   hello   नमस्ते world  ");
    EQUAL(commands.process("GET greeting"), "VALUE hello   नमस्ते world");
}

TEST(commands_reject_bad_input) {
    Store store(10);
    CommandProcessor commands(store);
    store.set("a", "1");
    for (const char* bad : {"", "   ", "JUMP", "SET", "SET a", "GET", "GET a b", "DEL", "EXPIRE a",
                            "EXPIRE a ten", "EXPIRE a 5x", "EXPIRE a 99999999999999999999",
                            "EXPIRE a 9999999999999", "TTL", "KEYS all", "STATS now", "QUIT now"}) {
        const std::string reply = commands.process(bad);
        if (!reply.starts_with("ERR ")) {
            throw std::runtime_error(std::string("accepted bad input: ") + bad);
        }
    }
    EQUAL(store.get("a").value_or("missing"), "1");
}

// ---------- Snapshot file ----------

TEST(snapshot_keeps_values_expiry_and_lru_order) {
    TempFolder folder;
    const SnapshotFile file(folder.path / "deep" / "data.snapshot");
    std::int64_t now = 0;
    Store before(3, [&now] { return now; });
    before.set("a", "one two");
    before.set("b", "नमस्ते");
    before.set("c", "3");
    before.expire("c", 10);
    before.get("a");  // order is now b, c, a
    file.save(before.snapshot());

    now = 4000;
    Store after(3, [&now] { return now; });
    after.restore(file.load());
    EQUAL(after.ttl("c"), 6);
    after.set("d", "4");  // evicts "b"
    CHECK(!after.exists("b"));
    EQUAL(after.get("a").value_or("missing"), "one two");
}

TEST(snapshot_skips_keys_that_expired_while_stopped) {
    TempFolder folder;
    const SnapshotFile file(folder.path / "data.snapshot");
    std::int64_t now = 0;
    Store before(3, [&now] { return now; });
    before.set("a", "1");
    before.expire("a", 1);
    file.save(before.snapshot());
    now = 60'000;
    Store after(3, [&now] { return now; });
    after.restore(file.load());
    EQUAL(after.stats().keys, 0u);
}

TEST(snapshot_missing_file_is_empty_but_damaged_file_is_an_error) {
    TempFolder folder;
    const fs::path path = folder.path / "data.snapshot";
    const SnapshotFile file(path);
    CHECK(file.load().empty());

    file.save({{"key", Entry{"a long enough value", Entry::kNever}}});
    const auto fullSize = fs::file_size(path);
    for (std::uintmax_t size = 0; size < fullSize; ++size) {
        file.save({{"key", Entry{"a long enough value", Entry::kNever}}});
        fs::resize_file(path, size);
        CHECK(throws([&file] { file.load(); }));
    }
    std::ofstream(path) << "this is some other file, not a snapshot";
    CHECK(throws([&file] { file.load(); }));
}

// ---------- Real server over TCP ----------

TEST(server_shares_data_between_clients) {
    TempFolder folder;
    Server server(testConfig(folder));
    server.start();
    Client first(server.port());
    Client second(server.port());
    EQUAL(first.send("SET city Delhi"), "OK");
    EQUAL(second.send("GET city"), "VALUE Delhi");
    EQUAL(first.send("QUIT"), "BYE");
    CHECK(throws([&first] { first.send("GET city"); }));
    EQUAL(second.send("GET city"), "VALUE Delhi");
}

TEST(server_handles_split_and_combined_packets) {
    TempFolder folder;
    Server server(testConfig(folder));
    server.start();
    Client client(server.port());
    EQUAL(client.send("SET a 1\nSET b 2\r\nGET b"), "OK");
    EQUAL(client.readReply(), "OK");
    EQUAL(client.readReply(), "VALUE 2");
    const std::string big(8000, 'x');  // arrives in more than one recv()
    EQUAL(client.send("SET big " + big), "OK");
    EQUAL(client.send("GET big"), "VALUE " + big);
}

TEST(server_rejects_lines_that_are_too_long) {
    TempFolder folder;
    Server server(testConfig(folder));
    server.start();
    Client bad(server.port());
    CHECK(bad.send(std::string(Server::kMaxLineLength + 1, 'x')).starts_with("ERR line is longer"));
    Client good(server.port());
    EQUAL(good.send("SET a 1"), "OK");
}

TEST(server_refuses_extra_clients_and_recovers) {
    TempFolder folder;
    Server server(testConfig(folder, 1));
    server.start();
    auto first = std::make_unique<Client>(server.port());
    EQUAL(first->send("SET a 1"), "OK");
    EQUAL(Client(server.port()).readReply(), "ERR too many clients");
    first.reset();

    // The worker needs a moment to notice that the first client left.
    bool connected = false;
    for (int attempt = 0; attempt < 100 && !connected; ++attempt) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        try {
            connected = Client(server.port()).send("GET a") == "VALUE 1";
        } catch (const std::exception&) {
        }
    }
    CHECK(connected);
}

TEST(server_answers_fifty_clients_at_once) {
    TempFolder folder;
    Server server(testConfig(folder));
    server.start();
    std::atomic<int> correct = 0;
    std::vector<std::thread> threads;
    for (int id = 0; id < 50; ++id) {
        threads.emplace_back([&server, &correct, id] {
            try {
                Client client(server.port());
                const std::string key = "client" + std::to_string(id);
                for (int i = 0; i < 100; ++i) {
                    const std::string value = std::to_string(i);
                    if (client.send("SET " + key + " " + value) == "OK" &&
                        client.send("GET " + key) == "VALUE " + value) {
                        ++correct;
                    }
                }
            } catch (const std::exception&) {
                // A lost connection leaves the count too low, which fails the check below.
            }
        });
    }
    for (auto& thread : threads) thread.join();
    EQUAL(correct.load(), 5000);
}

TEST(server_keeps_data_after_restart) {
    TempFolder folder;
    {
        Server server(testConfig(folder));
        server.start();
        Client client(server.port());
        client.send("SET saved yes");
        server.stop();  // must not hang while a client is still connected
    }
    Server server(testConfig(folder));
    server.start();
    EQUAL(Client(server.port()).send("GET saved"), "VALUE yes");
}

TEST(server_background_thread_removes_expired_keys) {
    TempFolder folder;
    Server server(testConfig(folder));
    server.start();
    Client client(server.port());
    client.send("SET temp 1");
    client.send("EXPIRE temp 1");
    // STATS never touches the key itself, so only the background thread can remove it.
    std::string stats;
    for (int attempt = 0; attempt < 50; ++attempt) {
        stats = client.send("STATS");
        if (stats.starts_with("STATS keys=0")) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    CHECK(stats.ends_with("expired=1"));
}

TEST(server_reports_a_port_that_is_in_use) {
    TempFolder folder;
    Server first(testConfig(folder));
    first.start();
    ServerConfig config = testConfig(folder);
    config.port = first.port();
    Server second(config);
    CHECK(throws([&second] { second.start(); }));
}

int main() {
    int failed = 0;
    for (const Test& test : allTests()) {
        try {
            test.run();
            std::cout << "PASS  " << test.name << '\n';
        } catch (const std::exception& e) {
            ++failed;
            std::cout << "FAIL  " << test.name << "  " << e.what() << '\n';
        }
    }
    std::cout << allTests().size() - static_cast<std::size_t>(failed) << " of " << allTests().size()
              << " tests passed\n";
    return failed == 0 ? 0 : 1;
}
