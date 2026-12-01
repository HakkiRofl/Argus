#include "discovery/beacon_listener.hpp"

#include <chrono>
#include <cstring>

#include <nlohmann/json.hpp>

#include "util/log.hpp"
#include "util/time.hpp"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using SocketHandle = SOCKET;
constexpr SocketHandle kInvalidSocketHandle = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using SocketHandle = int;
constexpr SocketHandle kInvalidSocketHandle = -1;
#endif

namespace argus {

namespace {
class WinSockRuntime {
public:
    WinSockRuntime() {
#ifdef _WIN32
        WSADATA wsa{};
        ok_ = WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
#endif
    }
    ~WinSockRuntime() {
#ifdef _WIN32
        if (ok_) WSACleanup();
#endif
    }
    bool ok() const { return ok_; }
private:
    bool ok_ = true;
};
WinSockRuntime& winsock() {
    static WinSockRuntime rt;
    return rt;
}
} // namespace

BeaconListener::BeaconListener(DiscoveryConfig cfg) : cfg_(std::move(cfg)) {}

BeaconListener::~BeaconListener() { stop(); }

void BeaconListener::start() {
    if (!cfg_.enabled) return;
    stop_ = false;
    worker_ = std::thread(&BeaconListener::runLoop, this);
    ARGUS_LOG_INFO("discovery: listening UDP :%d", cfg_.port);
}

void BeaconListener::stop() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
}

std::vector<DiscoveredCamera> BeaconListener::snapshot() const {
    const double now = nowSec();
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<DiscoveredCamera> out;
    for (auto it = found_.begin(); it != found_.end();) {
        if (now - it->second.lastSeen > 30.0) {
            it = found_.erase(it);
            continue;
        }
        out.push_back(it->second);
        ++it;
    }
    return out;
}

void BeaconListener::runLoop() {
    if (!winsock().ok()) {
        ARGUS_LOG_ERROR("discovery: WSAStartup failed");
        return;
    }

    const SocketHandle sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == kInvalidSocketHandle) return;

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(static_cast<unsigned short>(cfg_.port));
    if (bind(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        ARGUS_LOG_WARN("discovery: bind UDP :%d failed", cfg_.port);
#ifdef _WIN32
        closesocket(sock);
#else
        ::close(sock);
#endif
        return;
    }

    // Таймаут приёма, чтобы поток можно было остановить.
#ifdef _WIN32
    DWORD timeoutMs = 400;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO,
               reinterpret_cast<const char*>(&timeoutMs), sizeof(timeoutMs));
#else
    timeval tv{0, 400000};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
#endif

    char buf[2048];
    while (!stop_) {
        sockaddr_in from{};
#ifdef _WIN32
        int fromLen = sizeof(from);
#else
        socklen_t fromLen = sizeof(from);
#endif
        const int n = recvfrom(sock, buf, sizeof(buf) - 1, 0,
                               reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (n <= 0) continue;
        buf[n] = '\0';

        char ipBuf[64] = {0};
        inet_ntop(AF_INET, &from.sin_addr, ipBuf, sizeof(ipBuf));

        try {
            const auto j = nlohmann::json::parse(buf, buf + n);
            if (j.value("beacon", "") != "argus-cam") continue;
            DiscoveredCamera c;
            c.key = std::string(ipBuf) + ":" + std::to_string(j.value("port", 81));
            c.name = j.value("name", "argus-cam");
            c.ip = ipBuf;
            c.port = j.value("port", 81);
            c.fw = j.value("fw", "?");
            c.lastSeen = nowSec();
            std::lock_guard<std::mutex> lock(mutex_);
            const bool isNew = found_.find(c.key) == found_.end();
            found_[c.key] = std::move(c);
            if (isNew) {
                ARGUS_LOG_INFO("discovery: new camera %s", c.key.c_str());
            }
        } catch (const std::exception&) {
            // не наш протокол — игнорируем
        }
    }

#ifdef _WIN32
    closesocket(sock);
#else
    ::close(sock);
#endif
}

} // namespace argus