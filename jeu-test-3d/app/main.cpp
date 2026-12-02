#include "camera/Camera.hpp"
#include "editor/MapEditor.hpp"
#include "input/InputManager.hpp"
#include "map/MapData.hpp"
#include "net/LanDiscovery.hpp"
#include "net/NetSession.hpp"
#include "renderer/Renderer.hpp"
#include "scene/ArenaScene.hpp"
#include "scene/MultiplayerView.hpp"

#include <SDL2/SDL.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl2.h>
#include <phys3d/phys3d.hpp>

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
}

void printControls() {
    std::cout << "\n====================================================\n"
              << "    PHYS3D ARENA - MULTIJOUEUR LAN & GRAVITE 3D     \n"
              << "====================================================\n"
              << "  ZQSD / WASD    : Se deplacer\n"
              << "  Souris         : Regarder autour\n"
              << "  Espace / Shift : Sauter / Courir (stamina)\n"
              << "  Clic Gauche    : Tirer une boule physique\n"
              << "  Clic Droit     : Tir Laser Hitscan / Impulsion\n"
              << "  E              : Explosion physique\n"
              << "  V / X          : Gravity Shift (murs/plafond) / Reset\n"
              << "  C              : Grenade Vortex Gravitationnel (6s)\n"
              << "  B / G          : Inverser gravite / Lune-Terre\n"
              << "  F2             : Editeur d'arenes 3D (en Solo)\n"
              << "  Tab            : Menu Pause / Quitter partie\n"
              << "====================================================\n\n";
}

