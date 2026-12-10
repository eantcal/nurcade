// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "OpaqueRoom.h"
#include "Player.h"
#include "RenderSceneView.h"
#include "WorldJsonLoader.h"
#include "WorldMeshBuilder.h"

#include <windows.h>
#include <gl/GL.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr int kWidth = 768;
constexpr int kHeight = 576;
constexpr GLenum kVertexShader = 0x8B31;
constexpr GLenum kFragmentShader = 0x8B30;
constexpr GLenum kCompileStatus = 0x8B81;
constexpr GLenum kLinkStatus = 0x8B82;
constexpr GLenum kArrayBuffer = 0x8892;
constexpr GLenum kElementArrayBuffer = 0x8893;
constexpr GLenum kStaticDraw = 0x88E4;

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
    WglContext() = default;
    WglContext(const WglContext&) = delete;
    WglContext& operator=(const WglContext&) = delete;

    ~WglContext()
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
        constexpr wchar_t className[] = L"NuRcadeOpenGLPreview";
        const auto instance = GetModuleHandleW(nullptr);
        WNDCLASSW windowClass{};
        windowClass.style = CS_OWNDC;
        windowClass.lpfnWndProc = DefWindowProcW;
        windowClass.hInstance = instance;
        windowClass.lpszClassName = className;
        if (!RegisterClassW(&windowClass)) {
            throw std::runtime_error("Could not register the hidden OpenGL window.");
        }
        m_window = CreateWindowExW(0, className, L"nuRCADE OpenGL preview",
            WS_POPUP, 0, 0, kWidth, kHeight, nullptr, nullptr, instance, nullptr);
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

private:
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

    ~DrawResources()
    {
        gl.useProgram(0);
        glDeleteTextures(static_cast<GLsizei>(textures.size()), textures.data());
        gl.deleteBuffers(static_cast<GLsizei>(buffers.size()), buffers.data());
        gl.deleteVertexArrays(1, &vertexArray);
        if (program) gl.deleteProgram(program);
        if (fragmentShader) gl.deleteShader(fragmentShader);
        if (vertexShader) gl.deleteShader(vertexShader);
    }
};

struct RoomMaterial {
    MapCell::TextureKey key;
    const char* name;
    Color light;
    Color dark;
    Color joint;
    int tileWidth;
    int tileHeight;
    bool staggered;
};

const std::array<RoomMaterial, 4> kMaterials{{
    { 0x01, "wall", makeColor(174, 143, 111), makeColor(153, 124, 101), makeColor(94, 73, 62), 64, 32, true },
    { 0x02, "floor", makeColor(109, 119, 113), makeColor(74, 87, 84), makeColor(39, 49, 50), 32, 32, false },
    { 0x03, "ceiling", makeColor(195, 190, 173), makeColor(174, 172, 158), makeColor(108, 108, 101), 64, 64, false },
    { 0x04, "west face", makeColor(63, 117, 119), makeColor(49, 99, 104), makeColor(28, 62, 68), 32, 64, false },
}};

void installRoomTextures(WorldMap& map)
{
    constexpr int size = 128;
    for (const auto& material : kMaterials) {
        auto texture = std::make_shared<Texture>(size, size);
        for (int y = 0; y < size; ++y) {
            const auto row = y / material.tileHeight;
            const auto offset = material.staggered && row % 2 ? material.tileWidth / 2 : 0;
            for (int x = 0; x < size; ++x) {
                const auto shifted = x + offset;
                const auto column = shifted / material.tileWidth;
                const bool joint = shifted % material.tileWidth < 2 || y % material.tileHeight < 2;
                const auto tile = (row + column) % 2 ? material.dark : material.light;
                texture->setPixel(x, y, joint ? material.joint : tile);
            }
        }
        map.applyTexture(material.key, std::move(texture));
    }
}

