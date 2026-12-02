#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace game::net {

struct DiscoveredServer {
    std::string ip;
    std::uint16_t port{7777};
    std::string serverName;
    std::string mapName;
    int playerCount{0};
    int maxPlayers{8};
    float timeSinceSeen{0.0f};
};

/// Returns non-loopback IPv4 addresses of this machine so the Host can share their LAN IP easily.
std::vector<std::string> getLocalLanIPs();

class LanBroadcaster {
public:
    ~LanBroadcaster() { stop(); }

    bool start(std::uint16_t discoveryPort = 7778);
    void stop();

    void pollAndRespond(
        const std::string& serverName,
        const std::string& mapName,
        int playerCount,
        int maxPlayers,
        std::uint16_t gamePort
    );

private:
    int m_sock{-1};
};

class LanScanner {
public:
    ~LanScanner() { stop(); }

    bool start(std::uint16_t discoveryPort = 7778);
    void stop();
    void broadcastQuery();
    void update(float dt);

    [[nodiscard]] const std::vector<DiscoveredServer>& servers() const noexcept { return m_servers; }

private:
    int m_sock{-1};
    std::uint16_t m_discoveryPort{7778};
    float m_queryTimer{0.0f};
    std::vector<DiscoveredServer> m_servers;
};

} // namespace game::net

