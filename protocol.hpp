#pragma once

#include <string>
#include <vector>

namespace forgecache {

// ForgeCache uses a deliberately simple line-based protocol for the MVP
// rather than full RESP (Redis Serialization Protocol):
//
//   SET key value [EX seconds]\r\n
//   GET key\r\n
//   DEL key\r\n
//   EXPIRE key seconds\r\n
//   PING\r\n
//
// Replies:
//   +OK\r\n              simple success
//   $<value>\r\n         value (GET hit)
//   $-1\r\n              nil (GET/DEL/EXPIRE miss)
//   :<n>\r\n             integer reply
//   -ERR <message>\r\n   error

struct Command {
    enum class Type { SET, GET, DEL, EXPIRE, PING, UNKNOWN };
    Type type = Type::UNKNOWN;
    std::string key;
    std::string value;
    long ttl_seconds = 0;
    bool has_ttl = false;
};

// Tokens can be double quoted to contain spaces. Inside quoted tokens, a
// backslash escapes the next character. Newlines are not permitted in values.
// A malformed quoted string produces an empty token list and is rejected.
std::vector<std::string> tokenize(const std::string& line);
Command parse_command(const std::vector<std::string>& tokens);

} // namespace forgecache
