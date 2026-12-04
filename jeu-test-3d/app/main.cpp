#include "UiTheme.hpp"
#include "camera/Camera.hpp"
#include "editor/MapEditor.hpp"
#include "input/InputManager.hpp"
#include "map/MapData.hpp"
#include "net/LanDiscovery.hpp"
#include "net/NetSession.hpp"
#include "renderer/Renderer.hpp"
#include "scene/MultiplayerView.hpp"
#include "sim/GameSimulation.hpp"

#include <SDL2/SDL.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl2.h>
#include <phys3d/phys3d.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

enum class AppMode {
    MainMenu,
    Solo,
    Editor,
    HostLan,
    JoinLan
};

std::string resolveMapsDir() {
    namespace fs = std::filesystem;
    std::error_code ec;
    // 1. Portable bundle support: check ./maps next to executable first!
    const fs::path exePath = fs::read_symlink("/proc/self/exe", ec);
    if (!ec && exePath.has_parent_path()) {
        const fs::path siblingMaps = exePath.parent_path() / "maps";
        if (fs::exists(siblingMaps, ec)) {
            return siblingMaps.string();
        }
    }
    if (fs::exists("maps", ec)) {
        return fs::absolute("maps", ec).string();
    }
#ifdef PHYS3D_DEFAULT_MAPS_DIR
    return std::string(PHYS3D_DEFAULT_MAPS_DIR);
#else
    return "maps";
#endif
}

void ensureBuiltInMapsExist(const std::string& mapsDir) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(mapsDir, ec);

    const std::string sandboxPath = mapsDir + "/sandbox.json";
    if (!fs::exists(sandboxPath, ec)) {
        game::MapSerializer::saveToFile(game::MapSerializer::createSandboxArena(), sandboxPath);
    }

    const std::string gravityCubePath = mapsDir + "/gravity_cube.json";
    if (!fs::exists(gravityCubePath, ec)) {
        game::MapSerializer::saveToFile(game::MapSerializer::createGravityCubeArena(), gravityCubePath);
    }

    const std::string titanPath = mapsDir + "/titan_station.json";
    if (!fs::exists(titanPath, ec)) {
        game::MapSerializer::saveToFile(game::MapSerializer::createTitanArena(), titanPath);
    }

    const std::string tutorialPath = mapsDir + "/tutorial_arena.json";
    if (!fs::exists(tutorialPath, ec)) {
        game::MapSerializer::saveToFile(game::MapSerializer::createTutorialArena(), tutorialPath);
    }
}

void printControls() {
    std::cout << "\n==========================================================\n"
              << "    PHYS3D ARENA - MULTIJOUEUR LAN & GRAVITE 3D           \n"
              << "==========================================================\n"
              << "  ZQSD / WASD    : Se deplacer\n"
              << "  Souris         : Regarder autour\n"
              << "  Espace / Shift : Sauter (+ maintenir en l'air = Planeur!) / Courir\n"
              << "  Ctrl Gauche    : Air Dash directionnel (25 stamina)\n"
              << "  A (AZERTY) / Q : Grappin physique (maintenir + Espace)\n"
              << "  1 / 2 / 3      : Pulse Rifle / Rocket / Gravity Gun\n"
              << "  Clic Gauche    : Tirer (recul propulsif sur Rocket!)\n"
              << "  F / Clic M     : Coup de Couteau rapide (100 PV dans le dos!)\n"
              << "  Clic Droit / V : Gravity Shift (marcher sur murs/plafond)\n"
              << "  C / X          : Puits de Gravite (3s) / Reset gravite\n"
              << "  E / B / G      : Explosion / Inverser gravite / Lune-Terre\n"
              << "  4 / 5 / 6      : Spawn Cube / Sphere / Capsule (Solo)\n"
              << "  F2 / Tab / Esc : Editeur 3D / Scoreboard / Menu Pause\n"
              << "==========================================================\n\n";
}

