#include "net/NetSession.hpp"

#include <enet/enet.h>

#include <algorithm>
#include <atomic>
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
    bool enableLanDiscovery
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

    m_sim.loadMap(map);
    m_cachedMapJson = MapSerializer::toJsonString(map, -1); // compact JSON for fast network transfer
    m_latestSnapshot = m_sim.buildSnapshot();

    if (enableLanDiscovery) {
        m_broadcaster.start(DEFAULT_DISCOVERY_PORT);
    }

    std::cout << "[NetServer] Demarre sur UDP :" << port << " | Map='" << map.name << "'\n";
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

void NetServer::broadcastSnapshot(const WorldSnapshot& snap) {
    if (!m_host || m_peerToPlayer.empty()) return;
    const auto bytes = encodeWorldSnapshot(snap);
    ENetPacket* pkt = enet_packet_create(bytes.data(), bytes.size(), ENET_PACKET_FLAG_UNSEQUENCED);
    enet_host_broadcast(m_host, CHANNEL_UNRELIABLE, pkt);
}

void NetServer::broadcastEvents(const std::vector<SimEvent>& events) {
    if (!m_host || events.empty() || m_peerToPlayer.empty()) return;
    const auto bytes = encodeSimEvents(events);
    ENetPacket* pkt = enet_packet_create(bytes.data(), bytes.size(), ENET_PACKET_FLAG_RELIABLE);
    enet_host_broadcast(m_host, CHANNEL_RELIABLE, pkt);
}

void NetServer::update(float frameDt) {
    if (!m_host) return;

    // 1. Pump incoming ENet events
    ENetEvent ev;
    while (enet_host_service(m_host, &ev, 0) > 0) {
        switch (ev.type) {
            case ENET_EVENT_TYPE_CONNECT: {
                std::cout << "[NetServer] Connexion entrante (peer=" << ev.peer << ")\n";
                break;
            }
            case ENET_EVENT_TYPE_RECEIVE: {
                if (ev.packet->dataLength > 0) {
                    const auto type = static_cast<PacketType>(ev.packet->data[0]);
                    if (type == PacketType::ClientHello) {
                        std::string name;
                        if (decodeClientHello(ev.packet->data, ev.packet->dataLength, name)) {
                            PlayerId pid = m_sim.addPlayer(name);
                            m_peerToPlayer[ev.peer] = pid;
                            std::cout << "[NetServer] Joueur rejoint : '" << name << "' (ID=" << pid << ")\n";

                            const auto welcome = encodeServerWelcome(pid, m_sim.tick(), m_cachedMapJson);
                            ENetPacket* pkt = enet_packet_create(welcome.data(), welcome.size(), ENET_PACKET_FLAG_RELIABLE);
                            enet_peer_send(ev.peer, CHANNEL_RELIABLE, pkt);

                            // Immediately send an initial snapshot too
                            const auto snapBytes = encodeWorldSnapshot(m_sim.buildSnapshot());
                            ENetPacket* sPkt = enet_packet_create(snapBytes.data(), snapBytes.size(), ENET_PACKET_FLAG_RELIABLE);
                            enet_peer_send(ev.peer, CHANNEL_RELIABLE, sPkt);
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
                }
                break;
            }
            default:
                break;
        }
    }

    // 2. Step authoritative 60 Hz simulation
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

    if (stepped) {
        m_latestSnapshot = m_sim.buildSnapshot();
        // Broadcast snapshots at 30 Hz (every 2 ticks)
        if (m_ticksSinceSnapshot >= 2) {
            m_ticksSinceSnapshot = 0;
            broadcastSnapshot(m_latestSnapshot);
        }
    }

    enet_host_flush(m_host);

    // 3. Reply to LAN discovery pings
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
    if (m_peer) {
        enet_peer_disconnect_now(m_peer, 0);
        m_peer = nullptr;
    }
    if (m_host) {
        enet_host_destroy(m_host);
        m_host = nullptr;
        EnetRuntime::release();
    }
    m_connected = false;
    m_hasMap = false;
    m_hasSnapshot = false;
    m_localPlayerId = INVALID_PLAYER_ID;
    m_events.clear();
    m_statusText = "Deconnecte";
}

void NetClient::sendInput(const PlayerInputCmd& cmd) {
    if (!m_peer || !m_connected) return;
    const auto bytes = encodeClientInput(cmd);
    ENetPacket* pkt = enet_packet_create(bytes.data(), bytes.size(), 0);
    enet_peer_send(m_peer, CHANNEL_UNRELIABLE, pkt);
}

void NetClient::update(float frameDt) {
    if (!m_host) return;
    m_timeSinceSnapshot += frameDt;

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
                            if (!m_hasSnapshot || snap.tick >= m_currSnapshot.tick) {
                                if (m_hasSnapshot) {
                                    m_prevSnapshot = std::move(m_currSnapshot);
                                    m_snapshotInterval = phys3d::clamp(m_timeSinceSnapshot, 1.0f / 60.0f, 0.12f);
                                } else {
                                    m_prevSnapshot = snap;
                                }
                                m_currSnapshot = std::move(snap);
                                m_hasSnapshot = true;
                                m_timeSinceSnapshot = 0.0f;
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
}

float NetClient::snapshotAlpha() const noexcept {
    if (m_snapshotInterval <= phys3d::EPSILON) return 1.0f;
    return phys3d::clamp(m_timeSinceSnapshot / m_snapshotInterval, 0.0f, 1.0f);
}

std::uint32_t NetClient::pingMs() const noexcept {
    return (m_peer && m_connected) ? m_peer->roundTripTime : 0;
}

std::vector<SimEvent> NetClient::drainEvents() {
    std::vector<SimEvent> out;
    out.swap(m_events);
    return out;
}

} // namespace game::net

