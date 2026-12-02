#include "renderer/Renderer.hpp"

#include <cmath>
#include <iostream>
#include <vector>

#define glCreateShader            ::game::gl::CreateShader
#define glShaderSource            ::game::gl::ShaderSource
#define glCompileShader           ::game::gl::CompileShader
#define glGetShaderiv             ::game::gl::GetShaderiv
#define glGetShaderInfoLog        ::game::gl::GetShaderInfoLog
#define glDeleteShader            ::game::gl::DeleteShader
#define glCreateProgram           ::game::gl::CreateProgram
#define glAttachShader            ::game::gl::AttachShader
#define glLinkProgram             ::game::gl::LinkProgram
#define glGetProgramiv            ::game::gl::GetProgramiv
#define glGetProgramInfoLog       ::game::gl::GetProgramInfoLog
#define glDeleteProgram           ::game::gl::DeleteProgram
#define glUseProgram              ::game::gl::UseProgram
#define glGetUniformLocation      ::game::gl::GetUniformLocation
#define glUniformMatrix4fv        ::game::gl::UniformMatrix4fv
#define glUniform4f               ::game::gl::Uniform4f
#define glUniform3f               ::game::gl::Uniform3f
#define glUniform1i               ::game::gl::Uniform1i
#define glGenVertexArrays         ::game::gl::GenVertexArrays
#define glBindVertexArray         ::game::gl::BindVertexArray
#define glDeleteVertexArrays      ::game::gl::DeleteVertexArrays
#define glGenBuffers              ::game::gl::GenBuffers
#define glBindBuffer              ::game::gl::BindBuffer
#define glBufferData              ::game::gl::BufferData
#define glDeleteBuffers           ::game::gl::DeleteBuffers
#define glEnableVertexAttribArray ::game::gl::EnableVertexAttribArray
#define glVertexAttribPointer     ::game::gl::VertexAttribPointer

namespace game {

namespace {

const char* LIT_VERT_SRC = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;

uniform mat4 uModel;
uniform mat4 uViewProj;

out vec3 vWorldPos;
out vec3 vNormal;
out vec3 vLocalPos;

void main() {
    vec4 worldPos = uModel * vec4(aPos, 1.0);
    vWorldPos = worldPos.xyz;
    vNormal = normalize(mat3(transpose(inverse(uModel))) * aNormal);
    vLocalPos = aPos;
    gl_Position = uViewProj * worldPos;
}
)GLSL";

const char* LIT_FRAG_SRC = R"GLSL(
#version 330 core
in vec3 vWorldPos;
in vec3 vNormal;
in vec3 vLocalPos;

uniform vec4 uColor;
uniform vec3 uCamPos;
uniform int uMode;

out vec4 FragColor;

void main() {
    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCamPos - vWorldPos);
    vec3 L = normalize(vec3(0.45, 0.85, 0.35));
    vec3 H = normalize(L + V);

    vec3 baseColor = uColor.rgb;

    if (uMode == 1) {
        vec2 coord = vWorldPos.xz;
        vec2 cell = floor(coord);
        float checker = mod(cell.x + cell.y, 2.0);
        vec3 tileA = baseColor * 0.94;
        vec3 tileB = baseColor * 1.06;
        baseColor = mix(tileA, tileB, checker);

        vec2 grid1 = abs(fract(coord - 0.5) - 0.5) / max(fwidth(coord), vec2(0.0001));
        float line1 = 1.0 - min(min(grid1.x, grid1.y), 1.0);
        vec2 grid5 = abs(fract(coord * 0.2 - 0.5) - 0.5) / max(fwidth(coord * 0.2), vec2(0.0001));
        float line5 = 1.0 - min(min(grid5.x, grid5.y), 1.0);

        baseColor = mix(baseColor, baseColor * 0.72, line1 * 0.35);
        baseColor = mix(baseColor, vec3(0.25, 0.35, 0.45), line5 * 0.55);
    } else if (uMode == 2) {
        vec3 a = abs(vLocalPos);
        float max2 = max(min(a.x, a.y), max(min(a.y, a.z), min(a.x, a.z)));
        float edge = smoothstep(0.44, 0.495, max2);
        baseColor = mix(baseColor, baseColor * 0.62, edge * 0.75);
    }

    float hemi = N.y * 0.5 + 0.5;
    vec3 ambient = mix(vec3(0.20, 0.22, 0.28), vec3(0.48, 0.55, 0.65), hemi);
    float diff = max(dot(N, L), 0.0);
    float spec = pow(max(dot(N, H), 0.0), 32.0) * (uMode == 1 ? 0.12 : 0.35);

