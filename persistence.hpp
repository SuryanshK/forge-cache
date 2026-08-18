#pragma once

#include <string>
#include <mutex>
#include "store.hpp"

namespace forgecache {

// Append-only file (AOF) persistence: every SET/DEL that mutates state
// is written to disk (and flushed) before being applied in memory. On
// startup, the log is replayed to rebuild state.
class AofLog {
public:
    explicit AofLog(const std::string& path);
    ~AofLog();

    AofLog(const AofLog&) = delete;
    AofLog& operator=(const AofLog&) = delete;

    void open();
    void log_set(const std::string& key, const std::string& value,
                 Store::Expiration expires_at);
    void log_del(const std::string& key);
    void log_expire(const std::string& key,
                    std::chrono::system_clock::time_point expires_at);
    void replay_into(Store& store);

private:
    void append_record(const std::string& record);

    std::string path_;
    int fd_ = -1;
    std::mutex mutex_;
};

} // namespace forgecache
