#include "editor/MapEditor.hpp"

#include <SDL2/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace game {

using namespace phys3d;

namespace {

inline Color4 toColor4(const MapColor& c) noexcept {
    return Color4{c.r, c.g, c.b, c.a};
}

void pushWireBox(std::vector<DebugLine>& lines, const Transform& tf, const Vec3& h, const Color4& col) {
    const Vec3 c[8] = {
        tf.transformPoint({-h.x, -h.y, -h.z}),
        tf.transformPoint({ h.x, -h.y, -h.z}),
        tf.transformPoint({ h.x,  h.y, -h.z}),
        tf.transformPoint({-h.x,  h.y, -h.z}),
        tf.transformPoint({-h.x, -h.y,  h.z}),
        tf.transformPoint({ h.x, -h.y,  h.z}),
        tf.transformPoint({ h.x,  h.y,  h.z}),
        tf.transformPoint({-h.x,  h.y,  h.z})
    };
    const int edges[12][2] = {
        {0,1},{1,2},{2,3},{3,0},
        {4,5},{5,6},{6,7},{7,4},
        {0,4},{1,5},{2,6},{3,7}
    };
    for (const auto& e : edges) {
        lines.push_back({c[e[0]], c[e[1]], col});
    }
}

void pushGizmoArrows(std::vector<DebugLine>& lines, const Vec3& pos, int hoveredAxis, int activeAxis, float len = 2.6f) {
    const Vec3 dirs[3] = {Vec3::unitX(), Vec3::unitY(), Vec3::unitZ()};
    const Color4 baseCols[3] = {
        {0.95f, 0.22f, 0.22f, 1.0f},
        {0.22f, 0.95f, 0.30f, 1.0f},
        {0.25f, 0.55f, 1.00f, 1.0f}
    };
    const Color4 hiCol{1.0f, 0.95f, 0.25f, 1.0f};

    for (int i = 0; i < 3; ++i) {
        const bool hi = (i == activeAxis || i == hoveredAxis);
        const Color4 col = hi ? hiCol : baseCols[i];
        const Vec3 dir = dirs[i];
        Vec3 t1, t2;
        computeBasis(dir, t1, t2);
        const Vec3 tip = pos + dir * len;

        // Shaft
        lines.push_back({pos, tip, col});
        // 4-sided arrowhead cone
        const float headLen = 0.45f;
        const float headW = 0.18f;
        lines.push_back({tip, tip - dir * headLen + t1 * headW, col});
        lines.push_back({tip, tip - dir * headLen - t1 * headW, col});
        lines.push_back({tip, tip - dir * headLen + t2 * headW, col});
        lines.push_back({tip, tip - dir * headLen - t2 * headW, col});
    }
}

bool closestParamOnAxis(const Ray& ray, const Vec3& axisOrigin, const Vec3& axisDir, float& outT) noexcept {
    const Vec3 w0 = axisOrigin - ray.origin;
    const float b = dot(axisDir, ray.direction);
    const float denom = 1.0f - b * b;
    if (denom <= 1e-4f) {
        return false;
    }
    const float d = dot(axisDir, w0);
    const float e = dot(ray.direction, w0);
    outT = (b * e - d) / denom;
    return true;
}

Vec3 snapCardinalHorizontal(const Vec3& v) noexcept {
    if (std::abs(v.x) >= std::abs(v.z)) {
        return {v.x >= 0.0f ? 1.0f : -1.0f, 0.0f, 0.0f};
    }
    return {0.0f, 0.0f, v.z >= 0.0f ? 1.0f : -1.0f};
}

void inputTextString(const char* label, std::string& str) {
    char buf[128];
    std::snprintf(buf, sizeof(buf), "%s", str.c_str());
    if (ImGui::InputText(label, buf, sizeof(buf))) {
        str = buf;
    }
}

} // namespace

void MapEditor::open(const MapData& map, const std::string& filePath, const std::string& mapsDir) {
    m_map = map;
    m_mapsDir = mapsDir;
    m_filePath = filePath;
    m_selKind = EditorSelectionKind::None;
    m_selIndex = -1;
    m_hoveredGizmoAxis = -1;
    m_activeGizmoAxis = -1;
    m_statusMsg = "ZQSD + Espace/Ctrl : voler | Clic droit : tourner vue | Fleches ou gizmo RGB : deplacer l'objet.";

    m_flyCam.setTargetGravityBasis(Quat::identity(), true);
    m_flyCam.setPosition({0.0f, 9.0f, 16.0f});
    m_flyCam.resetAngles(0.0f, -0.35f);
    refreshMapList();
}

void MapEditor::refreshMapList() {
    m_availableFiles = MapSerializer::listMapFiles(m_mapsDir);
}

float MapEditor::snapVal(float v) const noexcept {
    if (!m_snapEnabled || m_snapStep <= 0.001f) return v;
    return std::round(v / m_snapStep) * m_snapStep;
}

Vec3 MapEditor::snapVec3(const Vec3& v) const noexcept {
    return {snapVal(v.x), snapVal(v.y), snapVal(v.z)};
}

Vec3 MapEditor::spawnPosAhead(float dist) const {
    return snapVec3(m_flyCam.position() + m_flyCam.forward() * dist);
}

Vec3* MapEditor::selectedPositionPtr() {
    if (m_selIndex < 0) return nullptr;
    if (m_selKind == EditorSelectionKind::Spawn && m_selIndex < static_cast<int>(m_map.spawnPoints.size())) {
        return &m_map.spawnPoints[m_selIndex].position;
    }
    if (m_selKind == EditorSelectionKind::Block && m_selIndex < static_cast<int>(m_map.blocks.size())) {
        return &m_map.blocks[m_selIndex].position;
    }
    if (m_selKind == EditorSelectionKind::GravityZone && m_selIndex < static_cast<int>(m_map.gravityZones.size())) {
        return &m_map.gravityZones[m_selIndex].position;
    }
    if (m_selKind == EditorSelectionKind::UtilityZone && m_selIndex < static_cast<int>(m_map.utilityZones.size())) {
        return &m_map.utilityZones[m_selIndex].position;
    }
    if (m_selKind == EditorSelectionKind::Teleporter && m_selIndex < static_cast<int>(m_map.teleporters.size())) {
        return &m_map.teleporters[m_selIndex].position;
    }
    if (m_selKind == EditorSelectionKind::Powerup && m_selIndex < static_cast<int>(m_map.powerups.size())) {
        return &m_map.powerups[m_selIndex].position;
    }
    return nullptr;
}

const Vec3* MapEditor::selectedPositionPtr() const {
    return const_cast<MapEditor*>(this)->selectedPositionPtr();
}

Ray MapEditor::makeMouseRay(float mouseX, float mouseY, int width, int height) const {
    const float ndcX = (2.0f * mouseX) / static_cast<float>(width) - 1.0f;
    const float ndcY = 1.0f - (2.0f * mouseY) / static_cast<float>(height);
    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const float tanHalfFov = std::tan((m_flyCam.fovDeg() * DEG_TO_RAD) * 0.5f);

    const Vec3 rayDir = (
        m_flyCam.forward()
        + m_flyCam.right() * (ndcX * tanHalfFov * aspect)
        + m_flyCam.cameraUp() * (ndcY * tanHalfFov)
    ).normalized();

    return Ray(m_flyCam.position(), rayDir, 150.0f);
}