    vec3 lit = baseColor * (ambient * 0.65 + vec3(0.98, 0.95, 0.88) * diff * 0.85) + vec3(1.0) * spec;

    float dist = length(uCamPos - vWorldPos);
    float fogFactor = clamp((dist - 35.0) / 95.0, 0.0, 1.0);
    vec3 skyColor = vec3(0.56, 0.73, 0.90);
    vec3 finalRgb = mix(lit, skyColor, fogFactor * fogFactor);

    FragColor = vec4(finalRgb, uColor.a);
}
)GLSL";

const char* LINE_VERT_SRC = R"GLSL(
#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aColor;

uniform mat4 uMVP;
out vec4 vColor;

void main() {
    vColor = aColor;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)GLSL";

const char* LINE_FRAG_SRC = R"GLSL(
#version 330 core
in vec4 vColor;
out vec4 FragColor;

void main() {
    FragColor = vColor;
}
)GLSL";

} // namespace

Renderer::~Renderer() {
    shutdown();
}

GLuint Renderer::compileShader(GLenum type, const char* src) {
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &src, nullptr);
    glCompileShader(shader);

    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        std::cerr << "[Renderer] Shader compile error:\n" << log << "\n";
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

GLuint Renderer::linkProgram(const char* vertSrc, const char* fragSrc) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, vertSrc);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fragSrc);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = GL_FALSE;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(prog, sizeof(log), nullptr, log);
        std::cerr << "[Renderer] Program link error:\n" << log << "\n";
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

Renderer::Mesh Renderer::createMesh(const std::vector<Vertex>& verts, const std::vector<unsigned int>& indices) {
    Mesh m{};
    m.indexCount = static_cast<GLsizei>(indices.size());

    glGenVertexArrays(1, &m.vao);
    glGenBuffers(1, &m.vbo);
    glGenBuffers(1, &m.ebo);

    glBindVertexArray(m.vao);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(Vertex)), verts.data(), GL_STATIC_DRAW);

    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr>(indices.size() * sizeof(unsigned int)), indices.data(), GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(3 * sizeof(float)));

    glBindVertexArray(0);
    return m;
}

void Renderer::destroyMesh(Mesh& mesh) {
    if (mesh.ebo) glDeleteBuffers(1, &mesh.ebo);
    if (mesh.vbo) glDeleteBuffers(1, &mesh.vbo);
    if (mesh.vao) glDeleteVertexArrays(1, &mesh.vao);
    mesh = {};
}