int runHeadlessSmokeTest(const std::string& mapsDir) {
    ensureBuiltInMapsExist(mapsDir);

    // 1. JSON map roundtrip + solo simulation
    game::MapData cubeMap;
    std::string err;
    if (!game::MapSerializer::loadFromFile(mapsDir + "/gravity_cube.json", cubeMap, &err)) {
        std::cerr << "[SmokeTest] Failed to load gravity_cube.json: " << err << "\n";
        return 1;
    }

    {
        game::Camera cam;
        game::ArenaScene scene;
        scene.loadMap(cubeMap, cam);
        for (int i = 0; i < 60; ++i) {
            scene.stepFixed(cam, game::FrameInput{}, game::ArenaScene::FIXED_DT);
        }
    }

    // 2. Real ENet Listen Server + Remote Client loopback integration test on 127.0.0.1:17777
    game::net::NetServer server;
    if (!server.start(17777, "SmokeTestHost", cubeMap, 8, false)) {
        std::cerr << "[SmokeTest] NetServer failed to start.\n";
        return 1;
    }
    const game::PlayerId hostId = server.addLocalPlayer("Host");

    game::net::NetClient client;
    // Test under simulated 60ms one-way latency (~120ms RTT) + 5% packet loss!
    client.simConfig().oneWayLatencyMs = 60.0f;
    client.simConfig().jitterMs = 10.0f;
    client.simConfig().packetLossPct = 5.0f;
    if (!client.connect("127.0.0.1", 17777, "Client")) {
        std::cerr << "[SmokeTest] NetClient failed to initiate connect.\n";
        return 1;
    }

    bool clientReady = false;
    bool gotTwoPlayers = false;
    bool interpOk = false;
    for (int step = 0; step < 180; ++step) {
        game::PlayerInputCmd hostCmd{};
        hostCmd.tick = static_cast<std::uint32_t>(step + 1);
        hostCmd.moveForward = 1.0f;
        server.submitLocalInput(hostCmd);

        if (client.isConnected() && client.hasMap()) {
            clientReady = true;
            game::PlayerInputCmd cliCmd{};
            cliCmd.moveForward = (step < 110) ? 1.0f : 0.0f;
            if (step == 60) cliCmd.buttons = game::BTN_SHOOT;
            if (step == 80) cliCmd.buttons = game::BTN_JUMP;
            client.stepLocalInput(cliCmd, game::GameSimulation::FIXED_DT);
        }

        server.update(game::GameSimulation::FIXED_DT);
        client.update(game::GameSimulation::FIXED_DT);

        if (client.hasSnapshot() && client.currentSnapshot().players.size() == 2) {
            gotTwoPlayers = true;
            const game::WorldSnapshot* sA = nullptr;
            const game::WorldSnapshot* sB = nullptr;
            float alpha = 0.0f;
            interpOk = client.sampleInterpolatedSnapshots(sA, sB, alpha);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }

    // Compare predicted client position vs authoritative server position after settling
    const auto* srvClientState = server.sim().findPlayerState(client.localPlayerId());
    const float predDrift = srvClientState
        ? phys3d::distance(client.predictedLocalPosition(), srvClientState->position)
        : 999.0f;

    const bool ok = clientReady && gotTwoPlayers && interpOk &&
                    hostId == 1 && client.localPlayerId() == 2 &&
                    client.mapData().name == cubeMap.name &&
                    client.predictionStats().lastAckTick > 0 &&
                    predDrift < 1.5f;

    std::cout << "[SmokeTest] ENet Lag+Prediction OK=" << (ok ? "YES" : "NO")
              << " | serverTick=" << server.sim().tick()
              << " | ackTick=" << client.predictionStats().lastAckTick
              << " | pending=" << client.predictionStats().pendingInputs
              << " | reconciles=" << client.predictionStats().reconciliations
              << " | predDrift=" << predDrift << "m"
              << " | snapBuf=" << client.snapshotBufferSize() << "\n";

    client.disconnect();
    server.stop();
    return ok ? 0 : 1;
}

void drawMultiplayerScoreboard(
    const game::WorldSnapshot& snap,
    game::PlayerId localId,
    const std::string& headerInfo,
    int width
) {
    ImGui::SetNextWindowPos(ImVec2(static_cast<float>(width) - 270.0f, 12.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(258.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.65f);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoInputs |
                                   ImGuiWindowFlags_NoSavedSettings;
    if (ImGui::Begin("##ScoreboardHUD", nullptr, flags)) {
        ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "%s", headerInfo.c_str());
        ImGui::Separator();
        for (const auto& p : snap.players) {
            const bool isMe = (p.id == localId);
            ImGui::TextColored(
                ImVec4(p.color.r, p.color.g, p.color.b, 1.0f),
                "%s%s", p.name.c_str(), isMe ? " (Vous)" : ""
            );
            ImGui::SameLine(145.0f);
            ImGui::Text("%dK/%dD  %dPV", p.kills, p.deaths, static_cast<int>(std::round(p.health)));
        }
    }
    ImGui::End();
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
    game::ArenaScene soloScene;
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

    // UI text buffers
    char nameBuf[64]{};
    char ipBuf[64]{};
    int portInput = static_cast<int>(gamePort);
    std::snprintf(nameBuf, sizeof(nameBuf), "%s", playerName.c_str());
    std::snprintf(ipBuf, sizeof(ipBuf), "%s", joinIp.c_str());

    const auto localIps = game::net::getLocalLanIPs();
    std::string hostIpHint = localIps.empty() ? "127.0.0.1" : localIps.front();

    inputManager.setEventHook([](const SDL_Event& ev) {
        ImGui_ImplSDL2_ProcessEvent(&ev);
    });
    inputManager.init(window);

    // Helper lambdas to switch modes cleanly
    auto stopNetworking = [&]() {
        netClient.disconnect();
        netServer.stop();
    };

    auto startSolo = [&](const std::string& mapPath) {
        stopNetworking();
        lanScanner.stop();
        game::MapData m;
        if (!game::MapSerializer::loadFromFile(mapPath, m)) {
            m = game::MapSerializer::createSandboxArena();
        }
        currentMapPath = mapPath;
        soloScene.loadMap(m, camera);
        mode = AppMode::Solo;
        inputManager.setMouseCaptured(true);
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
        if (netServer.start(port, playerName + "'s Arena", m, 8, true)) {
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

    auto openMainMenu = [&]() {
        stopNetworking();
        mode = AppMode::MainMenu;
        inputManager.setMouseCaptured(false);
        lanScanner.start(game::net::DEFAULT_DISCOVERY_PORT);
        // Background scene for menu preview
        soloScene.loadMap(selectedMap, camera);
    };

    // Initial startup mode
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

        if (input.toggleEditorPressed && (mode == AppMode::Solo || mode == AppMode::Editor)) {
            if (mode == AppMode::Solo) {
                mode = AppMode::Editor;
                inputManager.setMouseCaptured(false);
                editor.open(soloScene.currentMap(), currentMapPath, mapsDir);
            } else {
                mode = AppMode::Solo;
                currentMapPath = editor.currentFilePath();
                soloScene.loadMap(editor.map(), camera);
                inputManager.setMouseCaptured(true);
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
            soloScene.render(renderer, camera, input.windowWidth, input.windowHeight);

            ImGui::SetNextWindowPos(ImVec2(input.windowWidth * 0.5f, input.windowHeight * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(ImVec2(480.0f, 0.0f), ImGuiCond_Always);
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
                                soloScene.loadMap(selectedMap, camera);
                            }
                        }
                    }
                    ImGui::EndCombo();
                }

                if (ImGui::Button("Jouer en Solo", ImVec2(220, 34))) {
                    startSolo(currentMapPath);
                }
                ImGui::SameLine();
                if (ImGui::Button("Editeur d'Arenes 3D", ImVec2(225, 34))) {
                    lanScanner.stop();
                    game::MapData m;
                    if (!game::MapSerializer::loadFromFile(currentMapPath, m)) m = selectedMap;
                    mode = AppMode::Editor;
                    editor.open(m, currentMapPath, mapsDir);
                }

                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.45f, 1.0f), "HEBERGER UNE PARTIE LAN (Listen Server)");
                ImGui::TextDisabled("Votre IP locale : %s | Port UDP :", hostIpHint.c_str());
                ImGui::SameLine();
                ImGui::SetNextItemWidth(90.0f);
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
                ImGui::SetNextItemWidth(220.0f);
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
        // ==================== SOLO MODE ====================
        else if (mode == AppMode::Solo) {
            if (!pauseMenuOpen) {
                soloScene.update(input, camera, frameDt);
            }
            soloScene.render(renderer, camera, input.windowWidth, input.windowHeight);
        }
        // ==================== EDITOR MODE ====================
        else if (mode == AppMode::Editor) {
            const game::EditorResult edRes = editor.updateAndDrawUi(input.windowWidth, input.windowHeight, frameDt);
            editor.renderScene(renderer, input.windowWidth, input.windowHeight);

            if (edRes.requestPlaytest) {
                mode = AppMode::Solo;
                currentMapPath = editor.currentFilePath();
                soloScene.loadMap(editor.map(), camera);
                inputManager.setMouseCaptured(true);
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
                ? game::PlayerInputCmd{netServer.sim().tick(), 0.0f, 0.0f, camera.yaw(), camera.pitch(), 0}
                : game::makePlayerInputCmd(input, camera, netServer.sim().tick());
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

            mpView.pushEvents(netServer.drainLocalEvents());
            mpView.updateEffects(frameDt);
            mpView.syncLocalCamera(camera, hostPrevSnap, currSnap, 1.0f, netServer.localPlayerId(), frameDt);
            mpView.render(renderer, camera, hostPrevSnap, currSnap, 1.0f, netServer.localPlayerId(),
                          input.windowWidth, input.windowHeight);

            drawMultiplayerScoreboard(
                currSnap,
                netServer.localPlayerId(),
                "HOST LAN " + hostIpHint + ":" + std::to_string(netServer.port()),
                input.windowWidth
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
                    ? game::PlayerInputCmd{0, 0.0f, 0.0f, camera.yaw(), camera.pitch(), 0}
                    : game::makePlayerInputCmd(input, camera, 0);
                netClient.stepLocalInput(liveCmd, frameDt);
            }

            mpView.pushEvents(netClient.drainEvents());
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

                drawMultiplayerScoreboard(
                    netClient.currentSnapshot(),
                    netClient.localPlayerId(),
                    "CLIENT LAN | Ping: " + std::to_string(netClient.pingMs()) + " ms (F3: Reseau)",
                    input.windowWidth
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
            ImGui::SetNextWindowSize(ImVec2(350.0f, 0.0f), ImGuiCond_Always);
            if (ImGui::Begin("Menu Pause (Tab)", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse)) {
                if (ImGui::Button("Reprendre", ImVec2(-1, 32))) {
                    inputManager.setMouseCaptured(true);
                }
                if (mode == AppMode::HostLan) {
                    ImGui::Separator();
                    ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.45f, 1.0f), "Serveur actif : %s:%u", hostIpHint.c_str(), netServer.port());
                    ImGui::Text("Joueurs connectes : %zu", netServer.sim().playerCount());
                }
                if (mode == AppMode::Solo) {
                    if (ImGui::Button("Ouvrir l'Editeur de Map (F2)", ImVec2(-1, 30))) {
                        mode = AppMode::Editor;
                        editor.open(soloScene.currentMap(), currentMapPath, mapsDir);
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
                    << " | Map: " << netServer.sim().currentMap().name << " | FPS: " << fps;
            } else if (mode == AppMode::JoinLan) {
                oss << "Phys3D [CLIENT | Ping " << netClient.pingMs() << "ms] | "
                    << netClient.statusText() << " | FPS: " << fps;
            } else {
                const game::SceneStats st = soloScene.stats();
                oss << "Phys3D [" << st.mapName << "] | PV: " << static_cast<int>(std::round(st.health))
                    << " | STA: " << static_cast<int>(std::round(st.stamina))
                    << " | F2: Editeur | FPS: " << fps;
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