int runHeadlessSmokeTest(const std::string& mapsDir) {
    ensureBuiltInMapsExist(mapsDir);

    // 1. Load gravity_cube.json & titan_station.json (3rd huge map) & verify both serialize cleanly
    game::MapData cubeMap;
    game::MapData titanMap;
    std::string err;
    if (!game::MapSerializer::loadFromFile(mapsDir + "/gravity_cube.json", cubeMap, &err)) {
        std::cerr << "[SmokeTest] Failed to load gravity_cube.json: " << err << "\n";
        return 1;
    }
    if (!game::MapSerializer::loadFromFile(mapsDir + "/titan_station.json", titanMap, &err)) {
        std::cerr << "[SmokeTest] Failed to load titan_station.json: " << err << "\n";
        return 1;
    }
    game::MapData tutMap;
    if (!game::MapSerializer::loadFromFile(mapsDir + "/tutorial_arena.json", tutMap, &err)) {
        std::cerr << "[SmokeTest] Failed to load tutorial_arena.json: " << err << "\n";
        return 1;
    }

    // 2. Oddball + Global Gravity Cooldown test on Titan Skyport (96x48x96m!)
    {
        game::GameSimulation oddSim;
        game::MatchSettings oddCfg;
        oddCfg.gameMode = game::GameModeType::Oddball;
        oddCfg.scoreLimit = 25;
        oddCfg.randomMutators = false;
        oddCfg.initialMutator = game::RoundMutator::SniperMode;
        oddSim.setMatchSettings(oddCfg);
        oddSim.loadMap(titanMap);
        const game::PlayerId p1 = oddSim.addPlayer("Tester");
        oddSim.addBot();
        // Verify global gravity cooldown blocks immediate spam of B (BTN_INVERT_GLOBAL)
        game::PlayerInputCmd flip1{};
        flip1.tick = 1;
        flip1.buttons = game::BTN_INVERT_GLOBAL;
        oddSim.submitInput(p1, flip1);
        oddSim.stepTick(game::GameSimulation::FIXED_DT);
        const auto afterFlip1 = oddSim.buildSnapshot();

        game::PlayerInputCmd flip2{};
        flip2.tick = 2;
        flip2.buttons = game::BTN_INVERT_GLOBAL;
        oddSim.submitInput(p1, flip2);
        oddSim.stepTick(game::GameSimulation::FIXED_DT);
        const auto afterFlip2 = oddSim.buildSnapshot();
        if (!afterFlip1.invertedGravity || !afterFlip2.invertedGravity || afterFlip2.globalGravityCooldown <= 7.0f) {
            std::cerr << "[SmokeTest] Global gravity cooldown failed!\n";
            return 1;
        }

        for (int i = 2; i < 120; ++i) {
            game::PlayerInputCmd c{};
            c.tick = static_cast<std::uint32_t>(i + 1);
            c.moveForward = 1.0f;
            if (i == 20) c.buttons = game::BTN_GRAPPLE;
            if (i == 40) c.buttons = game::BTN_GRAVITY_VORTEX;
            if (i == 60) { c.weapon = game::WeaponType::PulseRifle; c.buttons = game::BTN_SHOOT; }
            oddSim.submitInput(p1, c);
            oddSim.stepTick(game::GameSimulation::FIXED_DT);
        }
        const auto snap = oddSim.buildSnapshot();
        for (const auto& pl : snap.players) {
            if (!std::isfinite(pl.position.x) || !std::isfinite(pl.position.y) || !std::isfinite(pl.position.z)) {
                std::cerr << "[SmokeTest] NaN position in Titan Oddball sim!\n";
                return 1;
            }
        }
    }

    // 2b. Verify standing on a moving kinematic platform carries the player cleanly!
    {
        game::MapData platMap = game::MapSerializer::createEmptyArena("PlatTest");
        platMap.spawnPoints.clear();
        platMap.spawnPoints.push_back({"OnPlat", {0.0f, 3.65f, 0.0f}, 0.0f, {0.0f, -1.0f, 0.0f}, 0});
        game::MapBlock plat;
        plat.name = "MovingPlat";
        plat.shape = phys3d::ShapeType::Box;
        plat.bodyType = phys3d::BodyType::Kinematic;
        plat.position = {0.0f, 2.0f, 0.0f};
        plat.halfExtents = {3.0f, 0.5f, 3.0f};
        plat.kinematicVelAmp = {8.0f, 0.0f, 0.0f};
        plat.kinematicVelFreq = {0.8f, 0.0f, 0.0f};
        platMap.blocks.push_back(plat);

        game::GameSimulation pSim;
        pSim.setMatchSettings({});
        pSim.loadMap(platMap);
        const game::PlayerId pid = pSim.addPlayer("Rider");
        for (int i = 0; i < 90; ++i) {
            game::PlayerInputCmd idle{};
            idle.tick = static_cast<std::uint32_t>(i + 1);
            pSim.submitInput(pid, idle);
            pSim.stepTick(game::GameSimulation::FIXED_DT);
        }
        const auto snap = pSim.buildSnapshot();
        const auto* rider = pSim.findPlayerState(pid);
        const float platX = snap.bodies.empty() ? 0.0f : snap.bodies.front().transform.position.x;
        if (!rider || std::abs(platX) < 3.0f || std::abs(rider->position.x - platX) > 0.35f) {
            std::cerr << "[SmokeTest] Moving platform ride failed! platX=" << platX
                      << " riderX=" << (rider ? rider->position.x : -999.0f) << "\n";
            return 1;
        }
    }

    // 2c. Verify Air Dash (burst speed + stamina + cooldown) & Melee Knife (damage + backstab!)
    {
        game::MapData duelMap = game::MapSerializer::createEmptyArena("DuelTest");
        duelMap.spawnPoints.clear();
        duelMap.spawnPoints.push_back({"Attacker", {0.0f, 1.8f, 2.0f}, 0.0f, {0.0f, -1.0f, 0.0f}, 0});
        duelMap.spawnPoints.push_back({"Victim",   {0.0f, 1.8f, 0.2f}, 0.0f, {0.0f, -1.0f, 0.0f}, 1});

        game::GameSimulation dSim;
        dSim.setMatchSettings({});
        dSim.loadMap(duelMap);
        const game::PlayerId pAtk = dSim.addPlayer("Atk");
        const game::PlayerId pVic = dSim.addPlayer("Vic");

        // Victim faces same direction (yaw=0 -> looking -Z), Attacker is behind at z=2.0 -> Backstab!
        game::PlayerInputCmd meleeCmd{};
        meleeCmd.tick = 1;
        meleeCmd.yaw = 0.0f;
        meleeCmd.pitch = 0.0f;
        meleeCmd.buttons = game::BTN_MELEE;
        dSim.submitInput(pAtk, meleeCmd);
        dSim.stepTick(game::GameSimulation::FIXED_DT);

        const auto* vicAfter = dSim.findPlayerState(pVic);
        if (!vicAfter || vicAfter->alive || vicAfter->deaths < 1) {
            std::cerr << "[SmokeTest] Melee backstab failed! alive=" << (vicAfter ? vicAfter->alive : true) << "\n";
            return 1;
        }

        // Now test Air Dash burst velocity + stamina drain + cooldown
        game::PlayerInputCmd dashCmd{};
        dashCmd.tick = 2;
        dashCmd.moveRight = 1.0f;
        dashCmd.buttons = game::BTN_AIR_DASH;
        dSim.submitInput(pAtk, dashCmd);
        dSim.stepTick(game::GameSimulation::FIXED_DT);

        const auto* atkAfter = dSim.findPlayerState(pAtk);
        if (!atkAfter || atkAfter->velocity.length() < 15.0f || atkAfter->dashCooldownRatio <= 0.5f || atkAfter->stamina > 80.0f) {
            std::cerr << "[SmokeTest] Air Dash failed! speed=" << (atkAfter ? atkAfter->velocity.length() : 0.0f)
                      << " cd=" << (atkAfter ? atkAfter->dashCooldownRatio : 0.0f) << "\n";
            return 1;
        }
    }

    // 2d. Verify Momentum-Preserving Teleporters (player + rocket) & Server Power-up Respawn!
    {
        game::MapData tpMap = game::MapSerializer::createEmptyArena("TpPowerupTest");
        tpMap.spawnPoints.clear();
        tpMap.spawnPoints.push_back({"Entry", {0.0f, 1.8f, 3.0f}, 0.0f, {0.0f, -1.0f, 0.0f}, 0});
        // Portal 1 at (0, 1.8, 0) -> Portal 2 at (0, 10.0, -10.0) pointing along +X (yaw=90 deg)!
        tpMap.teleporters.push_back({"TP_A", 1, 2, {0.0f, 1.8f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.5f, 1.1f, 12.0f, {0.1f, 0.8f, 1.0f, 0.9f}});
        tpMap.teleporters.push_back({"TP_B", 2, 1, {0.0f, 10.0f, -10.0f}, {0.0f, 90.0f, 0.0f}, 1.5f, 1.1f, 12.0f, {1.0f, 0.5f, 0.1f, 0.9f}});
        tpMap.powerups.push_back({"SpeedTest", {0.0f, 1.8f, 2.5f}, game::PowerupType::SpeedBoost, 3.0f});

        game::GameSimulation tpSim;
        tpSim.setMatchSettings({});
        tpSim.loadMap(tpMap);
        const game::PlayerId pId = tpSim.addPlayer("PortalRunner");

        // Tick 1: pick up SpeedBoost right next to spawn (distance 0.5m) & run forward (-Z) into TP_A!
        bool teleported = false;
        bool gotSpeedBuff = false;
        bool puRespawned = false;
        for (int i = 0; i < 240; ++i) {
            game::PlayerInputCmd cmd{};
            cmd.tick = static_cast<std::uint32_t>(i + 1);
            cmd.moveForward = (i < 45) ? 1.0f : 0.0f;
            if (i == 2) {
                cmd.weapon = game::WeaponType::RocketLauncher;
                cmd.buttons = game::BTN_SHOOT; // Fire rocket straight into TP_A!
            }
            tpSim.submitInput(pId, cmd);
            tpSim.stepTick(game::GameSimulation::FIXED_DT);

            const auto snap = tpSim.buildSnapshot();
            if (const auto* st = tpSim.findPlayerState(pId)) {
                if (st->speedBoostTimer > 5.0f) gotSpeedBuff = true;
                if (!teleported && st->position.y > 7.5f && st->velocity.x > 8.0f) {
                    teleported = true;
                }
            }
            if (i > 210 && !snap.powerups.empty() && snap.powerups[0].available) {
                puRespawned = true;
            }
        }
        if (!gotSpeedBuff || !teleported || !puRespawned) {
            std::cerr << "[SmokeTest] Teleporter/Powerup test failed! buff=" << gotSpeedBuff
                      << " tp=" << teleported << " respawn=" << puRespawned << "\n";
            return 1;
        }
    }

    // 2e. Verify Killstreaks (5-kill streak -> Upgraded Weapon + [R] Overdrive 3-Rocket Barrage!)
    {
        game::MapData ksMap = game::MapSerializer::createEmptyArena("KillstreakTest");
        ksMap.spawnPoints.clear();
        ksMap.spawnPoints.push_back({"Killer", {0.0f, 1.8f, 2.0f}, 0.0f, {0.0f, -1.0f, 0.0f}, 0});
        ksMap.spawnPoints.push_back({"Target", {0.0f, 1.8f, 0.3f}, 0.0f, {0.0f, -1.0f, 0.0f}, 1});

        game::GameSimulation ksSim;
        game::MatchSettings ksCfg;
        ksCfg.scoreLimit = 10;
        ksCfg.randomMutators = false;
        ksCfg.initialMutator = game::RoundMutator::None;
        ksSim.setMatchSettings(ksCfg);
        ksSim.loadMap(ksMap);
        const game::PlayerId pK = ksSim.addPlayer("Ace");
        const game::PlayerId pT = ksSim.addPlayer("Dummy");

        std::uint32_t t = 1;
        for (int k = 0; k < 5; ++k) {
            // Wait until target respawns (respawnDelay = 2.0s = 120 ticks)
            for (int w = 0; w < 140; ++w) {
                const auto* ts = ksSim.findPlayerState(pT);
                if (ts && ts->alive) break;
                ksSim.stepTick(game::GameSimulation::FIXED_DT);
            }
            // Aim PulseRifle directly at target and fire until killed (includes auto-reload between kills!)
            for (int s = 0; s < 220; ++s) {
                const auto* ksPtr = ksSim.findPlayerState(pK);
                if (!ksPtr) break;
                const game::PlayerNetState ks = *ksPtr;
                const auto* tsPtr = ksSim.findPlayerState(pT);
                if (!tsPtr || !tsPtr->alive) break;
                const game::PlayerNetState ts = *tsPtr;
                const phys3d::Vec3 d = (ts.position + phys3d::Vec3{0.0f, 0.25f, 0.0f}) - (ks.position + phys3d::Vec3{0.0f, 0.72f, 0.0f});
                const float horiz = std::sqrt(d.x * d.x + d.z * d.z);
                const float yaw = std::atan2(d.x, -d.z);
                const float pitch = std::atan2(d.y, std::max(horiz, 0.001f));
                game::PlayerInputCmd cmd{};
                cmd.tick = t++;
                cmd.yaw = yaw;
                cmd.pitch = pitch;
                cmd.weapon = game::WeaponType::PulseRifle;
                cmd.buttons = game::BTN_SHOOT;
                ksSim.submitInput(pK, cmd);
                ksSim.stepTick(game::GameSimulation::FIXED_DT);
            }
        }

        const auto* aceBefore = ksSim.findPlayerState(pK);
        if (!aceBefore || aceBefore->currentStreak < 5 || !aceBefore->weaponUpgraded || !aceBefore->killstreakReady) {
            std::cerr << "[SmokeTest] Killstreak unlock failed! streak=" << (aceBefore ? aceBefore->currentStreak : -1)
                      << " upg=" << (aceBefore ? aceBefore->weaponUpgraded : false)
                      << " ready=" << (aceBefore ? aceBefore->killstreakReady : false) << "\n";
            return 1;
        }

        // Trigger [R] Overdrive + 3-rocket barrage into open air!
        const std::size_t bodiesBefore = ksSim.buildSnapshot().bodies.size();
        game::PlayerInputCmd rCmd{};
        rCmd.tick = t++;
        rCmd.yaw = 0.0f;
        rCmd.pitch = 0.25f;
        rCmd.buttons = game::BTN_KILLSTREAK;
        ksSim.submitInput(pK, rCmd);
        ksSim.stepTick(game::GameSimulation::FIXED_DT);

        const auto snapAfter = ksSim.buildSnapshot();
        const auto* aceAfter = ksSim.findPlayerState(pK);
        if (!aceAfter || aceAfter->killstreakReady || aceAfter->overdriveTimer < 9.0f || snapAfter.bodies.size() < bodiesBefore + 3) {
            std::cerr << "[SmokeTest] Killstreak Overdrive activation failed! overdrive="
                      << (aceAfter ? aceAfter->overdriveTimer : 0.0f) << "\n";
            return 1;
        }
    }

    // 2f. Verify Glider (Planeur): holding SPACE in mid-air caps sink speed, glides forward, zero fall damage!
    {
        game::MapData glideMap = game::MapSerializer::createEmptyArena("GliderTest");
        glideMap.spawnPoints.clear();
        glideMap.spawnPoints.push_back({"HighDrop", {0.0f, 14.0f, 6.0f}, 0.0f, {0.0f, -1.0f, 0.0f}, 0});

        game::GameSimulation gSim;
        gSim.setMatchSettings({});
        gSim.loadMap(glideMap);
        const game::PlayerId pG = gSim.addPlayer("Pilot");

        bool sawGliding = false;
        float minVertVel = 0.0f;
        for (int i = 0; i < 120; ++i) {
            game::PlayerInputCmd cmd{};
            cmd.tick = static_cast<std::uint32_t>(i + 1);
            cmd.moveForward = 1.0f;
            cmd.buttons = game::BTN_GLIDE;
            gSim.submitInput(pG, cmd);
            gSim.stepTick(game::GameSimulation::FIXED_DT);

            if (const auto* st = gSim.findPlayerState(pG)) {
                if (st->gliding) {
                    sawGliding = true;
                    minVertVel = std::min(minVertVel, st->velocity.y);
                }
            }
        }
        // Release SPACE -> glider closes and triggers 4s cooldown; re-holding immediately must stay blocked!
        game::PlayerInputCmd relCmd{};
        relCmd.tick = 121;
        gSim.submitInput(pG, relCmd);
        gSim.stepTick(game::GameSimulation::FIXED_DT);

        game::PlayerInputCmd retryCmd{};
        retryCmd.tick = 122;
        retryCmd.buttons = game::BTN_GLIDE;
        gSim.submitInput(pG, retryCmd);
        gSim.stepTick(game::GameSimulation::FIXED_DT);

        const auto* finalG = gSim.findPlayerState(pG);
        if (!sawGliding || !finalG || minVertVel < -5.5f || finalG->health < 99.0f ||
            finalG->position.z > 0.0f || finalG->gliding || finalG->glideCooldownRatio < 0.85f) {
            std::cerr << "[SmokeTest] Glider test failed! gliding=" << sawGliding
                      << " minVy=" << minVertVel << " hp=" << (finalG ? finalG->health : 0.0f)
                      << " z=" << (finalG ? finalG->position.z : 999.0f)
                      << " cd=" << (finalG ? finalG->glideCooldownRatio : 0.0f) << "\n";
            return 1;
        }
    }

    // 2g. Verify 30s Gravity Gun cd, 6s Gravity Shift cd, 1.85s Rocket cd, 25-round Pulse mag, Headshot 75 dmg, Sniper 1-shot & Inverted Ceiling Spawn!
    {
        game::MapData invMap = game::MapSerializer::createEmptyArena("InvSpawnTest");
        invMap.spawnPoints.clear();
        invMap.spawnPoints.push_back({"P1", {0.0f, 1.8f,  4.0f},   0.0f, {0.0f, -1.0f, 0.0f}, 0});
        invMap.spawnPoints.push_back({"P2", {0.0f, 1.8f, -4.0f}, 180.0f, {0.0f, -1.0f, 0.0f}, 1});

        game::GameSimulation invSim;
        game::MatchSettings sCfg;
        sCfg.randomMutators = false;
        sCfg.initialMutator = game::RoundMutator::None;
        invSim.setMatchSettings(sCfg);
        invSim.loadMap(invMap);
        const game::PlayerId p1 = invSim.addPlayer("GravTester");
        const game::PlayerId p2 = invSim.addPlayer("HeadTarget");
        invSim.stepTick(game::GameSimulation::FIXED_DT); // Sync broadphase AABBs after spawn

        // Fire Pulse Rifle right at P2's helmet (+0.72m above center -> Headshot = 75 dmg -> 25 HP left!)
        {
            game::PlayerInputCmd hsCmd{};
            hsCmd.tick = 1;
            hsCmd.yaw = 0.0f;
            hsCmd.pitch = 0.0f;
            hsCmd.weapon = game::WeaponType::PulseRifle;
            hsCmd.buttons = game::BTN_SHOOT;
            invSim.submitInput(p1, hsCmd);
            invSim.stepTick(game::GameSimulation::FIXED_DT);

            const auto* tSt = invSim.findPlayerState(p2);
            if (!tSt || !tSt->alive || std::abs(tSt->health - 25.0f) > 1.0f) {
                std::cerr << "[SmokeTest] Headshot 75 dmg failed! hp=" << (tSt ? tSt->health : -1.0f) << "\n";
                return 1;
            }
        }

        // Wait for Pulse Rifle 0.22s fire cooldown to clear before firing Gravity Gun
        for (int w = 0; w < 16; ++w) {
            game::PlayerInputCmd idle{};
            idle.tick = static_cast<std::uint32_t>(2 + w);
            invSim.submitInput(p1, idle);
            invSim.stepTick(game::GameSimulation::FIXED_DT);
        }

        // Test Gravity Shift 6s cooldown + Gravity Gun 30s cooldown + Global invert
        {
            game::PlayerInputCmd cmd{};
            cmd.tick = 20;
            cmd.yaw = 0.0f;
            cmd.pitch = 0.35f;
            cmd.weapon = game::WeaponType::GravityDisruptor;
            cmd.buttons = game::BTN_SHOOT | game::BTN_GRAVITY_SHIFT | game::BTN_INVERT_GLOBAL;
            invSim.submitInput(p1, cmd);
            invSim.stepTick(game::GameSimulation::FIXED_DT);

            const auto* st1 = invSim.findPlayerState(p1);
            if (!st1 || st1->gravityGunCooldownRatio < 0.95f || st1->gravityShiftCooldownRatio < 0.90f) {
                std::cerr << "[SmokeTest] Gravity Gun/Shift cooldown failed! gun="
                          << (st1 ? st1->gravityGunCooldownRatio : 0.0f)
                          << " shift=" << (st1 ? st1->gravityShiftCooldownRatio : 0.0f) << "\n";
                return 1;
            }
        }

        // Empty 25-round Pulse Rifle magazine -> must auto-reload and refill back to 25!
        std::uint32_t tk = 21;
        bool sawReload = false;
        for (int s = 0; s < 560; ++s) {
            game::PlayerInputCmd pCmd{};
            pCmd.tick = tk++;
            pCmd.yaw = 1.57f;
            pCmd.weapon = game::WeaponType::PulseRifle;
            pCmd.buttons = sawReload ? 0 : game::BTN_SHOOT;
            invSim.submitInput(p1, pCmd);
            invSim.stepTick(game::GameSimulation::FIXED_DT);
            if (const auto* pst = invSim.findPlayerState(p1)) {
                if (pst->pulseReloadRatio > 0.1f && pst->pulseAmmo == 0) sawReload = true;
                if (sawReload && pst->pulseReloadRatio <= 0.01f && pst->pulseAmmo == game::GameSimulation::PULSE_MAG_SIZE) {
                    break;
                }
            }
        }
        const auto* stReloaded = invSim.findPlayerState(p1);
        if (!sawReload || !stReloaded || stReloaded->pulseAmmo != game::GameSimulation::PULSE_MAG_SIZE) {
            std::cerr << "[SmokeTest] Pulse Rifle 25-round reload failed! sawReload=" << sawReload
                      << " ammo=" << (stReloaded ? static_cast<int>(stReloaded->pulseAmmo) : -1) << "\n";
            return 1;
        }

        // Add a third player while global gravity is inverted -> must spawn on ceiling (~y=14.8m, up=-Y)!
        const game::PlayerId p3 = invSim.addPlayer("CeilingSpawn");
        const auto* st3 = invSim.findPlayerState(p3);
        const float upY = st3 ? st3->gravityBasis.rotate(phys3d::Vec3::unitY()).y : 1.0f;
        if (!st3 || st3->position.y < 13.5f || upY > -0.9f) {
            std::cerr << "[SmokeTest] Inverted ceiling spawn failed! y="
                      << (st3 ? st3->position.y : 0.0f) << " upY=" << upY << "\n";
            return 1;
        }

        // Verify Sniper Mode 1-Shot Instant Kill (even on body hit!)
        game::GameSimulation snipeSim;
        game::MatchSettings snipeCfg;
        snipeCfg.randomMutators = false;
        snipeCfg.initialMutator = game::RoundMutator::SniperMode;
        snipeSim.setMatchSettings(snipeCfg);
        snipeSim.loadMap(invMap);
        const game::PlayerId s1 = snipeSim.addPlayer("Sniper");
        const game::PlayerId s2 = snipeSim.addPlayer("Target");
        snipeSim.stepTick(game::GameSimulation::FIXED_DT); // Sync broadphase AABBs after spawn
        game::PlayerInputCmd snipeCmd{};
        snipeCmd.tick = 1;
        snipeCmd.yaw = 0.0f;
        snipeCmd.pitch = -0.09f; // Bodyshot -> must STILL instant-kill!
        snipeCmd.weapon = game::WeaponType::PulseRifle;
        snipeCmd.buttons = game::BTN_SHOOT;
        snipeSim.submitInput(s1, snipeCmd);
        snipeSim.stepTick(game::GameSimulation::FIXED_DT);
        const auto* s2St = snipeSim.findPlayerState(s2);
        if (!s2St || s2St->alive || s2St->deaths < 1) {
            std::cerr << "[SmokeTest] Sniper 1-shot kill failed!\n";
            return 1;
        }
    }

    // 2h) Keybindings save/load roundtrip & gaming mouse preset verification
    {
        game::InputManager imSave;
        imSave.applyGamingMousePreset();
        imSave.setBinding(game::BindAction::JumpGlide, game::InputBinding::key(SDL_SCANCODE_V));
        const std::string tmpCfg = "/tmp/phys3d_keybinds_test.cfg";
        if (!imSave.saveBindingsToFile(tmpCfg)) {
            std::cerr << "[SmokeTest] Keybinds save failed.\n";
            return 1;
        }
        game::InputManager imLoad;
        if (!imLoad.loadBindingsFromFile(tmpCfg)) {
            std::cerr << "[SmokeTest] Keybinds load failed.\n";
            return 1;
        }
        std::error_code ec;
        std::filesystem::remove(tmpCfg, ec);
        if (!imLoad.binding(game::BindAction::AirDash).isMouse ||
            imLoad.binding(game::BindAction::AirDash).mouseButton != SDL_BUTTON_X1 ||
            imLoad.binding(game::BindAction::JumpGlide).isMouse ||
            imLoad.binding(game::BindAction::JumpGlide).scancode != SDL_SCANCODE_V) {
            std::cerr << "[SmokeTest] Keybinds roundtrip mismatch.\n";
            return 1;
        }
    }

    // 3. Real ENet Listen Server + 1 AI Bot + Remote Client loopback test with 60ms latency + 5% loss
    game::net::NetServer server;
    game::MatchSettings lanCfg;
    lanCfg.gameMode = game::GameModeType::Deathmatch;
    lanCfg.scoreLimit = 10;
    lanCfg.randomMutators = false;
    lanCfg.initialMutator = game::RoundMutator::InfiniteGrapple;
    lanCfg.botCount = 1;
    if (!server.start(17777, "SmokeTestHost", cubeMap, 8, false, lanCfg)) {
        std::cerr << "[SmokeTest] NetServer failed to start.\n";
        return 1;
    }
    const game::PlayerId hostId = server.addLocalPlayer("Host");

    game::net::NetClient client;
    client.simConfig().oneWayLatencyMs = 60.0f;
    client.simConfig().jitterMs = 10.0f;
    client.simConfig().packetLossPct = 5.0f;
    if (!client.connect("127.0.0.1", 17777, "Client")) {
        std::cerr << "[SmokeTest] NetClient failed to initiate connect.\n";
        return 1;
    }

    bool clientReady = false;
    bool gotThreePlayers = false;
    bool interpOk = false;
    for (int step = 0; step < 180; ++step) {
        game::PlayerInputCmd hostCmd{};
        hostCmd.tick = static_cast<std::uint32_t>(step + 1);
        hostCmd.moveForward = 1.0f;
        if (step >= 30 && step <= 45) hostCmd.buttons |= game::BTN_GRAPPLE;
        server.submitLocalInput(hostCmd);

        if (client.isConnected() && client.hasMap()) {
            clientReady = true;
            game::PlayerInputCmd cliCmd{};
            cliCmd.moveForward = (step < 110) ? 1.0f : 0.0f;
            if (step == 50) { cliCmd.weapon = game::WeaponType::PulseRifle; cliCmd.buttons = game::BTN_SHOOT; }
            if (step == 70) { cliCmd.weapon = game::WeaponType::RocketLauncher; cliCmd.buttons = game::BTN_SHOOT; }
            if (step == 90) { cliCmd.weapon = game::WeaponType::GravityDisruptor; cliCmd.buttons = game::BTN_SHOOT; }
            if (step == 80) cliCmd.buttons |= game::BTN_JUMP;
            if (step == 95) cliCmd.buttons |= game::BTN_GRAVITY_VORTEX;
            client.stepLocalInput(cliCmd, game::GameSimulation::FIXED_DT);
        }

        server.update(game::GameSimulation::FIXED_DT);
        client.update(game::GameSimulation::FIXED_DT);

        if (client.hasSnapshot() && client.currentSnapshot().players.size() == 3) {
            gotThreePlayers = true;
            const game::WorldSnapshot* sA = nullptr;
            const game::WorldSnapshot* sB = nullptr;
            float alpha = 0.0f;
            interpOk = client.sampleInterpolatedSnapshots(sA, sB, alpha);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    const auto* srvClientState = server.sim().findPlayerState(client.localPlayerId());
    const float predDrift = srvClientState
        ? phys3d::distance(client.predictedLocalPosition(), srvClientState->position)
        : 999.0f;

    const bool okBase = clientReady && gotThreePlayers && interpOk &&
                        hostId != game::INVALID_PLAYER_ID &&
                        client.localPlayerId() != game::INVALID_PLAYER_ID &&
                        server.sim().botCount() == 1 &&
                        client.mapData().name == cubeMap.name &&
                        client.currentSnapshot().activeMutator == game::RoundMutator::InfiniteGrapple &&
                        client.predictionStats().lastAckTick > 0 &&
                        predDrift < 1.5f;

    // 3b. Verify LAN Round Restart synchronization (remote client automatically enters Round 2 without deco/reco!)
    const std::uint16_t roundBefore = client.currentSnapshot().roundId;
    server.simMutable().reset(true);
    for (int step = 0; step < 30; ++step) {
        server.update(game::GameSimulation::FIXED_DT);
        client.update(game::GameSimulation::FIXED_DT);
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
    }
    const bool roundSyncedOk = (client.currentSnapshot().roundId == roundBefore + 1) &&
                               (client.currentSnapshot().players.size() == 3);

    // 3c. Verify clean disconnect removes client immediately from server & snapshot (no ghost models / Tab leftovers!)
    const game::PlayerId disconnectedId = client.localPlayerId();
    client.disconnect();
    for (int step = 0; step < 20; ++step) {
        server.update(game::GameSimulation::FIXED_DT);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    bool ghostFound = false;
    for (const auto& pl : server.latestSnapshot().players) {
        if (pl.id == disconnectedId) ghostFound = true;
    }
    const bool disconnectCleanOk = !ghostFound && server.sim().playerCount() == 2;

    const bool ok = okBase && roundSyncedOk && disconnectCleanOk;

    std::cout << "[SmokeTest] ENet+RoundSync+CleanDeco+Sniper OK=" << (ok ? "YES" : "NO")
              << " | serverTick=" << server.sim().tick()
              << " | roundSync=" << (roundSyncedOk ? "YES" : "NO")
              << " | cleanDeco=" << (disconnectCleanOk ? "YES" : "NO")
              << " | ackTick=" << client.predictionStats().lastAckTick
              << " | predDrift=" << predDrift << "m\n";

    server.stop();
    return ok ? 0 : 1;
}

struct TutorialState {
    static constexpr int TOTAL_STEPS = 9;
    bool active{false};
    int step{0};               // 0..8 = active lessons, 9 = completed!
    float completeFlash{0.0f}; // Brief emerald celebration before advancing
    bool stepCleared{false};

    // Per-step progress trackers
    phys3d::Vec3 lastPos{0.0f, 1.8f, 22.0f};
    bool hasLastPos{false};
    float movedDistance{0.0f};
    bool sprinted{false};
    bool switchedWeapon{false};
    bool firedWeapon{false};
    game::WeaponType initialWeapon{game::WeaponType::PulseRifle};

    void start(game::WeaponType curWeapon) {
        active = true;
        step = 0;
        completeFlash = 0.0f;
        stepCleared = false;
        hasLastPos = false;
        movedDistance = 0.0f;
        sprinted = false;
        switchedWeapon = false;
        firedWeapon = false;
        initialWeapon = curWeapon;
    }

    void stop() {
        active = false;
    }

    void advanceNow(game::WeaponType curWeapon) {
        if (step < TOTAL_STEPS) {
            ++step;
        }
        stepCleared = false;
        completeFlash = 0.0f;
        movedDistance = 0.0f;
        sprinted = false;
        switchedWeapon = false;
        firedWeapon = false;
        initialWeapon = curWeapon;
    }

    void update(
        const game::FrameInput& input,
        const game::WorldSnapshot& snap,
        game::PlayerId localId,
        game::WeaponType curWeapon,
        float dt
    ) {
        if (!active || step >= TOTAL_STEPS) return;

        if (stepCleared) {
            completeFlash -= dt;
            if (completeFlash <= 0.0f) {
                advanceNow(curWeapon);
            }
            return;
        }

        const game::PlayerNetState* me = nullptr;
        for (const auto& p : snap.players) {
            if (p.id == localId) { me = &p; break; }
        }
        if (!me) return;

        float frameDist = 0.0f;
        if (hasLastPos) {
            frameDist = phys3d::distance(me->position, lastPos);
        }
        lastPos = me->position;
        hasLastPos = true;

        bool done = false;
        switch (step) {
            case 0: // Movement & Sprint
                if (frameDist < 5.0f) movedDistance += frameDist;
                if (input.sprint && frameDist > 0.01f) sprinted = true;
                done = (movedDistance >= 4.5f) || (sprinted && movedDistance >= 2.0f);
                break;
            case 1: // Air Dash (Ctrl)
                done = (me->dashCooldownRatio > 0.05f) || input.dashPressed;
                break;
            case 2: // Grappling Hook (A / Q)
                done = me->grappleActive;
                break;
            case 3: // Glider / Planeur (Hold SPACE in mid-air)
                done = me->gliding;
                break;
            case 4: // 3 Weapons & Recoil
                if (curWeapon != initialWeapon || input.weaponSelect != 0 || input.weaponWheelDelta != 0) {
                    switchedWeapon = true;
                }
                if (input.shootPressed || input.shootHeld || me->weaponCooldownRatio > 0.05f) {
                    firedWeapon = true;
                }
                done = switchedWeapon && firedWeapon;
                break;
            case 5: // Knife / Melee (F or Middle Click)
                done = (me->meleeCooldownRatio > 0.05f) || input.meleePressed;
                break;
            case 6: // Teleporters & Power-ups
                done = (me->speedBoostTimer > 0.1f) || (me->staminaBoostTimer > 0.1f) ||
                       (me->healFlash > 0.15f) || (frameDist > 6.0f);
                break;
            case 7: // Gravity Manipulation (Gravity Shift, Gravity Well 3s, Global Invert/Moon)
                done = input.gravityShiftPressed || input.raycastPushPressed ||
                       input.gravityVortexPressed || input.invertGlobalGravityPressed ||
                       input.toggleGravityPressed || (snap.globalGravityCooldown > 0.5f) ||
                       (me->gravityBasis.rotate(phys3d::Vec3::unitY()).y < 0.7f);
                break;
            case 8: // Combat, Killstreaks & Scoreboard
                done = (me->kills >= 1);
                break;
            default:
                break;
        }

        if (done) {
            stepCleared = true;
            completeFlash = 0.85f;
        }
    }
};

void drawTutorialOverlay(const game::ui::UiFonts& fonts, const TutorialState& tut) {
    if (!tut.active) return;
    using namespace game::ui;

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs |
                                   ImGuiWindowFlags_NoSavedSettings;

    ImGui::SetNextWindowPos(ImVec2(16.0f, 16.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(400.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.86f);

    if (ImGui::Begin("##TutorialCard", nullptr, flags)) {
        const bool finished = (tut.step >= TutorialState::TOTAL_STEPS);
        const ImVec4 accent = (finished || tut.stepCleared) ? Palette::Emerald : Palette::Cyan;
        drawCardTopAccent(accent, 3.0f);

        ImGui::PushFont(fonts.bold);
        ImGui::TextColored(accent, finished ? "TUTORIEL TERMINE !" : "TUTORIEL INTERACTIF");
        ImGui::PopFont();
        ImGui::SameLine();
        char stepBadge[32]{};
        if (finished) {
            std::snprintf(stepBadge, sizeof(stepBadge), "9 / 9 VALIDE");
        } else {
            std::snprintf(stepBadge, sizeof(stepBadge), "ETAPE %d / %d", tut.step + 1, TutorialState::TOTAL_STEPS);
        }
        drawPillBadge(fonts, stepBadge, accent);

        const float prog = static_cast<float>(std::min(tut.step + (tut.stepCleared ? 1 : 0), TutorialState::TOTAL_STEPS))
                         / static_cast<float>(TutorialState::TOTAL_STEPS);
        ImGui::ProgressBar(prog, ImVec2(-1.0f, 5.0f), "");
        ImGui::Dummy(ImVec2(0.0f, 4.0f));

        if (finished) {
            ImGui::TextWrapped("Bravo ! Vous maitrisez toutes les mecaniques de Phys3D Arena.");
            ImGui::Dummy(ImVec2(0.0f, 4.0f));
            ImGui::PushFont(fonts.small);
            ImGui::TextColored(Palette::TextMuted, "Continuez a vous entrainer librement ici, ou appuyez sur Echap pour retourner au Menu Principal et lancer une partie LAN ou Solo !");
            ImGui::PopFont();
        } else {
            struct Lesson {
                const char* title;
                const char* keys;
                const char* desc;
                const char* tip;
            };
            static const Lesson lessons[TutorialState::TOTAL_STEPS] = {
                {
                    "1. Deplacements & Sprint",
                    "ZQSD / WASD  +  Shift",
                    "Deplacez-vous dans l'arene et maintenez Shift pour sprinter (consomme de la stamina, barre bleue en bas a gauche).",
                    "Astuce : les plateformes mobiles vertes vous transportent automatiquement !"
                },
                {
                    "2. Air Dash Directionnel",
                    "Ctrl Gauche",
                    "Appuyez sur Ctrl Gauche pour faire un dash brusque dans votre direction (au sol ou en plein vol, coute 25 stamina).",
                    "Astuce : annule votre vitesse de chute et permet d'esquiver les roquettes !"
                },
                {
                    "3. Grappin Physique",
                    "A (AZERTY) / Q (QWERTY)",
                    "Visez une poutre doree au plafond ou un mur, maintenez A (ou Q) pour vous balancer, puis appuyez sur Espace pour un saut-catapulte !",
                    "Astuce : combinez Grappin -> Air Dash pour traverser toute l'arene."
                },
                {
                    "4. Planeur (Vol Plane)",
                    "Maintenir Espace en l'air",
                    "Sautez sur le tremplin orange (a droite) ou depuis une hauteur, puis maintenez Espace en descendant pour deployer le planeur !",
                    "Astuce : conserve votre elan, 0 degat de chute, recharge de 4s a la fermeture."
                },
                {
                    "5. Arsenal 3 Armes & Rocket Jump",
                    "1 / 2 / 3 (ou Molette)  +  Clic Gauche",
                    "Changez d'arme puis tirez ! [1] Pulse Rifle laser, [2] Rocket Launcher (propulse par le recul !), [3] Gravity Gun.",
                    "Astuce : tirez une roquette [2] vers le sol en sautant pour vous propulser !"
                },
                {
                    "6. Couteau & Bidons Explosifs",
                    "F  ou  Clic Molette",
                    "Donnez un coup de couteau rapide (55 PV de face, 100 PV one-shot dans le dos !). Faites exploser les bidons rouges ou brisez un mur orange.",
                    "Astuce : les bidons explosent en chaine et brisent les ponts destructibles !"
                },
                {
                    "7. Teleporteurs & Bonus",
                    "Portail Cyan  •  Bonus Flottants",
                    "Ramassez un bonus flottant devant vous (Vitesse +45%, Stamina Max, Soin) ou traversez le portail cyan a gauche !",
                    "Astuce : les portails conservent votre vitesse et teleporteront aussi vos roquettes !"
                },
                {
                    "8. Manipulation de la Gravite",
                    "Clic Molette / V  •  C  •  B / G  •  X",
                    "Visez un mur ou le plafond + Clic Molette (ou V) pour marcher dessus (aucun degat de chute !). C = Puits de Gravite (3s), B = Inverser, G = Lune, X = Reset.",
                    "Astuce : inverser la gravite [B] fait ecraser les spheres d'acier sur les ennemis !"
                },
                {
                    "9. Combat, Killstreaks & Scores",
                    "Eliminez le Bot  •  Tab (Scores)  •  R",
                    "Eliminez Bot_Alpha au fond du hall ! En partie : 3 kills = Momentum (+15% vit.), 5 kills = Arme+ et [R] Salve de 3 roquettes Overdrive !",
                    "Astuce : maintenez Tab a tout moment pour voir Kills, Series et Ping."
                }
            };

            const Lesson& L = lessons[tut.step];
            ImGui::PushFont(fonts.bold);
            ImGui::TextColored(Palette::TextPrimary, "%s", L.title);
            ImGui::PopFont();
            drawPillBadge(fonts, L.keys, Palette::Gold);
            ImGui::Dummy(ImVec2(0.0f, 3.0f));
            ImGui::TextWrapped("%s", L.desc);
            ImGui::Dummy(ImVec2(0.0f, 4.0f));
            ImGui::PushFont(fonts.small);
            if (tut.stepCleared) {
                ImGui::TextColored(Palette::Emerald, ">>> ETAPE VALIDEE ! Passage a la suite... <<<");
            } else {
                ImGui::TextColored(Palette::TextMuted, "%s", L.tip);
                ImGui::Dummy(ImVec2(0.0f, 2.0f));
                ImGui::TextColored(ImVec4(0.50f, 0.58f, 0.70f, 0.90f), "Echap : Menu Pause (Passer l'etape / Quitter tutoriel)");
            }
            ImGui::PopFont();
        }
    }
    ImGui::End();
}

void drawKeybindsModal(
    const game::ui::UiFonts& fonts,
    game::InputManager& inputMgr,
    bool& openFlag,
    int width,
    int height
) {
    if (!openFlag) return;
    using namespace game::ui;

    drawBackdropVignette(width, height, 0.58f, 0.84f);

    const float winW = std::min(880.0f, static_cast<float>(width) - 48.0f);
    const float winH = std::min(600.0f, static_cast<float>(height) - 44.0f);
    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) * 0.5f, static_cast<float>(height) * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.95f);

    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse;
    if (ImGui::Begin("##KeybindsModal", nullptr, flags)) {
        if (!inputMgr.isRebinding() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            openFlag = false;
        }
        drawCardTopAccent(Palette::Cyan, 3.0f);

        ImGui::PushFont(fonts.heading);
        ImGui::TextColored(Palette::TextPrimary, "CONFIGURATION DES TOUCHES");
        ImGui::PopFont();
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2.0f);
        drawPillBadge(fonts, "CLAVIER & BOUTONS SOURIS", Palette::Cyan);

        ImGui::PushFont(fonts.small);
        if (inputMgr.isRebinding()) {
            ImGui::TextColored(Palette::Gold, ">>> Appuyez sur une touche clavier ou un bouton souris pour : %s  (Echap = annuler) <<<",
                               game::InputManager::actionLabel(inputMgr.rebindingAction()));
        } else {
            ImGui::TextColored(Palette::TextMuted, "Cliquez sur une touche pour la modifier (boutons lateraux Souris 4/5 & Clic Molette supportes). Sauvegarde auto.");
        }
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0.0f, 4.0f));

        const float listH = ImGui::GetContentRegionAvail().y - 54.0f;
        const float colW = (ImGui::GetContentRegionAvail().x - 16.0f) * 0.5f;

        auto drawBindRow = [&](game::BindAction act) {
            const bool waiting = inputMgr.isRebinding() && inputMgr.rebindingAction() == act;
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(waiting ? Palette::Gold : Palette::TextPrimary, "%s", game::InputManager::actionLabel(act));

            const float btnW = 148.0f;
            ImGui::SameLine(ImGui::GetContentRegionAvail().x - btnW + ImGui::GetCursorPosX());
            std::string btnLabel = waiting ? "> Appuyez... <" : inputMgr.bindingLabel(act);
            btnLabel += "##Bind_" + std::to_string(static_cast<int>(act));

            if (waiting) {
                if (accentButton(fonts, btnLabel.c_str(), ImVec2(btnW, 30.0f), Palette::Gold, true)) {
                    inputMgr.cancelRebind();
                }
            } else {
                const bool isMouse = inputMgr.binding(act).isMouse;
                if (accentButton(fonts, btnLabel.c_str(), ImVec2(btnW, 30.0f), isMouse ? Palette::Violet : Palette::Cyan, false)) {
                    inputMgr.beginRebind(act);
                }
            }
        };

        // Left column: Movement & Combat
        if (ImGui::BeginChild("##KeyColLeft", ImVec2(colW, listH), true)) {
            drawSectionHeader(fonts, "DEPLACEMENTS & COMBAT", Palette::Cyan);
            drawBindRow(game::BindAction::MoveForward);
            drawBindRow(game::BindAction::MoveBackward);
            drawBindRow(game::BindAction::MoveLeft);
            drawBindRow(game::BindAction::MoveRight);
            drawBindRow(game::BindAction::JumpGlide);
            drawBindRow(game::BindAction::Sprint);
            drawBindRow(game::BindAction::AirDash);
            drawBindRow(game::BindAction::Grapple);
            drawBindRow(game::BindAction::Shoot);
            drawBindRow(game::BindAction::Aim);
            drawBindRow(game::BindAction::Melee);
            drawBindRow(game::BindAction::ReloadKillstreak);
        }
        ImGui::EndChild();

        ImGui::SameLine(0.0f, 16.0f);

        // Right column: Gravity & Interface
        if (ImGui::BeginChild("##KeyColRight", ImVec2(colW, listH), true)) {
            drawSectionHeader(fonts, "GRAVITE & INTERFACE", Palette::Violet);
            drawBindRow(game::BindAction::GravityShift);
            drawBindRow(game::BindAction::GravityWell);
            drawBindRow(game::BindAction::GravityReset);
            drawBindRow(game::BindAction::InvertGlobal);
            drawBindRow(game::BindAction::ToggleMoon);
            drawBindRow(game::BindAction::Explode);
            drawBindRow(game::BindAction::Scoreboard);

            ImGui::Dummy(ImVec2(0.0f, 10.0f));
            drawSectionHeader(fonts, "TOUCHES FIXES", Palette::TextMuted);
            ImGui::PushFont(fonts.small);
            ImGui::TextColored(Palette::TextMuted, "1 / 2 / 3 / Molette  : Changer d'arme");
            ImGui::TextColored(Palette::TextMuted, "4 / 5 / 6            : Spawn Props (Solo)");
            ImGui::TextColored(Palette::TextMuted, "F2 / F3 / Echap      : Editeur / Reseau / Pause");
            ImGui::PopFont();
        }
        ImGui::EndChild();

        ImGui::Dummy(ImVec2(0.0f, 6.0f));
        const float footW = (ImGui::GetContentRegionAvail().x - 20.0f) / 3.0f;
        if (accentButton(fonts, "PAR DEFAUT", ImVec2(footW, 38.0f), Palette::Amber, false)) {
            inputMgr.cancelRebind();
            inputMgr.resetDefaultBindings();
        }
        ImGui::SameLine(0.0f, 10.0f);
        if (accentButton(fonts, "PRESET SOURIS (POUCE)", ImVec2(footW, 38.0f), Palette::Violet, false)) {
            inputMgr.cancelRebind();
            inputMgr.applyGamingMousePreset();
        }
        ImGui::SameLine(0.0f, 10.0f);
        if (accentButton(fonts, "FERMER", ImVec2(footW, 38.0f), Palette::Emerald, true)) {
            inputMgr.cancelRebind();
            openFlag = false;
        }
    }
    ImGui::End();
}

void drawSniperScopeHud(
    const game::ui::UiFonts& fonts,
    float scopeAlpha,
    float cdRatio,
    float reloadRatio,
    std::uint8_t ammo,
    bool isHeadshotFlash,
    float hitmarkerAlpha,
    int width,
    int height
) {
    if (scopeAlpha <= 0.05f) return;
    using namespace game::ui;

    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const float cx = static_cast<float>(width) * 0.5f;
    const float cy = static_cast<float>(height) * 0.5f;
    const float R = std::min(static_cast<float>(width), static_cast<float>(height)) * 0.42f;
    const float outerR = std::hypot(static_cast<float>(width), static_cast<float>(height));

    // 1. Opaque black vignette mask surrounding the circular scope aperture (64 radial quads)
    const ImU32 maskCol = toU32(ImVec4(0.01f, 0.02f, 0.04f, 0.97f * scopeAlpha));
    constexpr int SEGS = 64;
    for (int i = 0; i < SEGS; ++i) {
        const float a0 = (static_cast<float>(i) / SEGS) * phys3d::TWO_PI;
        const float a1 = (static_cast<float>(i + 1) / SEGS) * phys3d::TWO_PI;
        const ImVec2 p0(cx + std::cos(a0) * R, cy + std::sin(a0) * R);
        const ImVec2 p1(cx + std::cos(a1) * R, cy + std::sin(a1) * R);
        const ImVec2 q1(cx + std::cos(a1) * outerR, cy + std::sin(a1) * outerR);
        const ImVec2 q0(cx + std::cos(a0) * outerR, cy + std::sin(a0) * outerR);
        dl->AddQuadFilled(p0, p1, q1, q0, maskCol);
    }

    // 2. Subtle inner optical glass shading & double metallic bezel
    dl->AddCircle(ImVec2(cx, cy), R - 3.0f, toU32(ImVec4(0.02f, 0.06f, 0.10f, 0.48f * scopeAlpha)), 64, 7.0f);
    dl->AddCircle(ImVec2(cx, cy), R + 1.5f, toU32(Palette::Gold, 0.65f * scopeAlpha), 64, 2.2f);
    dl->AddCircle(ImVec2(cx, cy), R + 6.0f, toU32(ImVec4(0.14f, 0.18f, 0.25f, 0.90f * scopeAlpha)), 64, 5.0f);

    // 3. Precision Mil-Dot Crosshair & Thick Outer Stadia Posts
    const ImU32 hairCol = toU32(ImVec4(0.06f, 0.09f, 0.13f, 0.92f * scopeAlpha));
    const ImU32 glowCol = toU32(Palette::Cyan, 0.55f * scopeAlpha);
    const ImU32 postCol = toU32(ImVec4(0.02f, 0.03f, 0.05f, 0.96f * scopeAlpha));

    dl->AddLine(ImVec2(cx - R, cy), ImVec2(cx + R, cy), hairCol, 1.3f);
    dl->AddLine(ImVec2(cx, cy - R), ImVec2(cx, cy + R), hairCol, 1.3f);

    // Thick outer stadia bars (left, right, bottom)
    const float postStart = R * 0.40f;
    dl->AddLine(ImVec2(cx - R, cy), ImVec2(cx - postStart, cy), postCol, 4.2f);
    dl->AddLine(ImVec2(cx + postStart, cy), ImVec2(cx + R, cy), postCol, 4.2f);
    dl->AddLine(ImVec2(cx, cy + postStart), ImVec2(cx, cy + R), postCol, 4.2f);

    // Mil-dot rangefinder ticks
    for (int k = 1; k <= 4; ++k) {
        const float off = R * (0.085f * static_cast<float>(k));
        const float tick = (k % 2 == 0) ? 7.5f : 4.5f;
        dl->AddLine(ImVec2(cx - off, cy - tick), ImVec2(cx - off, cy + tick), hairCol, 1.6f);
        dl->AddLine(ImVec2(cx + off, cy - tick), ImVec2(cx + off, cy + tick), hairCol, 1.6f);
        dl->AddLine(ImVec2(cx - tick, cy - off), ImVec2(cx + tick, cy - off), hairCol, 1.6f);
        dl->AddLine(ImVec2(cx - tick, cy + off), ImVec2(cx + tick, cy + off), hairCol, 1.6f);
        dl->AddCircleFilled(ImVec2(cx - off, cy), 1.8f, glowCol);
        dl->AddCircleFilled(ImVec2(cx + off, cy), 1.8f, glowCol);
        dl->AddCircleFilled(ImVec2(cx, cy + off), 1.8f, glowCol);
    }

    // Precision central illuminated dot
    dl->AddCircleFilled(ImVec2(cx, cy), 3.6f, toU32(Palette::Coral, 0.35f * scopeAlpha));
    dl->AddCircleFilled(ImVec2(cx, cy), 2.1f, toU32(Palette::Coral, 0.98f * scopeAlpha));

    // Hitmarker X inside the scope!
    if (hitmarkerAlpha > 0.02f) {
        const ImU32 hmCol = toU32(isHeadshotFlash ? Palette::Gold : Palette::Coral, hitmarkerAlpha);
        const float a = 7.0f;
        const float b = 17.0f;
        dl->AddLine(ImVec2(cx - b, cy - b), ImVec2(cx - a, cy - a), hmCol, 2.5f);
        dl->AddLine(ImVec2(cx + a, cy - a), ImVec2(cx + b, cy - b), hmCol, 2.5f);
        dl->AddLine(ImVec2(cx - b, cy + b), ImVec2(cx - a, cy + a), hmCol, 2.5f);
        dl->AddLine(ImVec2(cx + a, cy + a), ImVec2(cx + b, cy + b), hmCol, 2.5f);
    }

    // Bolt-action cycle / reload arc around center
    const float busyRatio = std::max(reloadRatio, cdRatio);
    if (busyRatio > 0.02f) {
        const float arcR = 26.0f;
        dl->PathArcTo(ImVec2(cx, cy), arcR, -phys3d::HALF_PI, -phys3d::HALF_PI + phys3d::TWO_PI * (1.0f - busyRatio), 28);
        dl->PathStroke(toU32(reloadRatio > 0.02f ? Palette::Amber : Palette::Gold, 0.85f * scopeAlpha), 0, 2.4f);
    }

    // Optical telemetry readout inside bottom rim of lens
    ImGui::PushFont(fonts.small);
    const char* zoomTxt = "OPTIC 3.4x  •  1-SHOT";
    char ammoTxt[48]{};
    if (reloadRatio > 0.02f) {
        std::snprintf(ammoTxt, sizeof(ammoTxt), "RECHARGEMENT %.1fs", reloadRatio * game::GameSimulation::SNIPER_RELOAD_TIME);
    } else {
        std::snprintf(ammoTxt, sizeof(ammoTxt), "SNIPER %u/%d", static_cast<unsigned>(ammo), game::GameSimulation::SNIPER_MAG_SIZE);
    }
    const ImVec2 zSz = ImGui::CalcTextSize(zoomTxt);
    const ImVec2 aSz = ImGui::CalcTextSize(ammoTxt);
    dl->AddText(ImVec2(cx - R * 0.66f, cy + R * 0.56f), toU32(Palette::Cyan, 0.85f * scopeAlpha), zoomTxt);
    dl->AddText(ImVec2(cx + R * 0.66f - aSz.x, cy + R * 0.56f), toU32(reloadRatio > 0.02f ? Palette::Amber : Palette::Gold, 0.90f * scopeAlpha), ammoTxt);
    (void)zSz;
    ImGui::PopFont();
}

void drawWeaponBarHud(
    const game::ui::UiFonts& fonts,
    const game::InputManager& inputMgr,
    game::WeaponType activeWeapon,
    float cdRatio,
    float dashCdRatio,
    float meleeCdRatio,
    float glideCdRatio,
    float gravShiftCdRatio,
    float gravGunCdRatio,
    std::uint8_t pulseAmmo,
    float pulseReloadRatio,
    bool sniperMode,
    bool carryingOddball,
    bool weaponUpgraded,
    bool grappleActive,
    bool gliding,
    int width,
    int height,
    bool soloHint
) {
    using namespace game::ui;
    const ImGuiWindowFlags hudFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs |
                                      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground;

    const float totalW = 630.0f;
    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) * 0.5f, static_cast<float>(height) - 12.0f), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(totalW, 0.0f), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 4.0f));
    if (ImGui::Begin("##WeaponBarHUD", nullptr, hudFlags)) {
        // Top row: 5 dynamic ability chips showing the player's actual custom keybinds!
        const float chipW = (totalW - 44.0f) / 5.0f;
        const std::string kDash    = "[" + inputMgr.bindingLabel(game::BindAction::AirDash) + "]";
        const std::string kMelee   = "[" + inputMgr.bindingLabel(game::BindAction::Melee) + "]";
        const std::string kGlide   = "[" + inputMgr.bindingLabel(game::BindAction::JumpGlide) + "]";
        const std::string kGrapple = "[" + inputMgr.bindingLabel(game::BindAction::Grapple) + "]";
        const std::string kGShift  = "[" + inputMgr.bindingLabel(game::BindAction::GravityShift) + "]";

        drawAbilityChip(fonts, kDash.c_str(), "Dash", false, dashCdRatio, dashCdRatio * game::GameSimulation::AIR_DASH_COOLDOWN, Palette::Cyan, chipW);
        ImGui::SameLine(0.0f, 7.0f);
        drawAbilityChip(fonts, kMelee.c_str(), "Lame", false, meleeCdRatio, meleeCdRatio * game::GameSimulation::MELEE_COOLDOWN, Palette::TextPrimary, chipW);
        ImGui::SameLine(0.0f, 7.0f);
        drawAbilityChip(fonts, kGlide.c_str(), "Planeur", gliding, glideCdRatio, glideCdRatio * game::GameSimulation::GLIDE_COOLDOWN, Palette::Cyan, chipW);
        ImGui::SameLine(0.0f, 7.0f);
        drawAbilityChip(fonts, kGrapple.c_str(), "Grappin", grappleActive, 0.0f, 0.0f, Palette::Emerald, chipW);
        ImGui::SameLine(0.0f, 7.0f);
        drawAbilityChip(fonts, kGShift.c_str(), "GravShift", false, gravShiftCdRatio, gravShiftCdRatio * game::GameSimulation::GRAVITY_SHIFT_COOLDOWN, Palette::Violet, chipW);

        ImGui::Dummy(ImVec2(0.0f, 2.0f));

        // Bottom row: 3 stylized weapon cards (or Oddball carrier notice)
        if (carryingOddball) {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = totalW - 14.0f;
            const float h = 48.0f;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), toU32(ImVec4(0.28f, 0.20f, 0.04f, 0.90f)), 10.0f);
            dl->AddRect(p, ImVec2(p.x + w, p.y + h), toU32(Palette::Gold, 0.95f), 10.0f, 0, 2.0f);
            ImGui::PushFont(fonts.bold);
            const char* msg = "ORBE PORTE — Tir bloque (Grappin, Dash, Planeur & Lame actifs !)";
            const ImVec2 ts = ImGui::CalcTextSize(msg);
            dl->AddText(ImVec2(p.x + (w - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f), toU32(Palette::Gold), msg);
            ImGui::PopFont();
            ImGui::Dummy(ImVec2(w, h));
        } else {
            const float cardW = (totalW - 30.0f) / 3.0f;
            const int magMax = sniperMode ? game::GameSimulation::SNIPER_MAG_SIZE : game::GameSimulation::PULSE_MAG_SIZE;
            const float relDur = sniperMode ? game::GameSimulation::SNIPER_RELOAD_TIME : game::GameSimulation::PULSE_RELOAD_TIME;
            char pulseLabel[32]{};
            if (pulseReloadRatio > 0.01f) {
                std::snprintf(pulseLabel, sizeof(pulseLabel), "RECH. %.1fs", pulseReloadRatio * relDur);
            } else if (sniperMode) {
                std::snprintf(pulseLabel, sizeof(pulseLabel), "SNIPER %u/%d", static_cast<unsigned>(pulseAmmo), magMax);
            } else {
                std::snprintf(pulseLabel, sizeof(pulseLabel), "%s %u/%d", weaponUpgraded ? "PULSE+" : "PULSE",
                              static_cast<unsigned>(pulseAmmo), magMax);
            }
            const float pulseBarCd = (pulseReloadRatio > 0.01f) ? pulseReloadRatio : (activeWeapon == game::WeaponType::PulseRifle ? cdRatio : 0.0f);
            const ImVec4 pulseCol = (pulseReloadRatio > 0.01f || pulseAmmo <= (sniperMode ? 1 : 5))
                ? Palette::Amber
                : (sniperMode ? Palette::Gold : Palette::Cyan);
            drawWeaponSlotCard(fonts, "1", pulseLabel, activeWeapon == game::WeaponType::PulseRifle, (weaponUpgraded || sniperMode) && pulseReloadRatio <= 0.01f, pulseCol, pulseBarCd, cardW);
            ImGui::SameLine(0.0f, 8.0f);
            drawWeaponSlotCard(fonts, "2", weaponUpgraded ? "ROCKET+" : "ROCKET", activeWeapon == game::WeaponType::RocketLauncher, weaponUpgraded, Palette::Amber, activeWeapon == game::WeaponType::RocketLauncher ? cdRatio : 0.0f, cardW);
            ImGui::SameLine(0.0f, 8.0f);
            char gravLabel[32]{};
            if (gravGunCdRatio > 0.01f) {
                std::snprintf(gravLabel, sizeof(gravLabel), "GRAV %.1fs", gravGunCdRatio * game::GameSimulation::GRAVITY_GUN_COOLDOWN);
            } else {
                std::snprintf(gravLabel, sizeof(gravLabel), "%s", weaponUpgraded ? "GRAV+" : "GRAVITY");
            }
            const float gravBarCd = std::max(gravGunCdRatio, activeWeapon == game::WeaponType::GravityDisruptor ? cdRatio : 0.0f);
            drawWeaponSlotCard(fonts, "3", gravLabel, activeWeapon == game::WeaponType::GravityDisruptor, weaponUpgraded && gravGunCdRatio <= 0.01f, Palette::Violet, gravBarCd, cardW);
        }

        ImGui::PushFont(fonts.small);
        const std::string hintStr =
            inputMgr.bindingLabel(game::BindAction::Aim) + (sniperMode ? ": Lunette  |  " : ": Viser  |  ") +
            inputMgr.bindingLabel(game::BindAction::ReloadKillstreak) + ": Recharger  |  " +
            inputMgr.bindingLabel(game::BindAction::GravityWell) + ": Puits 3s  |  " +
            inputMgr.bindingLabel(game::BindAction::Scoreboard) + ": Scores  |  Esc: Pause" +
            (soloHint ? "  |  F2: Edit" : "");
        const ImVec2 hs = ImGui::CalcTextSize(hintStr.c_str());
        ImGui::SetCursorPosX(std::max(0.0f, (totalW - hs.x) * 0.5f));
        ImGui::TextColored(ImVec4(0.75f, 0.82f, 0.92f, 0.85f), "%s", hintStr.c_str());
        ImGui::PopFont();
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

