#include "command_processor.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <sstream>
#include <vector>

namespace {

constexpr const char* kWhitespace = " \t\r\n\v\f";

std::vector<std::string> splitWords(const std::string& line) {
    std::istringstream stream(line);
    std::vector<std::string> words;
    std::string word;
    while (stream >> word) {
        words.push_back(word);
    }
    return words;
}

std::string toUpper(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return text;
}

std::string number(std::int64_t value) { return "INT " + std::to_string(value); }

std::string usage(const std::string& text) { return "ERR usage: " + text; }

}  // namespace

std::string CommandProcessor::process(const std::string& line) {
    const std::vector<std::string> args = splitWords(line);
    if (args.empty()) {
        return "ERR empty command";
    }
    const std::string command = toUpper(args[0]);
    const std::size_t count = args.size();

    if (command == "SET") return count >= 3 ? set(line) : usage("SET key value");
    if (command == "GET") return count == 2 ? get(args[1]) : usage("GET key");
    if (command == "DEL") return count == 2 ? number(store_.remove(args[1])) : usage("DEL key");
    if (command == "EXISTS") return count == 2 ? number(store_.exists(args[1])) : usage("EXISTS key");
    if (command == "EXPIRE") return count == 3 ? expire(args[1], args[2]) : usage("EXPIRE key seconds");
    if (command == "TTL") return count == 2 ? number(store_.ttl(args[1])) : usage("TTL key");
    if (command == "KEYS") return count == 1 ? keys() : usage("KEYS");
    if (command == "STATS") return count == 1 ? stats() : usage("STATS");
    if (command == "QUIT") return count == 1 ? kGoodbye : usage("QUIT");
    return "ERR unknown command '" + args[0] + "'";
}

std::string CommandProcessor::set(const std::string& line) {
    // Everything after the key is the value, so values can contain spaces.
    std::istringstream stream(line);
    std::string command;
    std::string key;
    stream >> command >> key >> std::ws;
    std::string value = line.substr(static_cast<std::size_t>(stream.tellg()));
    value.erase(value.find_last_not_of(kWhitespace) + 1);
    store_.set(key, value);
    return "OK";
}

std::string CommandProcessor::get(const std::string& key) {
    const std::optional<std::string> value = store_.get(key);
    return value ? "VALUE " + *value : "NIL";
}

std::string CommandProcessor::expire(const std::string& key, const std::string& secondsText) {
    std::int64_t seconds = 0;
    const char* end = secondsText.data() + secondsText.size();
    const auto [parsedTo, error] = std::from_chars(secondsText.data(), end, seconds);
    if (error != std::errc() || parsedTo != end) {
        return "ERR seconds must be a whole number";
    }
    if (seconds > Store::kMaxTtlSeconds) {
        return "ERR seconds is too large";
    }
    return number(store_.expire(key, seconds));
}

std::string CommandProcessor::keys() {
    const std::vector<std::string> keys = store_.keys();
    std::string reply = "KEYS " + std::to_string(keys.size());
    for (const std::string& key : keys) {
        reply += " " + key;
    }
    return reply;
}

std::string CommandProcessor::stats() {
    const Stats s = store_.stats();
    std::ostringstream reply;
    reply << "STATS keys=" << s.keys << " capacity=" << s.capacity << " hits=" << s.hits
          << " misses=" << s.misses << " evictions=" << s.evictions << " expired=" << s.expired;
    return reply.str();
}