bool Renderer::init() {
    if (!gl::loadFunctions()) {
        return false;
    }

    m_litProgram = linkProgram(LIT_VERT_SRC, LIT_FRAG_SRC);
    m_lineProgram = linkProgram(LINE_VERT_SRC, LINE_FRAG_SRC);
    if (!m_litProgram || !m_lineProgram) {
        return false;
    }

    m_uModel = glGetUniformLocation(m_litProgram, "uModel");
    m_uViewProj = glGetUniformLocation(m_litProgram, "uViewProj");
    m_uColor = glGetUniformLocation(m_litProgram, "uColor");
    m_uCamPos = glGetUniformLocation(m_litProgram, "uCamPos");
    m_uMode = glGetUniformLocation(m_litProgram, "uMode");

    m_uLineMVP = glGetUniformLocation(m_lineProgram, "uMVP");

    buildBoxMesh();
    buildSphereMesh(18, 28);
    buildCylinderMesh(28);
    buildPlaneMesh();

    glGenVertexArrays(1, &m_lineVao);
    glGenBuffers(1, &m_lineVbo);
    glBindVertexArray(m_lineVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_lineVbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 7 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    glBindVertexArray(0);

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    return true;
}

void Renderer::shutdown() {
    destroyMesh(m_boxMesh);
    destroyMesh(m_sphereMesh);
    destroyMesh(m_cylinderMesh);
    destroyMesh(m_planeMesh);

    if (m_lineVbo) { glDeleteBuffers(1, &m_lineVbo); m_lineVbo = 0; }
    if (m_lineVao) { glDeleteVertexArrays(1, &m_lineVao); m_lineVao = 0; }
    if (m_litProgram) { glDeleteProgram(m_litProgram); m_litProgram = 0; }
    if (m_lineProgram) { glDeleteProgram(m_lineProgram); m_lineProgram = 0; }
}

void Renderer::buildBoxMesh() {
    const std::vector<Vertex> verts = {
        // +Z
        {-0.5f, -0.5f,  0.5f,  0,  0,  1},
        { 0.5f, -0.5f,  0.5f,  0,  0,  1},
        { 0.5f,  0.5f,  0.5f,  0,  0,  1},
        {-0.5f,  0.5f,  0.5f,  0,  0,  1},
        // -Z
        { 0.5f, -0.5f, -0.5f,  0,  0, -1},
        {-0.5f, -0.5f, -0.5f,  0,  0, -1},
        {-0.5f,  0.5f, -0.5f,  0,  0, -1},
        { 0.5f,  0.5f, -0.5f,  0,  0, -1},
        // +X
        { 0.5f, -0.5f,  0.5f,  1,  0,  0},
        { 0.5f, -0.5f, -0.5f,  1,  0,  0},
        { 0.5f,  0.5f, -0.5f,  1,  0,  0},
        { 0.5f,  0.5f,  0.5f,  1,  0,  0},
        // -X
        {-0.5f, -0.5f, -0.5f, -1,  0,  0},
        {-0.5f, -0.5f,  0.5f, -1,  0,  0},
        {-0.5f,  0.5f,  0.5f, -1,  0,  0},
        {-0.5f,  0.5f, -0.5f, -1,  0,  0},
        // +Y
        {-0.5f,  0.5f,  0.5f,  0,  1,  0},
        { 0.5f,  0.5f,  0.5f,  0,  1,  0},
        { 0.5f,  0.5f, -0.5f,  0,  1,  0},
        {-0.5f,  0.5f, -0.5f,  0,  1,  0},
        // -Y
        {-0.5f, -0.5f, -0.5f,  0, -1,  0},
        { 0.5f, -0.5f, -0.5f,  0, -1,  0},
        { 0.5f, -0.5f,  0.5f,  0, -1,  0},
        {-0.5f, -0.5f,  0.5f,  0, -1,  0},
    };

    std::vector<unsigned int> idx;
    idx.reserve(36);
    for (unsigned int f = 0; f < 6; ++f) {
        unsigned int base = f * 4;
        idx.push_back(base + 0); idx.push_back(base + 1); idx.push_back(base + 2);
        idx.push_back(base + 0); idx.push_back(base + 2); idx.push_back(base + 3);
    }

    m_boxMesh = createMesh(verts, idx);
}

void Renderer::buildSphereMesh(int stacks, int slices) {
    std::vector<Vertex> verts;
    std::vector<unsigned int> idx;

    for (int i = 0; i <= stacks; ++i) {
        float v = static_cast<float>(i) / static_cast<float>(stacks);
        float phi = v * phys3d::PI;
        float y = std::cos(phi);
        float r = std::sin(phi);

        for (int j = 0; j <= slices; ++j) {
            float u = static_cast<float>(j) / static_cast<float>(slices);
            float theta = u * 2.0f * phys3d::PI;
            float x = r * std::cos(theta);
            float z = r * std::sin(theta);
            verts.push_back({x, y, z, x, y, z});
        }
    }

    const int stride = slices + 1;
    for (int i = 0; i < stacks; ++i) {
        for (int j = 0; j < slices; ++j) {
            unsigned int a = static_cast<unsigned int>(i * stride + j);
            unsigned int b = static_cast<unsigned int>((i + 1) * stride + j);
            unsigned int c = static_cast<unsigned int>((i + 1) * stride + j + 1);
            unsigned int d = static_cast<unsigned int>(i * stride + j + 1);

            idx.push_back(a); idx.push_back(c); idx.push_back(b);
            idx.push_back(a); idx.push_back(d); idx.push_back(c);
        }
    }

    m_sphereMesh = createMesh(verts, idx);
}

void Renderer::buildCylinderMesh(int slices) {
    std::vector<Vertex> verts;
    std::vector<unsigned int> idx;

    for (int j = 0; j <= slices; ++j) {
        float u = static_cast<float>(j) / static_cast<float>(slices);
        float theta = u * 2.0f * phys3d::PI;
        float x = std::cos(theta);
        float z = std::sin(theta);
        verts.push_back({x, -1.0f, z, x, 0.0f, z});
        verts.push_back({x,  1.0f, z, x, 0.0f, z});
    }

    for (int j = 0; j < slices; ++j) {
        unsigned int a = static_cast<unsigned int>(j * 2);
        unsigned int b = a + 1;
        unsigned int c = a + 2;
        unsigned int d = a + 3;
        idx.push_back(a); idx.push_back(b); idx.push_back(d);
        idx.push_back(a); idx.push_back(d); idx.push_back(c);
    }

    m_cylinderMesh = createMesh(verts, idx);
}

void Renderer::buildPlaneMesh() {
    const std::vector<Vertex> verts = {
        {-0.5f, 0.0f,  0.5f, 0, 1, 0},
        { 0.5f, 0.0f,  0.5f, 0, 1, 0},
        { 0.5f, 0.0f, -0.5f, 0, 1, 0},
        {-0.5f, 0.0f, -0.5f, 0, 1, 0},
    };
    const std::vector<unsigned int> idx = {0, 1, 2, 0, 2, 3};
    m_planeMesh = createMesh(verts, idx);
}

phys3d::Mat4 Renderer::makeScale(const phys3d::Vec3& s) noexcept {
    phys3d::Mat4 m = phys3d::Mat4::identity();
    m(0, 0) = s.x;
    m(1, 1) = s.y;
    m(2, 2) = s.z;
    return m;
}

void Renderer::beginFrame(int width, int height, const Camera& camera) {
    glViewport(0, 0, width, height);
    glClearColor(0.56f, 0.73f, 0.90f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const float aspect = height > 0 ? static_cast<float>(width) / static_cast<float>(height) : 16.0f / 9.0f;
    m_viewProj = camera.viewProjectionMatrix(aspect);
    m_camPos = camera.position();
}

void Renderer::setWireframe(bool enabled) {
    m_wireframe = enabled;
    glPolygonMode(GL_FRONT_AND_BACK, enabled ? GL_LINE : GL_FILL);
}

void Renderer::drawMesh(const Mesh& mesh, const phys3d::Mat4& model, const Color4& color, int mode, bool transparent) {
    glUseProgram(m_litProgram);
    glUniformMatrix4fv(m_uModel, 1, GL_FALSE, model.data());
    glUniformMatrix4fv(m_uViewProj, 1, GL_FALSE, m_viewProj.data());
    glUniform4f(m_uColor, color.r, color.g, color.b, color.a);
    glUniform3f(m_uCamPos, m_camPos.x, m_camPos.y, m_camPos.z);
    glUniform1i(m_uMode, mode);

    if (transparent) {
        glDepthMask(GL_FALSE);
        glDisable(GL_CULL_FACE);
    }

    glBindVertexArray(mesh.vao);
    glDrawElements(GL_TRIANGLES, mesh.indexCount, GL_UNSIGNED_INT, nullptr);
    glBindVertexArray(0);

    if (transparent) {
        glEnable(GL_CULL_FACE);
        glDepthMask(GL_TRUE);
    }
}

void Renderer::drawGround(float y, float size, const Color4& color) {
    phys3d::Mat4 model = phys3d::Transform({0.0f, y, 0.0f}).toMat4() * makeScale({size, 1.0f, size});
    drawMesh(m_planeMesh, model, color, 1, false);
}

void Renderer::drawBox(const phys3d::Transform& tf, const phys3d::Vec3& halfExtents, const Color4& color, bool isTrigger) {
    phys3d::Mat4 model = tf.toMat4() * makeScale(halfExtents * 2.0f);
    drawMesh(m_boxMesh, model, color, 2, isTrigger);
}

void Renderer::drawSphere(const phys3d::Transform& tf, float radius, const Color4& color, bool isTrigger) {
    phys3d::Mat4 model = tf.toMat4() * makeScale({radius, radius, radius});
    drawMesh(m_sphereMesh, model, color, 0, isTrigger);
}

void Renderer::drawCapsule(const phys3d::Transform& tf, float radius, float halfHeight, const Color4& color, bool isTrigger) {
    const phys3d::Mat4 base = tf.toMat4();

    if (halfHeight > 0.001f) {
        phys3d::Mat4 cylModel = base * makeScale({radius, halfHeight, radius});
        drawMesh(m_cylinderMesh, cylModel, color, 0, isTrigger);
    }

    phys3d::Transform topLocal({0.0f, halfHeight, 0.0f});
    phys3d::Transform botLocal({0.0f, -halfHeight, 0.0f});
    phys3d::Mat4 scaleR = makeScale({radius, radius, radius});

    drawMesh(m_sphereMesh, (tf * topLocal).toMat4() * scaleR, color, 0, isTrigger);
    drawMesh(m_sphereMesh, (tf * botLocal).toMat4() * scaleR, color, 0, isTrigger);
}

void Renderer::drawDebugLines(const std::vector<DebugLine>& lines, bool alwaysOnTop) {
    if (lines.empty()) return;

    std::vector<float> data;
    data.reserve(lines.size() * 14);
    for (const auto& l : lines) {
        data.push_back(l.start.x); data.push_back(l.start.y); data.push_back(l.start.z);
        data.push_back(l.color.r); data.push_back(l.color.g); data.push_back(l.color.b); data.push_back(l.color.a);

        data.push_back(l.end.x); data.push_back(l.end.y); data.push_back(l.end.z);
        data.push_back(l.color.r); data.push_back(l.color.g); data.push_back(l.color.b); data.push_back(l.color.a);
    }

    if (alwaysOnTop) {
        glDisable(GL_DEPTH_TEST);
    }

    glUseProgram(m_lineProgram);
    glUniformMatrix4fv(m_uLineMVP, 1, GL_FALSE, m_viewProj.data());

    glBindVertexArray(m_lineVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_lineVbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.size() * sizeof(float)), data.data(), GL_DYNAMIC_DRAW);

    glLineWidth(alwaysOnTop ? 3.0f : 2.0f);
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(lines.size() * 2));
    glBindVertexArray(0);

    if (alwaysOnTop) {
        glEnable(GL_DEPTH_TEST);
    }
}

