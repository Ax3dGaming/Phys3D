#pragma once

#include "net/ClientPrediction.hpp"
#include "net/LanDiscovery.hpp"
#include "net/NetProtocol.hpp"
#include "sim/GameSimulation.hpp"

#include <cstdint>
#include <deque>
#include <random>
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

/// Optional artificial network degradation for testing prediction/reconciliation/interpolation on LAN.
struct NetSimConfig {
    float oneWayLatencyMs{0.0f};  // RTT ~= 2 * oneWayLatencyMs
    float jitterMs{0.0f};
    float packetLossPct{0.0f};    // 0..100
};

class NetServer {
public:
    ~NetServer() { stop(); }

    bool start(
        std::uint16_t port,
        const std::string& serverName,
        const MapData& map,
        int maxPlayers = 8,
        bool enableLanDiscovery = true,
        const MatchSettings& settings = {}
    );
    void stop();

    /// Registers the Listen Server host's own local player directly in the simulation (zero latency).
    PlayerId addLocalPlayer(const std::string& name);
    void submitLocalInput(const PlayerInputCmd& cmd);
    PlayerId addBot();
    bool removeOneBot();

    void update(float frameDt);

    [[nodiscard]] bool isRunning() const noexcept { return m_host != nullptr; }
    [[nodiscard]] PlayerId localPlayerId() const noexcept { return m_localPlayerId; }
    [[nodiscard]] std::uint16_t port() const noexcept { return m_port; }
    [[nodiscard]] const GameSimulation& sim() const noexcept { return m_sim; }
    [[nodiscard]] GameSimulation& simMutable() noexcept { return m_sim; }
    [[nodiscard]] const WorldSnapshot& latestSnapshot() const noexcept { return m_latestSnapshot; }
    [[nodiscard]] std::vector<SimEvent> drainLocalEvents();

private:
    void broadcastSnapshot(const WorldSnapshot& snap);
    void broadcastSnapshotReliable(const WorldSnapshot& snap);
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
    std::uint16_t m_lastBroadcastRoundId{0};

    WorldSnapshot m_latestSnapshot;
    std::vector<SimEvent> m_localEvents;
};

class NetClient {
public:
    ~NetClient() { disconnect(); }

    bool connect(const std::string& ip, std::uint16_t port, const std::string& playerName);
    void disconnect();

    /// Sends a single raw input immediately (used by automated tests or manual tick loops).
    void sendInput(const PlayerInputCmd& cmd);

    /// Fixed 60 Hz client input tick + local client-side prediction + sending to server.
    void stepLocalInput(const PlayerInputCmd& liveInput, float frameDt);

    /// Pumps ENet, processes artificial latency queues, reconciles prediction, and advances interpolation clock.
    void update(float frameDt);

    [[nodiscard]] bool isConnecting() const noexcept { return m_peer != nullptr && !m_connected; }
    [[nodiscard]] bool isConnected() const noexcept { return m_connected; }
    [[nodiscard]] bool hasMap() const noexcept { return m_hasMap; }
    [[nodiscard]] bool hasSnapshot() const noexcept { return !m_snapshotBuffer.empty(); }

    [[nodiscard]] PlayerId localPlayerId() const noexcept { return m_localPlayerId; }
    [[nodiscard]] const MapData& mapData() const noexcept { return m_mapData; }
    [[nodiscard]] const WorldSnapshot& currentSnapshot() const noexcept;

    /// Samples bracketing snapshots from the jitter buffer at (serverTime - interpDelay) for smooth remote rendering.
    bool sampleInterpolatedSnapshots(const WorldSnapshot*& outA, const WorldSnapshot*& outB, float& outAlpha) const;

    // Client-side prediction accessors
    void setPredictionEnabled(bool enabled) noexcept { m_predictionEnabled = enabled; }
    [[nodiscard]] bool isPredictionEnabled() const noexcept { return m_predictionEnabled; }
    [[nodiscard]] bool hasPrediction() const noexcept { return m_predictionEnabled && m_predictor.isInitialized() && hasSnapshot(); }
    [[nodiscard]] phys3d::Vec3 predictedLocalPosition() const noexcept;
    [[nodiscard]] const phys3d::Quat& predictedLocalGravityBasis() const noexcept { return m_predictor.predictedGravityBasis(); }
    [[nodiscard]] const PredictionStats& predictionStats() const noexcept { return m_predictor.stats(); }

    // Interpolation & artificial lag controls
    void setInterpDelayMs(float ms) noexcept { m_interpDelaySec = phys3d::clamp(ms, 0.0f, 250.0f) * 0.001f; }
    [[nodiscard]] float interpDelayMs() const noexcept { return m_interpDelaySec * 1000.0f; }
    [[nodiscard]] std::size_t snapshotBufferSize() const noexcept { return m_snapshotBuffer.size(); }

    NetSimConfig& simConfig() noexcept { return m_simCfg; }
    const NetSimConfig& simConfig() const noexcept { return m_simCfg; }

    [[nodiscard]] std::uint32_t pingMs() const noexcept;
    [[nodiscard]] const std::string& statusText() const noexcept { return m_statusText; }

    [[nodiscard]] std::vector<SimEvent> drainEvents();

private:
    struct DelayedOutgoingInput {
        float deliverAt{0.0f};
        PlayerInputCmd cmd;
    };

    struct DelayedIncomingSnapshot {
        float deliverAt{0.0f};
        WorldSnapshot snap;
    };

    bool shouldDropPacket();
    float sampleOneWayDelaySec();
    void sendInputOverWire(const PlayerInputCmd& cmd);
    void acceptSnapshot(WorldSnapshot snap);

    _ENetHost* m_host{nullptr};
    _ENetPeer* m_peer{nullptr};

    std::string m_playerName{"Joueur"};
    std::string m_statusText{"Deconnecte"};
    bool m_connected{false};
    bool m_hasMap{false};
    PlayerId m_localPlayerId{INVALID_PLAYER_ID};

    MapData m_mapData;
    ClientPredictor m_predictor;
    bool m_predictionEnabled{true};

    // Client 60 Hz input accumulator
    float m_inputAccumulator{0.0f};
    float m_inputAlpha{0.0f};
    std::uint32_t m_nextInputTick{1};
    std::uint16_t m_latchedButtons{0};

    // Snapshot interpolation jitter buffer
    std::deque<WorldSnapshot> m_snapshotBuffer;
    WorldSnapshot m_emptySnap{};
    float m_interpDelaySec{0.065f};
    float m_renderServerTime{0.0f};
    bool m_renderClockInit{false};
    std::uint16_t m_lastRoundId{0};

    // Artificial latency / jitter / packet loss simulator
    NetSimConfig m_simCfg{};
    float m_localClock{0.0f};
    std::mt19937 m_rng{1337u};
    std::deque<DelayedOutgoingInput> m_delayedInputs;
    std::deque<DelayedIncomingSnapshot> m_delayedSnapshots;

    std::vector<SimEvent> m_events;
};

} // namespace game::net
