#include "map/MapData.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace game {

namespace fs = std::filesystem;
using json = nlohmann::json;
using namespace phys3d;

namespace {

json vec3ToJson(const Vec3& v) {
    return json::array({v.x, v.y, v.z});
}

Vec3 jsonToVec3(const json& j, const Vec3& fallback = Vec3::zero()) {
    if (!j.is_array() || j.size() < 3) return fallback;
    return Vec3{j[0].get<float>(), j[1].get<float>(), j[2].get<float>()};
}

json colorToJson(const MapColor& c) {
    return json::array({c.r, c.g, c.b, c.a});
}

MapColor jsonToColor(const json& j, const MapColor& fallback = {}) {
    if (!j.is_array() || j.size() < 4) return fallback;
    return MapColor{j[0].get<float>(), j[1].get<float>(), j[2].get<float>(), j[3].get<float>()};
}

std::string shapeToString(ShapeType t) {
    switch (t) {
        case ShapeType::Sphere:  return "sphere";
        case ShapeType::Box:     return "box";
        case ShapeType::Capsule: return "capsule";
        case ShapeType::Plane:   return "plane";
    }
    return "box";
}

ShapeType stringToShape(const std::string& s) {
    if (s == "sphere")  return ShapeType::Sphere;
    if (s == "capsule") return ShapeType::Capsule;
    if (s == "plane")   return ShapeType::Plane;
    return ShapeType::Box;
}

std::string bodyTypeToString(BodyType t) {
    switch (t) {
        case BodyType::Static:    return "static";
        case BodyType::Dynamic:   return "dynamic";
        case BodyType::Kinematic: return "kinematic";
    }
    return "static";
}

BodyType stringToBodyType(const std::string& s) {
    if (s == "dynamic")   return BodyType::Dynamic;
    if (s == "kinematic") return BodyType::Kinematic;
    return BodyType::Static;
}

std::string gravityModeToString(GravityZoneMode m) {
    switch (m) {
        case GravityZoneMode::Directional: return "directional";
        case GravityZoneMode::Scale:       return "scale";
        case GravityZoneMode::Radial:      return "radial";
    }
    return "directional";
}

GravityZoneMode stringToGravityMode(const std::string& s) {
    if (s == "scale")  return GravityZoneMode::Scale;
    if (s == "radial") return GravityZoneMode::Radial;
    return GravityZoneMode::Directional;
}

std::string utilityTypeToString(UtilityZoneType t) {
    switch (t) {
        case UtilityZoneType::JumpPad: return "jump_pad";
        case UtilityZoneType::Hazard:  return "hazard";
        case UtilityZoneType::Heal:    return "heal";
        case UtilityZoneType::Goal:    return "goal";
    }
    return "jump_pad";
}

UtilityZoneType stringToUtilityType(const std::string& s) {
    if (s == "hazard") return UtilityZoneType::Hazard;
    if (s == "heal")   return UtilityZoneType::Heal;
    if (s == "goal")   return UtilityZoneType::Goal;
    return UtilityZoneType::JumpPad;
}

} // namespace

std::string MapSerializer::toJsonString(const MapData& map, int indent) {
    json root;
    root["version"] = map.version;
    root["name"] = map.name;
    root["defaultGravity"] = vec3ToJson(map.defaultGravity);
    root["hasGroundPlane"] = map.hasGroundPlane;
    root["groundY"] = map.groundY;
    root["groundColor"] = colorToJson(map.groundColor);

    json spawns = json::array();
    for (const auto& sp : map.spawnPoints) {
        spawns.push_back({
            {"name", sp.name},
            {"position", vec3ToJson(sp.position)},
            {"yawDeg", sp.yawDeg},
            {"gravityDir", vec3ToJson(sp.gravityDir)},
            {"team", sp.team}
        });
    }
    root["spawnPoints"] = std::move(spawns);

    json blocks = json::array();
    for (const auto& b : map.blocks) {
        json jb{
            {"name", b.name},
            {"shape", shapeToString(b.shape)},
            {"bodyType", bodyTypeToString(b.bodyType)},
            {"position", vec3ToJson(b.position)},
            {"rotationDeg", vec3ToJson(b.rotationDeg)},
            {"halfExtents", vec3ToJson(b.halfExtents)},
            {"radius", b.radius},
            {"halfHeight", b.halfHeight},
            {"mass", b.mass},
            {"material", {
                {"restitution", b.material.restitution},
                {"staticFriction", b.material.staticFriction},
                {"dynamicFriction", b.material.dynamicFriction}
            }},
            {"color", colorToJson(b.color)},
            {"isTarget", b.isTarget},
            {"isExplosive", b.isExplosive},
            {"isDestructible", b.isDestructible},
            {"blockHealth", b.blockHealth}
        };
        if (b.bodyType == BodyType::Kinematic) {
            jb["kinematicVelAmp"] = vec3ToJson(b.kinematicVelAmp);
            jb["kinematicVelFreq"] = vec3ToJson(b.kinematicVelFreq);
        }
        blocks.push_back(std::move(jb));
    }
    root["blocks"] = std::move(blocks);

    json gzones = json::array();
    for (const auto& z : map.gravityZones) {
        gzones.push_back({
            {"name", z.name},
            {"isSphere", z.isSphere},
            {"position", vec3ToJson(z.position)},
            {"rotationDeg", vec3ToJson(z.rotationDeg)},
            {"halfExtents", vec3ToJson(z.halfExtents)},
            {"radius", z.radius},
            {"mode", gravityModeToString(z.mode)},
            {"gravity", vec3ToJson(z.gravity)},
            {"scale", z.scale},
            {"radialStrength", z.radialStrength},
            {"priority", z.priority},
            {"color", colorToJson(z.color)}
        });
    }
    root["gravityZones"] = std::move(gzones);

    json uzones = json::array();
    for (const auto& u : map.utilityZones) {
        uzones.push_back({
            {"name", u.name},
            {"type", utilityTypeToString(u.type)},
            {"position", vec3ToJson(u.position)},
            {"halfExtents", vec3ToJson(u.halfExtents)},
            {"impulse", vec3ToJson(u.impulse)},
            {"rate", u.rate},
            {"color", colorToJson(u.color)}
        });
    }
    root["utilityZones"] = std::move(uzones);

    json tps = json::array();
    for (const auto& tp : map.teleporters) {
        tps.push_back({
            {"name", tp.name},
            {"id", tp.id},
            {"targetId", tp.targetId},
            {"position", vec3ToJson(tp.position)},
            {"rotationDeg", vec3ToJson(tp.rotationDeg)},
            {"radius", tp.radius},
            {"exitBoost", tp.exitBoost},
            {"minExitSpeed", tp.minExitSpeed},
            {"color", colorToJson(tp.color)}
        });
    }
    root["teleporters"] = std::move(tps);

    json pus = json::array();
    for (const auto& pu : map.powerups) {
        const char* tStr = (pu.type == PowerupType::Heal) ? "heal"
                         : (pu.type == PowerupType::SpeedBoost) ? "speed"
                         : (pu.type == PowerupType::MaxStamina) ? "stamina"
                         : "random";
        pus.push_back({
            {"name", pu.name},
            {"position", vec3ToJson(pu.position)},
            {"type", tStr},
            {"respawnTime", pu.respawnTime}
        });
    }
    root["powerups"] = std::move(pus);

    return root.dump(indent);
}

