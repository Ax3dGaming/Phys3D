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
}

void printControls() {
    std::cout << "\n==========================================================\n"
              << "    PHYS3D ARENA - MULTIJOUEUR LAN & GRAVITE 3D           \n"
              << "==========================================================\n"
              << "  ZQSD / WASD    : Se deplacer\n"
              << "  Souris         : Regarder autour\n"
              << "  Espace / Shift : Sauter / Courir (stamina)\n"
              << "  A (AZERTY) / Q : Grappin physique (maintenir + Espace)\n"
              << "  1 / 2 / 3      : Pulse Rifle / Rocket / Gravity Gun\n"
              << "  Clic Gauche    : Tirer (recul propulsif sur Rocket!)\n"
              << "  Clic Droit / V : Gravity Shift (marcher sur murs/plafond)\n"
              << "  C / X          : Puits de Gravite (3s) / Reset gravite\n"
              << "  E / B / G      : Explosion / Inverser gravite / Lune-Terre\n"
              << "  4 / 5 / 6      : Spawn Cube / Sphere / Capsule (Solo)\n"
              << "  F2             : Editeur d'arenes 3D (en Solo)\n"
              << "  Tab            : Menu Pause / Ajouter-Retirer Bots\n"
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

    // 2. Oddball + Global Gravity Cooldown test on Titan Skyport (96x48x96m!)
    {
        game::GameSimulation oddSim;
        game::MatchSettings oddCfg;
        oddCfg.gameMode = game::GameModeType::Oddball;
        oddCfg.scoreLimit = 25;
        oddCfg.randomMutators = false;
        oddCfg.initialMutator = game::RoundMutator::BouncyBullets;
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

    const bool ok = clientReady && gotThreePlayers && interpOk &&
                    hostId != game::INVALID_PLAYER_ID &&
                    client.localPlayerId() != game::INVALID_PLAYER_ID &&
                    server.sim().botCount() == 1 &&
                    client.mapData().name == cubeMap.name &&
                    client.currentSnapshot().activeMutator == game::RoundMutator::InfiniteGrapple &&
                    client.predictionStats().lastAckTick > 0 &&
                    predDrift < 1.5f;

    std::cout << "[SmokeTest] ENet+Bots+Mutators+Grapple OK=" << (ok ? "YES" : "NO")
              << " | serverTick=" << server.sim().tick()
              << " | players=" << client.currentSnapshot().players.size()
              << " | bots=" << server.sim().botCount()
              << " | ackTick=" << client.predictionStats().lastAckTick
              << " | predDrift=" << predDrift << "m"
              << " | snapBuf=" << client.snapshotBufferSize() << "\n";

    client.disconnect();
    server.stop();
    return ok ? 0 : 1;
}

void drawWeaponBarHud(
    game::WeaponType activeWeapon,
    float cdRatio,
    bool carryingOddball,
    bool grappleActive,
    int width,
    int height,
    bool soloHint
) {
    const ImGuiWindowFlags hudFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs |
                                      ImGuiWindowFlags_NoSavedSettings;

    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) * 0.5f, static_cast<float>(height) - 18.0f), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(530.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.72f);
    if (ImGui::Begin("##WeaponBarHUD", nullptr, hudFlags)) {
        if (carryingOddball) {
            ImGui::TextColored(ImVec4(1.0f, 0.84f, 0.16f, 1.0f), "ORBE GRAVITATIONNEL PORTE — Tir bloque (Grappin A/Q actif !)");
        } else {
            const char* names[3] = {"[1] Pulse Rifle", "[2] Rocket", "[3] Gravity Gun"};
            const ImVec4 cols[3] = {
                {0.25f, 0.92f, 1.00f, 1.0f},
                {1.00f, 0.50f, 0.16f, 1.0f},
                {0.80f, 0.35f, 1.00f, 1.0f}
            };
            for (int i = 0; i < 3; ++i) {
                if (i > 0) ImGui::SameLine(0.0f, 16.0f);
                const bool active = (static_cast<int>(activeWeapon) == i);
                if (active) {
                    ImGui::TextColored(cols[i], "> %s <", names[i]);
                } else {
                    ImGui::TextDisabled("%s", names[i]);
                }
            }
            if (grappleActive) {
                ImGui::SameLine(0.0f, 14.0f);
                ImGui::TextColored(ImVec4(0.25f, 1.0f, 0.88f, 1.0f), "[GRAPPIN]");
            }
        }
        ImGui::ProgressBar(1.0f - cdRatio, ImVec2(-1.0f, 5.0f), "");
        if (soloHint) {
            ImGui::TextDisabled("Clic G: Tir | Clic D: GravShift | A/Q: Grappin | C: Puits 3s | 4-6: Props | F2: Editeur");
        } else {
            ImGui::TextDisabled("Clic G: Tir | 1-3/Molette: Arme | Clic D: GravShift | A/Q: Grappin | C: Puits 3s");
        }
    }
    ImGui::End();
}

