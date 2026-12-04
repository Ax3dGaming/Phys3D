#include "net/NetSession.hpp"

#include <enet/enet.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <iostream>

namespace game::net {

namespace {

std::atomic<int> g_enetRefCount{0};

} // namespace

bool EnetRuntime::acquire() {
    if (g_enetRefCount.fetch_add(1) == 0) {
        if (enet_initialize() != 0) {
            g_enetRefCount.fetch_sub(1);
            return false;
        }
    }
    return true;
}

void EnetRuntime::release() {
    if (g_enetRefCount.fetch_sub(1) == 1) {
        enet_deinitialize();
    }
}

// ======================= NetServer =======================

bool NetServer::start(
    std::uint16_t port,
    const std::string& serverName,
    const MapData& map,
    int maxPlayers,
    bool enableLanDiscovery,
    const MatchSettings& settings
) {
    stop();
    if (!EnetRuntime::acquire()) {
        std::cerr << "[NetServer] enet_initialize failed.\n";
        return false;
    }

    ENetAddress addr{};
    addr.host = ENET_HOST_ANY;
    addr.port = port;

    m_host = enet_host_create(&addr, static_cast<std::size_t>(maxPlayers), 2, 0, 0);
    if (!m_host) {
        std::cerr << "[NetServer] Impossible de binder le port UDP " << port << "\n";
        EnetRuntime::release();
        return false;
    }

    m_port = port;
    m_serverName = serverName;
    m_maxPlayers = maxPlayers;
    m_localPlayerId = INVALID_PLAYER_ID;
    m_accumulator = 0.0f;
    m_ticksSinceSnapshot = 0;
    m_lastBroadcastRoundId = 0;

    m_sim.setMatchSettings(settings);
    m_sim.loadMap(map);
    for (int i = 0; i < settings.botCount; ++i) {
        m_sim.addBot();
    }
    m_cachedMapJson = MapSerializer::toJsonString(map, -1);
    m_latestSnapshot = m_sim.buildSnapshot();

    if (enableLanDiscovery) {
        m_broadcaster.start(DEFAULT_DISCOVERY_PORT);
    }

    std::cout << "[NetServer] Demarre sur UDP :" << port << " | Map='" << map.name
              << "' | Mode=" << gameModeDisplayName(settings.gameMode)
              << " | Bots=" << settings.botCount << "\n";
    return true;
}

void NetServer::stop() {
    m_broadcaster.stop();
    if (m_host) {
        for (auto& [peer, pid] : m_peerToPlayer) {
            enet_peer_disconnect_now(peer, 0);
        }
        m_peerToPlayer.clear();
        enet_host_destroy(m_host);
        m_host = nullptr;
        EnetRuntime::release();
    }
    m_localPlayerId = INVALID_PLAYER_ID;
    m_localEvents.clear();
}

PlayerId NetServer::addLocalPlayer(const std::string& name) {
    m_localPlayerId = m_sim.addPlayer(name);
    m_latestSnapshot = m_sim.buildSnapshot();
    return m_localPlayerId;
}

void NetServer::submitLocalInput(const PlayerInputCmd& cmd) {
    if (m_localPlayerId != INVALID_PLAYER_ID) {
        m_sim.submitInput(m_localPlayerId, cmd);
    }
}

PlayerId NetServer::addBot() {
    PlayerId id = m_sim.addBot();
    m_latestSnapshot = m_sim.buildSnapshot();
    return id;
}

bool NetServer::removeOneBot() {
    bool removed = m_sim.removeOneBot();
    if (removed) {
        m_latestSnapshot = m_sim.buildSnapshot();
    }
    return removed;
}

void NetServer::broadcastSnapshot(const WorldSnapshot& snap) {
    if (!m_host || m_peerToPlayer.empty()) return;
    const auto bytes = encodeWorldSnapshot(snap);
    ENetPacket* pkt = enet_packet_create(bytes.data(), bytes.size(), ENET_PACKET_FLAG_UNSEQUENCED);
    enet_host_broadcast(m_host, CHANNEL_UNRELIABLE, pkt);
}

void NetServer::broadcastSnapshotReliable(const WorldSnapshot& snap) {
    if (!m_host || m_peerToPlayer.empty()) return;
    const auto bytes = encodeWorldSnapshot(snap);
    ENetPacket* pkt = enet_packet_create(bytes.data(), bytes.size(), ENET_PACKET_FLAG_RELIABLE);
    enet_host_broadcast(m_host, CHANNEL_RELIABLE, pkt);
}

void NetServer::broadcastEvents(const std::vector<SimEvent>& events) {
    if (!m_host || events.empty() || m_peerToPlayer.empty()) return;
    const auto bytes = encodeSimEvents(events);
    ENetPacket* pkt = enet_packet_create(bytes.data(), bytes.size(), ENET_PACKET_FLAG_RELIABLE);
    enet_host_broadcast(m_host, CHANNEL_RELIABLE, pkt);
}

void NetServer::update(float frameDt) {
    if (!m_host) return;

    ENetEvent ev;
    while (enet_host_service(m_host, &ev, 0) > 0) {
        switch (ev.type) {
            case ENET_EVENT_TYPE_CONNECT: {
                // Tight peer timeout (5s max instead of 30s) so crashed/dropped clients vanish fast!
                enet_peer_timeout(ev.peer, 8, 2500, 5000);
                std::cout << "[NetServer] Connexion entrante (peer=" << ev.peer << ")\n";
                break;
            }
            case ENET_EVENT_TYPE_RECEIVE: {
                if (ev.packet->dataLength > 0) {
                    const auto type = static_cast<PacketType>(ev.packet->data[0]);
                    if (type == PacketType::ClientHello) {
                        std::string name;
                        if (decodeClientHello(ev.packet->data, ev.packet->dataLength, name)) {
                            // Guard against duplicate ClientHello from same peer
                            if (auto existing = m_peerToPlayer.find(ev.peer); existing != m_peerToPlayer.end()) {
                                m_sim.removePlayer(existing->second);
                                m_peerToPlayer.erase(existing);
                            }
                            PlayerId pid = m_sim.addPlayer(name);
                            m_peerToPlayer[ev.peer] = pid;
                            std::cout << "[NetServer] Joueur rejoint : '" << name << "' (ID=" << pid << ")\n";

                            const auto welcome = encodeServerWelcome(pid, m_sim.tick(), m_cachedMapJson);
                            ENetPacket* pkt = enet_packet_create(welcome.data(), welcome.size(), ENET_PACKET_FLAG_RELIABLE);
                            enet_peer_send(ev.peer, CHANNEL_RELIABLE, pkt);

                            m_latestSnapshot = m_sim.buildSnapshot();
                            broadcastSnapshotReliable(m_latestSnapshot);
                        }
                    } else if (type == PacketType::ClientInput) {
                        auto it = m_peerToPlayer.find(ev.peer);
                        if (it != m_peerToPlayer.end()) {
                            PlayerInputCmd cmd;
                            if (decodeClientInput(ev.packet->data, ev.packet->dataLength, cmd)) {
                                m_sim.submitInput(it->second, cmd);
                            }
                        }
                    }
                }
                enet_packet_destroy(ev.packet);
                break;
            }
            case ENET_EVENT_TYPE_DISCONNECT: {
                auto it = m_peerToPlayer.find(ev.peer);
                if (it != m_peerToPlayer.end()) {
                    std::cout << "[NetServer] Joueur deconnecte (ID=" << it->second << ")\n";
                    m_sim.removePlayer(it->second);
                    m_peerToPlayer.erase(it);
                    m_latestSnapshot = m_sim.buildSnapshot();
                    broadcastSnapshotReliable(m_latestSnapshot);
                }
                break;
            }
            default:
                break;
        }
    }

    const float clampedDt = std::min(frameDt, GameSimulation::FIXED_DT * 6.0f);
    m_accumulator += clampedDt;

    bool stepped = false;
    while (m_accumulator >= GameSimulation::FIXED_DT) {
        m_sim.stepTick(GameSimulation::FIXED_DT);
        m_accumulator -= GameSimulation::FIXED_DT;
        ++m_ticksSinceSnapshot;
        stepped = true;

        auto evs = m_sim.drainEvents();
        if (!evs.empty()) {
            broadcastEvents(evs);
            m_localEvents.insert(m_localEvents.end(), evs.begin(), evs.end());
        }
    }

    // Keep authoritative per-player ping synced from ENet peer RTT for the live Scoreboard!
    for (const auto& [peer, pid] : m_peerToPlayer) {
        if (peer) {
            m_sim.setPlayerPing(pid, static_cast<std::uint16_t>(peer->roundTripTime));
        }
    }

    if (stepped) {
        m_latestSnapshot = m_sim.buildSnapshot();
        if (m_latestSnapshot.roundId != m_lastBroadcastRoundId) {
            m_lastBroadcastRoundId = m_latestSnapshot.roundId;
            m_ticksSinceSnapshot = 0;
            broadcastSnapshotReliable(m_latestSnapshot);
        } else if (m_ticksSinceSnapshot >= 2) {
            m_ticksSinceSnapshot = 0;
            broadcastSnapshot(m_latestSnapshot);
        }
    }

    enet_host_flush(m_host);

    m_broadcaster.pollAndRespond(
        m_serverName,
        m_sim.currentMap().name,
        static_cast<int>(m_sim.playerCount()),
        m_maxPlayers,
        m_port
    );
}

std::vector<SimEvent> NetServer::drainLocalEvents() {
    std::vector<SimEvent> out;
    out.swap(m_localEvents);
    return out;
}

// ======================= NetClient =======================

bool NetClient::connect(const std::string& ip, std::uint16_t port, const std::string& playerName) {
    disconnect();
    if (!EnetRuntime::acquire()) {
        m_statusText = "Erreur initialisation ENet";
        return false;
    }

    m_host = enet_host_create(nullptr, 1, 2, 0, 0);
    if (!m_host) {
        EnetRuntime::release();
        m_statusText = "Erreur creation client ENet";
        return false;
    }

    ENetAddress addr{};
    if (enet_address_set_host(&addr, ip.c_str()) != 0) {
        disconnect();
        m_statusText = "Adresse IP invalide : " + ip;
        return false;
    }
    addr.port = port;

    m_peer = enet_host_connect(m_host, &addr, 2, 0);
    if (!m_peer) {
        disconnect();
        m_statusText = "Impossible de creer la connexion vers " + ip;
        return false;
    }

    m_playerName = playerName;
    m_statusText = "Connexion a " + ip + ":" + std::to_string(port) + "...";
    return true;
}

void NetClient::disconnect() {
    if (m_peer && m_host) {
        // Graceful ENet disconnect handshake so server removes our player immediately!
        enet_peer_disconnect(m_peer, 0);
        ENetEvent ev;
        bool acked = false;
        for (int i = 0; i < 4 && !acked; ++i) {
            while (enet_host_service(m_host, &ev, 25) > 0) {
                if (ev.type == ENET_EVENT_TYPE_RECEIVE) {
                    enet_packet_destroy(ev.packet);
                } else if (ev.type == ENET_EVENT_TYPE_DISCONNECT) {
                    acked = true;
                    break;
                }
            }
        }
        if (!acked) {
            enet_peer_disconnect_now(m_peer, 0);
            enet_host_flush(m_host);
        }
        m_peer = nullptr;
    }
    if (m_host) {
        enet_host_destroy(m_host);
        m_host = nullptr;
        EnetRuntime::release();
    }
    m_connected = false;
    m_hasMap = false;
    m_localPlayerId = INVALID_PLAYER_ID;
    m_inputAccumulator = 0.0f;
    m_inputAlpha = 0.0f;
    m_nextInputTick = 1;
    m_latchedButtons = 0;
    m_snapshotBuffer.clear();
    m_renderClockInit = false;
    m_renderServerTime = 0.0f;
    m_lastRoundId = 0;
    m_localClock = 0.0f;
    m_delayedInputs.clear();
    m_delayedSnapshots.clear();
    m_events.clear();
    m_statusText = "Deconnecte";
}

bool NetClient::shouldDropPacket() {
    if (m_simCfg.packetLossPct <= 0.01f) return false;
    std::uniform_real_distribution<float> dist(0.0f, 100.0f);
    return dist(m_rng) < m_simCfg.packetLossPct;
}

float NetClient::sampleOneWayDelaySec() {
    if (m_simCfg.oneWayLatencyMs <= 0.01f && m_simCfg.jitterMs <= 0.01f) return 0.0f;
    float ms = m_simCfg.oneWayLatencyMs;
    if (m_simCfg.jitterMs > 0.01f) {
        std::uniform_real_distribution<float> j(-m_simCfg.jitterMs, m_simCfg.jitterMs);
        ms = std::max(0.0f, ms + j(m_rng));
    }
    return ms * 0.001f;
}

void NetClient::sendInputOverWire(const PlayerInputCmd& cmd) {
    if (!m_peer || !m_connected) return;
    const auto bytes = encodeClientInput(cmd);
    ENetPacket* pkt = enet_packet_create(bytes.data(), bytes.size(), 0);
    enet_peer_send(m_peer, CHANNEL_UNRELIABLE, pkt);
}

void NetClient::sendInput(const PlayerInputCmd& cmd) {
    if (!m_peer || !m_connected) return;
    if (shouldDropPacket()) return;

    const float delay = sampleOneWayDelaySec();
    if (delay > 0.0f) {
        m_delayedInputs.push_back({m_localClock + delay, cmd});
    } else {
        sendInputOverWire(cmd);
    }
}

void NetClient::stepLocalInput(const PlayerInputCmd& liveInput, float frameDt) {
    if (!m_connected || !m_hasMap) return;

    m_latchedButtons |= liveInput.buttons;
    m_inputAccumulator += std::min(frameDt, ClientPredictor::FIXED_DT * 6.0f);

    while (m_inputAccumulator >= ClientPredictor::FIXED_DT) {
        PlayerInputCmd cmd = liveInput;
        cmd.tick = m_nextInputTick++;
        cmd.buttons = m_latchedButtons;
        m_latchedButtons = 0;

        if (m_predictionEnabled && m_predictor.isInitialized()) {
            m_predictor.predictTick(cmd, ClientPredictor::FIXED_DT);
        }
        sendInput(cmd);

        m_inputAccumulator -= ClientPredictor::FIXED_DT;
    }

    m_inputAlpha = phys3d::clamp(m_inputAccumulator / ClientPredictor::FIXED_DT, 0.0f, 1.0f);
    if (m_predictionEnabled && m_predictor.isInitialized()) {
        m_predictor.decayVisualError(frameDt);
    }
}

void NetClient::acceptSnapshot(WorldSnapshot snap) {
    // Detect round transition (or backward tick jump) so remote clients ALWAYS transition cleanly to the new round!
    const bool roundChanged = (m_lastRoundId != 0 && snap.roundId != m_lastRoundId);
    const bool tickWrapped = !m_snapshotBuffer.empty() && (snap.tick + 120 < m_snapshotBuffer.back().tick);
    if (roundChanged || tickWrapped) {
        m_snapshotBuffer.clear();
        m_delayedSnapshots.clear();
        m_renderClockInit = false;
        if (m_predictor.isInitialized()) {
            m_predictor.reset();
        }
    } else if (!m_snapshotBuffer.empty() && snap.tick <= m_snapshotBuffer.back().tick) {
        return; // Drop out-of-order older snapshot from the same round
    }
    m_lastRoundId = snap.roundId;

    if (m_predictionEnabled && m_predictor.isInitialized() && m_localPlayerId != INVALID_PLAYER_ID) {
        m_predictor.reconcile(snap, m_localPlayerId);
    }

    m_snapshotBuffer.push_back(std::move(snap));
    while (m_snapshotBuffer.size() > 16) {
        m_snapshotBuffer.pop_front();
    }

    if (!m_renderClockInit) {
        m_renderServerTime = std::max(0.0f, m_snapshotBuffer.back().simTime - m_interpDelaySec);
        m_renderClockInit = true;
    }
}

void NetClient::update(float frameDt) {
    if (!m_host) return;
    m_localClock += frameDt;

    // 1. Flush delayed outgoing inputs (artificial lag simulator)
    while (!m_delayedInputs.empty() && m_delayedInputs.front().deliverAt <= m_localClock) {
        sendInputOverWire(m_delayedInputs.front().cmd);
        m_delayedInputs.pop_front();
    }

    // 2. Pump incoming ENet events
    ENetEvent ev;
    while (enet_host_service(m_host, &ev, 0) > 0) {
        switch (ev.type) {
            case ENET_EVENT_TYPE_CONNECT: {
                m_connected = true;
                m_statusText = "Connecte — attente de la map...";
                const auto hello = encodeClientHello(m_playerName);
                ENetPacket* pkt = enet_packet_create(hello.data(), hello.size(), ENET_PACKET_FLAG_RELIABLE);
                enet_peer_send(m_peer, CHANNEL_RELIABLE, pkt);
                enet_host_flush(m_host);
                break;
            }
            case ENET_EVENT_TYPE_RECEIVE: {
                if (ev.packet->dataLength > 0) {
                    const auto type = static_cast<PacketType>(ev.packet->data[0]);
                    if (type == PacketType::ServerWelcome) {
                        PlayerId pid = INVALID_PLAYER_ID;
                        std::uint32_t srvTick = 0;
                        std::string mapJson;
                        if (decodeServerWelcome(ev.packet->data, ev.packet->dataLength, pid, srvTick, mapJson)) {
                            std::string err;
                            if (MapSerializer::fromJsonString(mapJson, m_mapData, &err)) {
                                m_localPlayerId = pid;
                                m_hasMap = true;
                                m_predictor.init(m_mapData);
                                m_statusText = "En partie (" + m_mapData.name + ")";
                                std::cout << "[NetClient] Bienvenue ID=" << pid
                                          << " | Map recue : '" << m_mapData.name << "'\n";
                            } else {
                                m_statusText = "Erreur JSON map : " + err;
                            }
                        }
                    } else if (type == PacketType::WorldSnapshot) {
                        WorldSnapshot snap;
                        if (decodeWorldSnapshot(ev.packet->data, ev.packet->dataLength, snap)) {
                            // Always accept the very first snapshot; apply artificial loss/delay to subsequent ones
                            if (m_snapshotBuffer.empty()) {
                                acceptSnapshot(std::move(snap));
                            } else if (!shouldDropPacket()) {
                                const float delay = sampleOneWayDelaySec();
                                if (delay > 0.0f) {
                                    m_delayedSnapshots.push_back({m_localClock + delay, std::move(snap)});
                                } else {
                                    acceptSnapshot(std::move(snap));
                                }
                            }
                        }
                    } else if (type == PacketType::SimEvents) {
                        std::vector<SimEvent> evs;
                        if (decodeSimEvents(ev.packet->data, ev.packet->dataLength, evs)) {
                            m_events.insert(m_events.end(), evs.begin(), evs.end());
                        }
                    }
                }
                enet_packet_destroy(ev.packet);
                break;
            }
            case ENET_EVENT_TYPE_DISCONNECT: {
                m_connected = false;
                m_peer = nullptr;
                m_statusText = "Deconnecte du serveur";
                std::cout << "[NetClient] Deconnecte du serveur.\n";
                break;
            }
            default:
                break;
        }
    }

    // 3. Flush delayed incoming snapshots (extract first so acceptSnapshot can safely clear m_delayedSnapshots on round change!)
    std::vector<WorldSnapshot> readySnaps;
    for (auto it = m_delayedSnapshots.begin(); it != m_delayedSnapshots.end(); ) {
        if (it->deliverAt <= m_localClock) {
            readySnaps.push_back(std::move(it->snap));
            it = m_delayedSnapshots.erase(it);
        } else {
            ++it;
        }
    }
    for (WorldSnapshot& rs : readySnaps) {
        acceptSnapshot(std::move(rs));
    }

    // 4. Advance interpolation clock smoothly toward (latestSimTime - interpDelay)
    if (m_renderClockInit && !m_snapshotBuffer.empty()) {
        const float latestTime = m_snapshotBuffer.back().simTime;
        const float targetTime = std::max(0.0f, latestTime - m_interpDelaySec);
        m_renderServerTime += frameDt;

        const float drift = targetTime - m_renderServerTime;
        if (std::abs(drift) > 0.35f) {
            m_renderServerTime = targetTime; // Hard resync if huge hitch
        } else {
            m_renderServerTime += drift * phys3d::clamp(6.0f * frameDt, 0.0f, 1.0f);
        }
        m_renderServerTime = std::min(m_renderServerTime, latestTime);
    }

    enet_host_flush(m_host);
}

const WorldSnapshot& NetClient::currentSnapshot() const noexcept {
    return m_snapshotBuffer.empty() ? m_emptySnap : m_snapshotBuffer.back();
}

bool NetClient::sampleInterpolatedSnapshots(const WorldSnapshot*& outA, const WorldSnapshot*& outB, float& outAlpha) const {
    if (m_snapshotBuffer.empty()) return false;
    if (m_snapshotBuffer.size() == 1) {
        outA = &m_snapshotBuffer.front();
        outB = &m_snapshotBuffer.front();
        outAlpha = 1.0f;
        return true;
    }

    // Find pair [i, i+1] bracketing m_renderServerTime
    for (std::size_t i = 0; i + 1 < m_snapshotBuffer.size(); ++i) {
        const WorldSnapshot& a = m_snapshotBuffer[i];
        const WorldSnapshot& b = m_snapshotBuffer[i + 1];
        if (m_renderServerTime >= a.simTime && m_renderServerTime <= b.simTime) {
            const float span = b.simTime - a.simTime;
            outA = &a;
            outB = &b;
            outAlpha = (span > 1e-5f) ? phys3d::clamp((m_renderServerTime - a.simTime) / span, 0.0f, 1.0f) : 1.0f;
            return true;
        }
    }

    if (m_renderServerTime < m_snapshotBuffer.front().simTime) {
        outA = &m_snapshotBuffer.front();
        outB = &m_snapshotBuffer[1];
        outAlpha = 0.0f;
    } else {
        outA = &m_snapshotBuffer[m_snapshotBuffer.size() - 2];
        outB = &m_snapshotBuffer.back();
        outAlpha = 1.0f;
    }
    return true;
}

phys3d::Vec3 NetClient::predictedLocalPosition() const noexcept {
    return m_predictor.predictedPosition(m_inputAlpha);
}

std::uint32_t NetClient::pingMs() const noexcept {
    const std::uint32_t base = (m_peer && m_connected) ? m_peer->roundTripTime : 0;
    return base + static_cast<std::uint32_t>(std::round(m_simCfg.oneWayLatencyMs * 2.0f));
}

std::vector<SimEvent> NetClient::drainEvents() {
    std::vector<SimEvent> out;
    out.swap(m_events);
    return out;
}

} // namespace game::net
