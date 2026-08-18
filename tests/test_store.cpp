#include "persistence.hpp"
#include "protocol.hpp"
#include "store.hpp"

#include <chrono>
#include <cstdio>
#include <iostream>
#include <thread>
#include <unistd.h>

using namespace forgecache;

namespace {
int failures = 0;

#define CHECK(condition) do { \
    if (!(condition)) { \
        std::cerr << "FAIL: " << #condition << " at " << __FILE__ << ':' << __LINE__ << '\n'; \
        ++failures; \
    } \
} while (false)

void test_store() {
    Store store(2);
    std::string value;

    store.set("a", "one");
    CHECK(store.get("a", value));
    CHECK(value == "one");
    store.set("a", "two");
    CHECK(store.get("a", value));
    CHECK(value == "two");
    CHECK(store.del("a"));
    CHECK(!store.del("a"));

    store.set("a", "1");
    store.set("b", "2");
    CHECK(store.get("a", value)); // a becomes most recently used
    store.set("c", "3");
    CHECK(!store.get("b", value));
    CHECK(store.get("a", value));
    CHECK(store.get("c", value));

    store.set("ttl", "soon-gone", 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    CHECK(!store.get("ttl", value));
    CHECK(!store.exists("ttl"));
}

void test_protocol() {
    const Command plain = parse_command(tokenize("SET foo bar EX 30"));
    CHECK(plain.type == Command::Type::SET);
    CHECK(plain.key == "foo");
    CHECK(plain.value == "bar");
    CHECK(plain.has_ttl && plain.ttl_seconds == 30);

    const Command quoted = parse_command(tokenize("set \"my key\" \"a value with spaces\""));
    CHECK(quoted.type == Command::Type::SET);
    CHECK(quoted.key == "my key");
    CHECK(quoted.value == "a value with spaces");
    CHECK(parse_command(tokenize("SET key value EX 0")).type == Command::Type::UNKNOWN);
    CHECK(parse_command(tokenize("EXPIRE key -1")).type == Command::Type::UNKNOWN);
    CHECK(parse_command(tokenize("SET \"unterminated value")).type == Command::Type::UNKNOWN);
}

void test_aof() {
    const std::string path = "/tmp/forgecache-aof-test-" + std::to_string(::getpid()) + ".aof";
    std::remove(path.c_str());
    {
        Store store;
        AofLog log(path);
        log.open();
        const auto expiry = Store::deadline_after(2);
        log.log_set("key with spaces", "value with spaces", expiry);
        store.set_until("key with spaces", "value with spaces", expiry);
        const auto changed_expiry = Store::deadline_after(1);
        log.log_expire("key with spaces", changed_expiry);
        CHECK(store.expire_at("key with spaces", changed_expiry));
        log.log_set("remove-me", "x", std::nullopt);
        store.set("remove-me", "x");
        log.log_del("remove-me");
        CHECK(store.del("remove-me"));
    }
    Store restored;
    AofLog replay(path);
    replay.replay_into(restored);
    std::string value;
    CHECK(restored.get("key with spaces", value));
    CHECK(value == "value with spaces");
    CHECK(!restored.get("remove-me", value));
    std::remove(path.c_str());
}
} // namespace

int main() {
    test_store();
    test_protocol();
    test_aof();
    if (failures == 0) {
        std::cout << "All tests passed.\n";
        return 0;
    }
    std::cerr << failures << " test(s) failed.\n";
    return 1;
}
