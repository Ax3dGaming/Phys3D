#pragma once

#include "camera/Camera.hpp"
#include "map/MapData.hpp"
#include "renderer/Renderer.hpp"

#include <string>
#include <vector>

namespace game {

enum class EditorSelectionKind {
    None = 0,
    Spawn,
    Block,
    GravityZone,
    UtilityZone,
    Teleporter,
    Powerup
};

struct EditorResult {
    bool requestPlaytest{false};
    bool requestQuit{false};
};

class MapEditor {
public:
    void open(const MapData& map, const std::string& filePath, const std::string& mapsDir);

    EditorResult updateAndDrawUi(int width, int height, float dt);
    void renderScene(Renderer& renderer, int width, int height);

    [[nodiscard]] const MapData& map() const noexcept { return m_map; }
    [[nodiscard]] const std::string& currentFilePath() const noexcept { return m_filePath; }

private:
    void refreshMapList();
    void updateFlyCamera(int width, int height, float dt);
    void updateKeyboardNudge();
    phys3d::Ray makeMouseRay(float mouseX, float mouseY, int width, int height) const;
    int pickGizmoAxis(const phys3d::Ray& ray, const phys3d::Vec3& origin) const;
    void pickObjectAtMouse(float mouseX, float mouseY, int width, int height);
    phys3d::Vec3* selectedPositionPtr();
    const phys3d::Vec3* selectedPositionPtr() const;
    phys3d::Vec3 spawnPosAhead(float dist = 8.0f) const;
    float snapVal(float v) const noexcept;
    phys3d::Vec3 snapVec3(const phys3d::Vec3& v) const noexcept;
    void duplicateSelection();
    void deleteSelection();

    void drawTopToolbar(EditorResult& res);
    void drawLeftPaletteAndOutliner();
    void drawRightInspector();

    MapData m_map;
    Camera m_flyCam;
    std::string m_mapsDir{"jeu-test-3d/maps"};
    std::string m_filePath{"jeu-test-3d/maps/custom.json"};
    std::vector<std::string> m_availableFiles;
    std::string m_statusMsg;

    EditorSelectionKind m_selKind{EditorSelectionKind::None};
    int m_selIndex{-1};

    bool m_snapEnabled{true};
    float m_snapStep{0.5f};
    float m_animTime{0.0f};
    bool m_draggingLook{false};

    // Interactive 3D XYZ gizmo drag state (-1 = none, 0 = X, 1 = Y, 2 = Z)
    int m_hoveredGizmoAxis{-1};
    int m_activeGizmoAxis{-1};
    phys3d::Vec3 m_gizmoStartPos{0.0f, 0.0f, 0.0f};
    float m_gizmoStartParam{0.0f};
};

} // namespace game