void drawMultiplayerOverlays(
    const game::WorldSnapshot& snap,
    const game::MultiplayerView& view,
    game::PlayerId localId,
    game::WeaponType activeWeapon,
    const std::string& headerInfo,
    int width,
    int height,
    bool isSolo = false
) {
    const ImGuiWindowFlags hudFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs |
                                      ImGuiWindowFlags_NoSavedSettings;

    // 1. Top-Center Active Mutator & Oddball Banner
    float topBannerY = 12.0f;
    if (snap.activeMutator != game::RoundMutator::None) {
        ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) * 0.5f, topBannerY), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.75f);
        if (ImGui::Begin("##MutatorHUD", nullptr, hudFlags | ImGuiWindowFlags_AlwaysAutoResize)) {
            if (snap.activeMutator == game::RoundMutator::PeriodicInvert) {
                ImGui::TextColored(
                    ImVec4(0.76f, 0.48f, 1.0f, 1.0f),
                    "MUTATEUR : %s (inversion dans %.1fs)",
                    game::mutatorDisplayName(snap.activeMutator),
                    std::max(0.0f, snap.mutatorCountdown)
                );
            } else {
                ImGui::TextColored(
                    ImVec4(0.42f, 0.92f, 1.0f, 1.0f),
                    "MUTATEUR : %s",
                    game::mutatorDisplayName(snap.activeMutator)
                );
            }
        }
        ImGui::End();
        topBannerY += 38.0f;
    }

    if (snap.gameMode == game::GameModeType::Oddball) {
        ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) * 0.5f, topBannerY), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.78f);
        if (ImGui::Begin("##OddballHUD", nullptr, hudFlags | ImGuiWindowFlags_AlwaysAutoResize)) {
            if (snap.oddballCarrierId == localId) {
                ImGui::TextColored(
                    snap.oddballHeavyPhase ? ImVec4(1.0f, 0.45f, 0.16f, 1.0f) : ImVec4(1.0f, 0.90f, 0.22f, 1.0f),
                    "PATATE CHAUDE : VOUS PORTEZ L'ORBE ! [%s]",
                    snap.oddballHeavyPhase ? "ULTRA-LOURD" : "FLOTTANT"
                );
            } else if (snap.oddballCarrierId != game::INVALID_PLAYER_ID) {
                std::string carrierName = "Inconnu";
                for (const auto& p : snap.players) {
                    if (p.id == snap.oddballCarrierId) { carrierName = p.name; break; }
                }
                ImGui::TextColored(
                    ImVec4(1.0f, 0.80f, 0.24f, 1.0f),
                    "PATATE CHAUDE : Porte par %s [%s]",
                    carrierName.c_str(),
                    snap.oddballHeavyPhase ? "LOURD" : "FLOTTANT"
                );
            } else {
                ImGui::TextColored(ImVec4(1.0f, 0.92f, 0.35f, 1.0f), "PATATE CHAUDE : Orbe libre dans l'arene !");
            }
        }
        ImGui::End();
    }

    // 2. Top-Right Scoreboard + Killfeed
    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) - 312.0f, 12.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(300.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.68f);
    if (ImGui::Begin("##ScoreboardHUD", nullptr, hudFlags)) {
        ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "%s", headerInfo.c_str());
        if (snap.gameMode == game::GameModeType::Oddball) {
            ImGui::TextDisabled("Patate Chaude : premier a %d pts", snap.fragLimit);
        } else {
            ImGui::TextDisabled("Match FFA : premier a %d frags", snap.fragLimit);
        }
        // Global gravity status + shared cooldown indicator ([B] Invert / [G] Moon)
        const char* gravLabel = snap.invertedGravity
            ? (snap.lowGravity ? "Inversee + Lune" : "Inversee (+Y)")
            : (snap.lowGravity ? "Lunaire (0.3x)" : "Normale (-Y)");
        if (snap.globalGravityCooldown > 0.05f) {
            ImGui::TextColored(
                ImVec4(1.0f, 0.58f, 0.24f, 1.0f),
                "Gravite [B/G] : %s (%.1fs)",
                gravLabel,
                snap.globalGravityCooldown
            );
        } else {
            ImGui::TextColored(
                ImVec4(0.35f, 0.92f, 0.52f, 1.0f),
                "Gravite [B/G] : %s (PRETE)",
                gravLabel
            );
        }
        ImGui::Separator();

        std::vector<const game::PlayerNetState*> sorted;
        sorted.reserve(snap.players.size());
        for (const auto& p : snap.players) sorted.push_back(&p);
        std::sort(sorted.begin(), sorted.end(), [](const auto* a, const auto* b) {
            return a->kills > b->kills;
        });

        for (const auto* p : sorted) {
            const bool isMe = (p->id == localId);
            const bool hasOrb = (snap.gameMode == game::GameModeType::Oddball && snap.oddballCarrierId == p->id);
            ImGui::TextColored(
                ImVec4(p->color.r, p->color.g, p->color.b, 1.0f),
                "%s%s%s",
                p->name.c_str(),
                isMe ? " *" : "",
                hasOrb ? " [ORBE]" : ""
            );
            ImGui::SameLine(165.0f);
            if (snap.gameMode == game::GameModeType::Oddball) {
                ImGui::Text("%d pts  %dD  %dPV", p->kills, p->deaths, static_cast<int>(std::round(p->health)));
            } else {
                ImGui::Text("%dK / %dD  %dPV", p->kills, p->deaths, static_cast<int>(std::round(p->health)));
            }
        }

        if (!view.killfeed().empty()) {
            ImGui::Separator();
            for (const auto& kf : view.killfeed()) {
                const float a = phys3d::clamp(kf.timeLeft / 1.5f, 0.2f, 1.0f);
                ImGui::TextColored(ImVec4(kf.color.r, kf.color.g, kf.color.b, a), "%s", kf.text.c_str());
            }
        }
    }
    ImGui::End();

    // 3. Bottom-Center Weapon Bar + Grapple/Oddball status
    float cdRatio = 0.0f;
    bool grappleActive = false;
    for (const auto& p : snap.players) {
        if (p.id == localId) {
            cdRatio = p.weaponCooldownRatio;
            grappleActive = p.grappleActive;
            break;
        }
    }
    const bool carryingOddball = (snap.gameMode == game::GameModeType::Oddball && snap.oddballCarrierId == localId);
    drawWeaponBarHud(activeWeapon, cdRatio, carryingOddball, grappleActive, width, height, isSolo);

    // 4. Final Kill Slow-Mo & Victory Banner
    if (snap.slowMoActive || snap.matchOver) {
        ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) * 0.5f, static_cast<float>(height) * 0.28f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(460.0f, 0.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.86f);
        if (ImGui::Begin("##VictoryBanner", nullptr, hudFlags)) {
            if (snap.slowMoActive) {
                ImGui::TextColored(ImVec4(1.0f, 0.88f, 0.20f, 1.0f), "RALENTI FINAL — VICTOIRE DE %s !", snap.winnerName.c_str());
                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.65f, 0.90f, 1.0f, 1.0f), "Action finale au ralenti (0.22x)...");
            } else {
                ImGui::TextColored(ImVec4(1.0f, 0.86f, 0.22f, 1.0f), "VICTOIRE DE %s !", snap.winnerName.c_str());
                ImGui::Separator();
                ImGui::Text("Nouvelle manche dans %.1f s...", std::max(0.0f, snap.matchRestartTimer));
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
    ImGui::StyleColorsDark();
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

    auto stopNetworking = [&]() {
        netClient.disconnect();
        netServer.stop();
    };

    auto startSoloWithMap = [&](const game::MapData& mapData) {
        stopNetworking();
        lanScanner.stop();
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
    game::WeaponType activeWeapon = game::WeaponType::PulseRifle;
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
        const bool uiBlocksMouse = inMenu || inEditor || pauseMenuOpen;
        const bool uiBlocksKeyboard = inMenu || inEditor;

        const game::FrameInput input = inputManager.poll(uiBlocksMouse, uiBlocksKeyboard);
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

        // ==================== MAIN MENU ====================
        if (mode == AppMode::MainMenu) {
            lanScanner.update(frameDt);
            menuOrbitAngle += frameDt * 0.22f;
            camera.setTargetGravityBasis(phys3d::Quat::identity(), true);
            camera.setPosition({std::sin(menuOrbitAngle) * 14.0f, 11.0f, std::cos(menuOrbitAngle) * 14.0f});
            camera.resetAngles(menuOrbitAngle, -0.35f);
            mpView.updateEffects(frameDt);
            mpView.render(renderer, camera, soloCurrSnap, soloCurrSnap, 1.0f, game::INVALID_PLAYER_ID,
                          input.windowWidth, input.windowHeight);

            ImGui::SetNextWindowPos(ImVec2(input.windowWidth * 0.5f, input.windowHeight * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(ImVec2(510.0f, 0.0f), ImGuiCond_Always);
            if (ImGui::Begin("Phys3D Arena — Multijoueur LAN & Gravite", nullptr,
                             ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
                ImGui::InputText("Pseudo", nameBuf, sizeof(nameBuf));
                ImGui::Separator();

                const auto mapFiles = game::MapSerializer::listMapFiles(mapsDir);
                const std::string curMapLabel = std::filesystem::path(currentMapPath).filename().string();
                if (ImGui::BeginCombo("Arene (.json)", curMapLabel.c_str())) {
                    for (const auto& p : mapFiles) {
                        const std::string fn = std::filesystem::path(p).filename().string();
                        if (ImGui::Selectable(fn.c_str(), p == currentMapPath)) {
                            currentMapPath = p;
                            if (game::MapSerializer::loadFromFile(p, selectedMap)) {
                                loadMenuPreview(selectedMap);
                            }
                        }
                    }
                    ImGui::EndCombo();
                }

                // Match Rules: Mode, Mutators, Training Bots
                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.96f, 0.78f, 0.30f, 1.0f), "REGLES DE LA PARTIE (Solo & Host LAN)");
                int modeIdx = static_cast<int>(matchSettings.gameMode);
                const char* modeNames[2] = {"Deathmatch FFA", "Patate Chaude (Oddball)"};
                if (ImGui::Combo("Mode de jeu", &modeIdx, modeNames, 2)) {
                    matchSettings.gameMode = static_cast<game::GameModeType>(modeIdx);
                    matchSettings.scoreLimit = (matchSettings.gameMode == game::GameModeType::Oddball) ? 45 : 10;
                }

                ImGui::SetNextItemWidth(100.0f);
                const char* limitLabel = (matchSettings.gameMode == game::GameModeType::Oddball) ? "Pts Orbe" : "Frags";
                ImGui::InputInt(limitLabel, &matchSettings.scoreLimit, 1, 5);
                matchSettings.scoreLimit = std::clamp(matchSettings.scoreLimit, 3, 120);

                ImGui::SameLine(0.0f, 20.0f);
                ImGui::SetNextItemWidth(135.0f);
                ImGui::SliderInt("Bots IA", &matchSettings.botCount, 0, 4);

                ImGui::Checkbox("Mutateurs aleatoires a chaque manche", &matchSettings.randomMutators);
                int mutIdx = static_cast<int>(matchSettings.initialMutator);
                const char* mutNames[6] = {
                    "Classique (Aucun)",
                    "Gravite Lunaire",
                    "Inversion toutes les 15s",
                    "Balles Rebondissantes",
                    "Recul x3 (Rocket Jump!)",
                    "Grappin Infini"
                };
                if (ImGui::Combo(matchSettings.randomMutators ? "Mutateur 1ere manche" : "Mutateur fixe", &mutIdx, mutNames, 6)) {
                    matchSettings.initialMutator = static_cast<game::RoundMutator>(mutIdx);
                }

                ImGui::Spacing();
                if (ImGui::Button("Jouer en Solo (+ Bots)", ImVec2(238, 34))) {
                    startSolo(currentMapPath);
                }
                ImGui::SameLine();
                if (ImGui::Button("Editeur d'Arenes 3D", ImVec2(242, 34))) {
                    lanScanner.stop();
                    game::MapData m;
                    if (!game::MapSerializer::loadFromFile(currentMapPath, m)) m = selectedMap;
                    mode = AppMode::Editor;
                    editor.open(m, currentMapPath, mapsDir);
                }

                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.45f, 1.0f), "HEBERGER UNE PARTIE LAN (Drop-in / Drop-out)");
                ImGui::TextDisabled("IP : %s | Port UDP :", hostIpHint.c_str());
                ImGui::SameLine();
                ImGui::SetNextItemWidth(85.0f);
                ImGui::InputInt("##PortHost", &portInput, 0, 0);
                portInput = std::clamp(portInput, 1024, 65535);

                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.58f, 0.28f, 1.0f));
                if (ImGui::Button("Demarrer Serveur LAN (Host)", ImVec2(-1, 34))) {
                    hasHostPrevSnap = false;
                    startHost(currentMapPath, static_cast<std::uint16_t>(portInput));
                }
                ImGui::PopStyleColor();

                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.35f, 0.78f, 1.0f, 1.0f), "REJOINDRE UNE PARTIE LAN");
                const auto& discovered = lanScanner.servers();
                if (discovered.empty()) {
                    ImGui::TextDisabled("Recherche de parties sur le reseau local (UDP :7778)...");
                } else {
                    for (const auto& srv : discovered) {
                        std::ostringstream label;
                        label << srv.serverName << " [" << srv.mapName << "] ("
                              << srv.playerCount << "/" << srv.maxPlayers << ") - "
                              << srv.ip << ":" << srv.port;
                        if (ImGui::Button(label.str().c_str(), ImVec2(-1, 28))) {
                            clientMapBound = false;
                            startJoin(srv.ip, srv.port);
                        }
                    }
                }

                ImGui::Spacing();
                ImGui::SetNextItemWidth(240.0f);
                ImGui::InputText("IP Directe", ipBuf, sizeof(ipBuf));
                ImGui::SameLine();
                if (ImGui::Button("Rejoindre IP", ImVec2(-1, 0))) {
                    clientMapBound = false;
                    startJoin(ipBuf, static_cast<std::uint16_t>(portInput));
                }

                if (!menuError.empty()) {
                    ImGui::Separator();
                    ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "%s", menuError.c_str());
                }

                ImGui::Separator();
                if (ImGui::Button("Quitter le jeu", ImVec2(-1, 0))) {
                    running = false;
                }
            }
            ImGui::End();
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
            }

            const float alpha = phys3d::clamp(soloAccumulator / game::GameSimulation::FIXED_DT, 0.0f, 1.0f);
            mpView.syncLocalCamera(camera, soloPrevSnap, soloCurrSnap, alpha, soloPlayerId, frameDt);
            mpView.render(renderer, camera, soloPrevSnap, soloCurrSnap, alpha, soloPlayerId,
                          input.windowWidth, input.windowHeight);

            drawMultiplayerOverlays(
                soloCurrSnap,
                mpView,
                soloPlayerId,
                activeWeapon,
                "SOLO | " + soloSim.currentMap().name,
                input.windowWidth,
                input.windowHeight,
                true
            );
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
            mpView.syncLocalCamera(camera, hostPrevSnap, currSnap, 1.0f, netServer.localPlayerId(), frameDt);
            mpView.render(renderer, camera, hostPrevSnap, currSnap, 1.0f, netServer.localPlayerId(),
                          input.windowWidth, input.windowHeight);

            drawMultiplayerOverlays(
                currSnap,
                mpView,
                netServer.localPlayerId(),
                activeWeapon,
                "HOST LAN " + hostIpHint + ":" + std::to_string(netServer.port()),
                input.windowWidth,
                input.windowHeight,
                false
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

                mpView.render(renderer, camera, *snapA, *snapB, interpAlpha, netClient.localPlayerId(),
                              input.windowWidth, input.windowHeight);

                drawMultiplayerOverlays(
                    netClient.currentSnapshot(),
                    mpView,
                    netClient.localPlayerId(),
                    activeWeapon,
                    "CLIENT LAN | Ping: " + std::to_string(netClient.pingMs()) + " ms (F3: Reseau)",
                    input.windowWidth,
                    input.windowHeight,
                    false
                );

                // Net Debug & Artificial Lag Simulator overlay (F3 or when Pause Menu is open)
                if (showNetDebug || pauseMenuOpen) {
                    ImGui::SetNextWindowPos(ImVec2(14.0f, 14.0f), ImGuiCond_Always);
                    ImGui::SetNextWindowSize(ImVec2(320.0f, 0.0f), ImGuiCond_Always);
                    ImGui::SetNextWindowBgAlpha(0.78f);
                    const ImGuiWindowFlags dFlags = ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                                                    ImGuiWindowFlags_NoCollapse |
                                                    (pauseMenuOpen ? 0 : ImGuiWindowFlags_NoInputs);
                    if (ImGui::Begin("Reseau & Prediction (F3 / Tab)", nullptr, dFlags)) {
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
                renderer.beginFrame(input.windowWidth, input.windowHeight, camera);
                ImGui::SetNextWindowPos(ImVec2(input.windowWidth * 0.5f, input.windowHeight * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
                if (ImGui::Begin("Connexion LAN", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
                    ImGui::Text("%s", netClient.statusText().c_str());
                    if (ImGui::Button("Annuler / Retour Menu")) {
                        openMainMenu();
                    }
                }
                ImGui::End();
            }
        }

        // ==================== PAUSE MENU (Tab in Play Modes) ====================
        if (pauseMenuOpen) {
            ImGui::SetNextWindowPos(ImVec2(input.windowWidth * 0.5f, input.windowHeight * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(ImVec2(360.0f, 0.0f), ImGuiCond_Always);
            if (ImGui::Begin("Menu Pause (Tab)", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
                if (ImGui::Button("Reprendre", ImVec2(-1, 32))) {
                    inputManager.setMouseCaptured(true);
                }

                if (mode == AppMode::HostLan) {
                    ImGui::Separator();
                    ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.45f, 1.0f), "Serveur actif : %s:%u", hostIpHint.c_str(), netServer.port());
                    ImGui::Text("Joueurs : %zu (dont %d bots)", netServer.sim().playerCount(), netServer.sim().botCount());
                    if (ImGui::Button("+ Ajouter un Bot", ImVec2(165, 28))) {
                        netServer.addBot();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("- Retirer un Bot", ImVec2(165, 28))) {
                        netServer.removeOneBot();
                    }
                }

                if (mode == AppMode::Solo) {
                    ImGui::Separator();
                    ImGui::Text("Bots actifs : %d", soloSim.botCount());
                    if (ImGui::Button("+ Ajouter un Bot", ImVec2(165, 28))) {
                        soloSim.addBot();
                        soloCurrSnap = soloSim.buildSnapshot();
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("- Retirer un Bot", ImVec2(165, 28))) {
                        soloSim.removeOneBot();
                        soloCurrSnap = soloSim.buildSnapshot();
                    }
                    ImGui::Spacing();
                    if (ImGui::Button("Ouvrir l'Editeur de Map (F2)", ImVec2(-1, 30))) {
                        mode = AppMode::Editor;
                        editor.open(soloSim.currentMap(), currentMapPath, mapsDir);
                    }
                    ImGui::Separator();
                    ImGui::TextDisabled("Changer d'arene (Solo) :");
                    for (const std::string& path : game::MapSerializer::listMapFiles(mapsDir)) {
                        const std::string fname = std::filesystem::path(path).filename().string();
                        if (ImGui::Button(fname.c_str(), ImVec2(-1, 0))) {
                            startSolo(path);
                        }
                    }
                }

                ImGui::Separator();
                if (ImGui::Button("Retour au Menu Principal", ImVec2(-1, 30))) {
                    openMainMenu();
                }
                if (ImGui::Button("Quitter le jeu", ImVec2(-1, 0))) {
                    running = false;
                }
            }
            ImGui::End();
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
