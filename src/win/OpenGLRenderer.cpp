// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "OpenGLRenderer.h"
#include "FrameBuffer.h"
#include "Player.h"
#include "RenderSceneView.h"
#include "WorldMap.h"
#include "WorldMeshBuilder.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <gl/GL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

constexpr GLenum kVertexShader = 0x8B31;
constexpr GLenum kFragmentShader = 0x8B30;
constexpr GLenum kCompileStatus = 0x8B81;
constexpr GLenum kLinkStatus = 0x8B82;
constexpr GLenum kArrayBuffer = 0x8892;
constexpr GLenum kElementArrayBuffer = 0x8893;
constexpr GLenum kStaticDraw = 0x88E4;
constexpr GLenum kBgra = 0x80E1;

template<class Proc>
Proc loadGlProc(const char* name)
{
    const auto proc = wglGetProcAddress(name);
    const auto address = reinterpret_cast<std::uintptr_t>(proc);
    if (address <= 3 || address == ~std::uintptr_t{0}) {
        throw std::runtime_error(std::string("OpenGL procedure is unavailable: ") + name);
    }
    return reinterpret_cast<Proc>(proc);
}

class WglContext {
public:
    WglContext()
    {
        try {
            create();
        }
        catch (...) {
            release();
            throw;
        }
    }
    WglContext(const WglContext&) = delete;
    WglContext& operator=(const WglContext&) = delete;

    ~WglContext() { release(); }

    void activate() const
    {
        if (wglGetCurrentContext() != m_context && !wglMakeCurrent(m_dc, m_context)) {
            throw std::runtime_error("Could not activate the OpenGL context.");
        }
    }

    void resize(int width, int height)
    {
        if (width == m_width && height == m_height) {
            return;
        }
        if (!SetWindowPos(m_window, nullptr, 0, 0, width, height,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE)) {
            throw std::runtime_error("Could not resize the OpenGL surface.");
        }
        m_width = width;
        m_height = height;
    }

private:
    void release() noexcept
    {
        if (m_context) {
            wglMakeCurrent(nullptr, nullptr);
            wglDeleteContext(m_context);
        }
        if (m_dc) {
            ReleaseDC(m_window, m_dc);
        }
        if (m_window) {
            DestroyWindow(m_window);
        }
    }

    void create()
    {
        constexpr wchar_t className[] = L"NuRcadeOpenGLSurface";
        const auto instance = GetModuleHandleW(nullptr);
        WNDCLASSW windowClass{};
        windowClass.style = CS_OWNDC;
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = instance;
        windowClass.lpszClassName = className;
        if (!RegisterClassW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            throw std::runtime_error("Could not register the hidden OpenGL window.");
        }
        m_window = CreateWindowExW(0, className, L"nuRCADE OpenGL surface",
            WS_POPUP, 0, 0, m_width, m_height, nullptr, nullptr, instance, nullptr);
        if (!m_window || !(m_dc = GetDC(m_window))) {
            throw std::runtime_error("Could not create the hidden OpenGL window.");
        }

        PIXELFORMATDESCRIPTOR format{};
        format.nSize = sizeof(format);
        format.nVersion = 1;
        format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        format.iPixelType = PFD_TYPE_RGBA;
        format.cColorBits = 32;
        format.cDepthBits = 24;
        const int chosen = ChoosePixelFormat(m_dc, &format);
        if (!chosen || !SetPixelFormat(m_dc, chosen, &format)) {
            throw std::runtime_error("Could not set the OpenGL pixel format.");
        }

        m_context = wglCreateContext(m_dc);
        if (!m_context || !wglMakeCurrent(m_dc, m_context)) {
            throw std::runtime_error("Could not start WGL.");
        }

        using CreateContext = HGLRC (WINAPI*)(HDC, HGLRC, const int*);
        const auto createContext = loadGlProc<CreateContext>("wglCreateContextAttribsARB");
        constexpr int majorVersion = 0x2091;
        constexpr int minorVersion = 0x2092;
        constexpr int profileMask = 0x9126;
        constexpr int coreProfile = 0x0001;
        const int attributes[]{ majorVersion, 3, minorVersion, 3, profileMask, coreProfile, 0 };
        const auto core = createContext(m_dc, nullptr, attributes);
        if (!core) {
            throw std::runtime_error("The driver could not create an OpenGL 3.3 core context.");
        }
        if (!wglMakeCurrent(m_dc, core)) {
            wglDeleteContext(core);
            throw std::runtime_error("Could not activate the OpenGL core context.");
        }
        wglDeleteContext(m_context);
        m_context = core;
    }