void drawTopCompass(
    const game::ui::UiFonts& fonts,
    const game::WorldSnapshot& snap,
    const game::Camera& camera,
    game::PlayerId localId,
    int width
) {
    using namespace game::ui;

    const float compW = std::min(460.0f, static_cast<float>(width) - 420.0f);
    if (compW < 220.0f) return;
    const float compH = 38.0f;
    const float left = (static_cast<float>(width) - compW) * 0.5f;
    const float top = 10.0f;
    const float centerX = left + compW * 0.5f;

    ImDrawList* dl = ImGui::GetForegroundDrawList();

    // Obsidian Glass bar background + border + subtle top cyan highlight
    dl->AddRectFilled(ImVec2(left, top), ImVec2(left + compW, top + compH), toU32(Palette::BgDeep, 0.80f), 10.0f);
    dl->AddRect(ImVec2(left, top), ImVec2(left + compW, top + compH), toU32(Palette::Cyan, 0.34f), 10.0f, 0, 1.2f);
    dl->AddRectFilledMultiColor(
        ImVec2(left + 12.0f, top),
        ImVec2(left + compW - 12.0f, top + 2.0f),
        toU32(Palette::Cyan, 0.15f), toU32(Palette::Cyan, 0.75f),
        toU32(Palette::Cyan, 0.75f), toU32(Palette::Cyan, 0.15f)
    );

    // Compute live player heading in degrees [0, 360) (0 = N (-Z), 90 = E (+X), 180 = S (+Z), 270 = O (-X))
    float headingDeg = std::fmod(camera.yaw() * phys3d::RAD_TO_DEG, 360.0f);
    if (headingDeg < 0.0f) headingDeg += 360.0f;

    constexpr float HALF_FOV_DEG = 75.0f;
    const float pxPerDeg = (compW - 28.0f) / (HALF_FOV_DEG * 2.0f);

    dl->PushClipRect(ImVec2(left + 6.0f, top + 2.0f), ImVec2(left + compW - 6.0f, top + compH - 2.0f), true);

    // Tick marks every 15 deg + cardinal/intercardinal labels
    const int baseStep = static_cast<int>(std::floor((headingDeg - HALF_FOV_DEG) / 15.0f)) * 15;
    for (int deg = baseStep; deg <= static_cast<int>(headingDeg + HALF_FOV_DEG) + 15; deg += 15) {
        const float relDeg = static_cast<float>(deg) - headingDeg;
        if (std::abs(relDeg) > HALF_FOV_DEG + 4.0f) continue;

        const float x = centerX + relDeg * pxPerDeg;
        const float edgeFade = phys3d::clamp(1.0f - (std::abs(relDeg) / (HALF_FOV_DEG + 2.0f)), 0.12f, 1.0f);
        int normDeg = deg % 360;
        if (normDeg < 0) normDeg += 360;

        const char* label = nullptr;
        bool major = false;
        if (normDeg == 0)        { label = "N";  major = true; }
        else if (normDeg == 45)  { label = "NE"; }
        else if (normDeg == 90)  { label = "E";  major = true; }
        else if (normDeg == 135) { label = "SE"; }
        else if (normDeg == 180) { label = "S";  major = true; }
        else if (normDeg == 225) { label = "SO"; }
        else if (normDeg == 270) { label = "O";  major = true; }
        else if (normDeg == 315) { label = "NO"; }

        if (label) {
            ImGui::PushFont(major ? fonts.bold : fonts.small);
            const ImVec2 ts = ImGui::CalcTextSize(label);
            const ImVec4 col = (normDeg == 0) ? Palette::Cyan : (major ? Palette::TextPrimary : Palette::TextMuted);
            dl->AddText(ImVec2(x - ts.x * 0.5f, top + (major ? 6.0f : 9.0f)), toU32(col, edgeFade), label);
            ImGui::PopFont();
            dl->AddLine(ImVec2(x, top + compH - 7.0f), ImVec2(x, top + compH - 2.0f), toU32(col, edgeFade * 0.75f), 1.4f);
        } else {
            dl->AddLine(ImVec2(x, top + compH - 6.0f), ImVec2(x, top + compH - 2.0f), toU32(Palette::TextMuted, edgeFade * 0.45f), 1.0f);
        }
    }

    // Tactical radar blips: live enemy players & Oddball orb!
    const game::PlayerNetState* me = nullptr;
    for (const auto& p : snap.players) {
        if (p.id == localId) { me = &p; break; }
    }

    if (me) {
        auto drawTargetBlip = [&](const phys3d::Vec3& worldPos, const ImVec4& col, bool isDiamond, bool isImportant) {
            const phys3d::Vec3 relWorld = worldPos - me->position;
            const float dist = relWorld.length();
            if (dist < 0.8f) return;

            const phys3d::Vec3 localVec = me->gravityBasis.inverseRotate(relWorld);
            float relYaw = std::atan2(localVec.x, -localVec.z) - camera.yaw();
            while (relYaw > phys3d::PI)  relYaw -= phys3d::TWO_PI;
            while (relYaw < -phys3d::PI) relYaw += phys3d::TWO_PI;
            const float relDeg = relYaw * phys3d::RAD_TO_DEG;

            const float blipY = top + compH - 11.0f;
            if (std::abs(relDeg) <= HALF_FOV_DEG - 2.0f) {
                const float x = centerX + relDeg * pxPerDeg;
                const float r = isImportant ? 5.5f : 4.2f;
                if (isDiamond) {
                    const ImVec2 pts[4] = {{x, blipY - r}, {x + r, blipY}, {x, blipY + r}, {x - r, blipY}};
                    dl->AddConvexPolyFilled(pts, 4, toU32(col, 0.96f));
                    dl->AddPolyline(pts, 4, toU32(ImVec4(0.02f, 0.04f, 0.08f, 0.9f)), ImDrawFlags_Closed, 1.3f);
                } else {
                    dl->AddCircleFilled(ImVec2(x, blipY), r + 1.5f, toU32(ImVec4(0.02f, 0.04f, 0.08f, 0.85f)));
                    dl->AddCircleFilled(ImVec2(x, blipY), r, toU32(col, 0.96f));
                }
                // Subtle elevation chevron if target is clearly above or below you
                if (localVec.y > 2.5f) {
                    dl->AddTriangleFilled(ImVec2(x, blipY - r - 5.0f), ImVec2(x - 3.5f, blipY - r - 1.0f), ImVec2(x + 3.5f, blipY - r - 1.0f), toU32(col, 0.92f));
                } else if (localVec.y < -2.5f) {
                    dl->AddTriangleFilled(ImVec2(x, blipY + r + 5.0f), ImVec2(x - 3.5f, blipY + r + 1.0f), ImVec2(x + 3.5f, blipY + r + 1.0f), toU32(col, 0.92f));
                }
            } else {
                // Edge direction chevron when enemy/orb is behind or to your side!
                const bool toRight = (relDeg > 0.0f);
                const float ex = toRight ? (left + compW - 11.0f) : (left + 11.0f);
                const float dir = toRight ? 1.0f : -1.0f;
                dl->AddTriangleFilled(
                    ImVec2(ex + dir * 4.5f, blipY),
                    ImVec2(ex - dir * 3.0f, blipY - 4.5f),
                    ImVec2(ex - dir * 3.0f, blipY + 4.5f),
                    toU32(col, 0.85f)
                );
            }
        };

        for (const auto& p : snap.players) {
            if (p.id == localId || !p.alive) continue;
            const bool hasOrb = (snap.gameMode == game::GameModeType::Oddball && snap.oddballCarrierId == p.id);
            const ImVec4 col = hasOrb ? Palette::Gold : (p.isBot ? Palette::Coral : ImVec4(p.color.r, p.color.g, p.color.b, 1.0f));
            drawTargetBlip(p.position, col, hasOrb, hasOrb || p.weaponUpgraded);
        }

        // Loose Oddball orb marker on compass
        if (snap.gameMode == game::GameModeType::Oddball && snap.oddballCarrierId == game::INVALID_PLAYER_ID) {
            for (const auto& b : snap.bodies) {
                if (b.shape == phys3d::ShapeType::Sphere && b.color.r > 0.95f && b.color.g > 0.78f && b.color.b < 0.20f) {
                    drawTargetBlip(b.transform.position, Palette::Gold, true, true);
                    break;
                }
            }
        }
    }

    dl->PopClipRect();

    // Center pointer triangle + heading degrees readout
    dl->AddTriangleFilled(
        ImVec2(centerX, top + 6.0f),
        ImVec2(centerX - 5.0f, top - 1.0f),
        ImVec2(centerX + 5.0f, top - 1.0f),
        toU32(Palette::Cyan)
    );
    char degBuf[16]{};
    std::snprintf(degBuf, sizeof(degBuf), "%03d", static_cast<int>(std::round(headingDeg)) % 360);
    ImGui::PushFont(fonts.small);
    const ImVec2 dsz = ImGui::CalcTextSize(degBuf);
    const float pillW = dsz.x + 12.0f;
    dl->AddRectFilled(ImVec2(centerX - pillW * 0.5f, top + compH - 4.0f), ImVec2(centerX + pillW * 0.5f, top + compH + 12.0f), toU32(Palette::BgElevated, 0.94f), 5.0f);
    dl->AddRect(ImVec2(centerX - pillW * 0.5f, top + compH - 4.0f), ImVec2(centerX + pillW * 0.5f, top + compH + 12.0f), toU32(Palette::Cyan, 0.55f), 5.0f, 0, 1.0f);
    dl->AddText(ImVec2(centerX - dsz.x * 0.5f, top + compH - 3.0f), toU32(Palette::TextPrimary), degBuf);
    ImGui::PopFont();
}

