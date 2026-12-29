#pragma once

#include <string>

#include "store.hpp"

// Turns one line of text into a store operation and a one-line reply.
class CommandProcessor {
public:
    static constexpr const char* kGoodbye = "BYE";

    explicit CommandProcessor(Store& store) : store_(store) {}

    std::string process(const std::string& line);

private:
    std::string set(const std::string& line);
    std::string get(const std::string& key);
    std::string expire(const std::string& key, const std::string& secondsText);
    std::string keys();
    std::string stats();

    Store& store_;
};