    int m_width = 1;
    int m_height = 1;
    HWND m_window = nullptr;
    HDC m_dc = nullptr;
    HGLRC m_context = nullptr;
};

template<class Result, class... Args>
using GlProc = Result (APIENTRY*)(Args...);

struct OpenGLFunctions {
    GlProc<GLuint, GLenum> createShader = loadGlProc<decltype(createShader)>("glCreateShader");
    GlProc<void, GLuint, GLsizei, const char* const*, const GLint*> shaderSource =
        loadGlProc<decltype(shaderSource)>("glShaderSource");
    GlProc<void, GLuint> compileShader = loadGlProc<decltype(compileShader)>("glCompileShader");
    GlProc<void, GLuint, GLenum, GLint*> getShaderiv = loadGlProc<decltype(getShaderiv)>("glGetShaderiv");
    GlProc<void, GLuint, GLsizei, GLsizei*, char*> getShaderInfoLog =
        loadGlProc<decltype(getShaderInfoLog)>("glGetShaderInfoLog");
    GlProc<void, GLuint> deleteShader = loadGlProc<decltype(deleteShader)>("glDeleteShader");
    GlProc<GLuint> createProgram = loadGlProc<decltype(createProgram)>("glCreateProgram");
    GlProc<void, GLuint, GLuint> attachShader = loadGlProc<decltype(attachShader)>("glAttachShader");
    GlProc<void, GLuint> linkProgram = loadGlProc<decltype(linkProgram)>("glLinkProgram");
    GlProc<void, GLuint, GLenum, GLint*> getProgramiv = loadGlProc<decltype(getProgramiv)>("glGetProgramiv");
    GlProc<void, GLuint, GLsizei, GLsizei*, char*> getProgramInfoLog =
        loadGlProc<decltype(getProgramInfoLog)>("glGetProgramInfoLog");
    GlProc<void, GLuint> deleteProgram = loadGlProc<decltype(deleteProgram)>("glDeleteProgram");
    GlProc<void, GLuint> useProgram = loadGlProc<decltype(useProgram)>("glUseProgram");
    GlProc<GLint, GLuint, const char*> getUniformLocation =
        loadGlProc<decltype(getUniformLocation)>("glGetUniformLocation");
    GlProc<void, GLint, GLsizei, GLboolean, const GLfloat*> uniformMatrix4fv =
        loadGlProc<decltype(uniformMatrix4fv)>("glUniformMatrix4fv");
    GlProc<void, GLsizei, GLuint*> genVertexArrays = loadGlProc<decltype(genVertexArrays)>("glGenVertexArrays");
    GlProc<void, GLuint> bindVertexArray = loadGlProc<decltype(bindVertexArray)>("glBindVertexArray");
    GlProc<void, GLsizei, const GLuint*> deleteVertexArrays =
        loadGlProc<decltype(deleteVertexArrays)>("glDeleteVertexArrays");
    GlProc<void, GLsizei, GLuint*> genBuffers = loadGlProc<decltype(genBuffers)>("glGenBuffers");
    GlProc<void, GLenum, GLuint> bindBuffer = loadGlProc<decltype(bindBuffer)>("glBindBuffer");
    GlProc<void, GLenum, std::ptrdiff_t, const void*, GLenum> bufferData =
        loadGlProc<decltype(bufferData)>("glBufferData");
    GlProc<void, GLsizei, const GLuint*> deleteBuffers = loadGlProc<decltype(deleteBuffers)>("glDeleteBuffers");
    GlProc<void, GLuint> enableVertexAttribArray =
        loadGlProc<decltype(enableVertexAttribArray)>("glEnableVertexAttribArray");
    GlProc<void, GLuint, GLint, GLenum, GLboolean, GLsizei, const void*> vertexAttribPointer =
        loadGlProc<decltype(vertexAttribPointer)>("glVertexAttribPointer");
};

struct DrawResources {
    const OpenGLFunctions& gl;
    GLuint vertexShader = 0;
    GLuint fragmentShader = 0;
    GLuint program = 0;
    GLuint vertexArray = 0;
    std::array<GLuint, 2> buffers{};
    std::array<GLuint, 256> textures{};

    void clearTextures() noexcept
    {
        glDeleteTextures(static_cast<GLsizei>(textures.size()), textures.data());
        textures.fill(0);
    }

    ~DrawResources()
    {
        gl.useProgram(0);
        clearTextures();
        gl.deleteBuffers(static_cast<GLsizei>(buffers.size()), buffers.data());
        gl.deleteVertexArrays(1, &vertexArray);
        if (program) gl.deleteProgram(program);
        if (fragmentShader) gl.deleteShader(fragmentShader);
        if (vertexShader) gl.deleteShader(vertexShader);
    }
};

