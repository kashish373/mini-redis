#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lru_cache.hpp"

// A stored value and the time it expires, in milliseconds since 1970.
struct Entry {
    static constexpr std::int64_t kNever = -1;

    std::string value;
    std::int64_t expiresAt = kNever;

    bool isExpired(std::int64_t now) const { return expiresAt != kNever && now >= expiresAt; }
};

using Items = std::vector<std::pair<std::string, Entry>>;

struct Stats {
    std::size_t keys = 0;
    std::size_t capacity = 0;
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
    std::uint64_t evictions = 0;
    std::uint64_t expired = 0;
};

// Thread-safe key-value store with expiry and LRU eviction.
//
// One mutex protects everything. A read/write lock would not help much here,
// because even GET changes the LRU order and is therefore a write.
class Store {
public:
    using Clock = std::function<std::int64_t()>;

    static constexpr std::int64_t kNoExpiry = -1;
    static constexpr std::int64_t kNoKey = -2;
    static constexpr std::int64_t kMaxTtlSeconds = 100LL * 365 * 24 * 60 * 60;

    // Tests pass their own clock, so they can check expiry without sleeping.
    explicit Store(std::size_t capacity, Clock clock = systemClock);

    // Like Redis, SET clears any earlier expiry on the key.
    void set(const std::string& key, const std::string& value);
    std::optional<std::string> get(const std::string& key);
    bool remove(const std::string& key);
    bool exists(const std::string& key);

    // Zero or less deletes the key now. Returns false if the key is missing.
    bool expire(const std::string& key, std::int64_t seconds);

    // Returns seconds left (rounded up), kNoExpiry or kNoKey.
    std::int64_t ttl(const std::string& key);

    std::vector<std::string> keys() const;
    Stats stats() const;

    // Deletes every expired key. The background thread calls this.
    std::size_t removeExpired();

    // Copies the live entries, least recently used first.
    Items snapshot() const;

    // Oldest entries go in first, so the LRU order is rebuilt correctly.
    void restore(const Items& items);

    static std::int64_t systemClock();

private:
    // Finds a live entry and deletes it if it has expired. The caller must hold the mutex.
    const Entry* findLive(const std::string& key);

    mutable std::mutex mutex_;
    LruCache<std::string, Entry> cache_;
    Clock clock_;
    std::uint64_t hits_ = 0;
    std::uint64_t misses_ = 0;
    std::uint64_t evictions_ = 0;
    std::uint64_t expired_ = 0;
};
