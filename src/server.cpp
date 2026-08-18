#include "server.hpp"
#include "protocol.hpp"

#include <arpa/inet.h>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <netinet/in.h>
#include <poll.h>
#include <stdexcept>
#include <sys/socket.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <unordered_map>
#include <vector>

namespace forgecache {
namespace {
constexpr std::size_t kMaxRequestBuffer = 64 * 1024;
constexpr std::size_t kMaxReplyBuffer = 1024 * 1024;

std::atomic<bool> g_shutdown{false};
void handle_signal(int) { g_shutdown.store(true); }

bool set_nonblocking(int fd) {
    const int flags = fcntl(fd, F_GETFL, 0);
    return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

void disable_sigpipe(int fd) {
#ifdef SO_NOSIGPIPE
    const int enabled = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &enabled, sizeof(enabled));
#else
    (void)fd;
#endif
}

struct ClientState {
    std::string input;
    std::string output;
    bool close_after_write = false;
};
} // namespace

Server::Server(uint16_t port, Store& store, AofLog& aof)
    : port_(port), store_(store), aof_(aof) {}

std::string Server::dispatch(const std::string& line) {
    const Command cmd = parse_command(tokenize(line));
    switch (cmd.type) {
        case Command::Type::PING:
            return "+PONG\r\n";
        case Command::Type::GET: {
            std::string value;
            return store_.get(cmd.key, value) ? "$" + value + "\r\n" : "$-1\r\n";
        }
        case Command::Type::SET: {
            const Store::Expiration expiry = cmd.has_ttl
                ? Store::Expiration(Store::deadline_after(cmd.ttl_seconds)) : std::nullopt;
            aof_.log_set(cmd.key, cmd.value, expiry);
            store_.set_until(cmd.key, cmd.value, expiry);
            return "+OK\r\n";
        }
        case Command::Type::DEL: {
            if (!store_.exists(cmd.key)) return ":0\r\n";
            aof_.log_del(cmd.key);
            return store_.del(cmd.key) ? ":1\r\n" : ":0\r\n";
        }
        case Command::Type::EXPIRE: {
            if (!store_.exists(cmd.key)) return ":0\r\n";
            const auto expiry = Store::deadline_after(cmd.ttl_seconds);
            aof_.log_expire(cmd.key, expiry);
            return store_.expire_at(cmd.key, expiry) ? ":1\r\n" : ":0\r\n";
        }
        case Command::Type::UNKNOWN:
        default:
            return "-ERR unknown or malformed command\r\n";
    }
}

void Server::run() {
    g_shutdown.store(false);
    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    listen_fd_ = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd_ < 0) throw std::runtime_error("socket() failed");

