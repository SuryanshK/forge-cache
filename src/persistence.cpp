#include "persistence.hpp"

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <unistd.h>

namespace forgecache {
namespace {

std::string hex_encode(const std::string& input) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string encoded;
    encoded.reserve(input.size() * 2);
    for (unsigned char ch : input) {
        encoded += digits[ch >> 4];
        encoded += digits[ch & 0x0f];
    }
    return encoded;
}

bool hex_decode(const std::string& input, std::string& output) {
    if (input.size() % 2 != 0) return false;
    output.clear();
    output.reserve(input.size() / 2);
    const auto digit = [](char ch) -> int {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < input.size(); i += 2) {
        const int high = digit(input[i]);
        const int low = digit(input[i + 1]);
        if (high < 0 || low < 0) return false;
        output += static_cast<char>((high << 4) | low);
    }
    return true;
}

std::int64_t milliseconds_since_epoch(std::chrono::system_clock::time_point time) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count();
}

bool parse_i64(const std::string& input, std::int64_t& value) {
    try {
        std::size_t used = 0;
        const auto parsed = std::stoll(input, &used);
        if (used != input.size()) return false;
        value = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

Store::Expiration expiration_from_field(const std::string& input, bool& valid) {
    valid = true;
    if (input == "-") return std::nullopt;
    std::int64_t milliseconds = 0;
    if (!parse_i64(input, milliseconds)) {
        valid = false;
        return std::nullopt;
    }
    return std::chrono::system_clock::time_point(std::chrono::milliseconds(milliseconds));
}
} // namespace

AofLog::AofLog(const std::string& path) : path_(path) {}

AofLog::~AofLog() {
    if (fd_ >= 0) ::close(fd_);
}

void AofLog::open() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (fd_ >= 0) return;
    fd_ = ::open(path_.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0600);
    if (fd_ < 0) {
        throw std::runtime_error("failed to open AOF file '" + path_ + "': " +
                                 std::strerror(errno));
    }
}

void AofLog::append_record(const std::string& record) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (fd_ < 0) throw std::runtime_error("AOF is not open");
    std::size_t offset = 0;
    while (offset < record.size()) {
        const ssize_t count = ::write(fd_, record.data() + offset, record.size() - offset);
        if (count < 0) {
            if (errno == EINTR) continue;
            throw std::runtime_error("failed to append AOF: " + std::string(std::strerror(errno)));
        }
        offset += static_cast<std::size_t>(count);
    }
    if (::fsync(fd_) != 0) {
        throw std::runtime_error("failed to fsync AOF: " + std::string(std::strerror(errno)));
    }
}

void AofLog::log_set(const std::string& key, const std::string& value,
                     Store::Expiration expires_at) {
    const std::string expiry = expires_at ? std::to_string(milliseconds_since_epoch(*expires_at)) : "-";
    append_record("S " + hex_encode(key) + " " + hex_encode(value) + " " + expiry + "\n");
}

void AofLog::log_del(const std::string& key) {
    append_record("D " + hex_encode(key) + "\n");
}

void AofLog::log_expire(const std::string& key,
                        std::chrono::system_clock::time_point expires_at) {
    append_record("E " + hex_encode(key) + " " +
                  std::to_string(milliseconds_since_epoch(expires_at)) + "\n");
}

void AofLog::replay_into(Store& store) {
    std::ifstream in(path_);
    if (!in.is_open()) return;

    std::string line;
    std::size_t replayed = 0;
    std::size_t ignored = 0;
    while (std::getline(in, line)) {
        std::istringstream fields(line);
        std::string type;
        std::string key_field;
        std::string value_field;
        std::string extra;
        if (!(fields >> type >> key_field)) {
            ++ignored;
            continue;
        }
        std::string key;
        if (!hex_decode(key_field, key)) {
            ++ignored;
            continue;
        }
        if (type == "S") {
            fields >> value_field >> extra;
            bool valid_expiration = false;
            std::string value;
            const auto expiry = expiration_from_field(extra, valid_expiration);
            if (!hex_decode(value_field, value) || !valid_expiration || (fields >> extra)) {
                ++ignored;
                continue;
            }
            store.restore(key, value, expiry);
            ++replayed;
        } else if (type == "D" && !(fields >> extra)) {
            store.del(key);
            ++replayed;
        } else if (type == "E") {
            fields >> value_field;
            bool valid_expiration = false;
            const auto expiry = expiration_from_field(value_field, valid_expiration);
            if (!valid_expiration || !expiry || (fields >> extra)) {
                ++ignored;
                continue;
            }
            store.expire_at(key, *expiry);
            ++replayed;
        } else {
            ++ignored;
        }
    }
    std::cerr << "[forgecache] replayed " << replayed << " AOF records from " << path_;
    if (ignored != 0) std::cerr << " (ignored " << ignored << " malformed records)";
    std::cerr << '\n';
}

} // namespace forgecache