void Renderer::drawCrosshair(int width, int height, bool hitHighlight, float hitmarkerAlpha, bool isKillHitmarker) {
    if (width <= 0 || height <= 0) return;

    const float aspect = static_cast<float>(width) / static_cast<float>(height);
    const float sizeY = 0.022f;
    const float sizeX = sizeY / aspect;
    const float gapY = 0.006f;
    const float gapX = gapY / aspect;

    const Color4 col = hitHighlight
        ? Color4{1.0f, 0.35f, 0.2f, 0.95f}
        : Color4{1.0f, 1.0f, 1.0f, 0.85f};

    std::vector<float> verts;
    verts.reserve(16 * 7);
    auto pushLine = [&](float x0, float y0, float x1, float y1, const Color4& c) {
        verts.push_back(x0); verts.push_back(y0); verts.push_back(0.0f);
        verts.push_back(c.r); verts.push_back(c.g); verts.push_back(c.b); verts.push_back(c.a);
        verts.push_back(x1); verts.push_back(y1); verts.push_back(0.0f);
        verts.push_back(c.r); verts.push_back(c.g); verts.push_back(c.b); verts.push_back(c.a);
    };

    pushLine(-sizeX, 0.0f, -gapX, 0.0f, col);
    pushLine( gapX,  0.0f,  sizeX, 0.0f, col);
    pushLine(0.0f, -sizeY, 0.0f, -gapY, col);
    pushLine(0.0f,  gapY,  0.0f,  sizeY, col);

    // Diagonal X Hitmarker on confirmed hit / kill!
    if (hitmarkerAlpha > 0.01f) {
        const float hmInY = 0.010f;
        const float hmOutY = 0.028f * (isKillHitmarker ? 1.25f : 1.0f);
        const float hmInX = hmInY / aspect;
        const float hmOutX = hmOutY / aspect;
        const Color4 hmCol = isKillHitmarker
            ? Color4{1.0f, 0.22f, 0.18f, hitmarkerAlpha}
            : Color4{1.0f, 0.96f, 0.88f, hitmarkerAlpha};
        pushLine(-hmOutX, -hmOutY, -hmInX, -hmInY, hmCol);
        pushLine( hmInX,   hmInY,   hmOutX,  hmOutY, hmCol);
        pushLine(-hmOutX,  hmOutY, -hmInX,  hmInY, hmCol);
        pushLine( hmInX,  -hmInY,   hmOutX, -hmOutY, hmCol);
    }

    const bool wasWire = m_wireframe;
    if (wasWire) glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDisable(GL_DEPTH_TEST);

    glUseProgram(m_lineProgram);
    phys3d::Mat4 id = phys3d::Mat4::identity();
    glUniformMatrix4fv(m_uLineMVP, 1, GL_FALSE, id.data());

    glBindVertexArray(m_lineVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_lineVbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(float)), verts.data(), GL_DYNAMIC_DRAW);
    glLineWidth(2.5f);
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(verts.size() / 7));
    glBindVertexArray(0);

    glEnable(GL_DEPTH_TEST);
    if (wasWire) glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
}

