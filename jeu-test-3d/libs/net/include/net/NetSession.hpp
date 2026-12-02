#pragma once

#include "net/LanDiscovery.hpp"
#include "net/NetProtocol.hpp"
#include "sim/GameSimulation.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct _ENetHost;
struct _ENetPeer;

namespace game::net {

class EnetRuntime {
public:
    static bool acquire();
    static void release();
};

class NetServer {
public:
    ~NetServer() { stop(); }

    bool start(
        std::uint16_t port,
        const std::string& serverName,
        const MapData& map,
        int maxPlayers = 8,
        bool enableLanDiscovery = true
    );
    void stop();

    /// Registers the Listen Server host's own local player directly in the simulation (zero latency).
    PlayerId addLocalPlayer(const std::string& name);
    void submitLocalInput(const PlayerInputCmd& cmd);

    void update(float frameDt);

    [[nodiscard]] bool isRunning() const noexcept { return m_host != nullptr; }
    [[nodiscard]] PlayerId localPlayerId() const noexcept { return m_localPlayerId; }
    [[nodiscard]] std::uint16_t port() const noexcept { return m_port; }
    [[nodiscard]] const GameSimulation& sim() const noexcept { return m_sim; }
    [[nodiscard]] const WorldSnapshot& latestSnapshot() const noexcept { return m_latestSnapshot; }
    [[nodiscard]] std::vector<SimEvent> drainLocalEvents();

private:
    void broadcastSnapshot(const WorldSnapshot& snap);
    void broadcastEvents(const std::vector<SimEvent>& events);

    _ENetHost* m_host{nullptr};
    GameSimulation m_sim;
    LanBroadcaster m_broadcaster;

    std::string m_serverName{"Phys3D LAN"};
    std::string m_cachedMapJson;
    std::uint16_t m_port{DEFAULT_GAME_PORT};
    int m_maxPlayers{8};
    PlayerId m_localPlayerId{INVALID_PLAYER_ID};

    std::unordered_map<_ENetPeer*, PlayerId> m_peerToPlayer;
    float m_accumulator{0.0f};
    std::uint32_t m_ticksSinceSnapshot{0};

    WorldSnapshot m_latestSnapshot;
    std::vector<SimEvent> m_localEvents;
};

class NetClient {
public:
    ~NetClient() { disconnect(); }

    bool connect(const std::string& ip, std::uint16_t port, const std::string& playerName);
    void disconnect();

    void sendInput(const PlayerInputCmd& cmd);
    void update(float frameDt);

    [[nodiscard]] bool isConnecting() const noexcept { return m_peer != nullptr && !m_connected; }
    [[nodiscard]] bool isConnected() const noexcept { return m_connected; }
    [[nodiscard]] bool hasMap() const noexcept { return m_hasMap; }
    [[nodiscard]] bool hasSnapshot() const noexcept { return m_hasSnapshot; }

    [[nodiscard]] PlayerId localPlayerId() const noexcept { return m_localPlayerId; }
    [[nodiscard]] const MapData& mapData() const noexcept { return m_mapData; }
    [[nodiscard]] const WorldSnapshot& previousSnapshot() const noexcept { return m_prevSnapshot; }
    [[nodiscard]] const WorldSnapshot& currentSnapshot() const noexcept { return m_currSnapshot; }
    [[nodiscard]] float snapshotAlpha() const noexcept;
    [[nodiscard]] std::uint32_t pingMs() const noexcept;
    [[nodiscard]] const std::string& statusText() const noexcept { return m_statusText; }

    [[nodiscard]] std::vector<SimEvent> drainEvents();

private:
    _ENetHost* m_host{nullptr};
    _ENetPeer* m_peer{nullptr};

    std::string m_playerName{"Joueur"};
    std::string m_statusText{"Deconnecte"};
    bool m_connected{false};
    bool m_hasMap{false};
    bool m_hasSnapshot{false};
    PlayerId m_localPlayerId{INVALID_PLAYER_ID};

    MapData m_mapData;
    WorldSnapshot m_prevSnapshot;
    WorldSnapshot m_currSnapshot;
    float m_timeSinceSnapshot{0.0f};
    float m_snapshotInterval{1.0f / 30.0f};

    std::vector<SimEvent> m_events;
};

} // namespace game::net