    int reuse_address = 1;
    setsockopt(listen_fd_, SOL_SOCKET, SO_REUSEADDR, &reuse_address, sizeof(reuse_address));

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port_);
    if (bind(listen_fd_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
        const std::string message = std::strerror(errno);
        close(listen_fd_);
        listen_fd_ = -1;
        throw std::runtime_error("bind() failed: " + message);
    }
    if (listen(listen_fd_, 128) < 0 || !set_nonblocking(listen_fd_)) {
        const std::string message = std::strerror(errno);
        close(listen_fd_);
        listen_fd_ = -1;
        throw std::runtime_error("failed to start listener: " + message);
    }

    std::cerr << "[forgecache] listening on port " << port_ << '\n';
    std::vector<pollfd> fds{{listen_fd_, POLLIN, 0}};
    std::unordered_map<int, ClientState> clients;

    const auto close_client = [&clients](pollfd& descriptor) {
        close(descriptor.fd);
        clients.erase(descriptor.fd);
        descriptor.fd = -1;
    };
    const auto queue_reply = [](ClientState& client, const std::string& reply) {
        if (client.output.size() + reply.size() > kMaxReplyBuffer) {
            client.output = "-ERR output buffer limit exceeded\r\n";
            client.close_after_write = true;
        } else {
            client.output += reply;
        }
    };

    while (!g_shutdown.load()) {
        for (std::size_t i = 1; i < fds.size(); ++i) {
            const auto found = clients.find(fds[i].fd);
            fds[i].events = POLLIN | (found != clients.end() && !found->second.output.empty() ? POLLOUT : 0);
            fds[i].revents = 0;
        }
        const int ready = poll(fds.data(), static_cast<nfds_t>(fds.size()), 500);
        if (ready < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (ready == 0) continue;

        if (fds[0].revents & POLLIN) {
            while (true) {
                sockaddr_in client_address{};
                socklen_t length = sizeof(client_address);
                const int client_fd = accept(listen_fd_, reinterpret_cast<sockaddr*>(&client_address), &length);
                if (client_fd < 0) {
                    if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                        std::cerr << "[forgecache] accept failed: " << std::strerror(errno) << '\n';
                    }
                    break;
                }
                if (!set_nonblocking(client_fd)) {
                    close(client_fd);
                    continue;
                }
                disable_sigpipe(client_fd);
                fds.push_back({client_fd, POLLIN, 0});
                clients.emplace(client_fd, ClientState{});
            }
        }

        for (std::size_t i = 1; i < fds.size(); ++i) {
            pollfd& descriptor = fds[i];
            if (descriptor.fd < 0 || descriptor.revents == 0) continue;
            const auto found = clients.find(descriptor.fd);
            if (found == clients.end()) continue;
            ClientState& client = found->second;

            if (descriptor.revents & (POLLERR | POLLNVAL)) {
                close_client(descriptor);
                continue;
            }
            if (descriptor.revents & POLLIN) {
                char buffer[4096];
                bool peer_closed = false;
                while (true) {
                    const ssize_t count = recv(descriptor.fd, buffer, sizeof(buffer), 0);
                    if (count > 0) {
                        client.input.append(buffer, static_cast<std::size_t>(count));
                        if (client.input.size() > kMaxRequestBuffer) {
                            queue_reply(client, "-ERR request exceeds 64 KiB\r\n");
                            client.input.clear();
                            client.close_after_write = true;
                            break;
                        }
                        continue;
                    }
                    if (count == 0) peer_closed = true;
                    else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) peer_closed = true;
                    break;
                }
                while (!client.close_after_write) {
                    const std::size_t newline = client.input.find('\n');
                    if (newline == std::string::npos) break;
                    std::string line = client.input.substr(0, newline);
                    client.input.erase(0, newline + 1);
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    if (line.empty()) continue;
                    try {
                        queue_reply(client, dispatch(line));
                    } catch (const std::exception& error) {
                        std::cerr << "[forgecache] command failed: " << error.what() << '\n';
                        queue_reply(client, "-ERR persistence failure\r\n");
                    }
                }
                if (peer_closed && client.output.empty()) {
                    close_client(descriptor);
                    continue;
                }
                if (peer_closed) client.close_after_write = true;
            }
            if (descriptor.fd >= 0 && (descriptor.revents & POLLOUT) && !client.output.empty()) {
                while (!client.output.empty()) {
#ifdef MSG_NOSIGNAL
                    constexpr int send_flags = MSG_NOSIGNAL;
#else
                    constexpr int send_flags = 0;
#endif
                    const ssize_t count = send(descriptor.fd, client.output.data(), client.output.size(), send_flags);
                    if (count > 0) {
                        client.output.erase(0, static_cast<std::size_t>(count));
                    } else if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
                        break;
                    } else {
                        close_client(descriptor);
                        break;
                    }
                }
            }
            if (descriptor.fd >= 0 && client.close_after_write && client.output.empty()) {
                close_client(descriptor);
            }
        }
        fds.erase(std::remove_if(fds.begin(), fds.end(),
                                 [](const pollfd& descriptor) { return descriptor.fd < 0; }), fds.end());
    }

    std::cerr << "[forgecache] shutting down\n";
    for (const pollfd& descriptor : fds) {
        if (descriptor.fd >= 0) close(descriptor.fd);
    }
    listen_fd_ = -1;
}

} // namespace forgecache
