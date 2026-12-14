#include "headless.hpp"

#include <httplib/httplib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <iostream>
#include <mutex>
#include <optional>
#include <poll.h>
#include <stdexcept>
#include <syncstream>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <utility>

namespace apsis::shipyard::headless {
namespace {
using Clock = std::chrono::steady_clock;
using Deadline = Clock::time_point;

class Fd {
public:
    Fd() = default;
    explicit Fd(int value) : value_(value) {}
    ~Fd() { if (value_ >= 0) close(value_); }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    Fd(Fd&& other) noexcept : value_(std::exchange(other.value_, -1)) {}
    Fd& operator=(Fd&& other) noexcept {
        if (this != &other) reset(std::exchange(other.value_, -1));
        return *this;
    }
    int get() const { return value_; }
    void reset(int value = -1) {
        if (value_ >= 0) close(value_);
        value_ = value;
    }
private:
    int value_ = -1;
};

std::pair<Fd, Fd> socket_pair(int type) {
    int sockets[2]{};
    if (socketpair(AF_UNIX, type | SOCK_CLOEXEC, 0, sockets) != 0)
        throw std::runtime_error("Could not create worker sockets.");
    return {Fd(sockets[0]), Fd(sockets[1])};
}

bool ready(int fd, short events, Deadline deadline) {
    while (Clock::now() < deadline) {
        const auto time = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
        pollfd item{fd, events, 0};
        const int count = poll(&item, 1, static_cast<int>(std::max(time.count(), decltype(time.count()){0})));
        if (count > 0) return (item.revents & (events | POLLHUP)) != 0;
        if (count == 0 || errno != EINTR) break;
    }
    return false;
}

bool send_all(int fd, std::string_view bytes, Deadline deadline) {
    while (!bytes.empty() && ready(fd, POLLOUT, deadline)) {
        const auto count = send(fd, bytes.data(), bytes.size(), MSG_DONTWAIT | MSG_NOSIGNAL);
        if (count < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (count <= 0) return false;
        bytes.remove_prefix(static_cast<std::size_t>(count));
    }
    return bytes.empty();
}

bool receive_all(int fd, std::string& bytes, Deadline deadline) {
    std::size_t received = 0;
    while (received < bytes.size() && ready(fd, POLLIN, deadline)) {
        const auto count = recv(fd, bytes.data() + received, bytes.size() - received, MSG_DONTWAIT);
        if (count < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (count <= 0) return false;
        received += static_cast<std::size_t>(count);
    }
    return received == bytes.size();
}

struct Job {
    Operation operation;
    std::size_t bytes;
    Deadline deadline;
};
struct ResponseHeader { int status; std::size_t bytes; };

bool send_job(int control, int request, Job job) {
    alignas(cmsghdr) std::array<char, CMSG_SPACE(sizeof(int))> rights{};
    iovec data{&job, sizeof(job)};
    msghdr packet{};
    packet.msg_iov = &data;
    packet.msg_iovlen = 1;
    packet.msg_control = rights.data();
    packet.msg_controllen = rights.size();
    auto* message = CMSG_FIRSTHDR(&packet);
    message->cmsg_level = SOL_SOCKET;
    message->cmsg_type = SCM_RIGHTS;
    message->cmsg_len = CMSG_LEN(sizeof(int));
    std::memcpy(CMSG_DATA(message), &request, sizeof(request));
    return sendmsg(control, &packet, MSG_DONTWAIT | MSG_NOSIGNAL) == static_cast<ssize_t>(sizeof(job));
}

int receive_job(int control, Job& job) {
    alignas(cmsghdr) std::array<char, CMSG_SPACE(sizeof(int))> rights{};
    iovec data{&job, sizeof(job)};
    msghdr packet{};
    packet.msg_iov = &data;
    packet.msg_iovlen = 1;
    packet.msg_control = rights.data();
    packet.msg_controllen = rights.size();
    ssize_t count = -1;
    do { count = recvmsg(control, &packet, MSG_CMSG_CLOEXEC); } while (count < 0 && errno == EINTR);
    const auto* message = CMSG_FIRSTHDR(&packet);
    if (count != static_cast<ssize_t>(sizeof(job)) || !message ||
        message->cmsg_level != SOL_SOCKET || message->cmsg_type != SCM_RIGHTS ||
        message->cmsg_len != CMSG_LEN(sizeof(int))) return -1;
    int request = -1;
    std::memcpy(&request, CMSG_DATA(message), sizeof(request));
    return request;
}

void die_with_parent(pid_t parent) {
    if (prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || getppid() != parent) _exit(1);
}

void run_job(int request, const Job& job, const Assets& assets, const Settings& settings) {
    if (job.bytes > settings.input.maxBytes) return;
    std::string body(job.bytes, '\0');
    if (!receive_all(request, body, job.deadline)) return;
    auto reply = execute(job.operation, body, assets, settings);
    const auto encoded = encode(reply, job.operation, assets, settings, true);
    const ResponseHeader header{reply.status, encoded.size()};
    if (send_all(request, {reinterpret_cast<const char*>(&header), sizeof(header)}, job.deadline))
        send_all(request, encoded, job.deadline);
}

void reap(pid_t worker, Deadline deadline) {
    int status = 0;
    pid_t result = 0;
    while (Clock::now() < deadline) {
        result = waitpid(worker, &status, WNOHANG);
        if (result == worker || (result < 0 && errno != EINTR)) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    if (result == 0 || (result < 0 && errno == EINTR)) {
        kill(worker, SIGKILL);
        do { result = waitpid(worker, &status, 0); } while (result < 0 && errno == EINTR);
    }
    if (result == worker && WIFSIGNALED(status) && WTERMSIG(status) != SIGKILL)
        std::cerr << "Shipyard worker " << worker << " signal " << WTERMSIG(status)
                  << " core " << (WCOREDUMP(status) != 0) << '\n';
}

void broker(int control, const Assets& assets, const Settings& settings) {
    // This process stays single threaded. Each worker inherits the same loaded
    // snapshot and can be killed and reaped without interrupting the HTTP server.
    const auto parent = getpid();
    Job job{};
    for (int request = receive_job(control, job); request >= 0; request = receive_job(control, job)) {
        const Fd channel(request);
        if (Clock::now() >= job.deadline) continue;
        const auto worker = fork();
        if (worker == 0) {
            close(control);
            die_with_parent(parent);
            try { run_job(channel.get(), job, assets, settings); } catch (const std::exception&) { _exit(1); }
            _exit(0);
        }
        if (worker > 0) reap(worker, job.deadline);
    }
}

class WorkerBroker {
public:
    WorkerBroker(const Assets& assets, const Settings& settings) {
        auto [server, worker] = socket_pair(SOCK_SEQPACKET);
        const auto parent = getpid();
        child_ = fork();
        if (child_ < 0) throw std::runtime_error("Could not start Shipyard worker broker.");
        if (child_ == 0) {
            server.reset();
            die_with_parent(parent);
            broker(worker.get(), assets, settings);
            _exit(0);
        }
        control_ = std::move(server);
    }
    ~WorkerBroker() {
        control_.reset();
        reap(child_, Clock::now() + std::chrono::seconds(1));
    }
    std::optional<std::pair<int, std::string>> execute_request(Operation op, std::string_view body,
                                                               Deadline deadline, std::size_t max_output) const {
        auto [server, worker] = socket_pair(SOCK_STREAM);
        if (!send_job(control_.get(), worker.get(), {op, body.size(), deadline})) return std::nullopt;
        worker.reset();
        if (!send_all(server.get(), body, deadline)) return std::nullopt;
        std::string bytes(sizeof(ResponseHeader), '\0');
        if (!receive_all(server.get(), bytes, deadline)) return std::nullopt;
        ResponseHeader header{};
        std::memcpy(&header, bytes.data(), sizeof(header));
        if (header.bytes > max_output) return std::nullopt;
        bytes.resize(header.bytes);
        if (!receive_all(server.get(), bytes, deadline)) return std::nullopt;
        return std::pair{header.status, std::move(bytes)};
    }

private:
    Fd control_;
    pid_t child_ = -1;
};

void reply_with(httplib::Response& response, int status, std::string body) {
    response.status = status;
    if (status == 503) response.set_header("Retry-After", "1");
    response.set_content(std::move(body), "application/json");
}

bool json_content(const httplib::Request& request) {
    if (request.get_header_value_count("Content-Type") != 1 || request.has_header("Content-Encoding")) return false;
    auto type = request.get_header_value("Content-Type");
    if (const auto end = type.find(';'); end != std::string::npos) type.resize(end);
    while (!type.empty() && (type.back() == ' ' || type.back() == '\t')) type.pop_back();
    std::ranges::transform(type, type.begin(), [](unsigned char ch) { return std::tolower(ch); });
    return type == "application/json";
}

std::string_view operation_name(const httplib::Request& request) {
    const std::string_view path = request.path;
    if (path.starts_with("/v1/")) {
        if (auto match = operation(path.substr(4))) return name(*match);
    }
    if (path == "/healthz" || path == "/readyz") return path.substr(1);
    return {};
}

void readiness(httplib::Response& response, const Assets& assets, bool available, bool health) {
    if (!available) {
        auto error = failure(503, "readyz", &assets.rules, "not_ready", "Shipyard is busy or draining.");
        reply_with(response, error.status, error.envelope.dump());
        return;
    }
    reply_with(response, 200, Json{{"status", "PASS"}, {"pass", true},
        {"rulesSha256", health ? Json(nullptr) : Json(assets.rules.sha256())}}.dump());
}
} // namespace

int serve(const Assets& assets, const Settings& settings, const std::string& bind, int port) {
    sigset_t signals{};
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, SIGTERM);
    if (pthread_sigmask(SIG_BLOCK, &signals, nullptr) != 0)
        throw std::runtime_error("Could not set service signal mask.");
    WorkerBroker worker(assets, settings);
    httplib::Server server;
    server.new_task_queue = [] { return new httplib::ThreadPool(8, 0, 8); };
    server.set_keep_alive_max_count(1);
    server.set_read_timeout(std::min(settings.timeout, std::chrono::milliseconds(2000)));
    server.set_write_timeout(std::chrono::seconds(2));
    server.set_payload_max_length(settings.input.maxBytes);
    server.set_default_headers({{"Cache-Control", "no-store"}});
    std::atomic<bool> draining{false};
    std::atomic<std::uint64_t> sequence{0};
    std::mutex execution;
    const auto reject = [&](httplib::Response& response, int status, std::string_view op,
                            std::string code, std::string message) {
        auto error = failure(status, op, &assets.rules, std::move(code), std::move(message));
        reply_with(response, status, error.envelope.dump());
    };
    server.Get("/healthz", [&](const auto&, auto& response) { readiness(response, assets, true, true); });
    server.Get("/readyz", [&](const auto&, auto& response) {
        std::unique_lock lock(execution, std::try_to_lock);
        readiness(response, assets, lock.owns_lock() && !draining.load(), false);
    });
    server.set_error_handler([&](const auto& request, auto& response) {
        if (response.body.empty()) {
            const auto op = operation_name(request);
            if (response.status == 413)
                reject(response, 413, op, "resource_limit", "Request exceeds the operational byte limit.");
            else if (response.status >= 500)
                reject(response, response.status, op, "internal_error", "Shipyard could not complete the operation.");
            else
                reject(response, response.status, op, "invalid_request", "Malformed HTTP request or unknown route.");
        }
    });
    server.set_pre_routing_handler([&](const auto& request, auto& response) {
        if (request.has_header("Upgrade") || request.target.find('?') != std::string::npos) {
            reject(response, 400, operation_name(request), "invalid_request", "Expected a JSON request without a query or upgrade.");
            return httplib::Server::HandlerResponse::Handled;
        }
        return httplib::Server::HandlerResponse::Unhandled;
    });
    server.Post("/v1/(build|validate|perf|dock|render|selftest)",
        [&](const httplib::Request& request, httplib::Response& response, const httplib::ContentReader& read) {
            const auto started = Clock::now();
            const auto request_id = sequence.fetch_add(1) + 1;
            const auto op = operation_name(request);
            const auto handle = [&] {
                if (!json_content(request)) {
                    reject(response, 400, op, "invalid_content_type", "Expected an application/json request body.");
                    return;
                }
                std::unique_lock lock(execution, std::try_to_lock);
                if (!lock.owns_lock() || draining.load()) {
                    reject(response, 503, op, "not_ready", "Shipyard is busy or draining.");
                    return;
                }
                const auto deadline = started + settings.timeout;
                std::string body;
                bool oversized = false;
                const bool read_ok = read([&](const char* bytes, std::size_t length) {
                    oversized = length > settings.input.maxBytes - body.size();
                    if (oversized || Clock::now() >= deadline) return false;
                    body.append(bytes, length);
                    return true;
                });
                if (oversized || (!read_ok && response.status == 413)) {
                    reject(response, 413, op, "resource_limit", "Request exceeds the operational byte limit.");
                    return;
                }
                if (Clock::now() < deadline) {
                    if (!read_ok || body.empty()) {
                        reject(response, 400, op, "invalid_request", "Could not read the JSON request body.");
                        return;
                    }
                    if (auto result = worker.execute_request(*operation(op), body, deadline, settings.outputBytes)) {
                        reply_with(response, result->first, std::move(result->second));
                        return;
                    }
                }
                if (Clock::now() >= deadline)
                    reject(response, 503, op, "request_timeout", "Request exceeded the service time limit.");
                else
                    reject(response, 500, op, "internal_error", "Shipyard could not complete the operation.");
            };
            handle();
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started);
            response.set_header("X-Request-Id", std::to_string(request_id));
            std::osyncstream(std::cout) << Json{{"requestId", request_id}, {"operation", op},
                {"status", response.status}, {"durationMs", elapsed.count()}}.dump() << std::endl;
        });
    if (!server.bind_to_port(bind, port)) throw std::runtime_error("Could not bind Shipyard HTTP listener.");
    std::jthread stop_on_signal([&](std::stop_token stop) {
        while (!stop.stop_requested()) {
            constexpr timespec interval{0, 100000000};
            if (sigtimedwait(&signals, nullptr, &interval) >= 0) {
                draining.store(true);
                while (!server.is_running() && !stop.stop_requested())
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                if (!stop.stop_requested()) server.stop();
                return;
            }
        }
    });
    return server.listen_after_bind() ? 0 : 3;
}
} // namespace apsis::shipyard::headless