std::array<GLfloat, 16> worldToClip(const RenderSceneView& view)
{
    const auto& camera = view.camera;
    const auto angleUnit = 2.0 * std::numbers::pi / camera.deg360();
    const auto yaw = (camera.getAlpha() + camera.degHalfVisual()) * angleUnit;
    const auto forwardX = static_cast<float>(std::cos(yaw));
    const auto forwardZ = static_cast<float>(std::sin(yaw));
    const auto focalX = static_cast<float>(1.0 / std::tan(camera.degHalfVisual() * angleUnit));
    const auto focalY = focalX * kWidth / kHeight;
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
        -forwardZ * focalX, 0, forwardX * depthScale, forwardX,
        0, focalY, 0, 0,
        forwardX * focalX, 0, forwardZ * depthScale, forwardZ,
        -across * focalX, -static_cast<float>(y) * focalY, depthOffset - along * depthScale, -along,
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

void bindRoomTexture(DrawResources& resources, const WorldMap& map, MapCell::TextureKey key)
{
    auto& name = resources.textures[key];
    if (name) {
        glBindTexture(GL_TEXTURE_2D, name);
        return;
    }
    const auto* texture = map.getTexture(key);
    if (!texture || texture->empty()) {
        throw std::runtime_error("Missing room texture " + std::to_string(key));
    }
    glGenTextures(1, &name);
    glBindTexture(GL_TEXTURE_2D, name);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, texture->width(), texture->height(), 0,
        GL_RGBA, GL_UNSIGNED_BYTE, texture->pixels()); // nuRCADE stores RGBA bytes on Windows.
}

std::vector<std::uint8_t> drawRoom(const RenderSceneView& view, const WorldMesh& mesh)
{
    const OpenGLFunctions gl;
    DrawResources resources{ gl };
    linkRoomProgram(resources);
    gl.useProgram(resources.program);
    const auto matrix = worldToClip(view);
    const auto matrixLocation = gl.getUniformLocation(resources.program, "worldToClip");
    if (matrixLocation < 0) {
        throw std::runtime_error("Could not find the room projection uniform.");
    }
    gl.uniformMatrix4fv(matrixLocation, 1, GL_FALSE, matrix.data());

    gl.genVertexArrays(1, &resources.vertexArray);
    gl.bindVertexArray(resources.vertexArray);
    gl.genBuffers(static_cast<GLsizei>(resources.buffers.size()), resources.buffers.data());
    gl.bindBuffer(kArrayBuffer, resources.buffers[0]);
    gl.bufferData(kArrayBuffer, mesh.vertices.size() * sizeof(WorldMeshVertex), mesh.vertices.data(), kStaticDraw);
    gl.bindBuffer(kElementArrayBuffer, resources.buffers[1]);
    gl.bufferData(kElementArrayBuffer, mesh.indices.size() * sizeof(std::uint32_t), mesh.indices.data(), kStaticDraw);
    gl.enableVertexAttribArray(0);
    gl.vertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(WorldMeshVertex), nullptr);
    gl.enableVertexAttribArray(1);
    gl.vertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(WorldMeshVertex),
        reinterpret_cast<const void*>(offsetof(WorldMeshVertex, u)));

    glViewport(0, 0, kWidth, kHeight);
    glDisable(GL_DITHER);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glClearColor(0.06f, 0.08f, 0.1f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    for (const auto& quad : mesh.quads) {
        bindRoomTexture(resources, view.map, quad.textureKey);
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(WorldMeshQuad::kIndexCount), GL_UNSIGNED_INT,
            reinterpret_cast<const void*>(quad.firstIndex * sizeof(std::uint32_t)));
    }

    std::vector<std::uint8_t> pixels(kWidth * kHeight * 3);
    glReadBuffer(GL_BACK);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, kWidth, kHeight, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    const auto error = glGetError();
    if (error != GL_NO_ERROR) {
        throw std::runtime_error("OpenGL drawing or readback failed (error " + std::to_string(error) + ").");
    }
    return pixels;
}

void verifyRoom(const std::vector<std::uint8_t>& pixels)
{
    for (const auto& material : kMaterials) {
        std::size_t count = 0;
        for (std::size_t i = 0; i < pixels.size(); i += 3) {
            if (pixels[i] == colorRed(material.light)
                && pixels[i + 1] == colorGreen(material.light)
                && pixels[i + 2] == colorBlue(material.light)) {
                ++count;
            }
        }
        if (count < 32) {
            throw std::runtime_error(std::string("Expected material is missing: ") + material.name);
        }
        std::cout << material.name << ": " << count << " verified pixels\n";
    }
}