int MapEditor::pickGizmoAxis(const Ray& ray, const Vec3& origin) const {
    const float axisLen = 2.8f;
    const float hitRadius = 0.28f;
    const Vec3 dirs[3] = {Vec3::unitX(), Vec3::unitY(), Vec3::unitZ()};
    const Quat rots[3] = {
        Quat::fromAxisAngle(Vec3::unitZ(), -HALF_PI), // +Y -> +X
        Quat::identity(),                              // +Y -> +Y
        Quat::fromAxisAngle(Vec3::unitX(),  HALF_PI)   // +Y -> +Z
    };

    int bestAxis = -1;
    float bestDist = 150.0f;
    for (int i = 0; i < 3; ++i) {
        const Vec3 mid = origin + dirs[i] * (axisLen * 0.5f);
        const Collider cap = Collider::makeCapsule(hitRadius, axisLen * 0.5f);
        RaycastHit hit;
        if (Raycast::intersect(ray, cap, Transform(mid, rots[i]), hit) && hit.distance < bestDist) {
            bestDist = hit.distance;
            bestAxis = i;
        }
    }
    return bestAxis;
}

void MapEditor::updateKeyboardNudge() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantCaptureKeyboard) return;

    Vec3* pos = selectedPositionPtr();
    if (!pos) return;

    const float step = m_snapEnabled ? m_snapStep : 0.5f;
    const Vec3 fwdAxis = snapCardinalHorizontal(m_flyCam.horizontalForward());
    const Vec3 rightAxis = snapCardinalHorizontal(m_flyCam.horizontalRight());

    Vec3 delta = Vec3::zero();
    if (io.KeyShift) {
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true))   delta += Vec3::unitY() * step;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true)) delta -= Vec3::unitY() * step;
    } else {
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true))    delta += fwdAxis * step;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true))  delta -= fwdAxis * step;
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, true)) delta += rightAxis * step;
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true))  delta -= rightAxis * step;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_PageUp, true))   delta += Vec3::unitY() * step;
    if (ImGui::IsKeyPressed(ImGuiKey_PageDown, true)) delta -= Vec3::unitY() * step;

    if (delta.lengthSq() > 0.0f) {
        *pos += delta;
        if (m_snapEnabled) {
            *pos = snapVec3(*pos);
        }
    }
}

void MapEditor::updateFlyCamera(int width, int height, float dt) {
    ImGuiIO& io = ImGui::GetIO();

    // 1. Rotate fly-cam when holding Right Mouse Button or Middle Mouse Button
    if ((ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) && !io.WantCaptureMouse) {
        m_draggingLook = true;
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
        m_draggingLook = false;
    }

    if (m_draggingLook) {
        const ImVec2 delta = io.MouseDelta;
        if (std::abs(delta.x) < 180.0f && std::abs(delta.y) < 180.0f) {
            m_flyCam.applyMouseDelta(static_cast<int>(delta.x), static_cast<int>(delta.y));
        }
    }

    // 2. Always allow ZQSD + Space/Ctrl fly-cam movement whenever not typing in an ImGui input box!
    if (!io.WantCaptureKeyboard) {
        const Uint8* keys = SDL_GetKeyboardState(nullptr);
        Vec3 move = Vec3::zero();
        if (keys[SDL_SCANCODE_W]) move += m_flyCam.forward();
        if (keys[SDL_SCANCODE_S]) move -= m_flyCam.forward();
        if (keys[SDL_SCANCODE_D]) move += m_flyCam.right();
        if (keys[SDL_SCANCODE_A]) move -= m_flyCam.right();
        if (keys[SDL_SCANCODE_SPACE]) move += Vec3::unitY();
        if (keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL]) move -= Vec3::unitY();

        if (move.lengthSq() > 0.001f) {
            move.normalize();
            const bool fast = (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]) != 0;
            const float speed = fast ? 26.0f : 12.0f;
            m_flyCam.setPosition(m_flyCam.position() + move * (speed * dt));
        }
    }

    // Mouse wheel zooms camera along look direction
    if (!io.WantCaptureMouse && std::abs(io.MouseWheel) > 0.01f) {
        m_flyCam.setPosition(m_flyCam.position() + m_flyCam.forward() * (io.MouseWheel * 2.5f));
    }

    // 3. Interactive 3D Gizmo Arrow Dragging + Object Picking
    const Vec3 axisDirs[3] = {Vec3::unitX(), Vec3::unitY(), Vec3::unitZ()};
    const Ray mouseRay = (width > 0 && height > 0)
        ? makeMouseRay(io.MousePos.x, io.MousePos.y, width, height)
        : Ray(m_flyCam.position(), m_flyCam.forward(), 150.0f);

    m_hoveredGizmoAxis = -1;
    if (Vec3* selPos = selectedPositionPtr(); selPos && !io.WantCaptureMouse && m_activeGizmoAxis < 0) {
        m_hoveredGizmoAxis = pickGizmoAxis(mouseRay, *selPos);
    }

    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.WantCaptureMouse) {
        Vec3* selPos = selectedPositionPtr();
        int hitAxis = selPos ? pickGizmoAxis(mouseRay, *selPos) : -1;
        if (hitAxis >= 0 && selPos) {
            float startT = 0.0f;
            if (closestParamOnAxis(mouseRay, *selPos, axisDirs[hitAxis], startT)) {
                m_activeGizmoAxis = hitAxis;
                m_gizmoStartPos = *selPos;
                m_gizmoStartParam = startT;
            }
        } else {
            pickObjectAtMouse(io.MousePos.x, io.MousePos.y, width, height);
        }
    }

    if (m_activeGizmoAxis >= 0) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_activeGizmoAxis = -1;
        } else if (Vec3* selPos = selectedPositionPtr()) {
            float curT = 0.0f;
            if (closestParamOnAxis(mouseRay, m_gizmoStartPos, axisDirs[m_activeGizmoAxis], curT)) {
                float delta = curT - m_gizmoStartParam;
                if (m_snapEnabled) {
                    delta = snapVal(delta);
                }
                *selPos = m_gizmoStartPos + axisDirs[m_activeGizmoAxis] * delta;
            }
        } else {
            m_activeGizmoAxis = -1;
        }
    }

    // 4. Arrow-key nudging + Duplicate / Delete shortcuts
    updateKeyboardNudge();

    if (!io.WantCaptureKeyboard) {
        if (ImGui::IsKeyPressed(ImGuiKey_Delete)) {
            deleteSelection();
        }
        if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D)) {
            duplicateSelection();
        }
    }
}

