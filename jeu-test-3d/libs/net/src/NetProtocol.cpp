#include "net/NetProtocol.hpp"

#include <cstring>

namespace game::net {

namespace {

class ByteWriter {
public:
    std::vector<std::uint8_t> buf;

    template <typename T>
    void write(const T& val) {
        const auto* ptr = reinterpret_cast<const std::uint8_t*>(&val);
        buf.insert(buf.end(), ptr, ptr + sizeof(T));
    }

    void writeVec3(const phys3d::Vec3& v) {
        write(v.x); write(v.y); write(v.z);
    }

    void writeQuat(const phys3d::Quat& q) {
        write(q.x); write(q.y); write(q.z); write(q.w);
    }

    void writeColor(const MapColor& c) {
        write(c.r); write(c.g); write(c.b); write(c.a);
    }

    void writeString(const std::string& s) {
        const std::uint32_t len = static_cast<std::uint32_t>(s.size());
        write(len);
        if (len > 0) {
            const auto* ptr = reinterpret_cast<const std::uint8_t*>(s.data());
            buf.insert(buf.end(), ptr, ptr + len);
        }
    }
};

class ByteReader {
public:
    ByteReader(const std::uint8_t* data, std::size_t size) : m_data(data), m_size(size) {}

    template <typename T>
    bool read(T& out) {
        if (m_pos + sizeof(T) > m_size) return false;
        std::memcpy(&out, m_data + m_pos, sizeof(T));
        m_pos += sizeof(T);
        return true;
    }

    bool readVec3(phys3d::Vec3& v) {
        return read(v.x) && read(v.y) && read(v.z);
    }

    bool readQuat(phys3d::Quat& q) {
        return read(q.x) && read(q.y) && read(q.z) && read(q.w);
    }

    bool readColor(MapColor& c) {
        return read(c.r) && read(c.g) && read(c.b) && read(c.a);
    }