void Renderer::drawHud(int width, int height, const HudState& hud) {
    if (width <= 0 || height <= 0) return;

    std::vector<float> tris;
    tris.reserve(6 * 7 * 16);

    auto pushQuadPx = [&](float x, float y, float w, float h, const Color4& c) {
        if (w <= 0.0f || h <= 0.0f) return;
        const float x0 = (x / static_cast<float>(width)) * 2.0f - 1.0f;
        const float x1 = ((x + w) / static_cast<float>(width)) * 2.0f - 1.0f;
        const float y0 = (y / static_cast<float>(height)) * 2.0f - 1.0f;
        const float y1 = ((y + h) / static_cast<float>(height)) * 2.0f - 1.0f;

        auto pushVert = [&](float vx, float vy) {
            tris.push_back(vx); tris.push_back(vy); tris.push_back(0.0f);
            tris.push_back(c.r); tris.push_back(c.g); tris.push_back(c.b); tris.push_back(c.a);
        };

        pushVert(x0, y0); pushVert(x1, y0); pushVert(x1, y1);
        pushVert(x0, y0); pushVert(x1, y1); pushVert(x0, y1);
    };

    // Screen flash overlays (damage / heal / death)
    if (!hud.alive) {
        pushQuadPx(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), {0.55f, 0.04f, 0.04f, 0.45f});
    } else if (hud.damageFlash > 0.01f) {
        pushQuadPx(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), {0.85f, 0.08f, 0.06f, hud.damageFlash * 0.34f});
    }
    if (hud.alive && hud.healFlash > 0.01f) {
        pushQuadPx(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), {0.10f, 0.85f, 0.78f, hud.healFlash * 0.16f});
    }

    // Bottom-left HUD panel (pixel space from bottom-left)
    const float margin = 24.0f;
    const float pad = 12.0f;
    const float barW = 240.0f;
    const float hpH = 20.0f;
    const float staH = 14.0f;
    const float gap = 10.0f;
    const float border = 2.0f;

    const float panelW = barW + pad * 2.0f;
    const float panelH = hpH + staH + gap + pad * 2.0f;
    pushQuadPx(margin, margin, panelW, panelH, {0.07f, 0.09f, 0.12f, 0.72f});

    // Stamina bar (bottom)
    const float staX = margin + pad;
    const float staY = margin + pad;
    pushQuadPx(staX - border, staY - border, barW + border * 2.0f, staH + border * 2.0f, {0.22f, 0.26f, 0.32f, 0.90f});
    pushQuadPx(staX, staY, barW, staH, {0.11f, 0.13f, 0.17f, 0.95f});
    const float staRatio = phys3d::clamp(hud.staminaRatio, 0.0f, 1.0f);
    const Color4 staCol = hud.exhausted
        ? Color4{0.85f, 0.38f, 0.14f, 0.95f}
        : Color4{0.96f, 0.80f, 0.18f, 0.95f};
    pushQuadPx(staX, staY, barW * staRatio, staH, staCol);

    // Health bar (above stamina)
    const float hpX = margin + pad;
    const float hpY = staY + staH + gap;
    pushQuadPx(hpX - border, hpY - border, barW + border * 2.0f, hpH + border * 2.0f, {0.22f, 0.26f, 0.32f, 0.90f});
    pushQuadPx(hpX, hpY, barW, hpH, {0.11f, 0.13f, 0.17f, 0.95f});
    const float hpRatio = phys3d::clamp(hud.healthRatio, 0.0f, 1.0f);
    Color4 hpCol{0.20f, 0.82f, 0.36f, 0.95f};
    if (hpRatio < 0.30f) {
        hpCol = {0.92f, 0.20f, 0.20f, 0.95f};
    } else if (hpRatio < 0.60f) {
        hpCol = {0.95f, 0.62f, 0.16f, 0.95f};
    }
    pushQuadPx(hpX, hpY, barW * hpRatio, hpH, hpCol);

    const bool wasWire = m_wireframe;
    if (wasWire) glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    glUseProgram(m_lineProgram);
    const phys3d::Mat4 id = phys3d::Mat4::identity();
    glUniformMatrix4fv(m_uLineMVP, 1, GL_FALSE, id.data());

    glBindVertexArray(m_lineVao);
    glBindBuffer(GL_ARRAY_BUFFER, m_lineVbo);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(tris.size() * sizeof(float)), tris.data(), GL_DYNAMIC_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(tris.size() / 7));
    glBindVertexArray(0);

    glEnable(GL_CULL_FACE);
    glEnable(GL_DEPTH_TEST);
    if (wasWire) glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
}

} // namespace game