void MapEditor::pickObjectAtMouse(float mouseX, float mouseY, int width, int height) {
    if (width <= 0 || height <= 0) return;

    const Ray ray = makeMouseRay(mouseX, mouseY, width, height);

    float bestDist = 150.0f;
    EditorSelectionKind bestKind = EditorSelectionKind::None;
    int bestIdx = -1;

    auto testCollider = [&](const Collider& col, const Transform& tf, EditorSelectionKind kind, int idx) {
        RaycastHit hit;
        if (Raycast::intersect(ray, col, tf, hit) && hit.distance < bestDist) {
            bestDist = hit.distance;
            bestKind = kind;
            bestIdx = idx;
        }
    };

    for (int i = 0; i < static_cast<int>(m_map.spawnPoints.size()); ++i) {
        testCollider(Collider::makeSphere(0.75f), Transform(m_map.spawnPoints[i].position), EditorSelectionKind::Spawn, i);
    }
    for (int i = 0; i < static_cast<int>(m_map.blocks.size()); ++i) {
        const MapBlock& b = m_map.blocks[i];
        Collider col = (b.shape == ShapeType::Sphere)
            ? Collider::makeSphere(b.radius)
            : (b.shape == ShapeType::Capsule ? Collider::makeCapsule(b.radius, b.halfHeight)
                                             : Collider::makeBox(b.halfExtents));
        testCollider(col, Transform(b.position, eulerDegToQuat(b.rotationDeg)), EditorSelectionKind::Block, i);
    }
    for (int i = 0; i < static_cast<int>(m_map.utilityZones.size()); ++i) {
        const MapUtilityZone& u = m_map.utilityZones[i];
        testCollider(Collider::makeBox(u.halfExtents), Transform(u.position), EditorSelectionKind::UtilityZone, i);
    }
    for (int i = 0; i < static_cast<int>(m_map.gravityZones.size()); ++i) {
        const MapGravityZone& z = m_map.gravityZones[i];
        Collider col = z.isSphere ? Collider::makeSphere(z.radius) : Collider::makeBox(z.halfExtents);
        testCollider(col, Transform(z.position, eulerDegToQuat(z.rotationDeg)), EditorSelectionKind::GravityZone, i);
    }
    for (int i = 0; i < static_cast<int>(m_map.teleporters.size()); ++i) {
        const MapTeleporter& tp = m_map.teleporters[i];
        testCollider(Collider::makeSphere(tp.radius), Transform(tp.position), EditorSelectionKind::Teleporter, i);
    }
    for (int i = 0; i < static_cast<int>(m_map.powerups.size()); ++i) {
        const MapPowerupSpawner& pu = m_map.powerups[i];
        testCollider(Collider::makeSphere(0.8f), Transform(pu.position), EditorSelectionKind::Powerup, i);
    }

    m_selKind = bestKind;
    m_selIndex = bestIdx;
}

void MapEditor::duplicateSelection() {
    if (m_selIndex < 0) return;

    if (m_selKind == EditorSelectionKind::Spawn && m_selIndex < static_cast<int>(m_map.spawnPoints.size())) {
        MapSpawnPoint copy = m_map.spawnPoints[m_selIndex];
        copy.name += "_copy";
        copy.position.x += 2.0f;
        m_map.spawnPoints.push_back(copy);
        m_selIndex = static_cast<int>(m_map.spawnPoints.size()) - 1;
    } else if (m_selKind == EditorSelectionKind::Block && m_selIndex < static_cast<int>(m_map.blocks.size())) {
        MapBlock copy = m_map.blocks[m_selIndex];
        copy.name += "_copy";
        copy.position.x += 2.0f;
        m_map.blocks.push_back(copy);
        m_selIndex = static_cast<int>(m_map.blocks.size()) - 1;
    } else if (m_selKind == EditorSelectionKind::GravityZone && m_selIndex < static_cast<int>(m_map.gravityZones.size())) {
        MapGravityZone copy = m_map.gravityZones[m_selIndex];
        copy.name += "_copy";
        copy.position.x += 3.0f;
        m_map.gravityZones.push_back(copy);
        m_selIndex = static_cast<int>(m_map.gravityZones.size()) - 1;
    } else if (m_selKind == EditorSelectionKind::UtilityZone && m_selIndex < static_cast<int>(m_map.utilityZones.size())) {
        MapUtilityZone copy = m_map.utilityZones[m_selIndex];
        copy.name += "_copy";
        copy.position.x += 2.0f;
        m_map.utilityZones.push_back(copy);
        m_selIndex = static_cast<int>(m_map.utilityZones.size()) - 1;
    } else if (m_selKind == EditorSelectionKind::Teleporter && m_selIndex < static_cast<int>(m_map.teleporters.size())) {
        MapTeleporter copy = m_map.teleporters[m_selIndex];
        std::uint32_t maxId = 0;
        for (const auto& t : m_map.teleporters) maxId = std::max(maxId, t.id);
        const std::uint32_t origId = copy.id;
        copy.id = maxId + 1;
        copy.targetId = origId;
        copy.name = "Portail_" + std::to_string(copy.id);
        copy.position.x += 4.0f;
        m_map.teleporters.push_back(copy);
        m_selIndex = static_cast<int>(m_map.teleporters.size()) - 1;
    } else if (m_selKind == EditorSelectionKind::Powerup && m_selIndex < static_cast<int>(m_map.powerups.size())) {
        MapPowerupSpawner copy = m_map.powerups[m_selIndex];
        copy.name += "_copy";
        copy.position.x += 2.0f;
        m_map.powerups.push_back(copy);
        m_selIndex = static_cast<int>(m_map.powerups.size()) - 1;
    }
}

void MapEditor::deleteSelection() {
    if (m_selIndex < 0) return;

    if (m_selKind == EditorSelectionKind::Spawn && m_selIndex < static_cast<int>(m_map.spawnPoints.size())) {
        if (m_map.spawnPoints.size() > 1) {
            m_map.spawnPoints.erase(m_map.spawnPoints.begin() + m_selIndex);
        }
    } else if (m_selKind == EditorSelectionKind::Block && m_selIndex < static_cast<int>(m_map.blocks.size())) {
        m_map.blocks.erase(m_map.blocks.begin() + m_selIndex);
    } else if (m_selKind == EditorSelectionKind::GravityZone && m_selIndex < static_cast<int>(m_map.gravityZones.size())) {
        m_map.gravityZones.erase(m_map.gravityZones.begin() + m_selIndex);
    } else if (m_selKind == EditorSelectionKind::UtilityZone && m_selIndex < static_cast<int>(m_map.utilityZones.size())) {
        m_map.utilityZones.erase(m_map.utilityZones.begin() + m_selIndex);
    } else if (m_selKind == EditorSelectionKind::Teleporter && m_selIndex < static_cast<int>(m_map.teleporters.size())) {
        m_map.teleporters.erase(m_map.teleporters.begin() + m_selIndex);
    } else if (m_selKind == EditorSelectionKind::Powerup && m_selIndex < static_cast<int>(m_map.powerups.size())) {
        m_map.powerups.erase(m_map.powerups.begin() + m_selIndex);
    }

    m_selKind = EditorSelectionKind::None;
    m_selIndex = -1;
}

