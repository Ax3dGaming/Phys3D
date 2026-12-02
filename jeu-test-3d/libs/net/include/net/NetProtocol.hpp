#pragma once

#include "sim/GameSimulation.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace game::net {

inline constexpr std::uint16_t DEFAULT_GAME_PORT = 7777;
inline constexpr std::uint16_t DEFAULT_DISCOVERY_PORT = 7778;
inline constexpr std::uint8_t CHANNEL_RELIABLE = 0;
inline constexpr std::uint8_t CHANNEL_UNRELIABLE = 1;

enum class PacketType : std::uint8_t {
    ClientHello   = 1,
    ServerWelcome = 2,
    ClientInput   = 3,
    WorldSnapshot = 4,
    SimEvents     = 5
};

std::vector<std::uint8_t> encodeClientHello(const std::string& playerName);
bool decodeClientHello(const std::uint8_t* data, std::size_t size, std::string& outPlayerName);

std::vector<std::uint8_t> encodeServerWelcome(PlayerId assignedId, std::uint32_t serverTick, const std::string& mapJson);
bool decodeServerWelcome(const std::uint8_t* data, std::size_t size, PlayerId& outId, std::uint32_t& outTick, std::string& outMapJson);

std::vector<std::uint8_t> encodeClientInput(const PlayerInputCmd& cmd);
bool decodeClientInput(const std::uint8_t* data, std::size_t size, PlayerInputCmd& outCmd);

std::vector<std::uint8_t> encodeWorldSnapshot(const WorldSnapshot& snap);
bool decodeWorldSnapshot(const std::uint8_t* data, std::size_t size, WorldSnapshot& outSnap);

std::vector<std::uint8_t> encodeSimEvents(const std::vector<SimEvent>& events);
bool decodeSimEvents(const std::uint8_t* data, std::size_t size, std::vector<SimEvent>& outEvents);

} // namespace game::net