bool MapSerializer::fromJsonString(const std::string& jsonStr, MapData& outMap, std::string* outError) {
    try {
        const json root = json::parse(jsonStr);
        MapData map{};

        map.version = root.value("version", 1);
        map.name = root.value("name", std::string("Arene"));
        if (root.contains("defaultGravity")) {
            map.defaultGravity = jsonToVec3(root["defaultGravity"], {0.0f, -9.81f, 0.0f});
        }
        map.hasGroundPlane = root.value("hasGroundPlane", true);
        map.groundY = root.value("groundY", 0.0f);
        if (root.contains("groundColor")) {
            map.groundColor = jsonToColor(root["groundColor"], map.groundColor);
        }

        if (root.contains("spawnPoints") && root["spawnPoints"].is_array()) {
            for (const auto& jsp : root["spawnPoints"]) {
                MapSpawnPoint sp;
                sp.name = jsp.value("name", std::string("Spawn"));
                sp.position = jsonToVec3(jsp.value("position", json::array()), {0.0f, 1.8f, 10.0f});
                sp.yawDeg = jsp.value("yawDeg", 0.0f);
                sp.gravityDir = jsonToVec3(jsp.value("gravityDir", json::array()), {0.0f, -1.0f, 0.0f});
                sp.team = jsp.value("team", 0);
                map.spawnPoints.push_back(std::move(sp));
            }
        }

        if (root.contains("blocks") && root["blocks"].is_array()) {
            for (const auto& jb : root["blocks"]) {
                MapBlock b;
                b.name = jb.value("name", std::string("Block"));
                b.shape = stringToShape(jb.value("shape", std::string("box")));
                b.bodyType = stringToBodyType(jb.value("bodyType", std::string("static")));
                b.position = jsonToVec3(jb.value("position", json::array()));
                b.rotationDeg = jsonToVec3(jb.value("rotationDeg", json::array()));
                b.halfExtents = jsonToVec3(jb.value("halfExtents", json::array()), {1.0f, 1.0f, 1.0f});
                b.radius = jb.value("radius", 0.5f);
                b.halfHeight = jb.value("halfHeight", 0.6f);
                b.mass = jb.value("mass", 2.0f);
                if (jb.contains("material") && jb["material"].is_object()) {
                    const auto& jm = jb["material"];
                    b.material.restitution = jm.value("restitution", 0.25f);
                    b.material.staticFriction = jm.value("staticFriction", 0.65f);
                    b.material.dynamicFriction = jm.value("dynamicFriction", 0.45f);
                }
                if (jb.contains("color")) {
                    b.color = jsonToColor(jb["color"], b.color);
                }
                b.isTarget = jb.value("isTarget", false);
                b.isExplosive = jb.value("isExplosive", false);
                b.isDestructible = jb.value("isDestructible", false);
                b.blockHealth = jb.value("blockHealth", 55.0f);
                if (jb.contains("kinematicVelAmp")) {
                    b.kinematicVelAmp = jsonToVec3(jb["kinematicVelAmp"]);
                }
                if (jb.contains("kinematicVelFreq")) {
                    b.kinematicVelFreq = jsonToVec3(jb["kinematicVelFreq"]);
                }
                map.blocks.push_back(std::move(b));
            }
        }

        if (root.contains("gravityZones") && root["gravityZones"].is_array()) {
            for (const auto& jz : root["gravityZones"]) {
                MapGravityZone z;
                z.name = jz.value("name", std::string("GravityZone"));
                z.isSphere = jz.value("isSphere", false);
                z.position = jsonToVec3(jz.value("position", json::array()));
                z.rotationDeg = jsonToVec3(jz.value("rotationDeg", json::array()));
                z.halfExtents = jsonToVec3(jz.value("halfExtents", json::array()), {4.0f, 4.0f, 4.0f});
                z.radius = jz.value("radius", 5.0f);
                z.mode = stringToGravityMode(jz.value("mode", std::string("directional")));
                z.gravity = jsonToVec3(jz.value("gravity", json::array()), {0.0f, 9.81f, 0.0f});
                z.scale = jz.value("scale", 0.3f);
                z.radialStrength = jz.value("radialStrength", 18.0f);
                z.priority = jz.value("priority", 10);
                if (jz.contains("color")) {
                    z.color = jsonToColor(jz["color"], z.color);
                }
                map.gravityZones.push_back(std::move(z));
            }
        }

        if (root.contains("utilityZones") && root["utilityZones"].is_array()) {
            for (const auto& ju : root["utilityZones"]) {
                MapUtilityZone u;
                u.name = ju.value("name", std::string("UtilityZone"));
                u.type = stringToUtilityType(ju.value("type", std::string("jump_pad")));
                u.position = jsonToVec3(ju.value("position", json::array()));
                u.halfExtents = jsonToVec3(ju.value("halfExtents", json::array()), {1.6f, 0.25f, 1.6f});
                u.impulse = jsonToVec3(ju.value("impulse", json::array()), {0.0f, 14.5f, 0.0f});
                u.rate = ju.value("rate", 30.0f);
                if (ju.contains("color")) {
                    u.color = jsonToColor(ju["color"], u.color);
                }
                map.utilityZones.push_back(std::move(u));
            }
        }

        if (root.contains("teleporters") && root["teleporters"].is_array()) {
            for (const auto& jt : root["teleporters"]) {
                MapTeleporter tp;
                tp.name = jt.value("name", std::string("Portail"));
                tp.id = jt.value("id", 1u);
                tp.targetId = jt.value("targetId", 2u);
                tp.position = jsonToVec3(jt.value("position", json::array()), {0.0f, 1.8f, 0.0f});
                tp.rotationDeg = jsonToVec3(jt.value("rotationDeg", json::array()));
                tp.radius = jt.value("radius", 1.45f);
                tp.exitBoost = jt.value("exitBoost", 1.08f);
                tp.minExitSpeed = jt.value("minExitSpeed", 9.0f);
                if (jt.contains("color")) {
                    tp.color = jsonToColor(jt["color"], tp.color);
                }
                map.teleporters.push_back(std::move(tp));
            }
        }

        if (root.contains("powerups") && root["powerups"].is_array()) {
            for (const auto& jp : root["powerups"]) {
                MapPowerupSpawner pu;
                pu.name = jp.value("name", std::string("Bonus"));
                pu.position = jsonToVec3(jp.value("position", json::array()), {0.0f, 1.4f, 0.0f});
                const std::string tStr = jp.value("type", std::string("random"));
                if (tStr == "heal") pu.type = PowerupType::Heal;
                else if (tStr == "speed") pu.type = PowerupType::SpeedBoost;
                else if (tStr == "stamina") pu.type = PowerupType::MaxStamina;
                else pu.type = PowerupType::Random;
                pu.respawnTime = jp.value("respawnTime", 14.0f);
                map.powerups.push_back(std::move(pu));
            }
        }

        if (map.spawnPoints.empty()) {
            map.spawnPoints.push_back(MapSpawnPoint{"Spawn_0", {0.0f, 1.8f, 10.0f}, 0.0f, {0.0f, -1.0f, 0.0f}, 0});
        }

        outMap = std::move(map);
        return true;
    } catch (const std::exception& ex) {
        if (outError) *outError = ex.what();
        return false;
    }
}

bool MapSerializer::saveToFile(const MapData& map, const std::string& path, std::string* outError) {
    try {
        const fs::path p(path);
        if (p.has_parent_path()) {
            fs::create_directories(p.parent_path());
        }
        std::ofstream ofs(p);
        if (!ofs) {
            if (outError) *outError = "Impossible d'ouvrir en ecriture : " + path;
            return false;
        }
        ofs << toJsonString(map, 2) << "\n";
        return true;
    } catch (const std::exception& ex) {
        if (outError) *outError = ex.what();
        return false;
    }
}

bool MapSerializer::loadFromFile(const std::string& path, MapData& outMap, std::string* outError) {
    try {
        std::ifstream ifs(path);
        if (!ifs) {
            if (outError) *outError = "Fichier introuvable : " + path;
            return false;
        }
        std::ostringstream ss;
        ss << ifs.rdbuf();
        return fromJsonString(ss.str(), outMap, outError);
    } catch (const std::exception& ex) {
        if (outError) *outError = ex.what();
        return false;
    }
}

