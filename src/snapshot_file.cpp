#include "snapshot_file.hpp"

#include <fstream>
#include <stdexcept>

namespace {

constexpr std::uint64_t kMagic = 0x4D524431;  // "MRD1": identifies our file format
constexpr std::uint64_t kMaxTextBytes = 1024 * 1024;

// Numbers are written byte by byte, so the file does not depend on the CPU's byte order.
void writeNumber(std::ostream& out, std::uint64_t number) {
    for (int shift = 0; shift < 64; shift += 8) {
        out.put(static_cast<char>((number >> shift) & 0xFF));
    }
}

std::uint64_t readNumber(std::istream& in) {
    std::uint64_t number = 0;
    for (int shift = 0; shift < 64; shift += 8) {
        const int byte = in.get();
        if (byte == std::char_traits<char>::eof()) {
            throw std::runtime_error("damaged snapshot");
        }
        number |= static_cast<std::uint64_t>(byte) << shift;
    }
    return number;
}

void writeText(std::ostream& out, const std::string& text) {
    writeNumber(out, text.size());
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}

std::string readText(std::istream& in) {
    const std::uint64_t length = readNumber(in);
    if (length > kMaxTextBytes) {
        throw std::runtime_error("damaged snapshot");
    }
    std::string text(length, '\0');
    if (!in.read(text.data(), static_cast<std::streamsize>(length))) {
        throw std::runtime_error("damaged snapshot");
    }
    return text;
}

}  // namespace

void SnapshotFile::save(const Items& items) const {
    if (file_.has_parent_path()) {
        std::filesystem::create_directories(file_.parent_path());
    }
    std::filesystem::path temp = file_;
    temp += ".tmp";

    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    writeNumber(out, kMagic);
    writeNumber(out, items.size());
    for (const auto& [key, entry] : items) {
        writeText(out, key);
        writeText(out, entry.value);
        writeNumber(out, static_cast<std::uint64_t>(entry.expiresAt));
    }
    out.close();
    if (!out) {
        throw std::runtime_error("could not write " + temp.string());
    }
    std::filesystem::rename(temp, file_);
}

Items SnapshotFile::load() const {
    Items items;
    if (!std::filesystem::exists(file_)) {
        return items;
    }
    std::ifstream in(file_, std::ios::binary);
    if (!in) {
        throw std::runtime_error("could not open " + file_.string());
    }
    if (readNumber(in) != kMagic) {
        throw std::runtime_error("not a MiniRedis snapshot: " + file_.string());
    }
    const std::uint64_t count = readNumber(in);
    for (std::uint64_t i = 0; i < count; ++i) {
        std::string key = readText(in);
        std::string value = readText(in);
        const auto expiresAt = static_cast<std::int64_t>(readNumber(in));
        items.emplace_back(std::move(key), Entry{std::move(value), expiresAt});
    }
    return items;
}