void MapEditor::drawTopToolbar(EditorResult& res) {
    ImGui::SetNextWindowPos(ImVec2(10, 10), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetIO().DisplaySize.x - 20.0f, 0.0f), ImGuiCond_Always);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse;

    if (ImGui::Begin("##EditorToolbar", nullptr, flags)) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.62f, 0.28f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.74f, 0.34f, 1.0f));
        if (ImGui::Button("Tester / Jouer (F2)")) {
            res.requestPlaytest = true;
        }
        ImGui::PopStyleColor(2);

        ImGui::SameLine();
        ImGui::SetNextItemWidth(170.0f);
        inputTextString("##MapName", m_map.name);

        ImGui::SameLine();
        ImGui::SetNextItemWidth(230.0f);
        inputTextString("##FilePath", m_filePath);

        ImGui::SameLine();
        if (ImGui::Button("Sauvegarder")) {
            std::string err;
            if (MapSerializer::saveToFile(m_map, m_filePath, &err)) {
                m_statusMsg = "Sauvegarde OK : " + m_filePath;
                refreshMapList();
            } else {
                m_statusMsg = "Erreur sauvegarde : " + err;
            }
        }

        ImGui::SameLine();
        if (ImGui::Button("Charger...")) {
            refreshMapList();
            ImGui::OpenPopup("LoadMapPopup");
        }

        if (ImGui::BeginPopup("LoadMapPopup")) {
            ImGui::TextDisabled("Fichiers JSON (%s)", m_mapsDir.c_str());
            for (const std::string& path : m_availableFiles) {
                const std::string fname = std::filesystem::path(path).filename().string();
                if (ImGui::MenuItem(fname.c_str())) {
                    MapData loaded;
                    std::string err;
                    if (MapSerializer::loadFromFile(path, loaded, &err)) {
                        m_map = std::move(loaded);
                        m_filePath = path;
                        m_selKind = EditorSelectionKind::None;
                        m_selIndex = -1;
                        m_statusMsg = "Chargee : " + path;
                    } else {
                        m_statusMsg = "Erreur chargement : " + err;
                    }
                }
            }
            ImGui::Separator();
            ImGui::TextDisabled("Modeles integres");
            if (ImGui::MenuItem("Preset : Sandbox Physique")) {
                m_map = MapSerializer::createSandboxArena();
                m_filePath = m_mapsDir + "/sandbox.json";
                m_selKind = EditorSelectionKind::None;
                m_statusMsg = "Preset Sandbox charge.";
            }
            if (ImGui::MenuItem("Preset : Gravity Cube Arena")) {
                m_map = MapSerializer::createGravityCubeArena();
                m_filePath = m_mapsDir + "/gravity_cube.json";
                m_selKind = EditorSelectionKind::None;
                m_statusMsg = "Preset Gravity Cube charge.";
            }
            if (ImGui::MenuItem("Titan Skyport (Geante)")) {
                m_map = MapSerializer::createTitanArena();
                m_filePath = m_mapsDir + "/titan_station.json";
                m_selKind = EditorSelectionKind::None;
                m_statusMsg = "Preset Titan Skyport charge.";
            }
            if (ImGui::MenuItem("Nouvelle Arene Vide")) {
                m_map = MapSerializer::createEmptyArena("Nouvelle Arene");
                m_filePath = m_mapsDir + "/custom_arena.json";
                m_selKind = EditorSelectionKind::None;
                m_statusMsg = "Nouvelle arene vide creee.";
            }
            ImGui::EndPopup();
        }

        ImGui::SameLine();
        ImGui::Checkbox("Snap", &m_snapEnabled);
        if (m_snapEnabled) {
            ImGui::SameLine();
            ImGui::SetNextItemWidth(55.0f);
            ImGui::DragFloat("##SnapVal", &m_snapStep, 0.1f, 0.1f, 4.0f, "%.1fm");
        }

        ImGui::SameLine();
        ImGui::TextDisabled("| %s", m_statusMsg.c_str());
    }
    ImGui::End();
}