    bool readString(std::string& out, std::uint32_t maxLen = 2 * 1024 * 1024) {
        std::uint32_t len = 0;
        if (!read(len) || len > maxLen || m_pos + len > m_size) return false;
        out.assign(reinterpret_cast<const char*>(m_data + m_pos), len);
        m_pos += len;
        return true;
    }

private:
    const std::uint8_t* m_data{nullptr};
    std::size_t m_size{0};
    std::size_t m_pos{0};
};

} // namespace

std::vector<std::uint8_t> encodeClientHello(const std::string& playerName) {
    ByteWriter w;
    w.write(static_cast<std::uint8_t>(PacketType::ClientHello));
    w.writeString(playerName);
    return w.buf;
}

bool decodeClientHello(const std::uint8_t* data, std::size_t size, std::string& outPlayerName) {
    ByteReader r(data, size);
    std::uint8_t type = 0;
    return r.read(type) && type == static_cast<std::uint8_t>(PacketType::ClientHello) && r.readString(outPlayerName, 64);
}

std::vector<std::uint8_t> encodeServerWelcome(PlayerId assignedId, std::uint32_t serverTick, const std::string& mapJson) {
    ByteWriter w;
    w.write(static_cast<std::uint8_t>(PacketType::ServerWelcome));
    w.write(assignedId);
    w.write(serverTick);
    w.writeString(mapJson);
    return w.buf;
}

bool decodeServerWelcome(const std::uint8_t* data, std::size_t size, PlayerId& outId, std::uint32_t& outTick, std::string& outMapJson) {
    ByteReader r(data, size);
    std::uint8_t type = 0;
    return r.read(type) && type == static_cast<std::uint8_t>(PacketType::ServerWelcome) &&
           r.read(outId) && r.read(outTick) && r.readString(outMapJson);
}

std::vector<std::uint8_t> encodeClientInput(const PlayerInputCmd& cmd) {
    ByteWriter w;
    w.write(static_cast<std::uint8_t>(PacketType::ClientInput));
    w.write(cmd.tick);
    w.write(cmd.moveForward);
    w.write(cmd.moveRight);
    w.write(cmd.yaw);
    w.write(cmd.pitch);
    w.write(cmd.buttons);
    w.write(static_cast<std::uint8_t>(cmd.weapon));
    return w.buf;
}

bool decodeClientInput(const std::uint8_t* data, std::size_t size, PlayerInputCmd& outCmd) {
    ByteReader r(data, size);
    std::uint8_t type = 0;
    std::uint8_t weap = 0;
    if (!r.read(type) || type != static_cast<std::uint8_t>(PacketType::ClientInput) ||
        !r.read(outCmd.tick) || !r.read(outCmd.moveForward) || !r.read(outCmd.moveRight) ||
        !r.read(outCmd.yaw) || !r.read(outCmd.pitch) || !r.read(outCmd.buttons) || !r.read(weap)) {
        return false;
    }
    outCmd.weapon = (weap <= 2) ? static_cast<WeaponType>(weap) : WeaponType::PulseRifle;
    return true;
}

std::vector<std::uint8_t> encodeWorldSnapshot(const WorldSnapshot& snap) {
    ByteWriter w;
    w.buf.reserve(512 + snap.players.size() * 96 + snap.bodies.size() * 72);
    w.write(static_cast<std::uint8_t>(PacketType::WorldSnapshot));
    w.write(snap.tick);
    w.write(snap.roundId);
    w.write(snap.simTime);
    const std::uint8_t flags = static_cast<std::uint8_t>(
        (snap.lowGravity ? 1u : 0u) |
        (snap.invertedGravity ? 2u : 0u) |
        (snap.matchOver ? 4u : 0u) |
        (snap.slowMoActive ? 8u : 0u) |
        (snap.oddballHeavyPhase ? 16u : 0u)
    );
    w.write(flags);
    w.write(snap.globalGravityCooldown);
    w.write(static_cast<std::uint8_t>(snap.gameMode));
    w.write(static_cast<std::uint8_t>(snap.activeMutator));
    w.write(snap.mutatorCountdown);
    w.write(snap.oddballCarrierId);
    w.write(static_cast<std::int16_t>(snap.fragLimit));
    w.write(snap.winnerId);
    w.writeString(snap.winnerName);
    w.write(snap.matchRestartTimer);

    const std::uint16_t pCount = static_cast<std::uint16_t>(snap.players.size());
    w.write(pCount);
    for (const auto& p : snap.players) {
        w.write(p.id);
        w.writeString(p.name);
        w.write(p.lastInputTick);
        w.writeVec3(p.position);
        w.writeVec3(p.velocity);
        w.writeQuat(p.gravityBasis);
        w.write(p.yaw);
        w.write(p.pitch);
        w.write(p.health);
        w.write(p.maxHealth);
        w.write(p.stamina);
        w.write(p.maxStamina);
        w.write(p.damageFlash);
        w.write(p.healFlash);
        const std::uint8_t pFlags = static_cast<std::uint8_t>(
            (p.alive ? 1u : 0u) |
            (p.exhausted ? 2u : 0u) |
            (p.isBot ? 4u : 0u) |
            (p.grappleActive ? 8u : 0u) |
            (p.weaponUpgraded ? 16u : 0u) |
            (p.killstreakReady ? 32u : 0u) |
            (p.gliding ? 64u : 0u)
        );
        w.write(pFlags);
        w.writeVec3(p.grappleAnchor);
        w.write(static_cast<std::uint8_t>(p.weapon));
        w.write(p.weaponCooldownRatio);
        w.write(p.dashCooldownRatio);
        w.write(p.meleeCooldownRatio);
        w.write(p.glideCooldownRatio);
        w.write(p.gravityShiftCooldownRatio);
        w.write(p.gravityGunCooldownRatio);
        w.write(p.pulseAmmo);
        w.write(p.pulseReloadRatio);
        w.write(p.speedBoostTimer);
        w.write(p.staminaBoostTimer);
        w.write(p.overdriveTimer);
        w.write(static_cast<std::int16_t>(p.kills));
        w.write(static_cast<std::int16_t>(p.deaths));
        w.write(static_cast<std::int16_t>(p.currentStreak));
        w.write(static_cast<std::int16_t>(p.bestStreak));
        w.write(p.pingMs);
        w.writeColor(p.color);
    }

    const std::uint16_t bCount = static_cast<std::uint16_t>(snap.bodies.size());
    w.write(bCount);
    for (const auto& b : snap.bodies) {
        w.write(b.netId);
        w.write(static_cast<std::uint8_t>(b.shape));
        w.writeVec3(b.transform.position);
        w.writeQuat(b.transform.orientation);
        w.writeVec3(b.halfExtents);
        w.write(b.radius);
        w.write(b.halfHeight);
        w.writeColor(b.color);
        w.write(static_cast<std::uint8_t>(b.isSleeping ? 1 : 0));
    }

    const std::uint16_t zCount = static_cast<std::uint16_t>(snap.gravityZones.size());
    w.write(zCount);
    for (const auto& z : snap.gravityZones) {
        w.write(z.id);
        w.write(static_cast<std::uint8_t>(z.isSphere ? 1 : 0));
        w.writeVec3(z.transform.position);
        w.writeQuat(z.transform.orientation);
        w.writeVec3(z.halfExtents);
        w.write(z.radius);
        w.write(static_cast<std::uint8_t>(z.mode));
        w.writeVec3(z.gravity);
        w.write(z.lifetime);
        w.write(z.maxLifetime);
        w.writeColor(z.color);
    }

    const std::uint16_t puCount = static_cast<std::uint16_t>(snap.powerups.size());
    w.write(puCount);
    for (const auto& pu : snap.powerups) {
        w.write(pu.id);
        w.writeVec3(pu.position);
        w.write(static_cast<std::uint8_t>(pu.activeType));
        w.write(static_cast<std::uint8_t>(pu.available ? 1 : 0));
        w.write(pu.respawnTimer);
    }

    return w.buf;
}

bool decodeWorldSnapshot(const std::uint8_t* data, std::size_t size, WorldSnapshot& outSnap) {
    ByteReader r(data, size);
    std::uint8_t type = 0;
    if (!r.read(type) || type != static_cast<std::uint8_t>(PacketType::WorldSnapshot)) return false;

    WorldSnapshot snap{};
    std::uint8_t flags = 0;
    std::uint8_t gameMode = 0;
    std::uint8_t mutator = 0;
    std::int16_t fragLimit = 10;
    if (!r.read(snap.tick) || !r.read(snap.roundId) || !r.read(snap.simTime) || !r.read(flags) || !r.read(snap.globalGravityCooldown) ||
        !r.read(gameMode) || !r.read(mutator) || !r.read(snap.mutatorCountdown) || !r.read(snap.oddballCarrierId) ||
        !r.read(fragLimit) || !r.read(snap.winnerId) || !r.readString(snap.winnerName, 64) ||
        !r.read(snap.matchRestartTimer)) {
        return false;
    }
    snap.lowGravity = (flags & 1u) != 0;
    snap.invertedGravity = (flags & 2u) != 0;
    snap.matchOver = (flags & 4u) != 0;
    snap.slowMoActive = (flags & 8u) != 0;
    snap.oddballHeavyPhase = (flags & 16u) != 0;
    snap.gameMode = (gameMode <= 1) ? static_cast<GameModeType>(gameMode) : GameModeType::Deathmatch;
    snap.activeMutator = (mutator <= 5) ? static_cast<RoundMutator>(mutator) : RoundMutator::None;
    snap.fragLimit = fragLimit;

    std::uint16_t pCount = 0;
    if (!r.read(pCount) || pCount > 64) return false;
    snap.players.resize(pCount);
    for (auto& p : snap.players) {
        std::uint8_t pFlags = 0, weap = 0;
        std::int16_t kills = 0, deaths = 0, curStreak = 0, bestStreak = 0;
        if (!r.read(p.id) || !r.readString(p.name, 64) || !r.read(p.lastInputTick) ||
            !r.readVec3(p.position) || !r.readVec3(p.velocity) || !r.readQuat(p.gravityBasis) ||
            !r.read(p.yaw) || !r.read(p.pitch) ||
            !r.read(p.health) || !r.read(p.maxHealth) || !r.read(p.stamina) || !r.read(p.maxStamina) ||
            !r.read(p.damageFlash) || !r.read(p.healFlash) ||
            !r.read(pFlags) || !r.readVec3(p.grappleAnchor) || !r.read(weap) || !r.read(p.weaponCooldownRatio) ||
            !r.read(p.dashCooldownRatio) || !r.read(p.meleeCooldownRatio) || !r.read(p.glideCooldownRatio) ||
            !r.read(p.gravityShiftCooldownRatio) || !r.read(p.gravityGunCooldownRatio) || !r.read(p.pulseAmmo) || !r.read(p.pulseReloadRatio) ||
            !r.read(p.speedBoostTimer) || !r.read(p.staminaBoostTimer) || !r.read(p.overdriveTimer) ||
            !r.read(kills) || !r.read(deaths) || !r.read(curStreak) || !r.read(bestStreak) || !r.read(p.pingMs) ||
            !r.readColor(p.color)) {
            return false;
        }
        p.alive = (pFlags & 1u) != 0;
        p.exhausted = (pFlags & 2u) != 0;
        p.isBot = (pFlags & 4u) != 0;
        p.grappleActive = (pFlags & 8u) != 0;
        p.weaponUpgraded = (pFlags & 16u) != 0;
        p.killstreakReady = (pFlags & 32u) != 0;
        p.gliding = (pFlags & 64u) != 0;
        p.weapon = (weap <= 2) ? static_cast<WeaponType>(weap) : WeaponType::PulseRifle;
        p.kills = kills;
        p.deaths = deaths;
        p.currentStreak = curStreak;
        p.bestStreak = bestStreak;
    }

    std::uint16_t bCount = 0;
    if (!r.read(bCount) || bCount > 1024) return false;
    snap.bodies.resize(bCount);
    for (auto& b : snap.bodies) {
        std::uint8_t shape = 0, sleeping = 0;
        if (!r.read(b.netId) || !r.read(shape) ||
            !r.readVec3(b.transform.position) || !r.readQuat(b.transform.orientation) ||
            !r.readVec3(b.halfExtents) || !r.read(b.radius) || !r.read(b.halfHeight) ||
            !r.readColor(b.color) || !r.read(sleeping)) {
            return false;
        }
        b.shape = static_cast<phys3d::ShapeType>(shape);
        b.isSleeping = sleeping != 0;
    }

    std::uint16_t zCount = 0;
    if (!r.read(zCount) || zCount > 128) return false;
    snap.gravityZones.resize(zCount);
    for (auto& z : snap.gravityZones) {
        std::uint8_t isSphere = 0, mode = 0;
        if (!r.read(z.id) || !r.read(isSphere) ||
            !r.readVec3(z.transform.position) || !r.readQuat(z.transform.orientation) ||
            !r.readVec3(z.halfExtents) || !r.read(z.radius) || !r.read(mode) ||
            !r.readVec3(z.gravity) || !r.read(z.lifetime) || !r.read(z.maxLifetime) ||
            !r.readColor(z.color)) {
            return false;
        }
        z.isSphere = isSphere != 0;
        z.mode = static_cast<GravityZoneMode>(mode);
    }

    std::uint16_t puCount = 0;
    if (!r.read(puCount) || puCount > 128) return false;
    snap.powerups.resize(puCount);
    for (auto& pu : snap.powerups) {
        std::uint8_t pType = 0, avail = 0;
        if (!r.read(pu.id) || !r.readVec3(pu.position) || !r.read(pType) || !r.read(avail) || !r.read(pu.respawnTimer)) {
            return false;
        }
        pu.activeType = (pType <= 3) ? static_cast<PowerupType>(pType) : PowerupType::Heal;
        pu.available = (avail != 0);
    }

    outSnap = std::move(snap);
    return true;
}

std::vector<std::uint8_t> encodeSimEvents(const std::vector<SimEvent>& events) {
    ByteWriter w;
    w.write(static_cast<std::uint8_t>(PacketType::SimEvents));
    w.write(static_cast<std::uint16_t>(events.size()));
    for (const auto& ev : events) {
        w.write(static_cast<std::uint8_t>(ev.type));
        w.writeVec3(ev.start);
        w.writeVec3(ev.end);
        w.write(ev.radius);
        w.writeColor(ev.color);
        w.write(ev.actorId);
        w.write(static_cast<std::uint8_t>(ev.flag ? 1 : 0));
        w.writeString(ev.text);
    }
    return w.buf;
}

bool decodeSimEvents(const std::uint8_t* data, std::size_t size, std::vector<SimEvent>& outEvents) {
    ByteReader r(data, size);
    std::uint8_t type = 0;
    std::uint16_t count = 0;
    if (!r.read(type) || type != static_cast<std::uint8_t>(PacketType::SimEvents) || !r.read(count) || count > 256) {
        return false;
    }
    outEvents.resize(count);
    for (auto& ev : outEvents) {
        std::uint8_t et = 0, flag = 0;
        if (!r.read(et) || !r.readVec3(ev.start) || !r.readVec3(ev.end) ||
            !r.read(ev.radius) || !r.readColor(ev.color) || !r.read(ev.actorId) ||
            !r.read(flag) || !r.readString(ev.text, 128)) {
            return false;
        }
        ev.type = static_cast<SimEventType>(et);
        ev.flag = (flag != 0);
    }
    return true;
}

} // namespace game::net

