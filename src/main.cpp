#include <iostream>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include "store.hpp"
#include "persistence.hpp"
#include "server.hpp"

int main(int argc, char** argv) {
    try {
        uint16_t port = 6390;
        std::string aof_path = "forgecache.aof";
        std::size_t max_entries = 100000;

        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "--port" && i + 1 < argc) {
                const unsigned long parsed = std::stoul(argv[++i]);
                if (parsed == 0 || parsed > 65535) throw std::invalid_argument("port must be 1-65535");
                port = static_cast<uint16_t>(parsed);
            } else if (arg == "--aof" && i + 1 < argc) {
                aof_path = argv[++i];
            } else if (arg == "--max-entries" && i + 1 < argc) {
                const unsigned long long parsed = std::stoull(argv[++i]);
                if (parsed > std::numeric_limits<std::size_t>::max()) {
                    throw std::invalid_argument("max entries is too large");
                }
                max_entries = static_cast<std::size_t>(parsed);
            } else if (arg == "--help") {
                std::cout << "usage: forgecache [--port N] [--aof path] [--max-entries N]\n";
                return 0;
            } else {
                throw std::invalid_argument("unknown or incomplete option: " + arg);
            }
        }

        forgecache::Store store(max_entries);
        forgecache::AofLog aof(aof_path);

        aof.replay_into(store);
        aof.open();

        forgecache::Server server(port, store, aof);
        server.run();
    } catch (const std::exception& e) {
        std::cerr << "[forgecache] fatal: " << e.what() << '\n';
        return 1;
    }

    return 0;
}
