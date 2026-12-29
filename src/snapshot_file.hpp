#pragma once

#include <filesystem>

#include "store.hpp"

// Saves the store to one file and loads it back.
class SnapshotFile {
public:
    explicit SnapshotFile(std::filesystem::path file) : file_(std::move(file)) {}

    // Writes a temporary file and then renames it over the old one. If the program
    // stops halfway through, the previous snapshot is still intact.
    void save(const Items& items) const;

    // Returns the saved entries, or an empty list if there is no file yet.
    Items load() const;

private:
    std::filesystem::path file_;
};