void checkCom(HRESULT status, const char* message)
{
    if (FAILED(status)) {
        throw std::runtime_error(std::string(message) + " (HRESULT " + std::to_string(status) + ").");
    }
}

void writePng(const std::filesystem::path& output, const std::vector<std::uint8_t>& pixels)
{
    using Microsoft::WRL::ComPtr;
    checkCom(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "Could not initialize COM");
    struct ComCleanup { ~ComCleanup() { CoUninitialize(); } } cleanup;

    ComPtr<IWICImagingFactory> factory;
    checkCom(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(factory.GetAddressOf())), "Could not create WIC factory");
    ComPtr<IWICStream> stream;
    checkCom(factory->CreateStream(stream.GetAddressOf()), "Could not create PNG stream");
    checkCom(stream->InitializeFromFilename(output.c_str(), GENERIC_WRITE), "Could not open PNG output");
    ComPtr<IWICBitmapEncoder> encoder;
    checkCom(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf()), "Could not create PNG encoder");
    checkCom(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "Could not initialize PNG encoder");
    ComPtr<IWICBitmapFrameEncode> frame;
    checkCom(encoder->CreateNewFrame(frame.GetAddressOf(), nullptr), "Could not create PNG frame");
    checkCom(frame->Initialize(nullptr), "Could not initialize PNG frame");
    checkCom(frame->SetSize(kWidth, kHeight), "Could not set PNG dimensions");
    auto format = GUID_WICPixelFormat24bppBGR;
    checkCom(frame->SetPixelFormat(&format), "Could not set PNG pixel format");
    if (format != GUID_WICPixelFormat24bppBGR) {
        throw std::runtime_error("WIC did not accept BGR pixels for the PNG.");
    }

    std::vector<std::uint8_t> bgr(pixels.size());
    for (int y = 0; y < kHeight; ++y) {
        for (int x = 0; x < kWidth; ++x) {
            const auto source = ((kHeight - 1 - y) * kWidth + x) * 3;
            const auto dest = (y * kWidth + x) * 3;
            bgr[dest] = pixels[source + 2];
            bgr[dest + 1] = pixels[source + 1];
            bgr[dest + 2] = pixels[source];
        }
    }
    checkCom(frame->WritePixels(kHeight, kWidth * 3, static_cast<UINT>(bgr.size()), bgr.data()), "Could not write PNG pixels");
    checkCom(frame->Commit(), "Could not commit PNG frame");
    checkCom(encoder->Commit(), "Could not commit PNG");
}

} // namespace

int wmain(int argc, wchar_t* argv[])
{
    try {
        WglContext context;
        context.create();
        std::cout << "OpenGL " << reinterpret_cast<const char*>(glGetString(GL_VERSION))
                  << " on " << reinterpret_cast<const char*>(glGetString(GL_RENDERER)) << '\n';

        WorldMap map;
        const auto loaded = WorldJsonLoader{}.loadFromString(opaqueRoom::kWorld, map);
        if (!loaded.success || !map.hasPlayerStart()) {
            throw std::runtime_error(loaded.errors.empty() ? "Could not load the room camera." : loaded.errors.front());
        }
        installRoomTextures(map);

        Player camera(0, 0, 90, kWidth, kHeight);
        const auto [column, row] = map.getPlayerCellPos();
        camera.setPos({ column * map.getCellDx(), row * map.getCellDy() });
        const auto yaw = std::lround(map.getPlayerFacingDegrees() * camera.deg360() / 360.0);
        camera.setAlpha(static_cast<int>(yaw) - camera.degHalfVisual());

        const RenderSceneView view{ camera, map };
        const auto mesh = WorldMeshBuilder{}.build(view.map);
        const auto pixels = drawRoom(view, mesh);
        verifyRoom(pixels);

        const std::filesystem::path output = argc > 1 ? argv[1] : L"nurcade-opengl-room.png";
        writePng(output, pixels);
        std::cout << "Rendered " << mesh.quads.size() << " quads to " << output.string() << '\n';
        return 0;
    }
    catch (const std::exception& error) {
        std::cerr << "nuRCADE OpenGL preview: " << error.what() << '\n';
        return 1;
    }
}
