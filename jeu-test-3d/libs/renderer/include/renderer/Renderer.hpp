#pragma once

#include "camera/Camera.hpp"
#include "renderer/GlLoader.hpp"

#include <phys3d/phys3d.hpp>
#include <vector>

namespace game {

struct Color4 {
    float r{1.0f};
    float g{1.0f};
    float b{1.0f};
    float a{1.0f};
};

struct DebugLine {
    phys3d::Vec3 start;
    phys3d::Vec3 end;
    Color4 color;
};

struct HudState {
    float healthRatio{1.0f};
    float staminaRatio{1.0f};
    bool exhausted{false};
    bool alive{true};
    float damageFlash{0.0f};
    float healFlash{0.0f};
};

class Renderer {
public:
    Renderer() = default;
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool init();
    void shutdown();

    void beginFrame(int width, int height, const Camera& camera);

    void setWireframe(bool enabled);

    void drawGround(float y, float size, const Color4& color);
    void drawBox(const phys3d::Transform& tf, const phys3d::Vec3& halfExtents, const Color4& color, bool isTrigger = false);
    void drawSphere(const phys3d::Transform& tf, float radius, const Color4& color, bool isTrigger = false);
    void drawCapsule(const phys3d::Transform& tf, float radius, float halfHeight, const Color4& color, bool isTrigger = false);

    void drawDebugLines(const std::vector<DebugLine>& lines, bool alwaysOnTop = false);
    void drawCrosshair(
        int width,
        int height,
        bool hitHighlight = false,
        float hitmarkerAlpha = 0.0f,
        bool isKillHitmarker = false
    );
    void drawHud(int width, int height, const HudState& hud);

    static phys3d::Mat4 makeScale(const phys3d::Vec3& s) noexcept;

private:
    struct Mesh {
        GLuint vao{0};
        GLuint vbo{0};
        GLuint ebo{0};
        GLsizei indexCount{0};
    };

    struct Vertex {
        float px, py, pz;
        float nx, ny, nz;
    };

    GLuint compileShader(GLenum type, const char* src);
    GLuint linkProgram(const char* vertSrc, const char* fragSrc);

    Mesh createMesh(const std::vector<Vertex>& verts, const std::vector<unsigned int>& indices);
    void destroyMesh(Mesh& mesh);

    void buildBoxMesh();
    void buildSphereMesh(int stacks, int slices);
    void buildCylinderMesh(int slices);
    void buildPlaneMesh();

    void drawMesh(const Mesh& mesh, const phys3d::Mat4& model, const Color4& color, int mode, bool transparent = false);

    GLuint m_litProgram{0};
    GLuint m_lineProgram{0};

    GLint m_uModel{-1};
    GLint m_uViewProj{-1};
    GLint m_uColor{-1};
    GLint m_uCamPos{-1};
    GLint m_uMode{-1};

    GLint m_uLineMVP{-1};

    Mesh m_boxMesh{};
    Mesh m_sphereMesh{};
    Mesh m_cylinderMesh{};
    Mesh m_planeMesh{};

    GLuint m_lineVao{0};
    GLuint m_lineVbo{0};

    phys3d::Mat4 m_viewProj{phys3d::Mat4::identity()};
    phys3d::Vec3 m_camPos{0.0f, 0.0f, 0.0f};
    bool m_wireframe{false};
};

} // namespace game

