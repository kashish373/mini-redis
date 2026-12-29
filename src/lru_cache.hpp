#pragma once

#include <cstddef>
#include <memory>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

// A fixed-size cache that removes the least recently used entry when it is full.
//
// The hash map finds a node in O(1) on average. The doubly linked list keeps usage
// order: the most recently used node is next to head_, the oldest is next to tail_.
//
// This class is not thread-safe. Store guards it with a mutex.
template <typename Key, typename Value>
class LruCache {
public:
    explicit LruCache(std::size_t capacity) : capacity_(capacity) {
        if (capacity == 0) {
            throw std::invalid_argument("capacity must be at least 1");
        }
        head_.next = &tail_;
        tail_.prev = &head_;
    }

    // The list holds raw pointers into this object, so copying would break them.
    LruCache(const LruCache&) = delete;
    LruCache& operator=(const LruCache&) = delete;

    // Returns the value and marks it as most recently used, or returns nullptr.
    Value* get(const Key& key) {
        auto found = nodes_.find(key);
        if (found == nodes_.end()) {
            return nullptr;
        }
        Node* node = found->second.get();
        unlink(node);
        linkFirst(node);
        return &node->value;
    }

    // Returns the value without changing the usage order, or returns nullptr.
    const Value* peek(const Key& key) const {
        auto found = nodes_.find(key);
        return found == nodes_.end() ? nullptr : &found->second->value;
    }

    // Adds or replaces a value. Returns true if another entry was evicted to make room.
    bool put(const Key& key, Value value) {
        if (Value* existing = get(key)) {
            *existing = std::move(value);
            return false;
        }

        bool evicted = false;
        if (nodes_.size() == capacity_) {
            Node* oldest = tail_.prev;
            unlink(oldest);
            // Move the key out first: erase() destroys the node that owns it.
            Key oldestKey = std::move(oldest->key);
            nodes_.erase(oldestKey);
            evicted = true;
        }

        auto node = std::make_unique<Node>();
        node->key = key;
        node->value = std::move(value);
        Node* raw = node.get();
        nodes_.emplace(key, std::move(node));
        linkFirst(raw);
        return evicted;
    }

    bool remove(const Key& key) {
        auto found = nodes_.find(key);
        if (found == nodes_.end()) {
            return false;
        }
        unlink(found->second.get());
        nodes_.erase(found);
        return true;
    }

    std::size_t size() const { return nodes_.size(); }
    std::size_t capacity() const { return capacity_; }

    // Returns a copy of all entries, least recently used first.
    std::vector<std::pair<Key, Value>> itemsOldestFirst() const {
        std::vector<std::pair<Key, Value>> items;
        items.reserve(nodes_.size());
        for (const Node* node = tail_.prev; node != &head_; node = node->prev) {
            items.emplace_back(node->key, node->value);
        }
        return items;
    }

private:
    struct Node {
        Key key{};
        Value value{};
        Node* prev = nullptr;
        Node* next = nullptr;
    };

    void linkFirst(Node* node) {
        node->prev = &head_;
        node->next = head_.next;
        head_.next->prev = node;
        head_.next = node;
    }

    static void unlink(Node* node) {
        node->prev->next = node->next;
        node->next->prev = node->prev;
    }

    std::size_t capacity_;
    // The map owns the nodes. The list only points at them.
    std::unordered_map<Key, std::unique_ptr<Node>> nodes_;
    // Dummy nodes at both ends, so insert and remove need no null checks.
    Node head_;
    Node tail_;
};
