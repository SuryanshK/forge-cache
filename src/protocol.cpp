#include "protocol.hpp"

#include <algorithm>
#include <cctype>
#include <climits>

namespace forgecache {

std::vector<std::string> tokenize(const std::string& line) {
    std::vector<std::string> tokens;
    std::size_t cursor = 0;

    while (cursor < line.size()) {
        while (cursor < line.size() &&
               std::isspace(static_cast<unsigned char>(line[cursor]))) {
            ++cursor;
        }
        if (cursor == line.size()) break;

        std::string token;
        if (line[cursor] == '"') {
            ++cursor;
            bool closed = false;
            while (cursor < line.size()) {
                char ch = line[cursor++];
                if (ch == '\\') {
                    if (cursor == line.size()) return {};
                    token += line[cursor++];
                } else if (ch == '"') {
                    closed = true;
                    break;
                } else {
                    token += ch;
                }
            }
            if (!closed || (cursor < line.size() &&
                            !std::isspace(static_cast<unsigned char>(line[cursor])))) {
                return {};
            }
        } else {
            while (cursor < line.size() &&
                   !std::isspace(static_cast<unsigned char>(line[cursor]))) {
                token += line[cursor++];
            }
        }
        tokens.push_back(std::move(token));
    }
    return tokens;
}

namespace {
std::string to_upper(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    return value;
}

bool parse_long(const std::string& input, long& value) {
    try {
        std::size_t used = 0;
        const long parsed = std::stol(input, &used);
        if (used != input.size()) return false;
        value = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

bool valid_key(const std::string& key) {
    return !key.empty() && key.find_first_of("\r\n") == std::string::npos;
}
} // namespace

Command parse_command(const std::vector<std::string>& tokens) {
    Command cmd;
    if (tokens.empty()) return cmd;

    const std::string op = to_upper(tokens[0]);
    if (op == "PING" && tokens.size() == 1) {
        cmd.type = Command::Type::PING;
        return cmd;
    }
    if (op == "GET" && tokens.size() == 2 && valid_key(tokens[1])) {
        cmd.type = Command::Type::GET;
        cmd.key = tokens[1];
        return cmd;
    }
    if (op == "DEL" && tokens.size() == 2 && valid_key(tokens[1])) {
        cmd.type = Command::Type::DEL;
        cmd.key = tokens[1];
        return cmd;
    }
    if (op == "EXPIRE" && tokens.size() == 3 && valid_key(tokens[1])) {
        long ttl = 0;
        if (parse_long(tokens[2], ttl) && ttl >= 0) {
            cmd.type = Command::Type::EXPIRE;
            cmd.key = tokens[1];
            cmd.ttl_seconds = ttl;
            cmd.has_ttl = true;
        }
        return cmd;
    }
    if (op == "SET" && (tokens.size() == 3 || tokens.size() == 5) &&
        valid_key(tokens[1]) && tokens[2].find_first_of("\r\n") == std::string::npos) {
        cmd.type = Command::Type::SET;
        cmd.key = tokens[1];
        cmd.value = tokens[2];
        if (tokens.size() == 5) {
            long ttl = 0;
            if (to_upper(tokens[3]) != "EX" || !parse_long(tokens[4], ttl) || ttl <= 0) {
                cmd.type = Command::Type::UNKNOWN;
                return cmd;
            }
            cmd.ttl_seconds = ttl;
            cmd.has_ttl = true;
        }
        return cmd;
    }
    return cmd;
}

} // namespace forgecache