void MapEditor::drawLeftPaletteAndOutliner() {
    const float h = ImGui::GetIO().DisplaySize.y;
    ImGui::SetNextWindowPos(ImVec2(10, 62), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(270, h - 74), ImGuiCond_Always);

    if (ImGui::Begin("Palette & Scene", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
        if (ImGui::CollapsingHeader("Ajouter un objet", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::Button("Bloc Statique", ImVec2(120, 0))) {
                MapBlock b;
                b.name = "Bloc_" + std::to_string(m_map.blocks.size() + 1);
                b.position = spawnPosAhead();
                b.halfExtents = {1.5f, 1.0f, 1.5f};
                b.color = {0.48f, 0.54f, 0.62f, 1.0f};
                m_map.blocks.push_back(b);
                m_selKind = EditorSelectionKind::Block;
                m_selIndex = static_cast<int>(m_map.blocks.size()) - 1;
            }
            ImGui::SameLine();
            if (ImGui::Button("Rampe", ImVec2(120, 0))) {
                MapBlock b;
                b.name = "Rampe_" + std::to_string(m_map.blocks.size() + 1);
                b.position = spawnPosAhead();
                b.rotationDeg = {-20.0f, 0.0f, 0.0f};
                b.halfExtents = {2.5f, 0.25f, 4.5f};
                b.color = {0.50f, 0.56f, 0.64f, 1.0f};
                m_map.blocks.push_back(b);
                m_selKind = EditorSelectionKind::Block;
                m_selIndex = static_cast<int>(m_map.blocks.size()) - 1;
            }

            if (ImGui::Button("Caisse Dyn.", ImVec2(120, 0))) {
                MapBlock b;
                b.name = "Caisse_" + std::to_string(m_map.blocks.size() + 1);
                b.bodyType = BodyType::Dynamic;
                b.position = spawnPosAhead();
                b.halfExtents = {0.6f, 0.6f, 0.6f};
                b.color = {0.90f, 0.50f, 0.24f, 1.0f};
                m_map.blocks.push_back(b);
                m_selKind = EditorSelectionKind::Block;
                m_selIndex = static_cast<int>(m_map.blocks.size()) - 1;
            }
            ImGui::SameLine();
            if (ImGui::Button("Sphere Dyn.", ImVec2(120, 0))) {
                MapBlock b;
                b.name = "Sphere_" + std::to_string(m_map.blocks.size() + 1);
                b.shape = ShapeType::Sphere;
                b.bodyType = BodyType::Dynamic;
                b.position = spawnPosAhead();
                b.radius = 0.5f;
                b.material.restitution = 0.75f;
                b.color = {0.22f, 0.80f, 0.62f, 1.0f};
                m_map.blocks.push_back(b);
                m_selKind = EditorSelectionKind::Block;
                m_selIndex = static_cast<int>(m_map.blocks.size()) - 1;
            }

            if (ImGui::Button("Bidon Explosif", ImVec2(120, 0))) {
                MapBlock b;
                b.name = "Bidon_" + std::to_string(m_map.blocks.size() + 1);
                b.shape = ShapeType::Capsule;
                b.bodyType = BodyType::Dynamic;
                b.position = spawnPosAhead();
                b.radius = 0.38f;
                b.halfHeight = 0.52f;
                b.mass = 3.0f;
                b.color = {0.92f, 0.16f, 0.14f, 1.0f};
                b.isExplosive = true;
                b.blockHealth = 20.0f;
                m_map.blocks.push_back(b);
                m_selKind = EditorSelectionKind::Block;
                m_selIndex = static_cast<int>(m_map.blocks.size()) - 1;
            }
            ImGui::SameLine();
            if (ImGui::Button("Mur Destructible", ImVec2(120, 0))) {
                MapBlock b;
                b.name = "Destr_" + std::to_string(m_map.blocks.size() + 1);
                b.shape = ShapeType::Box;
                b.bodyType = BodyType::Static;
                b.position = spawnPosAhead();
                b.halfExtents = {2.0f, 1.5f, 0.4f};
                b.color = {0.72f, 0.56f, 0.36f, 1.0f};
                b.isDestructible = true;
                b.blockHealth = 50.0f;
                m_map.blocks.push_back(b);
                m_selKind = EditorSelectionKind::Block;
                m_selIndex = static_cast<int>(m_map.blocks.size()) - 1;
            }

            if (ImGui::Button("Platef. Mobile", ImVec2(120, 0))) {
                MapBlock b;
                b.name = "Plateforme_" + std::to_string(m_map.blocks.size() + 1);
                b.bodyType = BodyType::Kinematic;
                b.position = spawnPosAhead();
                b.halfExtents = {2.2f, 0.3f, 2.0f};
                b.kinematicVelAmp = {3.5f, 0.0f, 0.0f};
                b.kinematicVelFreq = {0.9f, 0.0f, 0.0f};
                b.color = {0.35f, 0.45f, 0.88f, 1.0f};
                m_map.blocks.push_back(b);
                m_selKind = EditorSelectionKind::Block;
                m_selIndex = static_cast<int>(m_map.blocks.size()) - 1;
            }
            ImGui::SameLine();
            if (ImGui::Button("Point Spawn", ImVec2(120, 0))) {
                MapSpawnPoint sp;
                sp.name = "Spawn_" + std::to_string(m_map.spawnPoints.size() + 1);
                sp.position = spawnPosAhead();
                m_map.spawnPoints.push_back(sp);
                m_selKind = EditorSelectionKind::Spawn;
                m_selIndex = static_cast<int>(m_map.spawnPoints.size()) - 1;
            }

            ImGui::Separator();
            if (ImGui::Button("Zone Grav. Dir.", ImVec2(120, 0))) {
                MapGravityZone z;
                z.name = "GravDir_" + std::to_string(m_map.gravityZones.size() + 1);
                z.position = spawnPosAhead(10.0f);
                z.halfExtents = {4.0f, 5.0f, 4.0f};
                z.mode = GravityZoneMode::Directional;
                z.gravity = {0.0f, 9.81f, 0.0f};
                z.color = {0.62f, 0.24f, 0.95f, 0.20f};
                m_map.gravityZones.push_back(z);
                m_selKind = EditorSelectionKind::GravityZone;
                m_selIndex = static_cast<int>(m_map.gravityZones.size()) - 1;
            }
            ImGui::SameLine();
            if (ImGui::Button("Zone Low-G", ImVec2(120, 0))) {
                MapGravityZone z;
                z.name = "LowG_" + std::to_string(m_map.gravityZones.size() + 1);
                z.isSphere = true;
                z.position = spawnPosAhead(10.0f);
                z.radius = 5.5f;
                z.mode = GravityZoneMode::Scale;
                z.scale = 0.2f;
                z.color = {0.20f, 0.85f, 0.95f, 0.18f};
                m_map.gravityZones.push_back(z);
                m_selKind = EditorSelectionKind::GravityZone;
                m_selIndex = static_cast<int>(m_map.gravityZones.size()) - 1;
            }

            if (ImGui::Button("Tremplin", ImVec2(120, 0))) {
                MapUtilityZone u{"Tremplin", UtilityZoneType::JumpPad, spawnPosAhead(), {1.6f, 0.25f, 1.6f}, {0.0f, 15.0f, 0.0f}, 0.0f, {1.0f, 0.52f, 0.10f, 0.55f}};
                m_map.utilityZones.push_back(u);
                m_selKind = EditorSelectionKind::UtilityZone;
                m_selIndex = static_cast<int>(m_map.utilityZones.size()) - 1;
            }
            ImGui::SameLine();
            if (ImGui::Button("Zone Soin", ImVec2(120, 0))) {
                MapUtilityZone u{"Soin", UtilityZoneType::Heal, spawnPosAhead(), {1.6f, 0.25f, 1.6f}, Vec3::zero(), 35.0f, {0.12f, 0.88f, 0.86f, 0.48f}};
                m_map.utilityZones.push_back(u);
                m_selKind = EditorSelectionKind::UtilityZone;
                m_selIndex = static_cast<int>(m_map.utilityZones.size()) - 1;
            }
            if (ImGui::Button("Zone Danger", ImVec2(120, 0))) {
                MapUtilityZone u{"Danger", UtilityZoneType::Hazard, spawnPosAhead(), {1.6f, 0.25f, 1.6f}, Vec3::zero(), 28.0f, {0.95f, 0.14f, 0.12f, 0.52f}};
                m_map.utilityZones.push_back(u);
                m_selKind = EditorSelectionKind::UtilityZone;
                m_selIndex = static_cast<int>(m_map.utilityZones.size()) - 1;
            }
            ImGui::SameLine();
            if (ImGui::Button("Zone Objectif", ImVec2(120, 0))) {
                MapUtilityZone u{"Objectif", UtilityZoneType::Goal, spawnPosAhead(), {3.0f, 1.2f, 2.5f}, Vec3::zero(), 0.0f, {0.15f, 0.92f, 0.45f, 0.34f}};
                m_map.utilityZones.push_back(u);
                m_selKind = EditorSelectionKind::UtilityZone;
                m_selIndex = static_cast<int>(m_map.utilityZones.size()) - 1;
            }
            if (ImGui::Button("Teleporteur", ImVec2(120, 0))) {
                std::uint32_t maxId = 0;
                for (const auto& t : m_map.teleporters) maxId = std::max(maxId, t.id);
                MapTeleporter tp;
                tp.id = maxId + 1;
                tp.targetId = (tp.id % 2 == 1) ? (tp.id + 1) : (tp.id - 1);
                tp.name = "Portail_" + std::to_string(tp.id);
                tp.position = spawnPosAhead();
                tp.color = (tp.id % 2 == 1) ? MapColor{0.15f, 0.85f, 1.0f, 0.90f} : MapColor{1.0f, 0.52f, 0.14f, 0.90f};
                m_map.teleporters.push_back(tp);
                m_selKind = EditorSelectionKind::Teleporter;
                m_selIndex = static_cast<int>(m_map.teleporters.size()) - 1;
            }
            ImGui::SameLine();
            if (ImGui::Button("Spawner Bonus", ImVec2(120, 0))) {
                MapPowerupSpawner pu;
                pu.name = "Bonus_" + std::to_string(m_map.powerups.size() + 1);
                pu.position = spawnPosAhead();
                pu.type = PowerupType::Random;
                pu.respawnTime = 14.0f;
                m_map.powerups.push_back(pu);
                m_selKind = EditorSelectionKind::Powerup;
                m_selIndex = static_cast<int>(m_map.powerups.size()) - 1;
            }
        }

        ImGui::Separator();
        if (ImGui::CollapsingHeader("Parametres Arene")) {
            ImGui::DragFloat3("Gravite def.", &m_map.defaultGravity.x, 0.2f);
            ImGui::Checkbox("Sol infini", &m_map.hasGroundPlane);
            if (m_map.hasGroundPlane) {
                ImGui::DragFloat("Hauteur sol", &m_map.groundY, 0.25f);
                ImGui::ColorEdit3("Couleur sol", &m_map.groundColor.r);
            }
        }

        ImGui::Separator();
        if (ImGui::CollapsingHeader("Hierarchie", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::TreeNode("Spawns")) {
                for (int i = 0; i < static_cast<int>(m_map.spawnPoints.size()); ++i) {
                    const bool sel = (m_selKind == EditorSelectionKind::Spawn && m_selIndex == i);
                    ImGui::PushID(1000 + i);
                    if (ImGui::Selectable(m_map.spawnPoints[i].name.c_str(), sel)) {
                        m_selKind = EditorSelectionKind::Spawn;
                        m_selIndex = i;
                    }
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
            if (ImGui::TreeNode("Zones Gravite")) {
                for (int i = 0; i < static_cast<int>(m_map.gravityZones.size()); ++i) {
                    const bool sel = (m_selKind == EditorSelectionKind::GravityZone && m_selIndex == i);
                    ImGui::PushID(2000 + i);
                    if (ImGui::Selectable(m_map.gravityZones[i].name.c_str(), sel)) {
                        m_selKind = EditorSelectionKind::GravityZone;
                        m_selIndex = i;
                    }
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
            if (ImGui::TreeNode("Zones Utilitaires")) {
                for (int i = 0; i < static_cast<int>(m_map.utilityZones.size()); ++i) {
                    const bool sel = (m_selKind == EditorSelectionKind::UtilityZone && m_selIndex == i);
                    ImGui::PushID(3000 + i);
                    if (ImGui::Selectable(m_map.utilityZones[i].name.c_str(), sel)) {
                        m_selKind = EditorSelectionKind::UtilityZone;
                        m_selIndex = i;
                    }
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
            if (ImGui::TreeNode("Teleporteurs")) {
                for (int i = 0; i < static_cast<int>(m_map.teleporters.size()); ++i) {
                    const bool sel = (m_selKind == EditorSelectionKind::Teleporter && m_selIndex == i);
                    ImGui::PushID(3500 + i);
                    const std::string lbl = m_map.teleporters[i].name + " (#" + std::to_string(m_map.teleporters[i].id)
                                          + " -> #" + std::to_string(m_map.teleporters[i].targetId) + ")";
                    if (ImGui::Selectable(lbl.c_str(), sel)) {
                        m_selKind = EditorSelectionKind::Teleporter;
                        m_selIndex = i;
                    }
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
            if (ImGui::TreeNode("Spawners Bonus")) {
                for (int i = 0; i < static_cast<int>(m_map.powerups.size()); ++i) {
                    const bool sel = (m_selKind == EditorSelectionKind::Powerup && m_selIndex == i);
                    ImGui::PushID(3800 + i);
                    if (ImGui::Selectable(m_map.powerups[i].name.c_str(), sel)) {
                        m_selKind = EditorSelectionKind::Powerup;
                        m_selIndex = i;
                    }
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
            if (ImGui::TreeNode("Blocs & Props")) {
                for (int i = 0; i < static_cast<int>(m_map.blocks.size()); ++i) {
                    const bool sel = (m_selKind == EditorSelectionKind::Block && m_selIndex == i);
                    ImGui::PushID(4000 + i);
                    if (ImGui::Selectable(m_map.blocks[i].name.c_str(), sel)) {
                        m_selKind = EditorSelectionKind::Block;
                        m_selIndex = i;
                    }
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
        }
    }
    ImGui::End();
}

void MapEditor::drawRightInspector() {
    const float w = ImGui::GetIO().DisplaySize.x;
    const float h = ImGui::GetIO().DisplaySize.y;
    ImGui::SetNextWindowPos(ImVec2(w - 300.0f, 62.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(290.0f, h - 74.0f), ImGuiCond_Always);

    if (ImGui::Begin("Inspecteur", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize)) {
        if (m_selKind == EditorSelectionKind::None || m_selIndex < 0) {
            ImGui::TextWrapped("Cliquez sur un objet dans la vue 3D ou dans la hierarchie pour l'editer.");
            ImGui::Separator();
            ImGui::TextDisabled("Controles Editeur :");
            ImGui::BulletText("ZQSD + Espace/Ctrl : Voler (Shift = rapide)");
            ImGui::BulletText("Clic Droit maintenu : Tourner la camera");
            ImGui::BulletText("Molette : Avancer / Reculer");
            ImGui::BulletText("Clic Gauche : Selectionner / Tirer fleche RGB");
            ImGui::BulletText("Fleches clavier : Deplacer l'objet (XZ)");
            ImGui::BulletText("Shift + Haut/Bas (ou PgUp/PgDn) : Deplacer Y");
            ImGui::BulletText("Ctrl+D / Suppr : Dupliquer / Supprimer");
            ImGui::BulletText("F2 : Jouer / Retour Editeur");
            ImGui::End();
            return;
        }

        if (ImGui::Button("Dupliquer (Ctrl+D)")) {
            duplicateSelection();
        }
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.18f, 0.18f, 1.0f));
        if (ImGui::Button("Supprimer")) {
            deleteSelection();
            ImGui::PopStyleColor();
            ImGui::End();
            return;
        }
        ImGui::PopStyleColor();
        ImGui::Separator();

        const float step = m_snapEnabled ? m_snapStep : 0.1f;

        if (m_selKind == EditorSelectionKind::Spawn && m_selIndex < static_cast<int>(m_map.spawnPoints.size())) {
            MapSpawnPoint& sp = m_map.spawnPoints[m_selIndex];
            inputTextString("Nom", sp.name);
            ImGui::DragFloat3("Position", &sp.position.x, step);
            ImGui::DragFloat("Yaw (deg)", &sp.yawDeg, 5.0f, -180.0f, 180.0f);
            ImGui::DragFloat3("Gravite Dir", &sp.gravityDir.x, 0.1f, -1.0f, 1.0f);
            ImGui::InputInt("Equipe", &sp.team);
        } else if (m_selKind == EditorSelectionKind::Block && m_selIndex < static_cast<int>(m_map.blocks.size())) {
            MapBlock& b = m_map.blocks[m_selIndex];
            inputTextString("Nom", b.name);

            int typeIdx = static_cast<int>(b.bodyType);
            if (ImGui::Combo("Type Corps", &typeIdx, "Statique\0Dynamique\0Cinematique\0")) {
                b.bodyType = static_cast<BodyType>(typeIdx);
            }

            int shapeIdx = (b.shape == ShapeType::Sphere) ? 1 : (b.shape == ShapeType::Capsule ? 2 : 0);
            if (ImGui::Combo("Forme", &shapeIdx, "Boite\0Sphere\0Capsule\0")) {
                b.shape = (shapeIdx == 1) ? ShapeType::Sphere : (shapeIdx == 2 ? ShapeType::Capsule : ShapeType::Box);
            }

            ImGui::DragFloat3("Position", &b.position.x, step);
            ImGui::DragFloat3("Rotation (deg)", &b.rotationDeg.x, 2.5f);

            if (b.shape == ShapeType::Box) {
                ImGui::DragFloat3("Demi-tailles", &b.halfExtents.x, 0.1f, 0.1f, 50.0f);
            } else if (b.shape == ShapeType::Sphere) {
                ImGui::DragFloat("Rayon", &b.radius, 0.05f, 0.1f, 20.0f);
            } else if (b.shape == ShapeType::Capsule) {
                ImGui::DragFloat("Rayon", &b.radius, 0.05f, 0.1f, 10.0f);
                ImGui::DragFloat("Demi-hauteur", &b.halfHeight, 0.05f, 0.0f, 20.0f);
            }

            if (b.bodyType == BodyType::Dynamic) {
                ImGui::DragFloat("Masse", &b.mass, 0.1f, 0.1f, 200.0f);
                ImGui::Checkbox("Cible doree", &b.isTarget);
                ImGui::Checkbox("Bidon Explosif", &b.isExplosive);
            } else if (b.bodyType == BodyType::Kinematic) {
                ImGui::DragFloat3("Vit. Ampl.", &b.kinematicVelAmp.x, 0.2f);
                ImGui::DragFloat3("Vit. Freq.", &b.kinematicVelFreq.x, 0.1f);
            }
            ImGui::Checkbox("Destructible", &b.isDestructible);
            if (b.isDestructible || b.isExplosive) {
                ImGui::DragFloat("PV Bloc", &b.blockHealth, 2.0f, 5.0f, 500.0f);
            }

            ImGui::DragFloat("Rebond", &b.material.restitution, 0.02f, 0.0f, 1.0f);
            ImGui::ColorEdit4("Couleur", &b.color.r);
        } else if (m_selKind == EditorSelectionKind::GravityZone && m_selIndex < static_cast<int>(m_map.gravityZones.size())) {
            MapGravityZone& z = m_map.gravityZones[m_selIndex];
            inputTextString("Nom", z.name);
            ImGui::Checkbox("Forme Spherique", &z.isSphere);
            ImGui::DragFloat3("Position", &z.position.x, step);
            if (!z.isSphere) {
                ImGui::DragFloat3("Rotation (deg)", &z.rotationDeg.x, 2.5f);
                ImGui::DragFloat3("Demi-tailles", &z.halfExtents.x, 0.2f, 0.5f, 40.0f);
            } else {
                ImGui::DragFloat("Rayon", &z.radius, 0.2f, 0.5f, 40.0f);
            }

            int modeIdx = static_cast<int>(z.mode);
            if (ImGui::Combo("Mode Gravite", &modeIdx, "Directionnelle\0Echelle (Low/High-G)\0Radiale (Vortex)\0")) {
                z.mode = static_cast<GravityZoneMode>(modeIdx);
            }
            if (z.mode == GravityZoneMode::Directional) {
                ImGui::DragFloat3("Vecteur Gravite", &z.gravity.x, 0.25f);
                if (ImGui::Button("Sol (-Y)"))     z.gravity = {0.0f, -9.81f, 0.0f};
                ImGui::SameLine();
                if (ImGui::Button("Plafond (+Y)")) z.gravity = {0.0f,  9.81f, 0.0f};
                if (ImGui::Button("Mur -X"))       z.gravity = {-9.81f, 0.0f, 0.0f};
                ImGui::SameLine();
                if (ImGui::Button("Mur +X"))       z.gravity = { 9.81f, 0.0f, 0.0f};
            } else if (z.mode == GravityZoneMode::Scale) {
                ImGui::DragFloat("Facteur", &z.scale, 0.05f, -3.0f, 5.0f);
            } else {
                ImGui::DragFloat("Force Radiale", &z.radialStrength, 0.5f, -40.0f, 40.0f);
            }

            ImGui::InputInt("Priorite", &z.priority);
            ImGui::ColorEdit4("Couleur", &z.color.r);
        } else if (m_selKind == EditorSelectionKind::UtilityZone && m_selIndex < static_cast<int>(m_map.utilityZones.size())) {
            MapUtilityZone& u = m_map.utilityZones[m_selIndex];
            inputTextString("Nom", u.name);
            int uIdx = static_cast<int>(u.type);
            if (ImGui::Combo("Type Zone", &uIdx, "Tremplin\0Danger\0Soin\0Objectif\0")) {
                u.type = static_cast<UtilityZoneType>(uIdx);
            }
            ImGui::DragFloat3("Position", &u.position.x, step);
            ImGui::DragFloat3("Demi-tailles", &u.halfExtents.x, 0.1f, 0.2f, 20.0f);
            if (u.type == UtilityZoneType::JumpPad) {
                ImGui::DragFloat3("Impulsion", &u.impulse.x, 0.5f);
            } else if (u.type == UtilityZoneType::Hazard || u.type == UtilityZoneType::Heal) {
                ImGui::DragFloat("Debit (PV/s)", &u.rate, 1.0f, 1.0f, 200.0f);
            }
            ImGui::ColorEdit4("Couleur", &u.color.r);
        } else if (m_selKind == EditorSelectionKind::Teleporter && m_selIndex < static_cast<int>(m_map.teleporters.size())) {
            MapTeleporter& tp = m_map.teleporters[m_selIndex];
            inputTextString("Nom", tp.name);
            int idVal = static_cast<int>(tp.id);
            int tgtVal = static_cast<int>(tp.targetId);
            if (ImGui::InputInt("ID Portail", &idVal)) tp.id = static_cast<std::uint32_t>(std::max(1, idVal));
            if (ImGui::InputInt("ID Cible", &tgtVal)) tp.targetId = static_cast<std::uint32_t>(std::max(1, tgtVal));
            ImGui::DragFloat3("Position", &tp.position.x, step);
            ImGui::DragFloat3("Rotation Sortie (deg)", &tp.rotationDeg.x, 1.0f, -180.0f, 180.0f);
            ImGui::DragFloat("Rayon", &tp.radius, 0.05f, 0.6f, 5.0f);
            ImGui::DragFloat("Boost Sortie", &tp.exitBoost, 0.05f, 0.5f, 2.5f);
            ImGui::DragFloat("Vitesse Min", &tp.minExitSpeed, 0.5f, 2.0f, 35.0f);
            ImGui::ColorEdit4("Couleur", &tp.color.r);
        } else if (m_selKind == EditorSelectionKind::Powerup && m_selIndex < static_cast<int>(m_map.powerups.size())) {
            MapPowerupSpawner& pu = m_map.powerups[m_selIndex];
            inputTextString("Nom", pu.name);
            int tIdx = static_cast<int>(pu.type);
            if (ImGui::Combo("Type Bonus", &tIdx, "Aleatoire\0Soin (+55 PV)\0Boost Vitesse\0Stamina Max\0")) {
                pu.type = static_cast<PowerupType>(tIdx);
            }
            ImGui::DragFloat3("Position", &pu.position.x, step);
            ImGui::DragFloat("Respawn (s)", &pu.respawnTime, 0.5f, 3.0f, 60.0f);
        }
    }
    ImGui::End();
}

EditorResult MapEditor::updateAndDrawUi(int width, int height, float dt) {
    m_animTime += dt;
    updateFlyCamera(width, height, dt);

    EditorResult res{};
    drawTopToolbar(res);
    drawLeftPaletteAndOutliner();
    drawRightInspector();
    return res;
}

void MapEditor::renderScene(Renderer& renderer, int width, int height) {
    renderer.beginFrame(width, height, m_flyCam);
    renderer.setWireframe(false);

    if (m_map.hasGroundPlane) {
        renderer.drawGround(m_map.groundY, 260.0f, toColor4(m_map.groundColor));
    }

    // Draw all blocks
    for (const MapBlock& b : m_map.blocks) {
        const Transform tf(b.position, eulerDegToQuat(b.rotationDeg));
        const Color4 col = toColor4(b.color);
        if (b.shape == ShapeType::Sphere) {
            renderer.drawSphere(tf, b.radius, col, false);
        } else if (b.shape == ShapeType::Capsule) {
            renderer.drawCapsule(tf, b.radius, b.halfHeight, col, false);
        } else {
            renderer.drawBox(tf, b.halfExtents, col, false);
        }
    }

    // Draw spawn markers
    for (const MapSpawnPoint& sp : m_map.spawnPoints) {
        const Vec3 up = (sp.gravityDir.lengthSq() > EPSILON) ? (-sp.gravityDir).normalized() : Vec3::unitY();
        const Quat q = alignUpQuaternion(Quat::identity(), up);
        renderer.drawCapsule(Transform(sp.position, q), 0.35f, 0.55f, {0.15f, 0.90f, 1.0f, 0.70f}, true);
    }

    // Draw utility zones
    for (const MapUtilityZone& u : m_map.utilityZones) {
        renderer.drawBox(Transform(u.position), u.halfExtents, toColor4(u.color), true);
    }

    // Draw gravity zones
    for (const MapGravityZone& z : m_map.gravityZones) {
        const Transform tf(z.position, eulerDegToQuat(z.rotationDeg));
        if (z.isSphere) {
            renderer.drawSphere(tf, z.radius, toColor4(z.color), true);
        } else {
            renderer.drawBox(tf, z.halfExtents, toColor4(z.color), true);
        }
    }

    // Draw teleporters & power-up spawners
    for (const MapTeleporter& tp : m_map.teleporters) {
        const Quat q = eulerDegToQuat(tp.rotationDeg);
        const Color4 c = toColor4(tp.color);
        renderer.drawBox(Transform(tp.position, q), {tp.radius * 0.85f, tp.radius * 0.85f, 0.10f}, {c.r, c.g, c.b, 0.35f}, true);
    }
    for (const MapPowerupSpawner& pu : m_map.powerups) {
        const Color4 c = (pu.type == PowerupType::Heal) ? Color4{0.16f, 0.95f, 0.46f, 0.85f}
                       : (pu.type == PowerupType::SpeedBoost) ? Color4{0.18f, 0.90f, 1.0f, 0.85f}
                       : (pu.type == PowerupType::MaxStamina) ? Color4{1.0f, 0.84f, 0.16f, 0.85f}
                       : Color4{0.90f, 0.55f, 1.0f, 0.85f};
        renderer.drawSphere(Transform(pu.position), 0.42f, c, false);
    }

    // Debug lines: gravity arrows + teleporter exit arrows & links + selection highlight + gizmo axes
    std::vector<DebugLine> lines;
    for (const MapTeleporter& tp : m_map.teleporters) {
        const Quat q = eulerDegToQuat(tp.rotationDeg);
        const Vec3 exitDir = q.rotate({0.0f, 0.0f, 1.0f}).normalized();
        const Vec3 right = q.rotate({1.0f, 0.0f, 0.0f}).normalized();
        const Vec3 tip = tp.position + exitDir * (tp.radius + 1.4f);
        lines.push_back({tp.position, tip, {1.0f, 0.95f, 0.35f, 1.0f}});
        lines.push_back({tip, tip - exitDir * 0.45f + right * 0.32f, {1.0f, 0.95f, 0.35f, 1.0f}});
        lines.push_back({tip, tip - exitDir * 0.45f - right * 0.32f, {1.0f, 0.95f, 0.35f, 1.0f}});
        for (const MapTeleporter& dst : m_map.teleporters) {
            if (dst.id == tp.targetId && dst.id != tp.id) {
                lines.push_back({tp.position, dst.position, {tp.color.r, tp.color.g, tp.color.b, 0.55f}});
                break;
            }
        }
    }
    for (const MapGravityZone& z : m_map.gravityZones) {
        if (z.mode == GravityZoneMode::Directional && z.gravity.lengthSq() > 0.1f) {
            const Vec3 dir = z.gravity.normalized();
            Vec3 t1, t2;
            computeBasis(dir, t1, t2);
            const Vec3 tip = z.position + dir * 2.5f;
            lines.push_back({z.position, tip, {0.9f, 0.6f, 1.0f, 1.0f}});
            lines.push_back({tip, tip - dir * 0.5f + t1 * 0.4f, {0.9f, 0.6f, 1.0f, 1.0f}});
            lines.push_back({tip, tip - dir * 0.5f - t1 * 0.4f, {0.9f, 0.6f, 1.0f, 1.0f}});
        }
    }

    std::vector<DebugLine> gizmoLines;
    const Color4 selCol{1.0f, 0.92f, 0.15f, 1.0f};
    if (m_selKind == EditorSelectionKind::Spawn && m_selIndex >= 0 && m_selIndex < static_cast<int>(m_map.spawnPoints.size())) {
        const auto& sp = m_map.spawnPoints[m_selIndex];
        pushWireBox(lines, Transform(sp.position), {0.6f, 1.1f, 0.6f}, selCol);
        pushGizmoArrows(gizmoLines, sp.position, m_hoveredGizmoAxis, m_activeGizmoAxis);
    } else if (m_selKind == EditorSelectionKind::Block && m_selIndex >= 0 && m_selIndex < static_cast<int>(m_map.blocks.size())) {
        const auto& b = m_map.blocks[m_selIndex];
        const Vec3 ext = (b.shape == ShapeType::Sphere) ? Vec3(b.radius)
                       : (b.shape == ShapeType::Capsule ? Vec3{b.radius, b.halfHeight + b.radius, b.radius}
                                                        : b.halfExtents);
        pushWireBox(lines, Transform(b.position, eulerDegToQuat(b.rotationDeg)), ext + Vec3(0.05f), selCol);
        pushGizmoArrows(gizmoLines, b.position, m_hoveredGizmoAxis, m_activeGizmoAxis);
    } else if (m_selKind == EditorSelectionKind::GravityZone && m_selIndex >= 0 && m_selIndex < static_cast<int>(m_map.gravityZones.size())) {
        const auto& z = m_map.gravityZones[m_selIndex];
        const Vec3 ext = z.isSphere ? Vec3(z.radius) : z.halfExtents;
        pushWireBox(lines, Transform(z.position, eulerDegToQuat(z.rotationDeg)), ext + Vec3(0.05f), selCol);
        pushGizmoArrows(gizmoLines, z.position, m_hoveredGizmoAxis, m_activeGizmoAxis);
    } else if (m_selKind == EditorSelectionKind::UtilityZone && m_selIndex >= 0 && m_selIndex < static_cast<int>(m_map.utilityZones.size())) {
        const auto& u = m_map.utilityZones[m_selIndex];
        pushWireBox(lines, Transform(u.position), u.halfExtents + Vec3(0.05f), selCol);
        pushGizmoArrows(gizmoLines, u.position, m_hoveredGizmoAxis, m_activeGizmoAxis);
    } else if (m_selKind == EditorSelectionKind::Teleporter && m_selIndex >= 0 && m_selIndex < static_cast<int>(m_map.teleporters.size())) {
        const auto& tp = m_map.teleporters[m_selIndex];
        pushWireBox(lines, Transform(tp.position, eulerDegToQuat(tp.rotationDeg)), Vec3(tp.radius + 0.08f), selCol);
        pushGizmoArrows(gizmoLines, tp.position, m_hoveredGizmoAxis, m_activeGizmoAxis);
    } else if (m_selKind == EditorSelectionKind::Powerup && m_selIndex >= 0 && m_selIndex < static_cast<int>(m_map.powerups.size())) {
        const auto& pu = m_map.powerups[m_selIndex];
        pushWireBox(lines, Transform(pu.position), Vec3(0.55f), selCol);
        pushGizmoArrows(gizmoLines, pu.position, m_hoveredGizmoAxis, m_activeGizmoAxis);
    }

    renderer.drawDebugLines(lines, false);
    renderer.drawDebugLines(gizmoLines, true);
}

} // namespace game