std::array<GLfloat, 16> worldToClip(const RenderSceneView& view, int width, int height)
{
    const auto& camera = view.camera;
    const auto angleUnit = 2.0 * std::numbers::pi / camera.deg360();
    const auto yaw = (camera.getAlpha() + camera.degHalfVisual()) * angleUnit;
    const auto forwardX = static_cast<float>(std::cos(yaw));
    const auto forwardZ = static_cast<float>(std::sin(yaw));
    const auto focalX = static_cast<float>(1.0 / std::tan(camera.degHalfVisual() * angleUnit));
    const auto focalY = focalX * width / height;
    const auto horizon = -static_cast<float>(camera.getSlope()) / height;
    const auto [x, z] = camera.getPosition();
    const auto y = view.map.getCellDy() * camera.getCenterProj();
    const auto along = static_cast<float>(forwardX * x + forwardZ * z);
    const auto across = static_cast<float>(-forwardZ * x + forwardX * z);
    constexpr float nearPlane = 0.5f;
    const auto farPlane = 2.0f * std::hypot(
        static_cast<float>(view.map.getMaxX()), static_cast<float>(view.map.getMaxY()));
    const auto depthScale = (farPlane + nearPlane) / (farPlane - nearPlane);
    const auto depthOffset = -2.0f * farPlane * nearPlane / (farPlane - nearPlane);

    // Column-major matrix. The clip W is the distance along the camera heading.
    return {{
        -forwardZ * focalX, forwardX * horizon, forwardX * depthScale, forwardX,
        0, focalY, 0, 0,
        forwardX * focalX, forwardZ * horizon, forwardZ * depthScale, forwardZ,
        -across * focalX, -static_cast<float>(y) * focalY - along * horizon, depthOffset - along * depthScale, -along,
    }};
}

void compileShader(const OpenGLFunctions& gl, GLuint& shader, GLenum type, const char* source)
{
    shader = gl.createShader(type);
    gl.shaderSource(shader, 1, &source, nullptr);
    gl.compileShader(shader);
    GLint status = GL_FALSE;
    gl.getShaderiv(shader, kCompileStatus, &status);
    if (!status) {
        std::array<char, 2048> log{};
        gl.getShaderInfoLog(shader, static_cast<GLsizei>(log.size()), nullptr, log.data());
        throw std::runtime_error(std::string("Shader compilation failed: ") + log.data());
    }
}

void linkRoomProgram(DrawResources& resources)
{
    constexpr auto vertexSource = R"(#version 330 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec2 uv;
uniform mat4 worldToClip;
out vec2 texcoord;
void main() {
    gl_Position = worldToClip * vec4(position, 1.0);
    texcoord = uv;
})";
    constexpr auto fragmentSource = R"(#version 330 core
in vec2 texcoord;
uniform sampler2D albedo;
out vec4 color;
void main() {
    color = vec4(texture(albedo, texcoord).rgb, 1.0);
})";

    const auto& gl = resources.gl;
    compileShader(gl, resources.vertexShader, kVertexShader, vertexSource);
    compileShader(gl, resources.fragmentShader, kFragmentShader, fragmentSource);
    resources.program = gl.createProgram();
    gl.attachShader(resources.program, resources.vertexShader);
    gl.attachShader(resources.program, resources.fragmentShader);
    gl.linkProgram(resources.program);
    GLint status = GL_FALSE;
    gl.getProgramiv(resources.program, kLinkStatus, &status);
    if (!status) {
        std::array<char, 2048> log{};
        gl.getProgramInfoLog(resources.program, static_cast<GLsizei>(log.size()), nullptr, log.data());
        throw std::runtime_error(std::string("Shader program link failed: ") + log.data());
    }
}

void bindWorldTexture(DrawResources& resources, const WorldMap& map, MapCell::TextureKey key)
{
    auto& name = resources.textures[key];
    if (name) {
        glBindTexture(GL_TEXTURE_2D, name);
        return;
    }
    const auto* texture = map.getTexture(key);
    if (!texture || texture->empty()) {
        throw std::runtime_error("Missing OpenGL texture key " + std::to_string(key));
    }
    glGenTextures(1, &name);
    glBindTexture(GL_TEXTURE_2D, name);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, texture->width(), texture->height(), 0,
        kBgra, GL_UNSIGNED_BYTE, texture->pixels()); // The Windows texture loader stores BGRA.
}

} // namespace