std::vector<std::string> MapSerializer::listMapFiles(const std::string& directory) {
    std::vector<std::string> files;
    std::error_code ec;
    if (!fs::exists(directory, ec)) {
        return files;
    }
    for (const auto& entry : fs::directory_iterator(directory, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".json") {
            files.push_back(entry.path().string());
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

MapData MapSerializer::createEmptyArena(const std::string& name) {
    MapData map;
    map.name = name;
    map.defaultGravity = {0.0f, -9.81f, 0.0f};
    map.hasGroundPlane = true;
    map.groundY = 0.0f;
    map.groundColor = {0.42f, 0.48f, 0.52f, 1.0f};

    map.spawnPoints.push_back({"Spawn_1", {0.0f, 1.8f, 10.0f}, 0.0f, {0.0f, -1.0f, 0.0f}, 0});
    map.spawnPoints.push_back({"Spawn_2", {0.0f, 1.8f, -10.0f}, 180.0f, {0.0f, -1.0f, 0.0f}, 1});

    const float halfSize = 20.0f;
    const float h = 16.0f;
    const float hh = h * 0.5f;
    const float t = 0.6f;

    auto addWall = [&](const std::string& n, Vec3 pos, Vec3 ext, MapColor col) {
        MapBlock b;
        b.name = n;
        b.shape = ShapeType::Box;
        b.bodyType = BodyType::Static;
        b.position = pos;
        b.halfExtents = ext;
        b.color = col;
        map.blocks.push_back(std::move(b));
    };

    const MapColor w1{0.34f, 0.39f, 0.46f, 1.0f};
    const MapColor w2{0.30f, 0.36f, 0.44f, 1.0f};
    const MapColor ceil{0.40f, 0.46f, 0.54f, 1.0f};

    addWall("Mur_Nord",  {0.0f, hh, -halfSize}, {halfSize + t, hh, t}, w1);
    addWall("Mur_Sud",   {0.0f, hh,  halfSize}, {halfSize + t, hh, t}, w1);
    addWall("Mur_Ouest", {-halfSize, hh, 0.0f}, {t, hh, halfSize}, w2);
    addWall("Mur_Est",   { halfSize, hh, 0.0f}, {t, hh, halfSize}, w2);
    addWall("Plafond",   {0.0f, h + t, 0.0f},   {halfSize + t, t, halfSize + t}, ceil);

    return map;
}

MapData MapSerializer::createSandboxArena() {
    MapData map;
    map.name = "Sandbox Physique";
    map.defaultGravity = {0.0f, -9.81f, 0.0f};
    map.hasGroundPlane = true;
    map.groundY = 0.0f;
    map.groundColor = {0.42f, 0.48f, 0.52f, 1.0f};

    map.spawnPoints.push_back({"Spawn_Principal", {0.0f, 1.8f, 10.0f}, 0.0f, {0.0f, -1.0f, 0.0f}, 0});
    map.spawnPoints.push_back({"Spawn_Nord",      {0.0f, 1.8f, -12.0f}, 180.0f, {0.0f, -1.0f, 0.0f}, 1});

    const float halfSize = 24.0f;
    const float arenaH = 20.0f;
    const float wallHH = arenaH * 0.5f;
    const float wallT = 0.6f;

    auto addStatic = [&](const std::string& n, Vec3 pos, Vec3 ext, Vec3 rotDeg, MapColor col) {
        MapBlock b;
        b.name = n;
        b.shape = ShapeType::Box;
        b.bodyType = BodyType::Static;
        b.position = pos;
        b.rotationDeg = rotDeg;
        b.halfExtents = ext;
        b.material = Material{0.3f, 0.65f, 0.45f};
        b.color = col;
        map.blocks.push_back(std::move(b));
    };

    const MapColor wallCol{0.34f, 0.39f, 0.46f, 1.0f};
    const MapColor wallAcc{0.30f, 0.36f, 0.44f, 1.0f};
    const MapColor ceilCol{0.40f, 0.46f, 0.54f, 1.0f};

    addStatic("Mur_Nord",  {0.0f, wallHH, -halfSize}, {halfSize + wallT, wallHH, wallT}, Vec3::zero(), wallCol);
    addStatic("Mur_Sud",   {0.0f, wallHH,  halfSize}, {halfSize + wallT, wallHH, wallT}, Vec3::zero(), wallCol);
    addStatic("Mur_Ouest", {-halfSize, wallHH, 0.0f}, {wallT, wallHH, halfSize}, Vec3::zero(), wallAcc);
    addStatic("Mur_Est",   { halfSize, wallHH, 0.0f}, {wallT, wallHH, halfSize}, Vec3::zero(), wallAcc);
    addStatic("Plafond",   {0.0f, arenaH + wallT, 0.0f}, {halfSize + wallT, wallT, halfSize + wallT}, Vec3::zero(), ceilCol);

    addStatic("Corniche_Plafond", {0.0f, arenaH - 0.8f, -4.0f}, {5.0f, 0.8f, 3.0f}, Vec3::zero(), {0.48f, 0.52f, 0.60f, 1.0f});
    addStatic("Corniche_MurOuest", {-halfSize + 1.0f, 9.0f, -4.0f}, {1.0f, 0.6f, 5.0f}, Vec3::zero(), {0.52f, 0.42f, 0.68f, 1.0f});
    addStatic("Rampe", {10.0f, 1.6f, -3.0f}, {2.6f, 0.25f, 5.5f}, {-18.33f, 0.0f, 0.0f}, {0.48f, 0.54f, 0.62f, 1.0f});

    // Pyramid + Target #1
    const float boxHalf = 0.55f;
    const float boxSize = boxHalf * 2.0f;
    const MapColor palette[4] = {
        {0.86f, 0.36f, 0.25f, 1.0f},
        {0.92f, 0.54f, 0.24f, 1.0f},
        {0.94f, 0.72f, 0.26f, 1.0f},
        {0.88f, 0.42f, 0.34f, 1.0f}
    };
    int boxIdx = 1;
    for (int row = 0; row < 4; ++row) {
        const int count = 4 - row;
        const float y = boxHalf + static_cast<float>(row) * (boxSize + 0.01f);
        const float startX = -0.5f * static_cast<float>(count - 1) * (boxSize + 0.08f);
        for (int i = 0; i < count; ++i) {
            MapBlock b;
            b.name = "Pyramide_" + std::to_string(boxIdx++);
            b.shape = ShapeType::Box;
            b.bodyType = BodyType::Dynamic;
            b.position = {startX + static_cast<float>(i) * (boxSize + 0.08f), y, -5.0f};
            b.halfExtents = {boxHalf, boxHalf, boxHalf};
            b.mass = 2.0f;
            b.material = Material{0.15f, 0.75f, 0.55f};
            b.color = palette[row % 4];
            map.blocks.push_back(std::move(b));
        }
    }

    auto addTargetSphere = [&](const std::string& n, Vec3 pos, float r) {
        MapBlock t;
        t.name = n;
        t.shape = ShapeType::Sphere;
        t.bodyType = BodyType::Dynamic;
        t.position = pos;
        t.radius = r;
        t.mass = 1.4f;
        t.material = Material{0.68f, 0.45f, 0.35f};
        t.color = {1.0f, 0.84f, 0.12f, 1.0f};
        t.isTarget = true;
        map.blocks.push_back(std::move(t));
    };
    auto addTargetBox = [&](const std::string& n, Vec3 pos, float h) {
        MapBlock t;
        t.name = n;
        t.shape = ShapeType::Box;
        t.bodyType = BodyType::Dynamic;
        t.position = pos;
        t.halfExtents = {h, h, h};
        t.mass = 1.5f;
        t.material = Material{0.35f, 0.65f, 0.5f};
        t.color = {1.0f, 0.84f, 0.12f, 1.0f};
        t.isTarget = true;
        map.blocks.push_back(std::move(t));
    };

    addTargetSphere("Cible_1", {0.0f, 4.0f * (boxSize + 0.01f) + 0.5f, -5.0f}, 0.48f);

    // Dominoes + Target #2
    for (int i = 0; i < 8; ++i) {
        MapBlock d;
        d.name = "Domino_" + std::to_string(i + 1);
        d.shape = ShapeType::Box;
        d.bodyType = BodyType::Dynamic;
        d.position = {-9.5f, 1.2f, 2.0f - static_cast<float>(i) * 1.45f};
        d.halfExtents = {0.65f, 1.2f, 0.16f};
        d.mass = 1.8f;
        d.material = Material{0.2f, 0.65f, 0.45f};
        const float blend = static_cast<float>(i) / 7.0f;
        d.color = {0.22f + 0.4f * blend, 0.58f, 0.85f - 0.3f * blend, 1.0f};
        map.blocks.push_back(std::move(d));
    }
    addTargetSphere("Cible_2", {-9.5f, 0.55f, -10.0f}, 0.5f);

    // Ramp spheres + Target #3
    const MapColor ballCols[3] = {
        {0.24f, 0.80f, 0.52f, 1.0f},
        {0.78f, 0.35f, 0.82f, 1.0f},
        {0.22f, 0.72f, 0.90f, 1.0f}
    };
    for (int i = 0; i < 3; ++i) {
        MapBlock s;
        s.name = "Bille_Rampe_" + std::to_string(i + 1);
        s.shape = ShapeType::Sphere;
        s.bodyType = BodyType::Dynamic;
        s.position = {8.8f + static_cast<float>(i) * 1.2f, 4.4f + static_cast<float>(i) * 0.4f, 0.5f};
        s.radius = 0.45f;
        s.mass = 1.5f;
        s.material = Material{0.72f, 0.5f, 0.35f};
        s.color = ballCols[i];
        map.blocks.push_back(std::move(s));
    }
    addTargetBox("Cible_3", {10.0f, 0.55f, -10.5f}, 0.48f);

    // Capsule bowling pins
    int pinIdx = 0;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col <= row; ++col) {
            MapBlock pin;
            pin.name = "Quille_" + std::to_string(pinIdx + 1);
            pin.shape = ShapeType::Capsule;
            pin.bodyType = BodyType::Dynamic;
            pin.position = {
                5.5f + (static_cast<float>(col) - 0.5f * static_cast<float>(row)) * 1.15f,
                1.02f,
                -11.0f - static_cast<float>(row) * 1.15f
            };
            pin.radius = 0.32f;
            pin.halfHeight = 0.65f;
            pin.mass = 1.2f;
            pin.material = Material{0.35f, 0.6f, 0.4f};
            pin.color = (pinIdx % 2 == 0) ? MapColor{0.95f, 0.95f, 0.95f, 1.0f} : MapColor{0.92f, 0.25f, 0.30f, 1.0f};
            map.blocks.push_back(std::move(pin));
            ++pinIdx;
        }
    }

    // Kinematic platform + Target #4 + Target #5
    {
        MapBlock plat;
        plat.name = "Plateforme_Mobile";
        plat.shape = ShapeType::Box;
        plat.bodyType = BodyType::Kinematic;
        plat.position = {-4.0f, 1.4f, -13.0f};
        plat.halfExtents = {2.4f, 0.3f, 2.0f};
        plat.material = Material{0.1f, 0.9f, 0.8f};
        plat.color = {0.35f, 0.45f, 0.88f, 1.0f};
        plat.kinematicVelAmp = {3.8f, 0.65f, 0.0f};
        plat.kinematicVelFreq = {0.9f, 1.4f, 0.0f};
        map.blocks.push_back(std::move(plat));
    }
    addTargetBox("Cible_4", {-4.0f, 2.25f, -13.0f}, 0.45f);
    addTargetSphere("Cible_5", {2.5f, 0.55f, 2.0f}, 0.48f);

    // Utility Zones
    map.utilityZones.push_back({"Tremplin", UtilityZoneType::JumpPad, {-3.5f, 0.25f, 4.5f}, {1.6f, 0.25f, 1.6f}, {0.0f, 14.5f, 0.0f}, 0.0f, {1.0f, 0.52f, 0.10f, 0.55f}});
    map.utilityZones.push_back({"Zone_Objectif", UtilityZoneType::Goal, {0.0f, 1.2f, -18.5f}, {3.8f, 1.2f, 2.8f}, Vec3::zero(), 0.0f, {0.15f, 0.92f, 0.45f, 0.34f}});
    map.utilityZones.push_back({"Zone_Danger", UtilityZoneType::Hazard, {-6.5f, 0.22f, 8.5f}, {1.6f, 0.22f, 1.6f}, Vec3::zero(), 28.0f, {0.95f, 0.14f, 0.12f, 0.52f}});
    map.utilityZones.push_back({"Zone_Soin", UtilityZoneType::Heal, {6.5f, 0.22f, 8.5f}, {1.6f, 0.22f, 1.6f}, Vec3::zero(), 35.0f, {0.12f, 0.88f, 0.86f, 0.48f}});

    // Gravity Zones
    {
        MapGravityZone gz;
        gz.name = "Zone_Mur_Ouest";
        gz.isSphere = false;
        gz.position = {-19.5f, 6.5f, -4.0f};
        gz.halfExtents = {4.5f, 6.5f, 8.5f};
        gz.mode = GravityZoneMode::Directional;
        gz.gravity = {-9.81f, 0.0f, 0.0f};
        gz.priority = 10;
        gz.color = {0.62f, 0.24f, 0.95f, 0.18f};
        map.gravityZones.push_back(std::move(gz));
    }
    {
        MapGravityZone gz;
        gz.name = "Colonne_Ascendante";
        gz.isSphere = false;
        gz.position = {17.0f, 10.0f, -6.0f};
        gz.halfExtents = {3.5f, 9.8f, 3.5f};
        gz.mode = GravityZoneMode::Directional;
        gz.gravity = {0.0f, 6.5f, 0.0f};
        gz.priority = 10;
        gz.color = {0.20f, 0.62f, 1.0f, 0.16f};
        map.gravityZones.push_back(std::move(gz));
    }

    return map;
}

MapData MapSerializer::createGravityCubeArena() {
    MapData map;
    map.name = "Gravity Cube Arena";
    map.defaultGravity = {0.0f, -9.81f, 0.0f};
    map.hasGroundPlane = true;
    map.groundY = 0.0f;
    map.groundColor = {0.32f, 0.36f, 0.44f, 1.0f};

    // 4 multi-orientation arena spawns (floor, ceiling, west wall, east wall!)
    map.spawnPoints.push_back({"Spawn_Sol_Sud",    {0.0f, 1.8f, 14.0f},  0.0f,   {0.0f, -1.0f, 0.0f}, 0});
    map.spawnPoints.push_back({"Spawn_Sol_Nord",   {0.0f, 1.8f, -14.0f}, 180.0f, {0.0f, -1.0f, 0.0f}, 1});
    map.spawnPoints.push_back({"Spawn_Plafond",    {0.0f, 20.0f, 0.0f},  0.0f,   {0.0f,  1.0f, 0.0f}, 1});
    map.spawnPoints.push_back({"Spawn_Mur_Ouest",  {-15.5f, 11.0f, 0.0f}, 90.0f, {-1.0f, 0.0f, 0.0f}, 0});

    const float halfS = 18.0f;
    const float h = 22.0f;
    const float hh = h * 0.5f;
    const float t = 0.6f;

    auto addStatic = [&](const std::string& n, Vec3 pos, Vec3 ext, Vec3 rotDeg, MapColor col) {
        MapBlock b;
        b.name = n;
        b.shape = ShapeType::Box;
        b.bodyType = BodyType::Static;
        b.position = pos;
        b.rotationDeg = rotDeg;
        b.halfExtents = ext;
        b.color = col;
        map.blocks.push_back(std::move(b));
    };

    // Enclosed 36x22x36 arena shell
    addStatic("Mur_Nord",  {0.0f, hh, -halfS}, {halfS + t, hh, t}, Vec3::zero(), {0.26f, 0.30f, 0.38f, 1.0f});
    addStatic("Mur_Sud",   {0.0f, hh,  halfS}, {halfS + t, hh, t}, Vec3::zero(), {0.26f, 0.30f, 0.38f, 1.0f});
    addStatic("Mur_Ouest", {-halfS, hh, 0.0f}, {t, hh, halfS}, Vec3::zero(), {0.30f, 0.26f, 0.42f, 1.0f});
    addStatic("Mur_Est",   { halfS, hh, 0.0f}, {t, hh, halfS}, Vec3::zero(), {0.22f, 0.34f, 0.42f, 1.0f});
    addStatic("Plafond",   {0.0f, h + t, 0.0f}, {halfS + t, t, halfS + t}, Vec3::zero(), {0.34f, 0.38f, 0.48f, 1.0f});

    // Symmetric tactical arena cover & elevated bridges (floor & ceiling!)
    addStatic("Pilier_NW", {-7.0f, hh, -7.0f}, {1.2f, hh, 1.2f}, Vec3::zero(), {0.42f, 0.46f, 0.54f, 1.0f});
    addStatic("Pilier_NE", { 7.0f, hh, -7.0f}, {1.2f, hh, 1.2f}, Vec3::zero(), {0.42f, 0.46f, 0.54f, 1.0f});
    addStatic("Pilier_SW", {-7.0f, hh,  7.0f}, {1.2f, hh, 1.2f}, Vec3::zero(), {0.42f, 0.46f, 0.54f, 1.0f});
    addStatic("Pilier_SE", { 7.0f, hh,  7.0f}, {1.2f, hh, 1.2f}, Vec3::zero(), {0.42f, 0.46f, 0.54f, 1.0f});

    addStatic("Pont_Bas",    {0.0f, 4.5f, 0.0f},  {6.0f, 0.4f, 2.2f}, Vec3::zero(), {0.50f, 0.55f, 0.64f, 1.0f});
    addStatic("Pont_Haut",   {0.0f, 17.5f, 0.0f}, {2.2f, 0.4f, 6.0f}, Vec3::zero(), {0.50f, 0.55f, 0.64f, 1.0f});
    addStatic("Cover_Sud",   {0.0f, 1.2f, 9.5f},  {3.2f, 1.2f, 0.6f}, Vec3::zero(), {0.55f, 0.45f, 0.35f, 1.0f});
    addStatic("Cover_Nord",  {0.0f, 1.2f, -9.5f}, {3.2f, 1.2f, 0.6f}, Vec3::zero(), {0.55f, 0.45f, 0.35f, 1.0f});

    // Destructible cover walls & elevated bridge panels (shoot them out to drop opponents!)
    auto addDestructible = [&](const std::string& n, Vec3 pos, Vec3 ext) {
        MapBlock d;
        d.name = n;
        d.shape = ShapeType::Box;
        d.bodyType = BodyType::Static;
        d.position = pos;
        d.halfExtents = ext;
        d.color = {0.72f, 0.56f, 0.36f, 1.0f};
        d.isDestructible = true;
        d.blockHealth = 48.0f;
        map.blocks.push_back(std::move(d));
    };
    addDestructible("Passerelle_Destr_W", {-4.5f, 4.5f, 4.5f}, {2.2f, 0.35f, 2.2f});
    addDestructible("Passerelle_Destr_E", { 4.5f, 4.5f, -4.5f}, {2.2f, 0.35f, 2.2f});
    addDestructible("Mur_Destr_Centre_W", {-3.5f, 1.6f, 0.0f}, {0.4f, 1.6f, 2.5f});
    addDestructible("Mur_Destr_Centre_E", { 3.5f, 1.6f, 0.0f}, {0.4f, 1.6f, 2.5f});

    // Explosive Red Barrels (chain-reaction physics traps!)
    const Vec3 barrelPositions[4] = {
        {-5.0f, 1.0f, 5.0f}, {5.0f, 1.0f, -5.0f},
        { 5.0f, 1.0f, 5.0f}, {-5.0f, 1.0f, -5.0f}
    };
    for (int i = 0; i < 4; ++i) {
        MapBlock bar;
        bar.name = "Bidon_Explosif_" + std::to_string(i + 1);
        bar.shape = ShapeType::Capsule;
        bar.bodyType = BodyType::Dynamic;
        bar.position = barrelPositions[i];
        bar.radius = 0.38f;
        bar.halfHeight = 0.52f;
        bar.mass = 3.0f;
        bar.color = {0.92f, 0.16f, 0.14f, 1.0f};
        bar.isExplosive = true;
        bar.blockHealth = 20.0f;
        map.blocks.push_back(std::move(bar));
    }

    // Heavy Metallic Crush Spheres (lethal when someone inverts gravity!)
    for (int i = 0; i < 3; ++i) {
        MapBlock sp;
        sp.name = "Sphere_Acier_" + std::to_string(i + 1);
        sp.shape = ShapeType::Sphere;
        sp.bodyType = BodyType::Dynamic;
        sp.position = {-4.0f + static_cast<float>(i) * 4.0f, 1.2f, -12.0f};
        sp.radius = 0.75f;
        sp.mass = 16.0f;
        sp.material = Material{0.45f, 0.5f, 0.35f};
        sp.color = {0.26f, 0.30f, 0.36f, 1.0f};
        map.blocks.push_back(std::move(sp));
    }

    // Dynamic physics crates floating near center
    for (int i = 0; i < 6; ++i) {
        const float angle = static_cast<float>(i) * (2.0f * PI / 6.0f);
        MapBlock c;
        c.name = "Caisse_Lourde_" + std::to_string(i + 1);
        c.shape = ShapeType::Box;
        c.bodyType = BodyType::Dynamic;
        c.position = {std::cos(angle) * 4.5f, 11.0f, std::sin(angle) * 4.5f};
        c.halfExtents = {0.65f, 0.65f, 0.65f};
        c.mass = 10.0f;
        c.color = {0.92f, 0.62f, 0.22f, 1.0f};
        map.blocks.push_back(std::move(c));
    }

    // Central Low-G / Zero-G Core
    {
        MapGravityZone core;
        core.name = "Coeur_Faible_Gravite";
        core.isSphere = true;
        core.position = {0.0f, 11.0f, 0.0f};
        core.radius = 6.5f;
        core.mode = GravityZoneMode::Scale;
        core.scale = 0.15f;
        core.priority = 15;
        core.color = {0.20f, 0.85f, 0.95f, 0.16f};
        map.gravityZones.push_back(std::move(core));
    }
    // West wall gravity strip
    {
        MapGravityZone w;
        w.name = "Piste_Mur_Ouest";
        w.isSphere = false;
        w.position = {-14.5f, 11.0f, 0.0f};
        w.halfExtents = {3.5f, 9.5f, 13.0f};
        w.mode = GravityZoneMode::Directional;
        w.gravity = {-9.81f, 0.0f, 0.0f};
        w.priority = 10;
        w.color = {0.65f, 0.25f, 0.95f, 0.16f};
        map.gravityZones.push_back(std::move(w));
    }
    // East wall gravity strip
    {
        MapGravityZone e;
        e.name = "Piste_Mur_Est";
        e.isSphere = false;
        e.position = {14.5f, 11.0f, 0.0f};
        e.halfExtents = {3.5f, 9.5f, 13.0f};
        e.mode = GravityZoneMode::Directional;
        e.gravity = {9.81f, 0.0f, 0.0f};
        e.priority = 10;
        e.color = {0.20f, 0.60f, 0.98f, 0.16f};
        map.gravityZones.push_back(std::move(e));
    }

    // Utility Pads
    map.utilityZones.push_back({"Tremplin_Sud",  UtilityZoneType::JumpPad, {0.0f, 0.25f, 5.5f},  {1.6f, 0.25f, 1.6f}, {0.0f, 15.0f, 0.0f}, 0.0f, {1.0f, 0.52f, 0.10f, 0.55f}});
    map.utilityZones.push_back({"Tremplin_Nord", UtilityZoneType::JumpPad, {0.0f, 0.25f, -5.5f}, {1.6f, 0.25f, 1.6f}, {0.0f, 15.0f, 0.0f}, 0.0f, {1.0f, 0.52f, 0.10f, 0.55f}});
    map.utilityZones.push_back({"Soin_Ouest",    UtilityZoneType::Heal,    {-11.0f, 0.22f, 0.0f}, {1.5f, 0.22f, 1.5f}, Vec3::zero(), 35.0f, {0.12f, 0.88f, 0.86f, 0.48f}});
    map.utilityZones.push_back({"Soin_Est",      UtilityZoneType::Heal,    { 11.0f, 0.22f, 0.0f}, {1.5f, 0.22f, 1.5f}, Vec3::zero(), 35.0f, {0.12f, 0.88f, 0.86f, 0.48f}});

    // Bidirectional Momentum-Preserving Teleporters (Ground West <-> High Balcony East angled toward center!)
    map.teleporters.push_back({"Portail_Sol_Ouest", 1, 2, {-13.0f, 2.0f, -8.5f}, {  0.0f,  90.0f, 0.0f}, 1.45f, 1.12f, 11.0f, {0.15f, 0.85f, 1.0f, 0.90f}});
    map.teleporters.push_back({"Portail_Haut_Est",  2, 1, { 12.5f, 8.2f,  8.5f}, {-22.0f, -90.0f, 0.0f}, 1.45f, 1.12f, 11.0f, {1.00f, 0.52f, 0.14f, 0.90f}});

    // Server-managed Power-up Spawners
    map.powerups.push_back({"Bonus_Centre_Aleatoire", { 0.0f, 1.5f,  0.0f}, PowerupType::Random,     12.0f});
    map.powerups.push_back({"Bonus_Vitesse_Nord",     { 0.0f, 7.6f, -11.0f}, PowerupType::SpeedBoost, 16.0f});
    map.powerups.push_back({"Bonus_Stamina_Sud",      { 0.0f, 7.6f,  11.0f}, PowerupType::MaxStamina, 16.0f});

    return map;
}

MapData MapSerializer::createTitanArena() {
    MapData map;
    map.name = "Titan Skyport (Geante)";
    map.defaultGravity = {0.0f, -9.81f, 0.0f};
    map.hasGroundPlane = true;
    map.groundY = 0.0f;
    map.groundColor = {0.26f, 0.30f, 0.36f, 1.0f};

    // 8 distributed spawn points across ground bases & upper corner bastions
    map.spawnPoints.push_back({"Spawn_Sud",       {  0.0f,  1.8f,  38.0f},    0.0f, {0.0f, -1.0f, 0.0f}, 0});
    map.spawnPoints.push_back({"Spawn_Nord",      {  0.0f,  1.8f, -38.0f},  180.0f, {0.0f, -1.0f, 0.0f}, 1});
    map.spawnPoints.push_back({"Spawn_Ouest",     {-38.0f,  1.8f,   0.0f},  -90.0f, {0.0f, -1.0f, 0.0f}, 0});
    map.spawnPoints.push_back({"Spawn_Est",       { 38.0f,  1.8f,   0.0f},   90.0f, {0.0f, -1.0f, 0.0f}, 1});
    map.spawnPoints.push_back({"Spawn_BastionNW", {-30.0f, 14.0f, -30.0f}, -135.0f, {0.0f, -1.0f, 0.0f}, 0});
    map.spawnPoints.push_back({"Spawn_BastionNE", { 30.0f, 14.0f, -30.0f},  135.0f, {0.0f, -1.0f, 0.0f}, 1});
    map.spawnPoints.push_back({"Spawn_BastionSW", {-30.0f, 14.0f,  30.0f},  -45.0f, {0.0f, -1.0f, 0.0f}, 0});
    map.spawnPoints.push_back({"Spawn_BastionSE", { 30.0f, 14.0f,  30.0f},   45.0f, {0.0f, -1.0f, 0.0f}, 1});

    const float halfSize = 48.0f; // 96m x 96m footprint!
    const float height   = 48.0f; // 48m tall vertical playground!
    const float hh       = height * 0.5f;
    const float t        = 1.0f;

    auto addBox = [&](const std::string& n, Vec3 pos, Vec3 ext, Vec3 rotDeg, MapColor col,
                      bool destructible = false, float hp = 85.0f) {
        MapBlock b;
        b.name = n;
        b.shape = ShapeType::Box;
        b.bodyType = BodyType::Static;
        b.position = pos;
        b.rotationDeg = rotDeg;
        b.halfExtents = ext;
        b.material = Material{0.25f, 0.65f, 0.45f};
        b.color = col;
        b.isDestructible = destructible;
        b.blockHealth = hp;
        map.blocks.push_back(std::move(b));
    };

    const MapColor wallNS   {0.22f, 0.27f, 0.34f, 1.0f};
    const MapColor wallWest {0.29f, 0.23f, 0.39f, 1.0f};
    const MapColor wallEast {0.20f, 0.31f, 0.41f, 1.0f};
    const MapColor ceilCol  {0.28f, 0.33f, 0.40f, 1.0f};
    const MapColor steelCol {0.42f, 0.48f, 0.56f, 1.0f};
    const MapColor accentCol{0.24f, 0.54f, 0.72f, 1.0f};
    const MapColor goldBeam {0.72f, 0.58f, 0.24f, 1.0f};
    const MapColor bridgeCol{0.78f, 0.58f, 0.26f, 1.0f};

    // 1. Monumental Outer Enclosure (96 x 48 x 96 m)
    addBox("Enceinte_Nord",  {0.0f, hh, -halfSize}, {halfSize + t, hh, t}, Vec3::zero(), wallNS);
    addBox("Enceinte_Sud",   {0.0f, hh,  halfSize}, {halfSize + t, hh, t}, Vec3::zero(), wallNS);
    addBox("Enceinte_Ouest", {-halfSize, hh, 0.0f}, {t, hh, halfSize},     Vec3::zero(), wallWest);
    addBox("Enceinte_Est",   { halfSize, hh, 0.0f}, {t, hh, halfSize},     Vec3::zero(), wallEast);
    addBox("Plafond_Titan",  {0.0f, height + t, 0.0f}, {halfSize + t, t, halfSize + t}, Vec3::zero(), ceilCol);

    // 2. Central Reactor Megatower (multi-tier hub with central hazard pit)
    // Four massive corner columns supporting the reactor core
    const float colOff = 8.5f;
    const Vec3 colCoords[4] = {{-colOff, 24.0f, -colOff}, {colOff, 24.0f, -colOff}, {-colOff, 24.0f, colOff}, {colOff, 24.0f, colOff}};
    for (int i = 0; i < 4; ++i) {
        addBox("Pilier_Reacteur_" + std::to_string(i + 1), colCoords[i], {1.6f, 24.0f, 1.6f}, Vec3::zero(), steelCol);
    }

    // Tier 1 Ring Walkways around the central pit (y = 11.5)
    addBox("Anneau_T1_Nord",  { 0.0f, 11.5f, -9.5f}, {11.0f, 0.6f, 2.6f}, Vec3::zero(), accentCol);
    addBox("Anneau_T1_Sud",   { 0.0f, 11.5f,  9.5f}, {11.0f, 0.6f, 2.6f}, Vec3::zero(), accentCol);
    addBox("Anneau_T1_Ouest", {-9.5f, 11.5f,  0.0f}, { 2.6f, 0.6f, 7.0f}, Vec3::zero(), accentCol);
    addBox("Anneau_T1_Est",   { 9.5f, 11.5f,  0.0f}, { 2.6f, 0.6f, 7.0f}, Vec3::zero(), accentCol);

    // Tier 2 Observatory Deck (y = 24.0)
    addBox("Anneau_T2_Nord",  { 0.0f, 24.0f, -10.5f}, {12.5f, 0.6f, 2.8f}, Vec3::zero(), steelCol);
    addBox("Anneau_T2_Sud",   { 0.0f, 24.0f,  10.5f}, {12.5f, 0.6f, 2.8f}, Vec3::zero(), steelCol);
    addBox("Anneau_T2_Ouest", {-10.5f, 24.0f,  0.0f}, { 2.8f, 0.6f, 7.8f}, Vec3::zero(), steelCol);
    addBox("Anneau_T2_Est",   { 10.5f, 24.0f,  0.0f}, { 2.8f, 0.6f, 7.8f}, Vec3::zero(), steelCol);

    // Tier 3 Inverted Ceiling Combat Deck (y = 37.5)
    addBox("Pont_Plafond_Centre", {0.0f, 37.5f, 0.0f}, {12.0f, 0.7f, 12.0f}, Vec3::zero(), {0.42f, 0.34f, 0.64f, 1.0f});

    // 4 Cardinal Ground Ramps leading up toward Tier 1
    addBox("Rampe_Nord",  { 0.0f, 5.5f, -21.0f}, {3.2f, 0.35f, 10.5f}, { 26.0f, 0.0f, 0.0f}, steelCol);
    addBox("Rampe_Sud",   { 0.0f, 5.5f,  21.0f}, {3.2f, 0.35f, 10.5f}, {-26.0f, 0.0f, 0.0f}, steelCol);
    addBox("Rampe_Ouest", {-21.0f, 5.5f,  0.0f}, {10.5f, 0.35f, 3.2f}, { 0.0f, 0.0f, -26.0f}, steelCol);
    addBox("Rampe_Est",   { 21.0f, 5.5f,  0.0f}, {10.5f, 0.35f, 3.2f}, { 0.0f, 0.0f,  26.0f}, steelCol);

    // 3. Four Giant Corner Bastions (+-30, y, +-30) with multi-level decks
    const float bOff = 30.0f;
    const Vec3 bastionPos[4] = {{-bOff, 0.0f, -bOff}, {bOff, 0.0f, -bOff}, {-bOff, 0.0f, bOff}, {bOff, 0.0f, bOff}};
    const char* bNames[4] = {"NW", "NE", "SW", "SE"};
    for (int i = 0; i < 4; ++i) {
        const Vec3 bp = bastionPos[i];
        const std::string tag = bNames[i];
        // Mid-tier Bastion Deck (y = 11.5)
        addBox("Bastion_Mid_" + tag, {bp.x, 11.5f, bp.z}, {8.5f, 0.7f, 8.5f}, Vec3::zero(), steelCol);
        // Upper Sniper/Rocket Deck (y = 24.0)
        addBox("Bastion_Top_" + tag, {bp.x, 24.0f, bp.z}, {6.5f, 0.7f, 6.5f}, Vec3::zero(), accentCol);
        // Support pillar under bastion
        addBox("Bastion_Pilier_" + tag, {bp.x, 12.0f, bp.z}, {2.4f, 12.0f, 2.4f}, Vec3::zero(), {0.32f, 0.37f, 0.44f, 1.0f});
        // Cover parapet wall on mid deck (destructible!)
        const float sx = (bp.x > 0.0f) ? -6.8f : 6.8f;
        const float sz = (bp.z > 0.0f) ? -6.8f : 6.8f;
        addBox("Parapet_Destructible_" + tag, {bp.x + sx, 13.6f, bp.z + sz}, {2.8f, 1.6f, 0.55f}, {0.0f, (i == 0 || i == 3) ? -45.0f : 45.0f, 0.0f}, bridgeCol, true, 65.0f);
    }

    // 4. Four Long Destructible Diagonal Sky-Bridges connecting Central Reactor to Corner Bastions!
    const Vec3 bridgePos[4] = {{-19.5f, 11.5f, -19.5f}, {19.5f, 11.5f, -19.5f}, {-19.5f, 11.5f, 19.5f}, {19.5f, 11.5f, 19.5f}};
    const float bridgeYaw[4] = {45.0f, -45.0f, -45.0f, 45.0f};
    for (int i = 0; i < 4; ++i) {
        addBox("Pont_Destructible_" + std::string(bNames[i]), bridgePos[i], {2.2f, 0.45f, 9.5f}, {0.0f, bridgeYaw[i], 0.0f}, bridgeCol, true, 80.0f);
    }

    // 5. High Altitude Grapple Sky-Beams (y = 32..36) spanning the entire 96m arena!
    addBox("Poutre_Grappin_NS_O", {-22.0f, 33.5f,  0.0f}, {1.2f, 1.2f, 44.0f}, Vec3::zero(), goldBeam);
    addBox("Poutre_Grappin_NS_E", { 22.0f, 33.5f,  0.0f}, {1.2f, 1.2f, 44.0f}, Vec3::zero(), goldBeam);
    addBox("Poutre_Grappin_EW_N", {  0.0f, 31.0f, -22.0f}, {44.0f, 1.2f, 1.2f}, Vec3::zero(), goldBeam);
    addBox("Poutre_Grappin_EW_S", {  0.0f, 31.0f,  22.0f}, {44.0f, 1.2f, 1.2f}, Vec3::zero(), goldBeam);

    // Wall-run ledges along West & East walls
    addBox("Corniche_Ouest_1", {-45.2f, 14.0f, -16.0f}, {2.2f, 0.6f, 12.0f}, Vec3::zero(), {0.58f, 0.38f, 0.78f, 1.0f});
    addBox("Corniche_Ouest_2", {-45.2f, 28.0f,  16.0f}, {2.2f, 0.6f, 12.0f}, Vec3::zero(), {0.58f, 0.38f, 0.78f, 1.0f});
    addBox("Corniche_Est_1",   { 45.2f, 14.0f,  16.0f}, {2.2f, 0.6f, 12.0f}, Vec3::zero(), {0.28f, 0.68f, 0.88f, 1.0f});
    addBox("Corniche_Est_2",   { 45.2f, 28.0f, -16.0f}, {2.2f, 0.6f, 12.0f}, Vec3::zero(), {0.28f, 0.68f, 0.88f, 1.0f});

    // 6. Two Giant Moving Kinematic Sky-Gondolas crossing the arena
    {
        MapBlock g1;
        g1.name = "Navette_NordSud";
        g1.shape = ShapeType::Box;
        g1.bodyType = BodyType::Kinematic;
        g1.position = {-22.0f, 18.0f, 0.0f};
        g1.halfExtents = {4.2f, 0.55f, 4.2f};
        g1.kinematicVelAmp = {0.0f, 0.0f, 14.0f};
        g1.kinematicVelFreq = {0.0f, 0.0f, 0.55f};
        g1.color = {0.22f, 0.82f, 0.65f, 1.0f};
        map.blocks.push_back(std::move(g1));

        MapBlock g2;
        g2.name = "Navette_EstOuest";
        g2.shape = ShapeType::Box;
        g2.bodyType = BodyType::Kinematic;
        g2.position = {0.0f, 26.5f, 22.0f};
        g2.halfExtents = {4.2f, 0.55f, 4.2f};
        g2.kinematicVelAmp = {14.0f, 0.0f, 0.0f};
        g2.kinematicVelFreq = {0.55f, 0.0f, 0.0f};
        g2.color = {0.95f, 0.56f, 0.22f, 1.0f};
        map.blocks.push_back(std::move(g2));
    }

    // 7. Interactive Physics Props: 8 Explosive Red Barrels (on bridges & central reactor)
    const Vec3 barrelCoords[8] = {
        {-19.5f, 13.0f, -19.5f}, { 19.5f, 13.0f, -19.5f},
        {-19.5f, 13.0f,  19.5f}, { 19.5f, 13.0f,  19.5f},
        {  0.0f, 13.0f,  -9.5f}, {  0.0f, 13.0f,   9.5f},
        { -9.5f, 13.0f,   0.0f}, {  9.5f, 13.0f,   0.0f}
    };
    for (int i = 0; i < 8; ++i) {
        MapBlock b;
        b.name = "Bidon_Titan_" + std::to_string(i + 1);
        b.shape = ShapeType::Capsule;
        b.bodyType = BodyType::Dynamic;
        b.position = barrelCoords[i];
        b.radius = 0.50f;
        b.halfHeight = 0.55f;
        b.mass = 6.5f;
        b.isExplosive = true;
        b.blockHealth = 22.0f;
        b.color = {0.94f, 0.16f, 0.14f, 1.0f};
        map.blocks.push_back(std::move(b));
    }

    // 6 Giant Heavy Steel Crush Spheres (20 kg each!) for epic gravity-inversion crush kills
    for (int i = 0; i < 6; ++i) {
        const float angle = static_cast<float>(i) * (2.0f * PI / 6.0f);
        MapBlock sp;
        sp.name = "Boule_Acier_Titan_" + std::to_string(i + 1);
        sp.shape = ShapeType::Sphere;
        sp.bodyType = BodyType::Dynamic;
        sp.position = {std::cos(angle) * 16.0f, 22.0f, std::sin(angle) * 16.0f};
        sp.radius = 1.25f;
        sp.mass = 20.0f;
        sp.material = Material{0.35f, 0.6f, 0.45f};
        sp.color = {0.26f, 0.30f, 0.36f, 1.0f};
        map.blocks.push_back(std::move(sp));
    }

    // 10 Heavy Crates floating around the central Zero-G Core & ground
    for (int i = 0; i < 10; ++i) {
        const float angle = static_cast<float>(i) * (2.0f * PI / 10.0f);
        MapBlock c;
        c.name = "Caisse_Titan_" + std::to_string(i + 1);
        c.shape = ShapeType::Box;
        c.bodyType = BodyType::Dynamic;
        c.position = {std::cos(angle) * 7.5f, 22.0f + (i % 2 == 0 ? 2.5f : -2.5f), std::sin(angle) * 7.5f};
        c.halfExtents = {0.85f, 0.85f, 0.85f};
        c.mass = 12.0f;
        c.color = {0.92f, 0.62f, 0.22f, 1.0f};
        map.blocks.push_back(std::move(c));
    }

    // 8. Massive Gravity Zones
    // Huge Central Zero-G Reactor Core
    {
        MapGravityZone core;
        core.name = "Coeur_Reacteur_ZeroG";
        core.isSphere = true;
        core.position = {0.0f, 22.0f, 0.0f};
        core.radius = 12.5f;
        core.mode = GravityZoneMode::Scale;
        core.scale = 0.12f;
        core.priority = 15;
        core.color = {0.18f, 0.88f, 0.96f, 0.15f};
        map.gravityZones.push_back(std::move(core));
    }
    // West Wall 72m Gravity Highway
    {
        MapGravityZone w;
        w.name = "Autoroute_Mur_Ouest";
        w.isSphere = false;
        w.position = {-43.0f, 24.0f, 0.0f};
        w.halfExtents = {5.0f, 20.0f, 36.0f};
        w.mode = GravityZoneMode::Directional;
        w.gravity = {-9.81f, 0.0f, 0.0f};
        w.priority = 10;
        w.color = {0.65f, 0.25f, 0.95f, 0.14f};
        map.gravityZones.push_back(std::move(w));
    }
    // East Wall 72m Gravity Highway
    {
        MapGravityZone e;
        e.name = "Autoroute_Mur_Est";
        e.isSphere = false;
        e.position = {43.0f, 24.0f, 0.0f};
        e.halfExtents = {5.0f, 20.0f, 36.0f};
        e.mode = GravityZoneMode::Directional;
        e.gravity = {9.81f, 0.0f, 0.0f};
        e.priority = 10;
        e.color = {0.20f, 0.60f, 0.98f, 0.14f};
        map.gravityZones.push_back(std::move(e));
    }
    // Inverted Ceiling Sky-Deck Zone
    {
        MapGravityZone c;
        c.name = "Zone_Plafond_Inverse";
        c.isSphere = false;
        c.position = {0.0f, 43.0f, 0.0f};
        c.halfExtents = {20.0f, 5.0f, 20.0f};
        c.mode = GravityZoneMode::Directional;
        c.gravity = {0.0f, 9.81f, 0.0f};
        c.priority = 12;
        c.color = {0.88f, 0.30f, 0.82f, 0.15f};
        map.gravityZones.push_back(std::move(c));
    }

    // 9. Utility Zones: 4 Mega Jump Pads, 4 Heal Pads & Central Reactor Hazard Pit
    map.utilityZones.push_back({"MegaTremplin_NW", UtilityZoneType::JumpPad, {-20.0f, 0.3f, -20.0f}, {2.4f, 0.3f, 2.4f}, {0.0f, 24.5f, 0.0f}, 0.0f, {1.0f, 0.52f, 0.10f, 0.58f}});
    map.utilityZones.push_back({"MegaTremplin_NE", UtilityZoneType::JumpPad, { 20.0f, 0.3f, -20.0f}, {2.4f, 0.3f, 2.4f}, {0.0f, 24.5f, 0.0f}, 0.0f, {1.0f, 0.52f, 0.10f, 0.58f}});
    map.utilityZones.push_back({"MegaTremplin_SW", UtilityZoneType::JumpPad, {-20.0f, 0.3f,  20.0f}, {2.4f, 0.3f, 2.4f}, {0.0f, 24.5f, 0.0f}, 0.0f, {1.0f, 0.52f, 0.10f, 0.58f}});
    map.utilityZones.push_back({"MegaTremplin_SE", UtilityZoneType::JumpPad, { 20.0f, 0.3f,  20.0f}, {2.4f, 0.3f, 2.4f}, {0.0f, 24.5f, 0.0f}, 0.0f, {1.0f, 0.52f, 0.10f, 0.58f}});

    map.utilityZones.push_back({"Soin_Nord",  UtilityZoneType::Heal, {  0.0f, 0.25f, -32.0f}, {2.2f, 0.25f, 2.2f}, Vec3::zero(), 40.0f, {0.12f, 0.88f, 0.86f, 0.48f}});
    map.utilityZones.push_back({"Soin_Sud",   UtilityZoneType::Heal, {  0.0f, 0.25f,  32.0f}, {2.2f, 0.25f, 2.2f}, Vec3::zero(), 40.0f, {0.12f, 0.88f, 0.86f, 0.48f}});
    map.utilityZones.push_back({"Soin_Ouest", UtilityZoneType::Heal, {-32.0f, 0.25f,   0.0f}, {2.2f, 0.25f, 2.2f}, Vec3::zero(), 40.0f, {0.12f, 0.88f, 0.86f, 0.48f}});
    map.utilityZones.push_back({"Soin_Est",   UtilityZoneType::Heal, { 32.0f, 0.25f,   0.0f}, {2.2f, 0.25f, 2.2f}, Vec3::zero(), 40.0f, {0.12f, 0.88f, 0.86f, 0.48f}});

    map.utilityZones.push_back({"Fosse_Reacteur", UtilityZoneType::Hazard, {0.0f, 0.25f, 0.0f}, {6.8f, 0.25f, 6.8f}, Vec3::zero(), 38.0f, {0.96f, 0.22f, 0.12f, 0.52f}});

    // 10. Two Long-Range Momentum-Preserving Teleporter Pairs (Ground Bases <-> Upper Bastion Sniper Decks!)
    map.teleporters.push_back({"Portail_Sud_Base",    1, 2, {  0.0f,  2.2f,  34.0f}, {  0.0f, 180.0f, 0.0f}, 1.75f, 1.15f, 14.0f, {0.15f, 0.88f, 1.0f, 0.90f}});
    map.teleporters.push_back({"Portail_Bastion_NE",  2, 1, { 28.0f, 26.8f, -28.0f}, {-18.0f, -45.0f, 0.0f}, 1.75f, 1.15f, 14.0f, {1.00f, 0.52f, 0.14f, 0.90f}});
    map.teleporters.push_back({"Portail_Nord_Base",   3, 4, {  0.0f,  2.2f, -34.0f}, {  0.0f,   0.0f, 0.0f}, 1.75f, 1.15f, 14.0f, {0.74f, 0.32f, 1.0f, 0.90f}});
    map.teleporters.push_back({"Portail_Bastion_SW",  4, 3, {-28.0f, 26.8f,  28.0f}, {-18.0f, 135.0f, 0.0f}, 1.75f, 1.15f, 14.0f, {1.00f, 0.86f, 0.16f, 0.90f}});

    // 11. Six Server-Managed Power-up Spawners across Reactors & Bastions
    map.powerups.push_back({"Bonus_Reacteur_N",  {  0.0f, 13.5f,  -9.5f}, PowerupType::Random,     12.0f});
    map.powerups.push_back({"Bonus_Reacteur_S",  {  0.0f, 13.5f,   9.5f}, PowerupType::Random,     12.0f});
    map.powerups.push_back({"Bonus_Vitesse_NW",  {-30.0f, 26.2f, -30.0f}, PowerupType::SpeedBoost, 16.0f});
    map.powerups.push_back({"Bonus_Stamina_SE",  { 30.0f, 26.2f,  30.0f}, PowerupType::MaxStamina, 16.0f});
    map.powerups.push_back({"Bonus_Soin_T2_O",   {-10.5f, 26.0f,   0.0f}, PowerupType::Heal,       14.0f});
    map.powerups.push_back({"Bonus_Soin_T2_E",   { 10.5f, 26.0f,   0.0f}, PowerupType::Heal,       14.0f});

    return map;
}

MapData MapSerializer::createTutorialArena() {
    MapData map;
    map.name = "Centre d'Entrainement (Tutoriel)";
    map.defaultGravity = {0.0f, -9.81f, 0.0f};
    map.hasGroundPlane = true;
    map.groundY = 0.0f;
    map.groundColor = {0.28f, 0.34f, 0.40f, 1.0f};

    // Player spawns at South end facing North (-Z) toward all clearly arranged training stations!
    map.spawnPoints.push_back({"Depart_Tutoriel", {0.0f, 1.8f, 22.0f},   0.0f, {0.0f, -1.0f, 0.0f}, 0});
    map.spawnPoints.push_back({"Stand_Bot",       {0.0f, 1.8f, -18.0f}, 180.0f, {0.0f, -1.0f, 0.0f}, 1});

    const float halfX = 26.0f;
    const float halfZ = 28.0f;
    const float height = 26.0f;
    const float hh = height * 0.5f;
    const float t = 0.8f;

    auto addBox = [&](const std::string& n, Vec3 pos, Vec3 ext, Vec3 rotDeg, MapColor col,
                      bool destructible = false, float hp = 60.0f) {
        MapBlock b;
        b.name = n;
        b.shape = ShapeType::Box;
        b.bodyType = BodyType::Static;
        b.position = pos;
        b.rotationDeg = rotDeg;
        b.halfExtents = ext;
        b.material = Material{0.25f, 0.65f, 0.45f};
        b.color = col;
        b.isDestructible = destructible;
        b.blockHealth = hp;
        map.blocks.push_back(std::move(b));
    };

    const MapColor wallNS   {0.22f, 0.28f, 0.36f, 1.0f};
    const MapColor wallWest {0.30f, 0.24f, 0.42f, 1.0f}; // Violet wall for Wall-Gravity practice!
    const MapColor wallEast {0.20f, 0.33f, 0.44f, 1.0f};
    const MapColor ceilCol  {0.28f, 0.35f, 0.44f, 1.0f};
    const MapColor goldBeam {0.92f, 0.72f, 0.18f, 1.0f};
    const MapColor deckCol  {0.38f, 0.46f, 0.56f, 1.0f};
    const MapColor destrCol {0.78f, 0.54f, 0.24f, 1.0f};

    // 1. Bright Enclosed Training Hall (52 x 26 x 56 m)
    addBox("Mur_Nord",   {0.0f, hh, -halfZ}, {halfX + t, hh, t}, Vec3::zero(), wallNS);
    addBox("Mur_Sud",    {0.0f, hh,  halfZ}, {halfX + t, hh, t}, Vec3::zero(), wallNS);
    addBox("Mur_Ouest",  {-halfX, hh, 0.0f}, {t, hh, halfZ},     Vec3::zero(), wallWest);
    addBox("Mur_Est",    { halfX, hh, 0.0f}, {t, hh, halfZ},     Vec3::zero(), wallEast);
    addBox("Plafond",    {0.0f, height + t, 0.0f}, {halfX + t, t, halfZ + t}, Vec3::zero(), ceilCol);

    // 2. High Golden Grapple Sky-Beams right ahead (easy to spot & swing on!)
    addBox("Poutre_Grappin_1", {0.0f, 12.5f,  8.0f}, {16.0f, 0.9f, 0.9f}, Vec3::zero(), goldBeam);
    addBox("Poutre_Grappin_2", {0.0f, 15.0f, -6.0f}, {16.0f, 0.9f, 0.9f}, Vec3::zero(), goldBeam);

    // 3. Elevated Glider Landing & Launch Decks
    addBox("Tour_Depart_Planeur", { 13.0f, 9.5f, 12.0f}, {5.0f, 0.6f, 5.0f}, Vec3::zero(), deckCol);
    addBox("Rampe_Tour_Planeur",  { 13.0f, 4.6f, 20.0f}, {3.0f, 0.35f, 6.2f}, {-35.0f, 0.0f, 0.0f}, deckCol);
    addBox("Plateforme_Atterrissage", {13.0f, 6.0f, -12.0f}, {6.0f, 0.6f, 6.0f}, Vec3::zero(), {0.24f, 0.62f, 0.78f, 1.0f});

    // 4. Destructible Target Walls & Shooting Range Cover
    addBox("Mur_Destructible_1", {-4.0f, 1.8f, 12.0f}, {2.4f, 1.8f, 0.45f}, Vec3::zero(), destrCol, true, 45.0f);
    addBox("Mur_Destructible_2", { 4.0f, 1.8f, 12.0f}, {2.4f, 1.8f, 0.45f}, Vec3::zero(), destrCol, true, 45.0f);

    // 5. Moving Kinematic Platform to practice riding & shooting on the move
    {
        MapBlock plat;
        plat.name = "Plateforme_Mobile_Tuto";
        plat.shape = ShapeType::Box;
        plat.bodyType = BodyType::Kinematic;
        plat.position = {0.0f, 5.5f, 2.0f};
        plat.halfExtents = {3.8f, 0.45f, 2.8f};
        plat.kinematicVelAmp = {6.5f, 0.0f, 0.0f};
        plat.kinematicVelFreq = {0.75f, 0.0f, 0.0f};
        plat.color = {0.20f, 0.82f, 0.62f, 1.0f};
        map.blocks.push_back(std::move(plat));
    }

    // 6. Explosive Red Barrels (for Knife / Pulse / Rocket chain reactions)
    const Vec3 barrels[4] = {
        {-6.5f, 1.2f, 11.5f}, {-2.0f, 1.2f, 8.5f},
        { 2.0f, 1.2f,  8.5f}, { 6.5f, 1.2f, 11.5f}
    };
    for (int i = 0; i < 4; ++i) {
        MapBlock b;
        b.name = "Bidon_Tuto_" + std::to_string(i + 1);
        b.shape = ShapeType::Capsule;
        b.bodyType = BodyType::Dynamic;
        b.position = barrels[i];
        b.radius = 0.44f;
        b.halfHeight = 0.50f;
        b.mass = 5.0f;
        b.isExplosive = true;
        b.blockHealth = 20.0f;
        b.color = {0.94f, 0.16f, 0.14f, 1.0f};
        map.blocks.push_back(std::move(b));
    }

    // Heavy Steel Crush Spheres & Crates for Gravity Inversion demo
    for (int i = 0; i < 3; ++i) {
        MapBlock sp;
        sp.name = "Sphere_Acier_Tuto_" + std::to_string(i + 1);
        sp.shape = ShapeType::Sphere;
        sp.bodyType = BodyType::Dynamic;
        sp.position = {-14.0f, 2.5f, -4.0f + static_cast<float>(i) * 4.5f};
        sp.radius = 0.90f;
        sp.mass = 16.0f;
        sp.color = {0.28f, 0.33f, 0.40f, 1.0f};
        map.blocks.push_back(std::move(sp));
    }

    // 7. Wall Gravity Zone on West Wall + Central Low-G Zone
    {
        MapGravityZone wallZ;
        wallZ.name = "Zone_Gravite_Mur_Ouest";
        wallZ.isSphere = false;
        wallZ.position = {-22.5f, 12.0f, 0.0f};
        wallZ.halfExtents = {3.5f, 10.0f, 18.0f};
        wallZ.mode = GravityZoneMode::Directional;
        wallZ.gravity = {-9.81f, 0.0f, 0.0f};
        wallZ.priority = 10;
        wallZ.color = {0.65f, 0.28f, 0.96f, 0.18f};
        map.gravityZones.push_back(std::move(wallZ));

        MapGravityZone lowG;
        lowG.name = "Zone_Faible_Gravite";
        lowG.isSphere = true;
        lowG.position = {0.0f, 9.0f, -10.0f};
        lowG.radius = 6.0f;
        lowG.mode = GravityZoneMode::Scale;
        lowG.scale = 0.18f;
        lowG.priority = 12;
        lowG.color = {0.18f, 0.88f, 0.96f, 0.16f};
        map.gravityZones.push_back(std::move(lowG));
    }

    // 8. Jump Pad (to launch high & test Glider!) + Heal Pad
    map.utilityZones.push_back({"Tremplin_Planeur", UtilityZoneType::JumpPad, {11.0f, 0.3f, 16.0f}, {2.2f, 0.3f, 2.2f}, {0.0f, 19.5f, 0.0f}, 0.0f, {1.0f, 0.52f, 0.10f, 0.60f}});
    map.utilityZones.push_back({"Soin_Tuto",        UtilityZoneType::Heal,    {-11.0f, 0.25f, 16.0f}, {2.0f, 0.25f, 2.0f}, Vec3::zero(), 45.0f, {0.12f, 0.88f, 0.86f, 0.50f}});

    // 9. Teleporter Pair (Cyan on ground left -> Orange on elevated deck right, angled toward center!)
    map.teleporters.push_back({"Portail_Entree", 1, 2, {-10.0f, 2.0f, 12.0f}, {  0.0f,  90.0f, 0.0f}, 1.55f, 1.15f, 12.0f, {0.15f, 0.88f, 1.0f, 0.92f}});
    map.teleporters.push_back({"Portail_Sortie", 2, 1, { 13.0f, 11.8f, 10.0f}, {-15.0f, 180.0f, 0.0f}, 1.55f, 1.15f, 12.0f, {1.00f, 0.52f, 0.14f, 0.92f}});

    // 10. All 3 Power-ups lined up clearly in front of the player
    map.powerups.push_back({"Bonus_Vitesse_Tuto", {-5.0f, 1.4f, 16.5f}, PowerupType::SpeedBoost, 8.0f});
    map.powerups.push_back({"Bonus_Stamina_Tuto", { 0.0f, 1.4f, 16.5f}, PowerupType::MaxStamina, 8.0f});
    map.powerups.push_back({"Bonus_Soin_Tuto",    { 5.0f, 1.4f, 16.5f}, PowerupType::Heal,       8.0f});

    return map;
}

} // namespace game

