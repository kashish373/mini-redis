#include "store.hpp"

#include <chrono>
#include <stdexcept>

Store::Store(std::size_t capacity, Clock clock) : cache_(capacity), clock_(std::move(clock)) {}

std::int64_t Store::systemClock() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

void Store::set(const std::string& key, const std::string& value) {
    std::lock_guard lock(mutex_);
    if (cache_.put(key, Entry{value, Entry::kNever})) {
        ++evictions_;
    }
}

std::optional<std::string> Store::get(const std::string& key) {
    std::lock_guard lock(mutex_);
    if (findLive(key) == nullptr) {
        ++misses_;
        return std::nullopt;
    }
    ++hits_;
    return cache_.get(key)->value;
}

bool Store::remove(const std::string& key) {
    std::lock_guard lock(mutex_);
    return findLive(key) != nullptr && cache_.remove(key);
}

bool Store::exists(const std::string& key) {
    std::lock_guard lock(mutex_);
    return findLive(key) != nullptr;
}

bool Store::expire(const std::string& key, std::int64_t seconds) {
    if (seconds > kMaxTtlSeconds) {
        throw std::invalid_argument("seconds is too large");
    }
    std::lock_guard lock(mutex_);
    if (findLive(key) == nullptr) {
        return false;
    }
    if (seconds <= 0) {
        cache_.remove(key);
    } else {
        cache_.get(key)->expiresAt = clock_() + seconds * 1000;
    }
    return true;
}

std::int64_t Store::ttl(const std::string& key) {
    std::lock_guard lock(mutex_);
    const std::int64_t now = clock_();
    const Entry* entry = findLive(key);
    if (entry == nullptr) {
        return kNoKey;
    }
    if (entry->expiresAt == Entry::kNever) {
        return kNoExpiry;
    }
    return (entry->expiresAt - now + 999) / 1000;
}

std::vector<std::string> Store::keys() const {
    std::vector<std::string> keys;
    for (auto& [key, entry] : snapshot()) {
        keys.push_back(key);
    }
    return keys;
}

Stats Store::stats() const {
    std::lock_guard lock(mutex_);
    return Stats{cache_.size(), cache_.capacity(), hits_, misses_, evictions_, expired_};
}

std::size_t Store::removeExpired() {
    std::lock_guard lock(mutex_);
    const std::int64_t now = clock_();
    std::size_t removed = 0;
    for (const auto& [key, entry] : cache_.itemsOldestFirst()) {
        if (entry.isExpired(now)) {
            cache_.remove(key);
            ++removed;
        }
    }
    expired_ += removed;
    return removed;
}

Items Store::snapshot() const {
    std::lock_guard lock(mutex_);
    const std::int64_t now = clock_();
    Items items = cache_.itemsOldestFirst();
    std::erase_if(items, [now](const auto& item) { return item.second.isExpired(now); });
    return items;
}

void Store::restore(const Items& items) {
    std::lock_guard lock(mutex_);
    const std::int64_t now = clock_();
    for (const auto& [key, entry] : items) {
        if (!entry.isExpired(now)) {
            cache_.put(key, entry);
        }
    }
}

const Entry* Store::findLive(const std::string& key) {
    const Entry* entry = cache_.peek(key);
    if (entry != nullptr && entry->isExpired(clock_())) {
        cache_.remove(key);
        ++expired_;
        return nullptr;
    }
    return entry;
}
