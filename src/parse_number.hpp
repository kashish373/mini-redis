#pragma once

#include <charconv>
#include <cstddef>
#include <stdexcept>
#include <string>

// Converts a command-line value to a whole number between min and max, or throws.
inline std::size_t parseNumber(const std::string& name, const std::string& text,
                               std::size_t min, std::size_t max) {
    std::size_t number = 0;
    const char* end = text.data() + text.size();
    const auto [parsedTo, error] = std::from_chars(text.data(), end, number);
    if (error != std::errc() || parsedTo != end || number < min || number > max) {
        throw std::invalid_argument(name + " must be a whole number from " + std::to_string(min) +
                                    " to " + std::to_string(max));
    }
    return number;
}
