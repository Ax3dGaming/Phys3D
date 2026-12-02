#include "net/LanDiscovery.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>
#include <sstream>

namespace game::net {

namespace {

constexpr const char* DISCOVER_MAGIC = "PHYS3D_DISCOVER";
constexpr const char* HOST_PREFIX = "PHYS3D_HOST|";

void setNonBlocking(int fd) {
    const int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
}

} // namespace

std::vector<std::string> getLocalLanIPs() {
    std::vector<std::string> ips;
    struct ifaddrs* ifaddr = nullptr;
    if (getifaddrs(&ifaddr) != 0) return ips;

    for (struct ifaddrs* ifa = ifaddr; ifa != nullptr; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
        const auto* addr = reinterpret_cast<const sockaddr_in*>(ifa->ifa_addr);
        char buf[INET_ADDRSTRLEN]{};
        if (inet_ntop(AF_INET, &addr->sin_addr, buf, sizeof(buf))) {
            const std::string ip(buf);
            if (ip != "127.0.0.1" && ip.rfind("127.", 0) != 0) {
                ips.push_back(ip);
            }
        }
    }
    freeifaddrs(ifaddr);
    return ips;
}

bool LanBroadcaster::start(std::uint16_t discoveryPort) {
    stop();
    m_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (m_sock < 0) return false;

    int reuse = 1;
    setsockopt(m_sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
    setNonBlocking(m_sock);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(discoveryPort);

    if (bind(m_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        stop();
        return false;
    }
    return true;
}

void LanBroadcaster::stop() {
    if (m_sock >= 0) {
        close(m_sock);
        m_sock = -1;
    }
}

void LanBroadcaster::pollAndRespond(
    const std::string& serverName,
    const std::string& mapName,
    int playerCount,
    int maxPlayers,
    std::uint16_t gamePort
) {
    if (m_sock < 0) return;

    char buf[256];
    sockaddr_in from{};
    socklen_t fromLen = sizeof(from);

    while (true) {
        const ssize_t n = recvfrom(m_sock, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (n <= 0) break;
        buf[n] = '\0';
        if (std::strcmp(buf, DISCOVER_MAGIC) == 0) {
            std::ostringstream oss;
            oss << HOST_PREFIX << serverName << "|" << mapName << "|"
                << playerCount << "|" << maxPlayers << "|" << gamePort;
            const std::string reply = oss.str();
            sendto(m_sock, reply.data(), reply.size(), 0, reinterpret_cast<const sockaddr*>(&from), fromLen);
        }
    }
}

bool LanScanner::start(std::uint16_t discoveryPort) {
    stop();
    m_discoveryPort = discoveryPort;
    m_sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (m_sock < 0) return false;

    int bcast = 1;
    setsockopt(m_sock, SOL_SOCKET, SO_BROADCAST, &bcast, sizeof(bcast));
    setNonBlocking(m_sock);

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = 0;
    if (bind(m_sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        stop();
        return false;
    }

    m_queryTimer = 0.0f;
    broadcastQuery();
    return true;
}

void LanScanner::stop() {
    if (m_sock >= 0) {
        close(m_sock);
        m_sock = -1;
    }
    m_servers.clear();
}

void LanScanner::broadcastQuery() {
    if (m_sock < 0) return;

    auto sendTo = [&](const char* ip) {
        sockaddr_in dst{};
        dst.sin_family = AF_INET;
        dst.sin_port = htons(m_discoveryPort);
        inet_pton(AF_INET, ip, &dst.sin_addr);
        sendto(m_sock, DISCOVER_MAGIC, std::strlen(DISCOVER_MAGIC), 0,
               reinterpret_cast<const sockaddr*>(&dst), sizeof(dst));
    };

    sendTo("255.255.255.255");
    sendTo("127.0.0.1"); // Also finds a Listen Server running on the same PC!
}

void LanScanner::update(float dt) {
    if (m_sock < 0) return;

    m_queryTimer += dt;
    if (m_queryTimer >= 1.5f) {
        m_queryTimer = 0.0f;
        broadcastQuery();
    }

    char buf[512];
    sockaddr_in from{};
    socklen_t fromLen = sizeof(from);

    while (true) {
        const ssize_t n = recvfrom(m_sock, buf, sizeof(buf) - 1, 0, reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (n <= 0) break;
        buf[n] = '\0';

        const std::string msg(buf);
        if (msg.rfind(HOST_PREFIX, 0) != 0) continue;

        char ipBuf[INET_ADDRSTRLEN]{};
        inet_ntop(AF_INET, &from.sin_addr, ipBuf, sizeof(ipBuf));
        const std::string ip(ipBuf);

        std::vector<std::string> parts;
        std::stringstream ss(msg.substr(std::strlen(HOST_PREFIX)));
        std::string item;
        while (std::getline(ss, item, '|')) {
            parts.push_back(item);
        }
        if (parts.size() < 5) continue;

        DiscoveredServer srv;
        srv.ip = ip;
        srv.serverName = parts[0];
        srv.mapName = parts[1];
        try {
            srv.playerCount = std::stoi(parts[2]);
            srv.maxPlayers = std::stoi(parts[3]);
            srv.port = static_cast<std::uint16_t>(std::stoi(parts[4]));
        } catch (...) {
            continue;
        }
        srv.timeSinceSeen = 0.0f;

        bool updated = false;
        for (auto& existing : m_servers) {
            if (existing.ip == srv.ip && existing.port == srv.port) {
                existing = srv;
                updated = true;
                break;
            }
        }
        if (!updated) {
            m_servers.push_back(std::move(srv));
        }
    }

    for (auto it = m_servers.begin(); it != m_servers.end(); ) {
        it->timeSinceSeen += dt;
        if (it->timeSinceSeen > 4.5f) {
            it = m_servers.erase(it);
        } else {
            ++it;
        }
    }
}

} // namespace game::net

