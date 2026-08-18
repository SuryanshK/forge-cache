#pragma once

#include <string>
#include <unordered_map>
#include <list>
#include <optional>
#include <mutex>
#include <chrono>
#include <cstddef>

namespace forgecache {

struct Entry {
    std::string value;
    std::optional<std::chrono::system_clock::time_point> expires_at;
};

// Thread-safe in-memory key-value store with TTL expiration and
// LRU eviction once a configured capacity is exceeded.
class Store {
public:
    using Expiration = std::optional<std::chrono::system_clock::time_point>;

    explicit Store(std::size_t max_entries = 100000);

    bool get(const std::string& key, std::string& out);
    void set(const std::string& key, const std::string& value,
             std::optional<long> ttl_seconds = std::nullopt);
    void set_until(const std::string& key, const std::string& value,
                   Expiration expires_at);
    bool del(const std::string& key);
    bool expire(const std::string& key, long ttl_seconds);
    bool expire_at(const std::string& key,
                   std::chrono::system_clock::time_point expires_at);
    bool exists(const std::string& key);
    std::size_t size() const;

    void restore(const std::string& key, const std::string& value,
                 Expiration expires_at);
    static std::chrono::system_clock::time_point deadline_after(long ttl_seconds);

private:
    struct MapValue {
        Entry entry;
        std::list<std::string>::iterator lru_it;
    };

    bool is_expired(const Entry& e) const;
    void remove(std::unordered_map<std::string, MapValue>::iterator it);
    void purge_expired();
    void touch(const std::string& key, MapValue& mv);
    void evict_if_needed();

    mutable std::mutex mutex_;
    std::unordered_map<std::string, MapValue> map_;
    std::list<std::string> lru_;
    std::size_t max_entries_;
};

} // namespace forgecache
