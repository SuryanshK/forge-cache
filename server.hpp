#pragma once

#include <cstdint>
#include <string>
#include "store.hpp"
#include "persistence.hpp"

namespace forgecache {

// Single-threaded, non-blocking TCP server built on poll(2). One thread
// multiplexes readiness events across all connected clients rather than
// spawning a thread per connection.
class Server {
public:
    Server(uint16_t port, Store& store, AofLog& aof);
    void run();

private:
    int listen_fd_ = -1;
    uint16_t port_;
    Store& store_;
    AofLog& aof_;

    std::string dispatch(const std::string& line);
};

} // namespace forgecache