void drawMultiplayerOverlays(
    const game::ui::UiFonts& fonts,
    const game::InputManager& inputMgr,
    const game::WorldSnapshot& snap,
    const game::MultiplayerView& view,
    const game::Camera& camera,
    game::PlayerId localId,
    game::WeaponType activeWeapon,
    const std::string& headerInfo,
    int width,
    int height,
    bool showFullScoreboard,
    bool isSolo = false,
    float sniperScopeAlpha = 0.0f
) {
    using namespace game::ui;
    const ImGuiWindowFlags hudFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs |
                                      ImGuiWindowFlags_NoSavedSettings;

    // 0. Top-Center Tactical Compass (Cardinals + Enemy/Orb Radar Markers)
    drawTopCompass(fonts, snap, camera, localId, width);

    // 1. Top-Center Active Mutator & Oddball Glass Pills (positioned cleanly below compass)
    float topBannerY = 64.0f;
    if (snap.activeMutator != game::RoundMutator::None) {
        ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) * 0.5f, topBannerY), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 4.0f));
        if (ImGui::Begin("##MutatorHUD", nullptr, hudFlags | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground)) {
            char mBuf[128]{};
            if (snap.activeMutator == game::RoundMutator::PeriodicInvert) {
                std::snprintf(mBuf, sizeof(mBuf), "MUTATEUR : %s  (%.1fs)", game::mutatorDisplayName(snap.activeMutator), std::max(0.0f, snap.mutatorCountdown));
                drawPillBadge(fonts, mBuf, Palette::Violet);
            } else {
                std::snprintf(mBuf, sizeof(mBuf), "MUTATEUR : %s", game::mutatorDisplayName(snap.activeMutator));
                drawPillBadge(fonts, mBuf, Palette::Cyan);
            }
        }
        ImGui::End();
        ImGui::PopStyleVar();
        topBannerY += 34.0f;
    }

    if (snap.gameMode == game::GameModeType::Oddball) {
        ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) * 0.5f, topBannerY), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.0f, 4.0f));
        if (ImGui::Begin("##OddballHUD", nullptr, hudFlags | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground)) {
            char oBuf[128]{};
            if (snap.oddballCarrierId == localId) {
                std::snprintf(oBuf, sizeof(oBuf), "VOUS PORTEZ L'ORBE  •  %s", snap.oddballHeavyPhase ? "ULTRA-LOURD" : "FLOTTANT");
                drawPillBadge(fonts, oBuf, snap.oddballHeavyPhase ? Palette::Amber : Palette::Gold);
            } else if (snap.oddballCarrierId != game::INVALID_PLAYER_ID) {
                std::string carrierName = "Inconnu";
                for (const auto& p : snap.players) {
                    if (p.id == snap.oddballCarrierId) { carrierName = p.name; break; }
                }
                std::snprintf(oBuf, sizeof(oBuf), "ORBE : %s  [%s]", carrierName.c_str(), snap.oddballHeavyPhase ? "LOURD" : "FLOTTANT");
                drawPillBadge(fonts, oBuf, Palette::Gold);
            } else {
                drawPillBadge(fonts, "PATATE CHAUDE : ORBE LIBRE DANS L'ARENE", Palette::Gold);
            }
        }
        ImGui::End();
        ImGui::PopStyleVar();
    }

    std::vector<const game::PlayerNetState*> sorted;
    sorted.reserve(snap.players.size());
    for (const auto& p : snap.players) sorted.push_back(&p);
    std::sort(sorted.begin(), sorted.end(), [](const auto* a, const auto* b) {
        return a->kills > b->kills;
    });

    // 2. Top-Right Glass HUD Card (Status, Global Gravity Cooldown, Mini-Leaderboard & Killfeed)
    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) - 324.0f, 14.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(310.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.76f);
    if (ImGui::Begin("##ScoreboardHUD", nullptr, hudFlags)) {
        drawCardTopAccent(Palette::Cyan, 2.5f);
        ImGui::PushFont(fonts.bold);
        ImGui::TextColored(Palette::Cyan, "%s", headerInfo.c_str());
        ImGui::PopFont();

        ImGui::PushFont(fonts.small);
        if (snap.gameMode == game::GameModeType::Oddball) {
            ImGui::TextColored(Palette::TextMuted, "Patate Chaude  •  Objectif %d pts", snap.fragLimit);
        } else {
            ImGui::TextColored(Palette::TextMuted, "Deathmatch FFA  •  Objectif %d frags", snap.fragLimit);
        }
        ImGui::PopFont();

        // Global gravity status pill
        const char* gravLabel = snap.invertedGravity
            ? (snap.lowGravity ? "Inversee + Lune" : "Inversee (+Y)")
            : (snap.lowGravity ? "Lunaire (0.3x)" : "Normale (-Y)");
        char gBuf[96]{};
        if (snap.globalGravityCooldown > 0.05f) {
            std::snprintf(gBuf, sizeof(gBuf), "Gravite [B/G] : %s  (%.1fs)", gravLabel, snap.globalGravityCooldown);
            drawPillBadge(fonts, gBuf, Palette::Amber);
        } else {
            std::snprintf(gBuf, sizeof(gBuf), "Gravite [B/G] : %s  •  PRETE", gravLabel);
            drawPillBadge(fonts, gBuf, Palette::Emerald);
        }

        ImGui::Separator();

        const std::size_t maxMini = std::min<std::size_t>(sorted.size(), 5);
        for (std::size_t idx = 0; idx < maxMini; ++idx) {
            const auto* p = sorted[idx];
            const bool isMe = (p->id == localId);
            const bool hasOrb = (snap.gameMode == game::GameModeType::Oddball && snap.oddballCarrierId == p->id);
            if (isMe) ImGui::PushFont(fonts.bold);
            ImGui::TextColored(
                ImVec4(p->color.r, p->color.g, p->color.b, 1.0f),
                "%s%s%s",
                p->name.c_str(),
                isMe ? " *" : "",
                hasOrb ? " [ORBE]" : ""
            );
            ImGui::SameLine(178.0f);
            if (snap.gameMode == game::GameModeType::Oddball) {
                ImGui::Text("%d pts  %dD", p->kills, p->deaths);
            } else {
                ImGui::Text("%dK / %dD  %dPV", p->kills, p->deaths, static_cast<int>(std::round(p->health)));
            }
            if (isMe) ImGui::PopFont();
        }

        if (!view.killfeed().empty()) {
            ImGui::Separator();
            ImGui::PushFont(fonts.small);
            for (const auto& kf : view.killfeed()) {
                const float a = phys3d::clamp(kf.timeLeft / 1.5f, 0.25f, 1.0f);
                ImGui::TextColored(ImVec4(kf.color.r, kf.color.g, kf.color.b, a), "%s", kf.text.c_str());
            }
            ImGui::PopFont();
        }
    }
    ImGui::End();

    // 3. Bottom-Center Weapon Cards + Ability Chips + Active Buffs/Killstreak Pills
    float cdRatio = 0.0f;
    float dashCdRatio = 0.0f;
    float meleeCdRatio = 0.0f;
    float glideCdRatio = 0.0f;
    float gravShiftCdRatio = 0.0f;
    float gravGunCdRatio = 0.0f;
    const bool sniperMode = (snap.activeMutator == game::RoundMutator::SniperMode);
    std::uint8_t pulseAmmo = sniperMode ? game::GameSimulation::SNIPER_MAG_SIZE : game::GameSimulation::PULSE_MAG_SIZE;
    float pulseReloadRatio = 0.0f;
    float speedBuff = 0.0f;
    float staminaBuff = 0.0f;
    float overdriveBuff = 0.0f;
    int myStreak = 0;
    bool myUpgraded = false;
    bool myKsReady = false;
    bool grappleActive = false;
    bool gliding = false;
    for (const auto& p : snap.players) {
        if (p.id == localId) {
            cdRatio = p.weaponCooldownRatio;
            dashCdRatio = p.dashCooldownRatio;
            meleeCdRatio = p.meleeCooldownRatio;
            glideCdRatio = p.glideCooldownRatio;
            gravShiftCdRatio = p.gravityShiftCooldownRatio;
            gravGunCdRatio = p.gravityGunCooldownRatio;
            pulseAmmo = p.pulseAmmo;
            pulseReloadRatio = p.pulseReloadRatio;
            speedBuff = p.speedBoostTimer;
            staminaBuff = p.staminaBoostTimer;
            overdriveBuff = p.overdriveTimer;
            myStreak = p.currentStreak;
            myUpgraded = p.weaponUpgraded;
            myKsReady = p.killstreakReady;
            grappleActive = p.grappleActive;
            gliding = p.gliding;
            break;
        }
    }

    // Optical Sniper Scope (Lunette) overlay when aiming in Sniper Mode!
    const float hmAlpha = phys3d::clamp(view.hitmarkerTimer() / 0.18f, 0.0f, 1.0f);
    if (sniperScopeAlpha > 0.05f) {
        drawSniperScopeHud(fonts, sniperScopeAlpha, cdRatio, pulseReloadRatio, pulseAmmo, view.hitmarkerIsHeadshot(), hmAlpha, width, height);
    }

    // Punchy HEADSHOT confirmation badge below crosshair!
    if (view.hitmarkerTimer() > 0.02f && view.hitmarkerIsHeadshot()) {
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        const float a = phys3d::clamp(view.hitmarkerTimer() / 0.22f, 0.0f, 1.0f);
        const char* hsTxt = view.hitmarkerIsKill() ? "HEADSHOT KILL !" : "HEADSHOT ! (-75 PV)";
        ImGui::PushFont(fonts.bold);
        const ImVec2 sz = ImGui::CalcTextSize(hsTxt);
        const float tx = static_cast<float>(width) * 0.5f - sz.x * 0.5f;
        const float ty = static_cast<float>(height) * 0.5f + 26.0f;
        dl->AddText(ImVec2(tx + 1.0f, ty + 1.0f), toU32(ImVec4(0.0f, 0.0f, 0.0f, 0.85f * a)), hsTxt);
        dl->AddText(ImVec2(tx, ty), toU32(view.hitmarkerIsKill() ? Palette::Coral : Palette::Gold, a), hsTxt);
        ImGui::PopFont();
    }
    if (speedBuff > 0.05f || staminaBuff > 0.05f || overdriveBuff > 0.05f || myKsReady || myStreak >= 3) {
        ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) * 0.5f, static_cast<float>(height) - 122.0f), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 4.0f));
        if (ImGui::Begin("##BuffsHUD", nullptr, hudFlags | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoBackground)) {
            bool first = true;
            auto nextPill = [&]() {
                if (!first) ImGui::SameLine(0.0f, 8.0f);
                first = false;
            };
            char bBuf[96]{};
            if (myKsReady) {
                nextPill();
                drawPillBadge(fonts, "[R] OVERDRIVE + SALVE PRETE !", Palette::Gold);
            }
            if (overdriveBuff > 0.05f) {
                nextPill();
                std::snprintf(bBuf, sizeof(bBuf), "OVERDRIVE  %.1fs", overdriveBuff);
                drawPillBadge(fonts, bBuf, Palette::Amber);
            } else if (myStreak >= 3) {
                nextPill();
                std::snprintf(bBuf, sizeof(bBuf), "SERIE x%d  •  %s", myStreak, myUpgraded ? "ARME+" : "Momentum");
                drawPillBadge(fonts, bBuf, Palette::Gold);
            }
            if (speedBuff > 0.05f) {
                nextPill();
                std::snprintf(bBuf, sizeof(bBuf), "VITESSE +45%%  %.1fs", speedBuff);
                drawPillBadge(fonts, bBuf, Palette::Cyan);
            }
            if (staminaBuff > 0.05f) {
                nextPill();
                std::snprintf(bBuf, sizeof(bBuf), "STAMINA MAX  %.1fs", staminaBuff);
                drawPillBadge(fonts, bBuf, Palette::Gold);
            }
        }
        ImGui::End();
        ImGui::PopStyleVar();
    }
    const bool carryingOddball = (snap.gameMode == game::GameModeType::Oddball && snap.oddballCarrierId == localId);
    drawWeaponBarHud(fonts, inputMgr, activeWeapon, cdRatio, dashCdRatio, meleeCdRatio, glideCdRatio, gravShiftCdRatio, gravGunCdRatio, pulseAmmo, pulseReloadRatio, sniperMode, carryingOddball, myUpgraded, grappleActive, gliding, width, height, isSolo);

    // 4. Full Center Scoreboard when holding TAB (or at match end!)
    if (showFullScoreboard || (snap.matchOver && !snap.slowMoActive)) {
        ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) * 0.5f, static_cast<float>(height) * 0.54f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(720.0f, 0.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.92f);
        if (ImGui::Begin("##FullScoreboard", nullptr, hudFlags)) {
            drawCardTopAccent(Palette::Cyan, 3.0f);
            ImGui::PushFont(fonts.heading);
            ImGui::TextColored(Palette::TextPrimary, "TABLEAU DES SCORES");
            ImGui::PopFont();
            ImGui::SameLine();
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3.0f);
            drawPillBadge(fonts, headerInfo.c_str(), Palette::Cyan);

            ImGui::PushFont(fonts.small);
            ImGui::TextColored(Palette::TextMuted, "Mode : %s   •   Objectif : %d   •   Mutateur : %s",
                               game::gameModeDisplayName(snap.gameMode),
                               snap.fragLimit,
                               game::mutatorDisplayName(snap.activeMutator));
            ImGui::PopFont();
            ImGui::Dummy(ImVec2(0.0f, 4.0f));

            if (ImGui::BeginTable("##ScoreTable", 6, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_PadOuterX)) {
                ImGui::TableSetupColumn("JOUEUR", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn(snap.gameMode == game::GameModeType::Oddball ? "PTS" : "KILLS", ImGuiTableColumnFlags_WidthFixed, 60.0f);
                ImGui::TableSetupColumn("MORTS", ImGuiTableColumnFlags_WidthFixed, 60.0f);
                ImGui::TableSetupColumn("K/D", ImGuiTableColumnFlags_WidthFixed, 65.0f);
                ImGui::TableSetupColumn("SERIE (MAX)", ImGuiTableColumnFlags_WidthFixed, 105.0f);
                ImGui::TableSetupColumn("PING", ImGuiTableColumnFlags_WidthFixed, 72.0f);
                ImGui::TableHeadersRow();

                for (const auto* p : sorted) {
                    ImGui::TableNextRow(0, 28.0f);
                    ImGui::TableSetColumnIndex(0);
                    const bool isMe = (p->id == localId);
                    const bool hasOrb = (snap.gameMode == game::GameModeType::Oddball && snap.oddballCarrierId == p->id);
                    if (isMe) ImGui::PushFont(fonts.bold);
                    ImGui::TextColored(
                        ImVec4(p->color.r, p->color.g, p->color.b, 1.0f),
                        "%s%s%s%s%s",
                        p->name.c_str(),
                        isMe ? "  (Vous)" : "",
                        p->isBot ? "  [BOT]" : "",
                        hasOrb ? "  [ORBE]" : "",
                        p->weaponUpgraded ? "  [FEU]" : ""
                    );
                    if (isMe) ImGui::PopFont();
                    ImGui::TableSetColumnIndex(1);
                    ImGui::PushFont(fonts.bold);
                    ImGui::Text("%d", p->kills);
                    ImGui::PopFont();
                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextColored(Palette::TextMuted, "%d", p->deaths);
                    ImGui::TableSetColumnIndex(3);
                    const float kd = (p->deaths > 0) ? (static_cast<float>(p->kills) / static_cast<float>(p->deaths)) : static_cast<float>(p->kills);
                    ImGui::Text("%.2f", kd);
                    ImGui::TableSetColumnIndex(4);
                    if (p->currentStreak >= 3) {
                        ImGui::TextColored(Palette::Gold, "%d (%d)", p->currentStreak, p->bestStreak);
                    } else {
                        ImGui::Text("%d (%d)", p->currentStreak, p->bestStreak);
                    }
                    ImGui::TableSetColumnIndex(5);
                    if (p->isBot) {
                        ImGui::TextColored(Palette::TextMuted, "BOT");
                    } else {
                        const ImVec4 pingCol = (p->pingMs < 60) ? Palette::Emerald
                                             : (p->pingMs < 130 ? Palette::Amber : Palette::Coral);
                        ImGui::TextColored(pingCol, "%u ms", static_cast<unsigned>(p->pingMs));
                    }
                }
                ImGui::EndTable();
            }
        }
        ImGui::End();
    }

    // 5. Final Kill Slow-Mo & Cinematic Victory Banner
    if (snap.slowMoActive || snap.matchOver) {
        ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) * 0.5f, static_cast<float>(height) * 0.22f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(540.0f, 0.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.90f);
        if (ImGui::Begin("##VictoryBanner", nullptr, hudFlags)) {
            drawCardTopAccent(Palette::Gold, 3.5f);
            if (snap.slowMoActive) {
                ImGui::PushFont(fonts.title);
                ImGui::TextColored(Palette::Gold, "RALENTI FINAL");
                ImGui::PopFont();
                ImGui::PushFont(fonts.heading);
                ImGui::TextColored(Palette::TextPrimary, "Victoire de %s !", snap.winnerName.c_str());
                ImGui::PopFont();
                ImGui::TextColored(Palette::Cyan, "Bullet-time 0.22x sur l'action decisive...");
            } else {
                ImGui::PushFont(fonts.title);
                ImGui::TextColored(Palette::Gold, "VICTOIRE DE %s !", snap.winnerName.c_str());
                ImGui::PopFont();
                ImGui::TextColored(Palette::TextMuted, "Nouvelle manche automatique dans %.1f s...", std::max(0.0f, snap.matchRestartTimer));
                ImGui::ProgressBar(phys3d::clamp(1.0f - snap.matchRestartTimer / 3.0f, 0.0f, 1.0f), ImVec2(-1.0f, 6.0f), "");
            }
        }
        ImGui::End();
    }
}

} // namespace