struct OpenGLRenderer::Impl {
    WglContext context;
    OpenGLFunctions gl;
    DrawResources resources{ gl };
    FrameBuffer frame;
    const WorldMap* world = nullptr;
    std::vector<WorldMeshQuad> quads;
    GLint matrixLocation = -1;

    Impl()
    {
        linkRoomProgram(resources);
        matrixLocation = gl.getUniformLocation(resources.program, "worldToClip");
        if (matrixLocation < 0) {
            throw std::runtime_error("Could not find the OpenGL projection uniform.");
        }

        gl.genVertexArrays(1, &resources.vertexArray);
        gl.bindVertexArray(resources.vertexArray);
        gl.genBuffers(static_cast<GLsizei>(resources.buffers.size()), resources.buffers.data());
        gl.bindBuffer(kArrayBuffer, resources.buffers[0]);
        gl.bindBuffer(kElementArrayBuffer, resources.buffers[1]);
        gl.enableVertexAttribArray(0);
        gl.vertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(WorldMeshVertex), nullptr);
        gl.enableVertexAttribArray(1);
        gl.vertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(WorldMeshVertex),
            reinterpret_cast<const void*>(offsetof(WorldMeshVertex, u)));

        glDisable(GL_DITHER);
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_CULL_FACE);
        glClearColor(0.06f, 0.08f, 0.1f, 1.0f);
    }

    void uploadWorld(const WorldMap& map)
    {
        auto mesh = WorldMeshBuilder{}.build(map);
        resources.clearTextures();
        gl.bindVertexArray(resources.vertexArray);
        gl.bindBuffer(kArrayBuffer, resources.buffers[0]);
        gl.bufferData(kArrayBuffer,
            mesh.vertices.size() * sizeof(WorldMeshVertex), mesh.vertices.data(), kStaticDraw);
        gl.bindBuffer(kElementArrayBuffer, resources.buffers[1]);
        gl.bufferData(kElementArrayBuffer,
            mesh.indices.size() * sizeof(std::uint32_t), mesh.indices.data(), kStaticDraw);
        quads = std::move(mesh.quads);
        world = &map;
    }

    const FrameBuffer& render(const RenderSceneView& scene, int width, int height)
    {
        if (width <= 0 || height <= 0) {
            throw std::invalid_argument("OpenGL frame dimensions must be positive.");
        }
        context.activate();
        context.resize(width, height);
        if (world != &scene.map) {
            uploadWorld(scene.map);
        }
        if (frame.width() != static_cast<std::uint32_t>(width)
            || frame.height() != static_cast<std::uint32_t>(height)) {
            frame.resize(width, height);
        }

        gl.useProgram(resources.program);
        gl.bindVertexArray(resources.vertexArray);
        const auto matrix = worldToClip(scene, width, height);
        gl.uniformMatrix4fv(matrixLocation, 1, GL_FALSE, matrix.data());
        glViewport(0, 0, width, height);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        for (const auto& quad : quads) {
            bindWorldTexture(resources, scene.map, quad.textureKey);
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(WorldMeshQuad::kIndexCount), GL_UNSIGNED_INT,
                reinterpret_cast<const void*>(quad.firstIndex * sizeof(std::uint32_t)));
        }

        glReadBuffer(GL_BACK);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(0, 0, width, height, kBgra, GL_UNSIGNED_BYTE, frame.data());
        const auto error = glGetError();
        if (error != GL_NO_ERROR) {
            throw std::runtime_error("OpenGL drawing or readback failed (error " + std::to_string(error) + ").");
        }

        // OpenGL reads bottom-up. Both Windows presenters consume top-down frames.
        auto* const pixels = frame.pixels();
        const auto stride = static_cast<std::size_t>(width);
        for (int y = 0; y < height / 2; ++y) {
            auto* const top = pixels + y * stride;
            auto* const bottom = pixels + (height - 1 - y) * stride;
            std::swap_ranges(top, top + stride, bottom);
        }
        return frame;
    }
};

OpenGLRenderer::OpenGLRenderer() : m_impl(std::make_unique<Impl>()) {}
OpenGLRenderer::~OpenGLRenderer() = default;

const FrameBuffer& OpenGLRenderer::render(const RenderSceneView& scene, int width, int height)
{
    return m_impl->render(scene, width, height);
}

void OpenGLRenderer::invalidateWorld() noexcept
{
    m_impl->world = nullptr;
}

std::string OpenGLRenderer::driverDescription() const
{
    m_impl->context.activate();
    const auto* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    const auto* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    return std::string(version ? version : "unknown version") + " on "
        + (renderer ? renderer : "unknown renderer");
}
