#include "store.hpp"

#include <stdexcept>

namespace forgecache {

Store::Store(std::size_t max_entries) : max_entries_(max_entries) {}

std::chrono::system_clock::time_point Store::deadline_after(long ttl_seconds) {
    if (ttl_seconds < 0) {
        throw std::invalid_argument("TTL must not be negative");
    }
    return std::chrono::system_clock::now() + std::chrono::seconds(ttl_seconds);
}

bool Store::is_expired(const Entry& e) const {
    return e.expires_at.has_value() &&
           std::chrono::system_clock::now() >= *e.expires_at;
}

void Store::remove(std::unordered_map<std::string, MapValue>::iterator it) {
    lru_.erase(it->second.lru_it);
    map_.erase(it);
}

void Store::purge_expired() {
    for (auto it = map_.begin(); it != map_.end();) {
        if (is_expired(it->second.entry)) {
            lru_.erase(it->second.lru_it);
            it = map_.erase(it);
        } else {
            ++it;
        }
    }
}

void Store::touch(const std::string& key, MapValue& mv) {
    lru_.erase(mv.lru_it);
    lru_.push_front(key);
    mv.lru_it = lru_.begin();
}

void Store::evict_if_needed() {
    while (map_.size() > max_entries_ && !lru_.empty()) {
        const std::string victim = lru_.back();
        map_.erase(victim);
        lru_.pop_back();
    }
}

bool Store::get(const std::string& key, std::string& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = map_.find(key);
    if (it == map_.end()) return false;
    if (is_expired(it->second.entry)) {
        remove(it);
        return false;
    }
    out = it->second.entry.value;
    touch(key, it->second);
    return true;
}

void Store::set(const std::string& key, const std::string& value,
                std::optional<long> ttl_seconds) {
    set_until(key, value,
              ttl_seconds ? Expiration(deadline_after(*ttl_seconds)) : std::nullopt);
}

void Store::set_until(const std::string& key, const std::string& value,
                      Expiration expires_at) {
    std::lock_guard<std::mutex> lock(mutex_);
    purge_expired();
    auto it = map_.find(key);
    if (it != map_.end()) {
        it->second.entry = Entry{value, expires_at};
        touch(key, it->second);
        return;
    }
    lru_.push_front(key);
    map_.emplace(key, MapValue{Entry{value, expires_at}, lru_.begin()});
    evict_if_needed();
}

void Store::restore(const std::string& key, const std::string& value,
                    Expiration expires_at) {
    set_until(key, value, expires_at);
}

bool Store::del(const std::string& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = map_.find(key);
    if (it == map_.end()) return false;
    if (is_expired(it->second.entry)) {
        remove(it);
        return false;
    }
    remove(it);
    return true;
}

bool Store::exists(const std::string& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = map_.find(key);
    if (it == map_.end()) return false;
    if (is_expired(it->second.entry)) {
        remove(it);
        return false;
    }
    return true;
}

bool Store::expire(const std::string& key, long ttl_seconds) {
    return expire_at(key, deadline_after(ttl_seconds));
}

bool Store::expire_at(const std::string& key,
                      std::chrono::system_clock::time_point expires_at) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = map_.find(key);
    if (it == map_.end()) return false;
    if (is_expired(it->second.entry)) {
        remove(it);
        return false;
    }
    it->second.entry.expires_at = expires_at;
    return true;
}

std::size_t Store::size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    const_cast<Store*>(this)->purge_expired();
    return map_.size();
}

} // namespace forgecache