int main(int argc, char** argv) {
    const std::string mapsDir = resolveMapsDir();
    std::string initialMapPath = mapsDir + "/gravity_cube.json";
    std::string playerName = "Joueur";
    std::string joinIp = "127.0.0.1";
    std::uint16_t gamePort = game::net::DEFAULT_GAME_PORT;
    AppMode mode = AppMode::MainMenu;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--test") {
            return runHeadlessSmokeTest(mapsDir);
        } else if (arg == "--solo") {
            mode = AppMode::Solo;
        } else if (arg == "--editor") {
            mode = AppMode::Editor;
        } else if (arg == "--host") {
            mode = AppMode::HostLan;
        } else if (arg == "--join" && i + 1 < argc) {
            mode = AppMode::JoinLan;
            joinIp = argv[++i];
        } else if (arg == "--map" && i + 1 < argc) {
            initialMapPath = argv[++i];
        } else if (arg == "--name" && i + 1 < argc) {
            playerName = argv[++i];
        } else if (arg == "--port" && i + 1 < argc) {
            gamePort = static_cast<std::uint16_t>(std::stoi(argv[++i]));
        }
    }

    ensureBuiltInMapsExist(mapsDir);

    SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_MODE_WARP, "0");
    SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SCALING, "0");

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << "\n";
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
    SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 4);

    SDL_Window* window = SDL_CreateWindow(
        "Phys3D Arena LAN",
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        1280,
        720,
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_SHOWN
    );
    if (!window) {
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 0);
        SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 0);
        window = SDL_CreateWindow(
            "Phys3D Arena LAN",
            SDL_WINDOWPOS_CENTERED,
            SDL_WINDOWPOS_CENTERED,
            1280,
            720,
            SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_SHOWN
        );
        if (!window) {
            std::cerr << "SDL_CreateWindow failed: " << SDL_GetError() << "\n";
            SDL_Quit();
            return 1;
        }
    }

    SDL_GLContext glCtx = SDL_GL_CreateContext(window);
    if (!glCtx) {
        std::cerr << "SDL_GL_CreateContext failed: " << SDL_GetError() << "\n";
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    SDL_GL_SetSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    const game::ui::UiFonts uiFonts = game::ui::initArenaUiTheme();
    ImGui_ImplSDL2_InitForOpenGL(window, glCtx);
    ImGui_ImplOpenGL3_Init("#version 330");

    game::Renderer renderer;
    if (!renderer.init()) {
        std::cerr << "Renderer init failed.\n";
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL2_Shutdown();
        ImGui::DestroyContext();
        SDL_GL_DeleteContext(glCtx);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }

    game::Camera camera;
    game::InputManager inputManager;
    game::GameSimulation soloSim;
    game::PlayerId soloPlayerId = game::INVALID_PLAYER_ID;
    float soloAccumulator = 0.0f;
    std::uint32_t soloInputTick = 0;
    game::WorldSnapshot soloPrevSnap;
    game::WorldSnapshot soloCurrSnap;
    TutorialState tutorialState;

    game::MapEditor editor;
    game::MultiplayerView mpView;
    game::net::NetServer netServer;
    game::net::NetClient netClient;
    game::net::LanScanner lanScanner;

    game::MapData selectedMap;
    if (!game::MapSerializer::loadFromFile(initialMapPath, selectedMap)) {
        selectedMap = game::MapSerializer::createGravityCubeArena();
    }
    std::string currentMapPath = initialMapPath;
    std::string menuError;

    // UI settings shared by Solo & Host LAN
    char nameBuf[64]{};
    char ipBuf[64]{};
    int portInput = static_cast<int>(gamePort);
    game::MatchSettings matchSettings;
    matchSettings.gameMode = game::GameModeType::Deathmatch;
    matchSettings.scoreLimit = 10;
    matchSettings.randomMutators = true;
    matchSettings.initialMutator = game::RoundMutator::None;
    matchSettings.botCount = 2;

    std::snprintf(nameBuf, sizeof(nameBuf), "%s", playerName.c_str());
    std::snprintf(ipBuf, sizeof(ipBuf), "%s", joinIp.c_str());

    const auto localIps = game::net::getLocalLanIPs();
    std::string hostIpHint = localIps.empty() ? "127.0.0.1" : localIps.front();

    inputManager.setEventHook([](const SDL_Event& ev) {
        ImGui_ImplSDL2_ProcessEvent(&ev);
    });
    inputManager.init(window);

    // Load saved custom keybinds from disk (next to maps/ folder, portable with zero sudo!)
    const std::string keybindsPath = (std::filesystem::path(mapsDir).parent_path() / "keybinds.cfg").string();
    inputManager.loadBindingsFromFile(keybindsPath);

    auto stopNetworking = [&]() {
        netClient.disconnect();
        netServer.stop();
    };

    auto startSoloWithMap = [&](const game::MapData& mapData) {
        stopNetworking();
        lanScanner.stop();
        tutorialState.stop();
        playerName = nameBuf;
        soloSim.setMatchSettings(matchSettings);
        soloSim.loadMap(mapData);
        soloPlayerId = soloSim.addPlayer(playerName.empty() ? "Joueur" : playerName);
        for (int b = 0; b < matchSettings.botCount; ++b) {
            soloSim.addBot();
        }
        soloAccumulator = 0.0f;
        soloInputTick = 0;
        soloCurrSnap = soloSim.buildSnapshot();
        soloPrevSnap = soloCurrSnap;
        mpView.setMap(mapData);
        mode = AppMode::Solo;
        inputManager.setMouseCaptured(true);
    };

    auto startTutorial = [&]() {
        stopNetworking();
        lanScanner.stop();
        const std::string tutPath = mapsDir + "/tutorial_arena.json";
        game::MapData m;
        if (!game::MapSerializer::loadFromFile(tutPath, m)) {
            m = game::MapSerializer::createTutorialArena();
        }
        currentMapPath = tutPath;
        playerName = nameBuf;

        game::MatchSettings tutSettings;
        tutSettings.gameMode = game::GameModeType::Deathmatch;
        tutSettings.scoreLimit = 25;
        tutSettings.randomMutators = false;
        tutSettings.initialMutator = game::RoundMutator::None;
        tutSettings.botCount = 1;

        soloSim.setMatchSettings(tutSettings);
        soloSim.loadMap(m);
        soloPlayerId = soloSim.addPlayer(playerName.empty() ? "Recrue" : playerName);
        soloSim.addBot();
        soloAccumulator = 0.0f;
        soloInputTick = 0;
        soloCurrSnap = soloSim.buildSnapshot();
        soloPrevSnap = soloCurrSnap;
        mpView.setMap(m);
        mode = AppMode::Solo;
        inputManager.setMouseCaptured(true);
        tutorialState.start(game::WeaponType::PulseRifle);
    };

    auto startSolo = [&](const std::string& mapPath) {
        game::MapData m;
        if (!game::MapSerializer::loadFromFile(mapPath, m)) {
            m = game::MapSerializer::createGravityCubeArena();
        }
        currentMapPath = mapPath;
        startSoloWithMap(m);
    };

    auto startHost = [&](const std::string& mapPath, std::uint16_t port) {
        stopNetworking();
        lanScanner.stop();
        game::MapData m;
        if (!game::MapSerializer::loadFromFile(mapPath, m)) {
            m = game::MapSerializer::createGravityCubeArena();
        }
        currentMapPath = mapPath;
        playerName = nameBuf;
        if (netServer.start(port, playerName + "'s Arena", m, 8, true, matchSettings)) {
            netServer.addLocalPlayer(playerName);
            mpView.setMap(m);
            mode = AppMode::HostLan;
            inputManager.setMouseCaptured(true);
            menuError.clear();
        } else {
            menuError = "Impossible d'heberger sur le port UDP " + std::to_string(port);
            mode = AppMode::MainMenu;
            inputManager.setMouseCaptured(false);
        }
    };

    auto startJoin = [&](const std::string& ip, std::uint16_t port) {
        stopNetworking();
        lanScanner.stop();
        playerName = nameBuf;
        if (netClient.connect(ip, port, playerName)) {
            mpView.resetCameraState();
            mode = AppMode::JoinLan;
            inputManager.setMouseCaptured(true);
            menuError.clear();
        } else {
            menuError = netClient.statusText();
            mode = AppMode::MainMenu;
            inputManager.setMouseCaptured(false);
        }
    };

    auto loadMenuPreview = [&](const game::MapData& mapData) {
        soloSim.setMatchSettings({});
        soloSim.loadMap(mapData);
        soloPlayerId = game::INVALID_PLAYER_ID;
        soloCurrSnap = soloSim.buildSnapshot();
        soloPrevSnap = soloCurrSnap;
        mpView.setMap(mapData);
    };

    auto openMainMenu = [&]() {
        stopNetworking();
        tutorialState.stop();
        mode = AppMode::MainMenu;
        inputManager.setMouseCaptured(false);
        lanScanner.start(game::net::DEFAULT_DISCOVERY_PORT);
        loadMenuPreview(selectedMap);
    };

    if (mode == AppMode::Solo) {
        startSolo(initialMapPath);
    } else if (mode == AppMode::Editor) {
        inputManager.setMouseCaptured(false);
        editor.open(selectedMap, currentMapPath, mapsDir);
    } else if (mode == AppMode::HostLan) {
        startHost(initialMapPath, gamePort);
    } else if (mode == AppMode::JoinLan) {
        startJoin(joinIp, gamePort);
    } else {
        openMainMenu();
    }

    printControls();

    std::uint64_t prevTicks = SDL_GetPerformanceCounter();
    const double perfFreq = static_cast<double>(SDL_GetPerformanceFrequency());
    float titleTimer = 0.0f;
    int frameCount = 0;
    bool clientMapBound = false;
    bool showNetDebug = false;
    bool showKeybindsModal = false;
    game::WeaponType activeWeapon = game::WeaponType::PulseRifle;
    float currentFovDeg = 68.0f;
    float sniperScopeBlend = 0.0f;

    auto updateAdsAndScope = [&](const game::WorldSnapshot& snap, game::PlayerId lid, bool allowAim, float dt) {
        bool alive = false;
        for (const auto& p : snap.players) {
            if (p.id == lid) { alive = p.alive; break; }
        }
        const bool carryingOrb = (snap.gameMode == game::GameModeType::Oddball && snap.oddballCarrierId == lid);
        const bool aiming = allowAim && alive && !carryingOrb;
        const bool sniperScoped = aiming &&
                                  (snap.activeMutator == game::RoundMutator::SniperMode) &&
                                  (activeWeapon == game::WeaponType::PulseRifle);

        const float targetFov = sniperScoped ? 20.0f : (aiming ? 46.0f : 68.0f);
        const float targetScope = sniperScoped ? 1.0f : 0.0f;
        const float rate = phys3d::clamp(1.0f - std::exp(-16.0f * dt), 0.0f, 1.0f);
        currentFovDeg += (targetFov - currentFovDeg) * rate;
        sniperScopeBlend += (targetScope - sniperScopeBlend) * rate;
        camera.setFov(currentFovDeg);
        camera.setSensitivity(0.0024f * (currentFovDeg / 68.0f));
    };

    game::WorldSnapshot hostPrevSnap;
    bool hasHostPrevSnap = false;
    float menuOrbitAngle = 0.0f;
    bool running = true;

    while (running) {
        const std::uint64_t nowTicks = SDL_GetPerformanceCounter();
        float frameDt = static_cast<float>(static_cast<double>(nowTicks - prevTicks) / perfFreq);
        prevTicks = nowTicks;
        frameDt = phys3d::clamp(frameDt, 0.0001f, 0.05f);

        const bool inMenu = (mode == AppMode::MainMenu);
        const bool inEditor = (mode == AppMode::Editor);
        const bool isPlaying = (mode == AppMode::Solo || mode == AppMode::HostLan || mode == AppMode::JoinLan);
        const bool pauseMenuOpen = isPlaying && !inputManager.isMouseCaptured();
        const bool uiBlocksMouse = inMenu || inEditor || pauseMenuOpen || showKeybindsModal;
        const bool uiBlocksKeyboard = inMenu || inEditor || showKeybindsModal;

        const game::FrameInput input = inputManager.poll(uiBlocksMouse, uiBlocksKeyboard);
        if (inputManager.consumeBindingsDirty()) {
            inputManager.saveBindingsToFile(keybindsPath);
        }
        if (input.quit) {
            break;
        }

        if (input.toggleNetDebugPressed && mode == AppMode::JoinLan) {
            showNetDebug = !showNetDebug;
        }

        // Unified weapon selection (1 / 2 / 3 + Numpad + Mouse Wheel) across Solo, Host & Client
        if (isPlaying && !pauseMenuOpen) {
            if (input.weaponSelect >= 1 && input.weaponSelect <= 3) {
                activeWeapon = static_cast<game::WeaponType>(input.weaponSelect - 1);
            }
            if (input.weaponWheelDelta != 0) {
                int w = static_cast<int>(activeWeapon);
                w = (w + (input.weaponWheelDelta > 0 ? 2 : 1)) % 3;
                activeWeapon = static_cast<game::WeaponType>(w);
            }
        }

        if (input.toggleEditorPressed && (mode == AppMode::Solo || mode == AppMode::Editor)) {
            if (mode == AppMode::Solo) {
                mode = AppMode::Editor;
                inputManager.setMouseCaptured(false);
                editor.open(soloSim.currentMap(), currentMapPath, mapsDir);
            } else {
                currentMapPath = editor.currentFilePath();
                startSoloWithMap(editor.map());
            }
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();

        // ==================== MAIN MENU (Modern 2-Column Glassmorphism Dashboard) ====================
        if (mode == AppMode::MainMenu) {
            currentFovDeg = 68.0f;
            sniperScopeBlend = 0.0f;
            camera.setFov(currentFovDeg);
            camera.setSensitivity(0.0024f);
            using namespace game::ui;
            lanScanner.update(frameDt);
            menuOrbitAngle += frameDt * 0.18f;
            camera.setTargetGravityBasis(phys3d::Quat::identity(), true);
            const float orbitR = (selectedMap.name.find("Titan") != std::string::npos) ? 28.0f : 15.0f;
            const float orbitY = (selectedMap.name.find("Titan") != std::string::npos) ? 20.0f : 11.5f;
            camera.setPosition({std::sin(menuOrbitAngle) * orbitR, orbitY, std::cos(menuOrbitAngle) * orbitR});
            camera.resetAngles(menuOrbitAngle, -0.35f);
            mpView.updateEffects(frameDt);
            mpView.render(renderer, camera, soloCurrSnap, soloCurrSnap, 1.0f, game::INVALID_PLAYER_ID,
                          input.windowWidth, input.windowHeight);

            drawBackdropVignette(input.windowWidth, input.windowHeight, 0.44f, 0.78f);

            const float dashW = std::min(1080.0f, static_cast<float>(input.windowWidth) - 44.0f);
            const float dashH = std::min(660.0f, static_cast<float>(input.windowHeight) - 36.0f);
            ImGui::SetNextWindowPos(ImVec2(input.windowWidth * 0.5f, input.windowHeight * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(ImVec2(dashW, dashH), ImGuiCond_Always);
            const ImGuiWindowFlags rootFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                               ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                                               ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar;
            if (!showKeybindsModal) {
                if (ImGui::Begin("##MainMenuDashboard", nullptr, rootFlags)) {
                // --- HERO TOP BAR ---
                ImGui::PushFont(uiFonts.title);
                ImGui::TextColored(Palette::TextPrimary, "PHYS3D");
                ImGui::SameLine(0.0f, 10.0f);
                ImGui::TextColored(Palette::Cyan, "ARENA");
                ImGui::PopFont();

                ImGui::SameLine(0.0f, 18.0f);
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 9.0f);
                drawPillBadge(uiFonts, "LAN  •  GRAVITE 3D  •  C++20", Palette::Violet);

                // Profile + IP badge pinned to right of header
                const float rightBlockW = 365.0f;
                ImGui::SameLine(std::max(360.0f, dashW - rightBlockW - 24.0f));
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.0f);
                ImGui::SetNextItemWidth(175.0f);
                ImGui::InputTextWithHint("##PseudoInput", "Votre pseudo...", nameBuf, sizeof(nameBuf));
                ImGui::SameLine(0.0f, 10.0f);
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3.0f);
                const std::string ipBadge = "IP " + hostIpHint;
                drawPillBadge(uiFonts, ipBadge.c_str(), Palette::Emerald);

                ImGui::Dummy(ImVec2(0.0f, 6.0f));

                const float bodyH = ImGui::GetContentRegionAvail().y - 8.0f;
                const float leftW = dashW * 0.56f;
                const float rightW = ImGui::GetContentRegionAvail().x - leftW - 14.0f;

                // --- LEFT GLASS CARD: ARENA SELECTION + MATCH RULES + PLAY ACTIONS ---
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Palette::BgDeep);
                if (ImGui::BeginChild("##LeftCard", ImVec2(leftW, bodyH), true, ImGuiWindowFlags_NoScrollbar)) {
                    drawSectionHeader(uiFonts, "CHOISIR UNE ARENE", Palette::Cyan);

                    const auto mapFiles = game::MapSerializer::listMapFiles(mapsDir);
                    const float availW = ImGui::GetContentRegionAvail().x;
                    const int cols = (mapFiles.size() >= 2) ? 2 : 1;
                    const float cardW = (cols == 2) ? ((availW - 10.0f) * 0.5f) : availW;

                    if (ImGui::BeginChild("##ArenaGrid", ImVec2(availW, std::min(120.0f, bodyH * 0.24f)), false)) {
                        for (std::size_t i = 0; i < mapFiles.size(); ++i) {
                            const std::string& p = mapFiles[i];
                            const std::string stem = std::filesystem::path(p).stem().string();
                            std::string niceName = stem;
                            const char* tag = "ARENE CUSTOM (.json)";
                            ImVec4 tagCol = Palette::Violet;
                            if (stem == "gravity_cube") {
                                niceName = "Gravity Cube";
                                tag = "CUBE 3D • PORTAILS • BIDONS";
                                tagCol = Palette::Cyan;
                            } else if (stem == "titan_station") {
                                niceName = "Titan Skyport";
                                tag = "GEANTE 96m • PLANEUR & GRAPPIN";
                                tagCol = Palette::Gold;
                            } else if (stem == "sandbox") {
                                niceName = "Sandbox Physique";
                                tag = "BAC A SABLE • PROPS";
                                tagCol = Palette::Emerald;
                            } else if (stem == "tutorial_arena") {
                                niceName = "Centre Tutoriel";
                                tag = "PARCOURS • TOUTES MECANIQUES";
                                tagCol = Palette::Violet;
                            }

                            if (cols == 2 && (i % 2 == 1)) ImGui::SameLine(0.0f, 10.0f);
                            const std::string btnId = "##Arena_" + std::to_string(i);
                            if (arenaCardButton(uiFonts, btnId.c_str(), niceName.c_str(), tag, tagCol, p == currentMapPath, cardW)) {
                                currentMapPath = p;
                                if (game::MapSerializer::loadFromFile(p, selectedMap)) {
                                    loadMenuPreview(selectedMap);
                                }
                            }
                        }
                    }
                    ImGui::EndChild();

                    ImGui::Dummy(ImVec2(0.0f, 6.0f));
                    drawSectionHeader(uiFonts, "REGLES DE LA PARTIE", Palette::Amber);

                    // Mode toggle cards (Deathmatch vs Oddball)
                    const float modeBtnW = (availW - 10.0f) * 0.5f;
                    const bool isDM = (matchSettings.gameMode == game::GameModeType::Deathmatch);
                    if (accentButton(uiFonts, "Deathmatch FFA", ImVec2(modeBtnW, 36.0f), Palette::Cyan, isDM)) {
                        matchSettings.gameMode = game::GameModeType::Deathmatch;
                        matchSettings.scoreLimit = 10;
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    if (accentButton(uiFonts, "Patate Chaude (Orbe)", ImVec2(modeBtnW, 36.0f), Palette::Gold, !isDM)) {
                        matchSettings.gameMode = game::GameModeType::Oddball;
                        matchSettings.scoreLimit = 45;
                    }

                    ImGui::Dummy(ImVec2(0.0f, 4.0f));
                    ImGui::SetNextItemWidth(105.0f);
                    const char* limitLabel = isDM ? "Frags" : "Pts Orbe";
                    ImGui::InputInt(limitLabel, &matchSettings.scoreLimit, 1, 5);
                    matchSettings.scoreLimit = std::clamp(matchSettings.scoreLimit, 3, 120);

                    ImGui::SameLine(0.0f, 18.0f);
                    ImGui::SetNextItemWidth(160.0f);
                    ImGui::SliderInt("Bots IA", &matchSettings.botCount, 0, 4);

                    ImGui::Checkbox("Mutateurs aleatoires a chaque manche", &matchSettings.randomMutators);
                    int mutIdx = static_cast<int>(matchSettings.initialMutator);
                    const char* mutNames[6] = {
                        "Classique (Aucun)",
                        "Gravite Lunaire (0.3x)",
                        "Inversion toutes les 15s",
                        "Sniper 1-Shot (Lunette)",
                        "Recul x3 (Rocket Jump !)",
                        "Grappin Turbo Infini"
                    };
                    ImGui::SetNextItemWidth(availW * 0.62f);
                    if (ImGui::Combo(matchSettings.randomMutators ? "1ere manche" : "Mutateur fixe", &mutIdx, mutNames, 6)) {
                        matchSettings.initialMutator = static_cast<game::RoundMutator>(mutIdx);
                    }

                    ImGui::Dummy(ImVec2(0.0f, 10.0f));
                    drawSectionHeader(uiFonts, "LANCER", Palette::Emerald);

                    // Primary green HOST LAN button + inline port input
                    const float hostW = availW - 110.0f;
                    if (accentButton(uiFonts, "HEBERGER UNE PARTIE LAN", ImVec2(hostW, 44.0f), Palette::Emerald, true)) {
                        hasHostPrevSnap = false;
                        startHost(currentMapPath, static_cast<std::uint16_t>(portInput));
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    ImGui::BeginGroup();
                    ImGui::PushFont(uiFonts.small);
                    ImGui::TextColored(Palette::TextMuted, "Port UDP");
                    ImGui::PopFont();
                    ImGui::SetNextItemWidth(98.0f);
                    ImGui::InputInt("##PortHost", &portInput, 0, 0);
                    portInput = std::clamp(portInput, 1024, 65535);
                    ImGui::EndGroup();

                    ImGui::Dummy(ImVec2(0.0f, 4.0f));
                    const float thirdW = (availW - 20.0f) / 3.0f;
                    if (accentButton(uiFonts, "SOLO (+ Bots)", ImVec2(thirdW, 40.0f), Palette::Cyan, false)) {
                        startSolo(currentMapPath);
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    if (accentButton(uiFonts, "TUTORIEL", ImVec2(thirdW, 40.0f), Palette::Violet, true)) {
                        activeWeapon = game::WeaponType::PulseRifle;
                        startTutorial();
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    if (accentButton(uiFonts, "EDITEUR 3D", ImVec2(thirdW, 40.0f), Palette::Amber, false)) {
                        lanScanner.stop();
                        game::MapData m;
                        if (!game::MapSerializer::loadFromFile(currentMapPath, m)) m = selectedMap;
                        mode = AppMode::Editor;
                        editor.open(m, currentMapPath, mapsDir);
                    }
                }
                ImGui::EndChild();
                ImGui::PopStyleColor();

                ImGui::SameLine(0.0f, 14.0f);

                // --- RIGHT GLASS CARD: LAN DISCOVERY + DIRECT IP + CONTROLS CHEAT SHEET ---
                ImGui::PushStyleColor(ImGuiCol_ChildBg, Palette::BgDeep);
                if (ImGui::BeginChild("##RightCard", ImVec2(rightW, bodyH), true, ImGuiWindowFlags_NoScrollbar)) {
                    drawSectionHeader(uiFonts, "REJOINDRE UNE PARTIE LAN", Palette::Cyan);

                    const float rAvailW = ImGui::GetContentRegionAvail().x;
                    const auto& discovered = lanScanner.servers();

                    if (ImGui::BeginChild("##LanList", ImVec2(rAvailW, 138.0f), true)) {
                        if (discovered.empty()) {
                            ImGui::Dummy(ImVec2(0.0f, 28.0f));
                            const int dots = static_cast<int>(menuOrbitAngle * 8.0f) % 4;
                            std::string scanTxt = "Recherche de parties locales (UDP :7778)" + std::string(dots, '.');
                            ImGui::PushFont(uiFonts.small);
                            const ImVec2 ts = ImGui::CalcTextSize(scanTxt.c_str());
                            ImGui::SetCursorPosX((ImGui::GetContentRegionAvail().x - ts.x) * 0.5f);
                            ImGui::TextColored(Palette::TextMuted, "%s", scanTxt.c_str());
                            ImGui::PopFont();
                        } else {
                            for (std::size_t i = 0; i < discovered.size(); ++i) {
                                const auto& srv = discovered[i];
                                std::ostringstream title, sub;
                                title << srv.serverName << "   (" << srv.playerCount << "/" << srv.maxPlayers << ")";
                                sub << srv.mapName << "  •  " << srv.ip << ":" << srv.port;
                                const std::string id = "##LanSrv_" + std::to_string(i);
                                if (arenaCardButton(uiFonts, id.c_str(), title.str().c_str(), sub.str().c_str(), Palette::Emerald, false, ImGui::GetContentRegionAvail().x)) {
                                    clientMapBound = false;
                                    startJoin(srv.ip, srv.port);
                                }
                                ImGui::Dummy(ImVec2(0.0f, 4.0f));
                            }
                        }
                    }
                    ImGui::EndChild();

                    ImGui::Dummy(ImVec2(0.0f, 6.0f));
                    ImGui::PushFont(uiFonts.small);
                    ImGui::TextColored(Palette::TextMuted, "Connexion par IP directe (ideal reseau IUT) :");
                    ImGui::PopFont();
                    ImGui::SetNextItemWidth(rAvailW - 138.0f);
                    ImGui::InputTextWithHint("##DirectIP", "ex: 192.168.1.42", ipBuf, sizeof(ipBuf));
                    ImGui::SameLine(0.0f, 8.0f);
                    if (accentButton(uiFonts, "REJOINDRE", ImVec2(130.0f, 34.0f), Palette::Cyan, true)) {
                        clientMapBound = false;
                        startJoin(ipBuf, static_cast<std::uint16_t>(portInput));
                    }

                    if (!menuError.empty()) {
                        ImGui::Dummy(ImVec2(0.0f, 4.0f));
                        drawPillBadge(uiFonts, menuError.c_str(), Palette::Coral);
                    }

                    ImGui::Dummy(ImVec2(0.0f, 12.0f));
                    drawSectionHeader(uiFonts, "COMMANDES RAPIDES", Palette::Violet);

                    // Clean two-column key cheat sheet reflecting the player's actual custom keybinds!
                    auto keyRow = [&](const std::string& k1, const char* d1, const std::string& k2, const char* d2) {
                        ImGui::PushFont(uiFonts.small);
                        ImGui::TextColored(Palette::Cyan, "%-10s", k1.c_str());
                        ImGui::SameLine(86.0f);
                        ImGui::TextColored(Palette::TextPrimary, "%s", d1);
                        ImGui::SameLine(rAvailW * 0.52f);
                        ImGui::TextColored(Palette::Cyan, "%-9s", k2.c_str());
                        ImGui::SameLine(rAvailW * 0.52f + 78.0f);
                        ImGui::TextColored(Palette::TextPrimary, "%s", d2);
                        ImGui::PopFont();
                    };
                    const std::string moveKeys = inputManager.bindingLabel(game::BindAction::MoveForward)
                                               + inputManager.bindingLabel(game::BindAction::MoveLeft)
                                               + inputManager.bindingLabel(game::BindAction::MoveBackward)
                                               + inputManager.bindingLabel(game::BindAction::MoveRight);
                    keyRow(moveKeys,                                                      "Deplacer",     "1 / 2 / 3", "Armes");
                    keyRow(inputManager.bindingLabel(game::BindAction::Aim),              "Viser/Lunette", inputManager.bindingLabel(game::BindAction::GravityShift), "GravShift");
                    keyRow(inputManager.bindingLabel(game::BindAction::JumpGlide),        "Saut/Planeur",  inputManager.bindingLabel(game::BindAction::Melee),        "Couteau");
                    keyRow(inputManager.bindingLabel(game::BindAction::AirDash),          "Air Dash",      inputManager.bindingLabel(game::BindAction::Grapple),      "Grappin");
                    keyRow(inputManager.bindingLabel(game::BindAction::ReloadKillstreak), "Rech./Salve",   inputManager.bindingLabel(game::BindAction::Scoreboard),   "Scores");

                    // Keybinds & Quit buttons anchored cleanly at bottom of right card
                    const float remY = ImGui::GetContentRegionAvail().y;
                    if (remY > 44.0f) {
                        ImGui::Dummy(ImVec2(0.0f, remY - 40.0f));
                    }
                    const float botW = (rAvailW - 10.0f) * 0.5f;
                    if (accentButton(uiFonts, "CONTROLES / TOUCHES", ImVec2(botW, 36.0f), Palette::Cyan, false)) {
                        showKeybindsModal = true;
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    if (accentButton(uiFonts, "QUITTER", ImVec2(botW, 36.0f), Palette::Coral, false)) {
                        running = false;
                    }
                }
                ImGui::EndChild();
                ImGui::PopStyleColor();
                }
                ImGui::End();
            }
        }
        // ==================== SOLO MODE (Unified GameSimulation + Bots + Mutators) ====================
        else if (mode == AppMode::Solo) {
            if (!pauseMenuOpen) {
                if (input.mouseDeltaX != 0 || input.mouseDeltaY != 0) {
                    camera.applyMouseDelta(input.mouseDeltaX, input.mouseDeltaY);
                }
                if (input.spawnBoxPressed)     soloSim.spawnSandboxProp(soloPlayerId, phys3d::ShapeType::Box);
                if (input.spawnSpherePressed)  soloSim.spawnSandboxProp(soloPlayerId, phys3d::ShapeType::Sphere);
                if (input.spawnCapsulePressed) soloSim.spawnSandboxProp(soloPlayerId, phys3d::ShapeType::Capsule);

                const game::PlayerInputCmd cmd = game::makePlayerInputCmd(input, camera, ++soloInputTick, activeWeapon);
                soloSim.submitInput(soloPlayerId, cmd);

                soloAccumulator += std::min(frameDt, game::GameSimulation::FIXED_DT * 6.0f);
                bool stepped = false;
                while (soloAccumulator >= game::GameSimulation::FIXED_DT) {
                    soloPrevSnap = soloCurrSnap;
                    soloSim.stepTick(game::GameSimulation::FIXED_DT);
                    mpView.pushEvents(soloSim.drainEvents(), soloPlayerId);
                    soloAccumulator -= game::GameSimulation::FIXED_DT;
                    stepped = true;
                }
                if (stepped) {
                    soloCurrSnap = soloSim.buildSnapshot();
                }
                mpView.updateEffects(frameDt);
                if (tutorialState.active) {
                    tutorialState.update(input, soloCurrSnap, soloPlayerId, activeWeapon, frameDt);
                }
            }

            const float alpha = phys3d::clamp(soloAccumulator / game::GameSimulation::FIXED_DT, 0.0f, 1.0f);
            updateAdsAndScope(soloCurrSnap, soloPlayerId, input.aimHeld && !pauseMenuOpen, frameDt);
            mpView.syncLocalCamera(camera, soloPrevSnap, soloCurrSnap, alpha, soloPlayerId, frameDt);
            mpView.render(renderer, camera, soloPrevSnap, soloCurrSnap, alpha, soloPlayerId,
                          input.windowWidth, input.windowHeight, sniperScopeBlend > 0.35f);

            drawMultiplayerOverlays(
                uiFonts,
                inputManager,
                soloCurrSnap,
                mpView,
                camera,
                soloPlayerId,
                activeWeapon,
                tutorialState.active ? "TUTORIEL INTERACTIF" : ("SOLO | " + soloSim.currentMap().name),
                input.windowWidth,
                input.windowHeight,
                input.scoreboardHeld && !pauseMenuOpen,
                true,
                sniperScopeBlend
            );
            if (tutorialState.active && !pauseMenuOpen) {
                drawTutorialOverlay(uiFonts, tutorialState);
            }
        }
        // ==================== EDITOR MODE ====================
        else if (mode == AppMode::Editor) {
            const game::EditorResult edRes = editor.updateAndDrawUi(input.windowWidth, input.windowHeight, frameDt);
            editor.renderScene(renderer, input.windowWidth, input.windowHeight);

            if (edRes.requestPlaytest) {
                currentMapPath = editor.currentFilePath();
                startSoloWithMap(editor.map());
            } else if (edRes.requestQuit) {
                running = false;
            }
        }
        // ==================== HOST LAN (LISTEN SERVER) ====================
        else if (mode == AppMode::HostLan) {
            if (!pauseMenuOpen && (input.mouseDeltaX != 0 || input.mouseDeltaY != 0)) {
                camera.applyMouseDelta(input.mouseDeltaX, input.mouseDeltaY);
            }
            const game::PlayerInputCmd cmd = pauseMenuOpen
                ? game::PlayerInputCmd{netServer.sim().tick(), 0.0f, 0.0f, camera.yaw(), camera.pitch(), 0, activeWeapon}
                : game::makePlayerInputCmd(input, camera, netServer.sim().tick(), activeWeapon);
            netServer.submitLocalInput(cmd);

            if (hasHostPrevSnap) {
                hostPrevSnap = netServer.latestSnapshot();
            }
            netServer.update(frameDt);
            const auto& currSnap = netServer.latestSnapshot();
            if (!hasHostPrevSnap) {
                hostPrevSnap = currSnap;
                hasHostPrevSnap = true;
            }

            mpView.pushEvents(netServer.drainLocalEvents(), netServer.localPlayerId());
            mpView.updateEffects(frameDt);
            updateAdsAndScope(currSnap, netServer.localPlayerId(), input.aimHeld && !pauseMenuOpen, frameDt);
            mpView.syncLocalCamera(camera, hostPrevSnap, currSnap, 1.0f, netServer.localPlayerId(), frameDt);
            mpView.render(renderer, camera, hostPrevSnap, currSnap, 1.0f, netServer.localPlayerId(),
                          input.windowWidth, input.windowHeight, sniperScopeBlend > 0.35f);

            drawMultiplayerOverlays(
                uiFonts,
                inputManager,
                currSnap,
                mpView,
                camera,
                netServer.localPlayerId(),
                activeWeapon,
                "HOST LAN " + hostIpHint + ":" + std::to_string(netServer.port()),
                input.windowWidth,
                input.windowHeight,
                input.scoreboardHeld && !pauseMenuOpen,
                false,
                sniperScopeBlend
            );
        }
        // ==================== JOIN LAN (CLIENT) ====================
        else if (mode == AppMode::JoinLan) {
            netClient.update(frameDt);

            if (netClient.hasMap() && !clientMapBound) {
                mpView.setMap(netClient.mapData());
                clientMapBound = true;
            }

            if (netClient.isConnected() && netClient.hasMap()) {
                if (!pauseMenuOpen && (input.mouseDeltaX != 0 || input.mouseDeltaY != 0)) {
                    camera.applyMouseDelta(input.mouseDeltaX, input.mouseDeltaY);
                }
                const game::PlayerInputCmd liveCmd = pauseMenuOpen
                    ? game::PlayerInputCmd{0, 0.0f, 0.0f, camera.yaw(), camera.pitch(), 0, activeWeapon}
                    : game::makePlayerInputCmd(input, camera, 0, activeWeapon);
                netClient.stepLocalInput(liveCmd, frameDt);
            }

            mpView.pushEvents(netClient.drainEvents(), netClient.localPlayerId());
            mpView.updateEffects(frameDt);

            const game::WorldSnapshot* snapA = nullptr;
            const game::WorldSnapshot* snapB = nullptr;
            float interpAlpha = 1.0f;
            if (netClient.hasMap() && netClient.sampleInterpolatedSnapshots(snapA, snapB, interpAlpha)) {
                if (netClient.hasPrediction()) {
                    mpView.syncPredictedCamera(
                        camera,
                        netClient.predictedLocalPosition(),
                        netClient.predictedLocalGravityBasis(),
                        netClient.currentSnapshot(),
                        netClient.localPlayerId(),
                        frameDt
                    );
                } else {
                    mpView.syncLocalCamera(camera, *snapA, *snapB, interpAlpha, netClient.localPlayerId(), frameDt);
                }

                updateAdsAndScope(netClient.currentSnapshot(), netClient.localPlayerId(), input.aimHeld && !pauseMenuOpen, frameDt);
                mpView.render(renderer, camera, *snapA, *snapB, interpAlpha, netClient.localPlayerId(),
                              input.windowWidth, input.windowHeight, sniperScopeBlend > 0.35f);

                drawMultiplayerOverlays(
                    uiFonts,
                    inputManager,
                    netClient.currentSnapshot(),
                    mpView,
                    camera,
                    netClient.localPlayerId(),
                    activeWeapon,
                    "CLIENT LAN | Ping: " + std::to_string(netClient.pingMs()) + " ms (F3: Reseau)",
                    input.windowWidth,
                    input.windowHeight,
                    input.scoreboardHeld && !pauseMenuOpen,
                    false,
                    sniperScopeBlend
                );

                // Net Debug & Artificial Lag Simulator overlay (F3 or when Pause Menu is open)
                if (showNetDebug || pauseMenuOpen) {
                    ImGui::SetNextWindowPos(ImVec2(14.0f, 14.0f), ImGuiCond_Always);
                    ImGui::SetNextWindowSize(ImVec2(320.0f, 0.0f), ImGuiCond_Always);
                    ImGui::SetNextWindowBgAlpha(0.78f);
                    const ImGuiWindowFlags dFlags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                                    ImGuiWindowFlags_NoCollapse |
                                                    (pauseMenuOpen ? 0 : ImGuiWindowFlags_NoInputs);
                    if (ImGui::Begin("Reseau & Prediction (F3 / Echap)", nullptr, dFlags)) {
                        const auto& ps = netClient.predictionStats();
                        bool predOn = netClient.isPredictionEnabled();
                        if (ImGui::Checkbox("Prediction Client + Reconciliation", &predOn)) {
                            netClient.setPredictionEnabled(predOn);
                        }
                        float interpMs = netClient.interpDelayMs();
                        if (ImGui::SliderFloat("Buffer Interp (ms)", &interpMs, 15.0f, 200.0f, "%.0f ms")) {
                            netClient.setInterpDelayMs(interpMs);
                        }
                        ImGui::Separator();
                        ImGui::TextDisabled("Simulateur de conditions reseau :");
                        ImGui::SliderFloat("Latence (1-way ms)", &netClient.simConfig().oneWayLatencyMs, 0.0f, 200.0f, "%.0f ms");
                        ImGui::SliderFloat("Jitter (ms)", &netClient.simConfig().jitterMs, 0.0f, 50.0f, "%.0f ms");
                        ImGui::SliderFloat("Perte paquets (%%)", &netClient.simConfig().packetLossPct, 0.0f, 20.0f, "%.1f%%");
                        ImGui::Separator();
                        ImGui::Text("Ping effectif : %u ms | Buffer : %zu snaps", netClient.pingMs(), netClient.snapshotBufferSize());
                        ImGui::Text("Inputs en attente : %zu | Ack tick : %u", ps.pendingInputs, ps.lastAckTick);
                        ImGui::Text("Derniere correction : %.1f cm (%llu total)",
                                    ps.lastErrorMeters * 100.0f,
                                    static_cast<unsigned long long>(ps.reconciliations));
                    }
                    ImGui::End();
                }
            } else {
                using namespace game::ui;
                renderer.beginFrame(input.windowWidth, input.windowHeight, camera);
                drawBackdropVignette(input.windowWidth, input.windowHeight, 0.55f, 0.85f);
                ImGui::SetNextWindowPos(ImVec2(input.windowWidth * 0.5f, input.windowHeight * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
                ImGui::SetNextWindowSize(ImVec2(400.0f, 0.0f), ImGuiCond_Always);
                if (ImGui::Begin("##ConnectingCard", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
                    drawCardTopAccent(Palette::Cyan, 3.0f);
                    drawSectionHeader(uiFonts, "CONNEXION LAN", Palette::Cyan);
                    ImGui::TextWrapped("%s", netClient.statusText().c_str());
                    ImGui::Dummy(ImVec2(0.0f, 10.0f));
                    if (accentButton(uiFonts, "ANNULER / RETOUR MENU", ImVec2(-1.0f, 38.0f), Palette::Coral, false)) {
                        openMainMenu();
                    }
                }
                ImGui::End();
            }
        }

        // ==================== PAUSE MENU (Escape in Play Modes) ====================
        if (pauseMenuOpen && !showKeybindsModal) {
            using namespace game::ui;
            drawBackdropVignette(input.windowWidth, input.windowHeight, 0.42f, 0.68f);
            ImGui::SetNextWindowPos(ImVec2(input.windowWidth * 0.5f, input.windowHeight * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(ImVec2(420.0f, 0.0f), ImGuiCond_Always);
            if (ImGui::Begin("##PauseOverlay", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
                drawCardTopAccent(Palette::Cyan, 3.0f);
                ImGui::PushFont(uiFonts.title);
                ImGui::TextColored(Palette::TextPrimary, "PAUSE");
                ImGui::PopFont();
                ImGui::SameLine();
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 10.0f);
                drawPillBadge(uiFonts, "ECHAP POUR REPRENDRE", Palette::Cyan);

                ImGui::Dummy(ImVec2(0.0f, 6.0f));
                if (accentButton(uiFonts, "REPRENDRE LA PARTIE", ImVec2(-1.0f, 42.0f), Palette::Cyan, true)) {
                    inputManager.setMouseCaptured(true);
                }
                if (accentButton(uiFonts, "CONFIGURER LES TOUCHES", ImVec2(-1.0f, 36.0f), Palette::Violet, false)) {
                    showKeybindsModal = true;
                }

                if (mode == AppMode::HostLan) {
                    ImGui::Dummy(ImVec2(0.0f, 6.0f));
                    drawSectionHeader(uiFonts, "SERVEUR LAN ACTIF", Palette::Emerald);
                    char sBuf[128]{};
                    std::snprintf(sBuf, sizeof(sBuf), "%s:%u  •  %zu joueurs (%d bots)",
                                  hostIpHint.c_str(), netServer.port(), netServer.sim().playerCount(), netServer.sim().botCount());
                    drawPillBadge(uiFonts, sBuf, Palette::Emerald);
                    ImGui::Dummy(ImVec2(0.0f, 4.0f));
                    const float bw = (ImGui::GetContentRegionAvail().x - 10.0f) * 0.5f;
                    if (accentButton(uiFonts, "+ AJOUTER BOT", ImVec2(bw, 34.0f), Palette::Emerald, false)) {
                        netServer.addBot();
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    if (accentButton(uiFonts, "- RETIRER BOT", ImVec2(bw, 34.0f), Palette::Amber, false)) {
                        netServer.removeOneBot();
                    }
                }

                if (mode == AppMode::Solo) {
                    if (tutorialState.active) {
                        ImGui::Dummy(ImVec2(0.0f, 6.0f));
                        drawSectionHeader(uiFonts, "PROGRESSION TUTORIEL", Palette::Violet);
                        const float bw = (ImGui::GetContentRegionAvail().x - 10.0f) * 0.5f;
                        if (accentButton(uiFonts, "PASSER L'ETAPE", ImVec2(bw, 34.0f), Palette::Cyan, false)) {
                            tutorialState.advanceNow(activeWeapon);
                            inputManager.setMouseCaptured(true);
                        }
                        ImGui::SameLine(0.0f, 10.0f);
                        if (accentButton(uiFonts, "RECOMMENCER", ImVec2(bw, 34.0f), Palette::Violet, false)) {
                            activeWeapon = game::WeaponType::PulseRifle;
                            startTutorial();
                        }
                    }
                    ImGui::Dummy(ImVec2(0.0f, 6.0f));
                    drawSectionHeader(uiFonts, "BOTS & ARENE SOLO", Palette::Amber);
                    char bBuf[64]{};
                    std::snprintf(bBuf, sizeof(bBuf), "Bots IA actifs : %d", soloSim.botCount());
                    drawPillBadge(uiFonts, bBuf, Palette::Amber);
                    ImGui::Dummy(ImVec2(0.0f, 4.0f));
                    const float bw = (ImGui::GetContentRegionAvail().x - 10.0f) * 0.5f;
                    if (accentButton(uiFonts, "+ AJOUTER BOT", ImVec2(bw, 34.0f), Palette::Emerald, false)) {
                        soloSim.addBot();
                        soloCurrSnap = soloSim.buildSnapshot();
                    }
                    ImGui::SameLine(0.0f, 10.0f);
                    if (accentButton(uiFonts, "- RETIRER BOT", ImVec2(bw, 34.0f), Palette::Amber, false)) {
                        soloSim.removeOneBot();
                        soloCurrSnap = soloSim.buildSnapshot();
                    }
                    ImGui::Dummy(ImVec2(0.0f, 4.0f));
                    if (accentButton(uiFonts, "OUVRIR L'EDITEUR 3D (F2)", ImVec2(-1.0f, 36.0f), Palette::Violet, false)) {
                        mode = AppMode::Editor;
                        editor.open(soloSim.currentMap(), currentMapPath, mapsDir);
                    }
                    ImGui::Dummy(ImVec2(0.0f, 4.0f));
                    ImGui::PushFont(uiFonts.small);
                    ImGui::TextColored(Palette::TextMuted, "Changer d'arene :");
                    ImGui::PopFont();
                    for (const std::string& path : game::MapSerializer::listMapFiles(mapsDir)) {
                        const std::string fname = std::filesystem::path(path).stem().string();
                        if (ImGui::Button(fname.c_str(), ImVec2(-1.0f, 28.0f))) {
                            startSolo(path);
                        }
                    }
                }

                ImGui::Dummy(ImVec2(0.0f, 8.0f));
                const float fw = (ImGui::GetContentRegionAvail().x - 10.0f) * 0.5f;
                if (accentButton(uiFonts, "MENU PRINCIPAL", ImVec2(fw, 36.0f), Palette::TextMuted, false)) {
                    openMainMenu();
                }
                ImGui::SameLine(0.0f, 10.0f);
                if (accentButton(uiFonts, "QUITTER", ImVec2(fw, 36.0f), Palette::Coral, false)) {
                    running = false;
                }
            }
            ImGui::End();
        }

        if (showKeybindsModal) {
            drawKeybindsModal(uiFonts, inputManager, showKeybindsModal, input.windowWidth, input.windowHeight);
        }

        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);

        ++frameCount;
        titleTimer += frameDt;
        if (titleTimer >= 0.25f) {
            const int fps = static_cast<int>(std::round(static_cast<float>(frameCount) / titleTimer));
            std::ostringstream oss;
            if (mode == AppMode::MainMenu) {
                oss << "Phys3D Arena LAN | Menu Principal | FPS: " << fps;
            } else if (mode == AppMode::Editor) {
                oss << "Phys3D Editeur | " << editor.map().name << " | F2: Jouer | FPS: " << fps;
            } else if (mode == AppMode::HostLan) {
                oss << "Phys3D [HOST " << hostIpHint << ":" << netServer.port()
                    << "] | Joueurs: " << netServer.sim().playerCount()
                    << " | " << game::mutatorDisplayName(netServer.latestSnapshot().activeMutator)
                    << " | FPS: " << fps;
            } else if (mode == AppMode::JoinLan) {
                oss << "Phys3D [CLIENT | Ping " << netClient.pingMs() << "ms] | "
                    << netClient.statusText() << " | FPS: " << fps;
            } else {
                oss << "Phys3D [SOLO: " << soloSim.currentMap().name
                    << "] | " << game::mutatorDisplayName(soloCurrSnap.activeMutator)
                    << " | Bots: " << soloSim.botCount()
                    << " | FPS: " << fps;
            }
            SDL_SetWindowTitle(window, oss.str().c_str());
            titleTimer = 0.0f;
            frameCount = 0;
        }
    }

    stopNetworking();
    lanScanner.stop();
    renderer.shutdown();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_GL_DeleteContext(glCtx);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
