// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "OpenGLRenderer.h"
#include "OpenGLAir.h"
#include "OpenGLDaylight.h"
#include "OpenGLSurface.h"
#include "FrameBuffer.h"
#include "Plasma.h"
#include "Player.h"
#include "RenderSceneView.h"
#include "ViewWeapon.h"
#include "WorldMap.h"
#include "WallDetail.h"
#include "WorldMeshBuilder.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <GL/gl.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace {

constexpr std::size_t kMaxPointLights = 16;

constexpr GLenum kVertexShader = 0x8B31;
constexpr GLenum kFragmentShader = 0x8B30;
constexpr GLenum kCompileStatus = 0x8B81;
constexpr GLenum kLinkStatus = 0x8B82;
constexpr GLenum kArrayBuffer = 0x8892;
constexpr GLenum kElementArrayBuffer = 0x8893;
constexpr GLenum kStaticDraw = 0x88E4;
constexpr GLenum kStreamDraw = 0x88E0;
constexpr GLenum kBgra = 0x80E1;
constexpr GLenum kFramebuffer = 0x8D40;
constexpr GLenum kRenderbuffer = 0x8D41;
constexpr GLenum kReadFramebuffer = 0x8CA8;
constexpr GLenum kDrawFramebuffer = 0x8CA9;
constexpr GLenum kMaxSamples = 0x8D57;
constexpr GLenum kTextureMaxAnisotropy = 0x84FE;
constexpr GLenum kMaxTextureMaxAnisotropy = 0x84FF;
constexpr GLenum kColorAttachment = 0x8CE0;
constexpr GLenum kDepthAttachment = 0x8D00;
constexpr GLenum kDepthComponent24 = 0x81A6;
constexpr GLenum kFramebufferComplete = 0x8CD5;
constexpr GLenum kTexture0 = 0x84C0;
constexpr GLenum kTexture1 = 0x84C1;
constexpr GLenum kTexture2 = 0x84C2;
constexpr GLenum kTexture3 = 0x84C3;
constexpr GLenum kTexture4 = 0x84C4;
constexpr GLenum kTexture5 = 0x84C5;
constexpr GLenum kTexture6 = 0x84C6;
constexpr GLenum kTexture7 = 0x84C7;
constexpr GLenum kTexture8 = 0x84C8;
constexpr GLenum kTexture9 = 0x84C9;
constexpr GLenum kTexture10 = 0x84CA;
constexpr GLenum kTexture11 = 0x84CB;
constexpr GLenum kTexture12 = 0x84CC;
constexpr GLenum kTexture2DArray = 0x8C1A;
constexpr GLenum kTextureCompareMode = 0x884C;
constexpr GLint kCompareRefToTexture = 0x884E;
constexpr GLenum kRg16f = 0x822F;
constexpr GLenum kRg16 = 0x822C;
constexpr GLenum kRgba16f = 0x881A;
constexpr GLenum kRg = 0x8227;
constexpr GLenum kClampToEdge = 0x812F;
constexpr double kInstrumentSeconds = 0.05;
constexpr double kInstrumentReach = 7.0; // In cells.
constexpr int kShadowSize = 384;
constexpr float kShadowMargin = 6.0f / kShadowSize; // Every face sees a little beyond its edges, for the soft filter.
constexpr int kSolarShadowSize = 2048;
constexpr std::size_t kMaxFloatingShadows = 6; // Of floating machines, one for each light that reaches them.
constexpr int kFloatingShadowSize = 256;

template<class Result, class... Args>
using GlProc = Result (APIENTRY*)(Args...);

struct OpenGLFunctions {
    const OpenGLSurface& surface;

    template<class Proc>
    Proc load(const char* name) const
    {
        const auto procedure = surface.procedure(name);
        if (!procedure) {
            throw std::runtime_error(std::string("OpenGL procedure is unavailable: ") + name);
        }
        return reinterpret_cast<Proc>(procedure);
    }

    GlProc<GLuint, GLenum> createShader = load<decltype(createShader)>("glCreateShader");
    GlProc<void, GLuint, GLsizei, const char* const*, const GLint*> shaderSource =
        load<decltype(shaderSource)>("glShaderSource");
    GlProc<void, GLuint> compileShader = load<decltype(compileShader)>("glCompileShader");
    GlProc<void, GLuint, GLenum, GLint*> getShaderiv = load<decltype(getShaderiv)>("glGetShaderiv");
    GlProc<void, GLuint, GLsizei, GLsizei*, char*> getShaderInfoLog =
        load<decltype(getShaderInfoLog)>("glGetShaderInfoLog");
    GlProc<void, GLuint> deleteShader = load<decltype(deleteShader)>("glDeleteShader");
    GlProc<GLuint> createProgram = load<decltype(createProgram)>("glCreateProgram");
    GlProc<void, GLuint, GLuint> attachShader = load<decltype(attachShader)>("glAttachShader");
    GlProc<void, GLuint> linkProgram = load<decltype(linkProgram)>("glLinkProgram");
    GlProc<void, GLuint, GLenum, GLint*> getProgramiv = load<decltype(getProgramiv)>("glGetProgramiv");
    GlProc<void, GLuint, GLsizei, GLsizei*, char*> getProgramInfoLog =
        load<decltype(getProgramInfoLog)>("glGetProgramInfoLog");
    GlProc<void, GLuint> deleteProgram = load<decltype(deleteProgram)>("glDeleteProgram");
    GlProc<void, GLuint> useProgram = load<decltype(useProgram)>("glUseProgram");
    GlProc<GLint, GLuint, const char*> getUniformLocation =
        load<decltype(getUniformLocation)>("glGetUniformLocation");
    GlProc<void, GLint, GLint> uniform1i = load<decltype(uniform1i)>("glUniform1i");
    GlProc<void, GLint, GLint, GLint> uniform2i = load<decltype(uniform2i)>("glUniform2i");
    GlProc<void, GLint, GLint, GLint, GLint, GLint> uniform4i = load<decltype(uniform4i)>("glUniform4i");
    GlProc<void, GLint, GLfloat> uniform1f = load<decltype(uniform1f)>("glUniform1f");
    GlProc<void, GLint, GLfloat, GLfloat> uniform2f = load<decltype(uniform2f)>("glUniform2f");
    GlProc<void, GLint, GLfloat, GLfloat, GLfloat> uniform3f = load<decltype(uniform3f)>("glUniform3f");
    GlProc<void, GLint, GLsizei, const GLfloat*> uniform2fv = load<decltype(uniform2fv)>("glUniform2fv");
    GlProc<void, GLint, GLsizei, const GLfloat*> uniform4fv = load<decltype(uniform4fv)>("glUniform4fv");
    GlProc<void, GLint, GLsizei, GLboolean, const GLfloat*> uniformMatrix4x3fv =
        load<decltype(uniformMatrix4x3fv)>("glUniformMatrix4x3fv");
    GlProc<void, GLint, GLsizei, GLboolean, const GLfloat*> uniformMatrix4fv =
        load<decltype(uniformMatrix4fv)>("glUniformMatrix4fv");
    GlProc<void, GLsizei, GLuint*> genVertexArrays = load<decltype(genVertexArrays)>("glGenVertexArrays");
    GlProc<void, GLuint> bindVertexArray = load<decltype(bindVertexArray)>("glBindVertexArray");
    GlProc<void, GLsizei, const GLuint*> deleteVertexArrays =
        load<decltype(deleteVertexArrays)>("glDeleteVertexArrays");
    GlProc<void, GLsizei, GLuint*> genBuffers = load<decltype(genBuffers)>("glGenBuffers");
    GlProc<void, GLenum, GLuint> bindBuffer = load<decltype(bindBuffer)>("glBindBuffer");
    GlProc<void, GLenum, std::ptrdiff_t, const void*, GLenum> bufferData =
        load<decltype(bufferData)>("glBufferData");
    GlProc<void, GLsizei, const GLuint*> deleteBuffers = load<decltype(deleteBuffers)>("glDeleteBuffers");
    GlProc<void, GLuint> enableVertexAttribArray =
        load<decltype(enableVertexAttribArray)>("glEnableVertexAttribArray");
    GlProc<void, GLuint, GLint, GLenum, GLboolean, GLsizei, const void*> vertexAttribPointer =
        load<decltype(vertexAttribPointer)>("glVertexAttribPointer");
    GlProc<void, GLsizei, GLuint*> genFramebuffers =
        load<decltype(genFramebuffers)>("glGenFramebuffers");
    GlProc<void, GLenum, GLuint> bindFramebuffer =
        load<decltype(bindFramebuffer)>("glBindFramebuffer");
    GlProc<void, GLenum, GLenum, GLenum, GLuint, GLint> framebufferTexture2D =
        load<decltype(framebufferTexture2D)>("glFramebufferTexture2D");
    GlProc<void, GLenum, GLenum, GLuint, GLint, GLint> framebufferTextureLayer =
        load<decltype(framebufferTextureLayer)>("glFramebufferTextureLayer");
    GlProc<void, GLenum, GLint, GLint, GLsizei, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*> texImage3D =
        load<decltype(texImage3D)>("glTexImage3D");
    GlProc<void, GLint, GLsizei, const GLint*> uniform1iv = load<decltype(uniform1iv)>("glUniform1iv");
    GlProc<GLenum, GLenum> checkFramebufferStatus =
        load<decltype(checkFramebufferStatus)>("glCheckFramebufferStatus");
    GlProc<void, GLsizei, const GLuint*> deleteFramebuffers =
        load<decltype(deleteFramebuffers)>("glDeleteFramebuffers");
    GlProc<void, GLsizei, GLuint*> genRenderbuffers =
        load<decltype(genRenderbuffers)>("glGenRenderbuffers");
    GlProc<void, GLenum, GLuint> bindRenderbuffer =
        load<decltype(bindRenderbuffer)>("glBindRenderbuffer");
    GlProc<void, GLenum, GLenum, GLsizei, GLsizei> renderbufferStorage =
        load<decltype(renderbufferStorage)>("glRenderbufferStorage");
    GlProc<void, GLenum, GLenum, GLenum, GLuint> framebufferRenderbuffer =
        load<decltype(framebufferRenderbuffer)>("glFramebufferRenderbuffer");
    GlProc<void, GLsizei, const GLuint*> deleteRenderbuffers =
        load<decltype(deleteRenderbuffers)>("glDeleteRenderbuffers");
    GlProc<void, GLenum> activeTexture = load<decltype(activeTexture)>("glActiveTexture");
    GlProc<void, GLenum> generateMipmap = load<decltype(generateMipmap)>("glGenerateMipmap");
    GlProc<void, GLenum, GLenum, GLenum, GLenum> blendFuncSeparate =
        load<decltype(blendFuncSeparate)>("glBlendFuncSeparate");
    GlProc<void, GLenum, GLsizei, GLenum, GLsizei, GLsizei> renderbufferStorageMultisample =
        load<decltype(renderbufferStorageMultisample)>("glRenderbufferStorageMultisample");
    GlProc<void, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum> blitFramebuffer =
        load<decltype(blitFramebuffer)>("glBlitFramebuffer");
    GlProc<void, GLsizei, GLuint*> genSamplers = load<decltype(genSamplers)>("glGenSamplers");
    GlProc<void, GLsizei, const GLuint*> deleteSamplers = load<decltype(deleteSamplers)>("glDeleteSamplers");
    GlProc<void, GLuint, GLenum, GLint> samplerParameteri =
        load<decltype(samplerParameteri)>("glSamplerParameteri");
    GlProc<void, GLuint, GLuint> bindSampler = load<decltype(bindSampler)>("glBindSampler");
};

struct GpuTexture {
    GLuint name = 0;
    GLuint wallDetail = 0;
    bool hasAlpha = false;
    bool hasPartialAlpha = false;
};

enum class ShadingDistance : GLint {
    Wall,
    Horizontal,
    Sprite,
};

constexpr auto kNoEmitter = std::numeric_limits<std::size_t>::max();

struct GpuPointLight {
    std::array<GLfloat, 4> positionRange;
    std::array<GLfloat, 4> colorIntensity;
    GLint shadow = -1; // Which shadow map, or none.
    GLint caster = -1; // Its place among the lamps that cast a shadow, or none.
    std::size_t emitter = kNoEmitter; // The model that holds the lamp.
    std::array<GLfloat, 4> cone{ 0.0f, -1.0f, 0.0f, -2.0f }; // Where a beam points, and the cosine at its edge. Every direction below -1.
};

// What a floating machine hides from one light. It is drawn again for every picture, because it never rests.
struct FloatingShadow {
    GLint light = -1; // Among the lights of the picture. The sun is -1.
    std::array<GLfloat, 16> toClip{};
    std::array<GLfloat, 4> shape{}; // Distance and radius of the machine, size of the light, and scale of the map.
};

struct WorldDraw {
    WorldMeshSurface surface;
    float centerX;
    float centerZ;
    ShadingDistance shadingDistance;
    std::array<float, 4> sphere{}; // Around the surface: center and radius.
};

using Billboard = std::array<WorldMeshVertex, 4>;

enum class AlphaMode : GLint {
    Opaque,
    ColorKey,
    TextureAlpha,
};

enum class OverlayMode : GLint {
    None,
    Opaque,
    TextureAlpha,
};

struct DrawMaterial {
    GLuint albedo;
    AlphaMode alphaMode;
    Color colorKey;
    GLuint overlay;
    OverlayMode overlayMode;
    ShadingDistance shadingDistance;
    std::array<GLfloat, 4> pbr{ -1.0f, 1.0f, 0.0f, 0.0f };
    GLfloat panoramaReflection = 0.0f;
    GLuint metallicRoughness = 0;
    GLuint normal = 0;
    GLuint emissive = 0;
    GLfloat emissiveStrength = 1.6f;
};

DrawMaterial makeMaterial(
    const GpuTexture& base, bool cutout, const GpuTexture* overlay, ShadingDistance shadingDistance, Color colorKey = 0)
{
    auto alphaMode = AlphaMode::Opaque;
    if (cutout) {
        alphaMode = base.hasAlpha ? AlphaMode::TextureAlpha : AlphaMode::ColorKey;
    }
    auto overlayMode = OverlayMode::None;
    if (overlay) {
        overlayMode = overlay->hasAlpha ? OverlayMode::TextureAlpha : OverlayMode::Opaque;
    }
    return { base.name, alphaMode, colorKey, overlay ? overlay->name : 0, overlayMode, shadingDistance };
}

struct BlendedDraw {
    float depth;
    DrawMaterial material;
    std::variant<WorldMeshSurface, Billboard> geometry;
};

struct ShaderProgram {
    GLuint vertex = 0;
    GLuint fragment = 0;
    GLuint name = 0;

    void release(const OpenGLFunctions& gl) const noexcept
    {
        if (name) gl.deleteProgram(name);
        if (fragment) gl.deleteShader(fragment);
        if (vertex) gl.deleteShader(vertex);
    }
};

struct DrawResources {
    const OpenGLFunctions& gl;
    ShaderProgram worldProgram;
    ShaderProgram shadowProgram;
    GLuint shadowFramebuffer = 0;
    GLuint shadowMaps = 0; // Six layers for each lamp.
    ShaderProgram solarShadowProgram;
    GLuint solarShadowFramebuffer = 0;
    GLuint solarShadowDepth = 0;
    ShaderProgram floatingShadowProgram;
    GLuint floatingShadowFramebuffer = 0;
    GLuint floatingShadowMaps = 0;
    ShaderProgram compositeProgram;
    GLuint worldFramebuffer = 0;
    GLuint worldColor = 0;
    GLuint worldDepth = 0;
    ShaderProgram occlusionProgram;
    GLuint occlusionFramebuffer = 0;
    GLuint occlusion = 0; // Half the size of the frame: open share and distance.
    ShaderProgram particleProgram;
    GLuint particleFramebuffer = 0; // Only worldColor, so that the particles can read the depth.
    GLuint particleVertexArray = 0;
    GLuint particleBuffer = 0;
    ShaderProgram airProgram;
    GLuint airFramebuffer = 0;
    GLuint airLight = 0; // Half the size of the frame: light and distance.
    GLuint noise = 0;
    // The finished frame. A hidden window owns no pixels that could be read back reliably.
    GLuint frameFramebuffer = 0;
    GLuint frameColor = 0;
    int targetWidth = 0;
    int targetHeight = 0;
    // The world is drawn here first when antialiasing, then resolved into worldColor.
    GLuint multisampleFramebuffer = 0;
    std::array<GLuint, 2> multisampleBuffers{}; // Color and depth.
    int targetSamples = 0;
    GLuint surfaceSampler = 0;
    GLuint vertexArray = 0;
    std::array<GLuint, 2> buffers{};
    GLuint spriteVertexArray = 0;
    GLuint spriteBuffer = 0;
    GLuint riggedVertexArray = 0;
    std::array<GLuint, 2> riggedBuffers{};
    GLuint hologramTexture = 0;
    GLuint weaponTexture = 0;
    std::shared_ptr<const Texture> weaponFrame;
    std::unordered_map<MapCell::TextureResourceKey, GpuTexture> textures;

    void clearTextures() noexcept
    {
        for (const auto& entry : textures) {
            glDeleteTextures(1, &entry.second.name);
            glDeleteTextures(1, &entry.second.wallDetail);
        }
        textures.clear();
    }

    void bindWorldTarget(int width, int height, int samples)
    {
        const bool resized = width != targetWidth || height != targetHeight;
        if (samples > 1 && (resized || samples != targetSamples)) {
            const std::array<GLenum, 2> formats{ GL_RGBA8, kDepthComponent24 };
            for (std::size_t index = 0; index < formats.size(); ++index) {
                gl.bindRenderbuffer(kRenderbuffer, multisampleBuffers[index]);
                gl.renderbufferStorageMultisample(kRenderbuffer, samples, formats[index], width, height);
            }
            gl.bindFramebuffer(kFramebuffer, multisampleFramebuffer);
            if (gl.checkFramebufferStatus(kFramebuffer) != kFramebufferComplete) {
                throw std::runtime_error("Could not allocate the OpenGL antialiasing framebuffer.");
            }
        }
        targetSamples = samples;
        if (!resized) {
            gl.bindFramebuffer(kFramebuffer, samples > 1 ? multisampleFramebuffer : worldFramebuffer);
            return;
        }
        gl.bindFramebuffer(kFramebuffer, worldFramebuffer);
        glBindTexture(GL_TEXTURE_2D, worldColor);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glBindTexture(GL_TEXTURE_2D, worldDepth);
        glTexImage2D(GL_TEXTURE_2D, 0, kDepthComponent24, width, height, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        if (gl.checkFramebufferStatus(kFramebuffer) != kFramebufferComplete) {
            throw std::runtime_error("Could not allocate the OpenGL world framebuffer.");
        }
        gl.bindFramebuffer(kFramebuffer, occlusionFramebuffer);
        glBindTexture(GL_TEXTURE_2D, occlusion);
        glTexImage2D(GL_TEXTURE_2D, 0, kRg16f, (width + 1) / 2, (height + 1) / 2, 0, kRg, GL_FLOAT, nullptr);
        if (gl.checkFramebufferStatus(kFramebuffer) != kFramebufferComplete) {
            throw std::runtime_error("Could not allocate the OpenGL occlusion framebuffer.");
        }
        gl.bindFramebuffer(kFramebuffer, airFramebuffer);
        glBindTexture(GL_TEXTURE_2D, airLight);
        glTexImage2D(GL_TEXTURE_2D, 0, kRgba16f, (width + 1) / 2, (height + 1) / 2, 0, GL_RGBA, GL_FLOAT, nullptr);
        if (gl.checkFramebufferStatus(kFramebuffer) != kFramebufferComplete) {
            throw std::runtime_error("Could not allocate the OpenGL framebuffer of the air.");
        }
        gl.bindFramebuffer(kFramebuffer, frameFramebuffer);
        gl.bindRenderbuffer(kRenderbuffer, frameColor);
        gl.renderbufferStorage(kRenderbuffer, GL_RGBA8, width, height);
        if (gl.checkFramebufferStatus(kFramebuffer) != kFramebufferComplete) {
            throw std::runtime_error("Could not allocate the OpenGL frame.");
        }
        targetWidth = width;
        targetHeight = height;
        gl.bindFramebuffer(kFramebuffer, samples > 1 ? multisampleFramebuffer : worldFramebuffer);
    }

    void resolveWorldTarget(bool depth) const
    {
        if (targetSamples > 1) {
            gl.bindFramebuffer(kReadFramebuffer, multisampleFramebuffer);
            gl.bindFramebuffer(kDrawFramebuffer, worldFramebuffer);
            gl.blitFramebuffer(0, 0, targetWidth, targetHeight, 0, 0, targetWidth, targetHeight,
                GL_COLOR_BUFFER_BIT | (depth ? GL_DEPTH_BUFFER_BIT : 0), GL_NEAREST);
        }
    }

    void bindWeaponTexture(const std::shared_ptr<const Texture>& texture)
    {
        if (!weaponTexture) {
            glGenTextures(1, &weaponTexture);
            glBindTexture(GL_TEXTURE_2D, weaponTexture);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        }
        else {
            glBindTexture(GL_TEXTURE_2D, weaponTexture);
        }
        if (weaponFrame == texture) {
            return;
        }

        if (weaponFrame && weaponFrame->width() == texture->width() && weaponFrame->height() == texture->height()) {
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, texture->width(), texture->height(),
                kBgra, GL_UNSIGNED_BYTE, texture->pixels());
        }
        else {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, texture->width(), texture->height(), 0,
                kBgra, GL_UNSIGNED_BYTE, texture->pixels());
        }
        weaponFrame = texture;
    }

    ~DrawResources()
    {
        gl.useProgram(0);
        clearTextures();
        glDeleteTextures(1, &weaponTexture);
        glDeleteTextures(1, &hologramTexture);
        gl.deleteFramebuffers(1, &frameFramebuffer);
        gl.deleteRenderbuffers(1, &frameColor);
        gl.deleteFramebuffers(1, &worldFramebuffer);
        gl.deleteFramebuffers(1, &multisampleFramebuffer);
        gl.deleteRenderbuffers(static_cast<GLsizei>(multisampleBuffers.size()), multisampleBuffers.data());
        gl.deleteSamplers(1, &surfaceSampler);
        glDeleteTextures(1, &worldDepth);
        gl.deleteFramebuffers(1, &occlusionFramebuffer);
        glDeleteTextures(1, &occlusion);
        occlusionProgram.release(gl);
        particleProgram.release(gl);
        airProgram.release(gl);
        gl.deleteFramebuffers(1, &particleFramebuffer);
        gl.deleteFramebuffers(1, &airFramebuffer);
        gl.deleteVertexArrays(1, &particleVertexArray);
        gl.deleteBuffers(1, &particleBuffer);
        glDeleteTextures(1, &airLight);
        glDeleteTextures(1, &noise);
        glDeleteTextures(1, &worldColor);
        gl.deleteBuffers(static_cast<GLsizei>(buffers.size()), buffers.data());
        gl.deleteVertexArrays(1, &vertexArray);
        gl.deleteBuffers(1, &spriteBuffer);
        gl.deleteVertexArrays(1, &spriteVertexArray);
        gl.deleteBuffers(static_cast<GLsizei>(riggedBuffers.size()), riggedBuffers.data());
        gl.deleteVertexArrays(1, &riggedVertexArray);
        compositeProgram.release(gl);
        worldProgram.release(gl);
        shadowProgram.release(gl);
        gl.deleteFramebuffers(1, &shadowFramebuffer);
        glDeleteTextures(1, &shadowMaps);
        solarShadowProgram.release(gl);
        gl.deleteFramebuffers(1, &solarShadowFramebuffer);
        glDeleteTextures(1, &solarShadowDepth);
        floatingShadowProgram.release(gl);
        gl.deleteFramebuffers(1, &floatingShadowFramebuffer);
        glDeleteTextures(1, &floatingShadowMaps);
    }
};

std::pair<float, float> cameraHeading(const Player& camera)
{
    const auto unit = 2.0 * std::numbers::pi / camera.deg360();
    const auto yaw = (camera.getAlpha() + camera.degHalfVisual()) * unit;
    return { static_cast<float>(std::cos(yaw)), static_cast<float>(std::sin(yaw)) };
}

struct CameraProjection {
    float focalX;
    float focalY;
    float horizon;
    float firstRayAngle;
    float rayAngleStep;
    float roll; // Radians.
    float aspect; // Width over height.
    float climb; // Of the middle of the picture, for each unit ahead.
    float pitchCosine = 1.0f; // Of the turned camera. The horizon stays in the middle then.
    float pitchSine = 0.0f;
};

CameraProjection cameraProjection(const RenderSceneView& view, double wallProjectionScale,
    int width, int height, OpenGLProjection projection)
{
    const auto& camera = view.camera;
    const auto angleUnit = 2.0 * std::numbers::pi / camera.deg360();
    const auto halfVisual = camera.degHalfVisual();
    const auto projectionWidth = camera.getXProjRes();
    const auto projectionHeight = camera.getYProjRes();
    const auto outerRay = std::max(halfVisual, projectionWidth - halfVisual);
    const auto horizonRow = (projectionHeight + camera.getSlope()) / 2;
    const auto zoom = view.viewWeapon ? view.viewWeapon->zoom() : 1.0;
    const auto focalX = zoom / std::tan(outerRay * angleUnit);
    // At a fixed viewport height each world unit retains its horizontal pixel size.
    const auto scaleX = projection == OpenGLProjection::Panoramic ? static_cast<double>(height) / width : 1.0;
    CameraProjection result{
        static_cast<float>(focalX * scaleX),
        static_cast<float>(2.0 * zoom * wallProjectionScale / view.map.getCellDy() / projectionHeight),
        static_cast<float>(zoom) * (1.0f - 2.0f * horizonRow / projectionHeight),
        static_cast<float>(-halfVisual * angleUnit / zoom),
        static_cast<float>(angleUnit * projectionWidth / width / zoom),
        projection == OpenGLProjection::Panoramic ? static_cast<float>(view.cameraRoll) : 0.0f,
        static_cast<float>(width) / static_cast<float>(height),
        0.0f,
    };
    result.climb = -result.horizon / result.focalY;
    if (projection == OpenGLProjection::Panoramic) {
        // A shifted picture stretches the more it moves. Turning the camera does not.
        result.pitchCosine = 1.0f / std::hypot(1.0f, result.climb);
        result.pitchSine = result.climb * result.pitchCosine;
        result.horizon = 0.0f;
    }
    return result;
}

constexpr float kNearPlane = 2.0f; // About a centimetre. Closer would cost depth precision far away.

float farPlaneOf(const WorldMap& map, float backdropReach)
{
    return 2.0f * std::hypot(static_cast<float>(map.getMaxX()), static_cast<float>(map.getMaxY())) + backdropReach;
}

std::array<GLfloat, 16> worldToClip(
    const RenderSceneView& view, std::pair<float, float> heading, const CameraProjection& projection,
    float backdropReach)
{
    const auto& camera = view.camera;
    const auto [forwardX, forwardZ] = heading;
    const auto focalX = projection.focalX;
    const auto focalY = projection.focalY;
    const auto horizon = projection.horizon;
    const auto [x, z] = camera.getPosition();
    const auto y = view.map.getCellDy() * camera.getCenterProj() + view.map.groundHeightAt(x, z);
    const auto level = static_cast<float>(forwardX * x + forwardZ * z);
    const auto c = projection.pitchCosine;
    const auto s = projection.pitchSine;
    const auto along = c * level + s * static_cast<float>(y);
    const auto above = c * static_cast<float>(y) - s * level;
    const auto across = static_cast<float>(-forwardZ * x + forwardX * z);
    constexpr auto nearPlane = kNearPlane;
    const auto farPlane = farPlaneOf(view.map, backdropReach);
    const auto depthScale = (farPlane + nearPlane) / (farPlane - nearPlane);
    const auto depthOffset = -2.0f * farPlane * nearPlane / (farPlane - nearPlane);

    // Column-major matrix. The clip W is the distance along the view.
    std::array<GLfloat, 16> result{{
        -forwardZ * focalX, forwardX * (c * horizon - s * focalY), forwardX * c * depthScale, forwardX * c,
        0, c * focalY + s * horizon, s * depthScale, s,
        forwardX * focalX, forwardZ * (c * horizon - s * focalY), forwardZ * c * depthScale, forwardZ * c,
        -across * focalX, -above * focalY - along * horizon, depthOffset - along * depthScale, -along,
    }};
    if (projection.roll != 0.0f) {
        // The picture turns around its middle.
        const auto c = std::cos(projection.roll);
        const auto s = std::sin(projection.roll);
        for (std::size_t column = 0; column < result.size(); column += 4) {
            const auto right = result[column] * projection.aspect;
            const auto up = result[column + 1];
            result[column] = (c * right - s * up) / projection.aspect;
            result[column + 1] = s * right + c * up;
        }
    }
    return result;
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

void linkProgram(const OpenGLFunctions& gl, ShaderProgram& program, const char* vertexSource, const char* fragmentSource)
{
    compileShader(gl, program.vertex, kVertexShader, vertexSource);
    compileShader(gl, program.fragment, kFragmentShader, fragmentSource);
    program.name = gl.createProgram();
    gl.attachShader(program.name, program.vertex);
    gl.attachShader(program.name, program.fragment);
    gl.linkProgram(program.name);
    GLint status = GL_FALSE;
    gl.getProgramiv(program.name, kLinkStatus, &status);
    if (!status) {
        std::array<char, 2048> log{};
        gl.getProgramInfoLog(program.name, static_cast<GLsizei>(log.size()), nullptr, log.data());
        throw std::runtime_error(std::string("Shader program link failed: ") + log.data());
    }
}

void linkWorldProgram(DrawResources& resources)
{
    const auto vertexSource = "#version 330 core\n#define MAX_BONES " + std::to_string(SpriteModelRig::kMaxBones) + R"(
layout(location = 0) in vec3 position;
layout(location = 1) in vec2 uv;
layout(location = 2) in float light;
layout(location = 3) in vec3 normal;
layout(location = 4) in vec4 boneIndices;
layout(location = 5) in vec4 boneWeights;
layout(location = 6) in float boneOcclusion;
uniform bool rigged;
uniform mat4x3 bones[MAX_BONES];
uniform mat4 worldToClip;
uniform vec2 cameraXZ;
uniform mat4 modelTransform;
out vec2 texcoord;
out vec2 cameraOffset;
out float surfaceLight;
out vec3 worldPosition;
out vec3 smoothNormal;
out vec3 restPosition;
out float occlusion;
void main() {
    vec3 local = position;
    restPosition = position;
    occlusion = 1.0;
    surfaceLight = light;
    smoothNormal = vec3(0.0);
    if (rigged) {
        mat4x3 bone = bones[int(boneIndices.x)] * boneWeights.x + bones[int(boneIndices.y)] * boneWeights.y
            + bones[int(boneIndices.z)] * boneWeights.z + bones[int(boneIndices.w)] * boneWeights.w;
        local = bone * vec4(position, 1.0);
        vec3 turned = mat3(modelTransform) * (mat3(bone) * normal);
        smoothNormal = turned * inversesqrt(max(dot(turned, turned), 1.0e-12));
        surfaceLight = 1.0; // The fragment shader lights bodies per pixel.
        occlusion = boneOcclusion;
    } else if (dot(normal, normal) > 0.25) {
        smoothNormal = mat3(modelTransform) * normal;
    }
    worldPosition = (modelTransform * vec4(local, 1.0)).xyz;
    gl_Position = worldToClip * vec4(worldPosition, 1.0);
    texcoord = uv;
    cameraOffset = worldPosition.xz - cameraXZ;
})";
    const auto fragmentSource = "#version 330 core\n#define MAX_POINT_LIGHTS " + std::to_string(kMaxPointLights) +
        "\n#define MAX_FLOATING_SHADOWS " + std::to_string(kMaxFloatingShadows) +
        R"(
in vec2 texcoord;
in vec2 cameraOffset;
in float surfaceLight;
in vec3 worldPosition;
in vec3 smoothNormal;
in vec3 restPosition;
in float occlusion;
uniform bool rigged;
uniform float injury; // Share of the health lost by a rigged body. Negative for a machine.
uniform vec3 plasmaGlow;
uniform vec3 plasma; // One for a shot, two for a burst and three for a burn, then its age and a seed. Four for flames, then the time.
// Five for falling water and six for the foam where it lands, then the time. Seven for a missile, a quarter more when it comes head on.
uniform float liquid; // The time plus one. Zero for surfaces that do not flow.
uniform vec4 flowNorth; // The current at the two corners to the north, then at those to the south.
uniform vec4 flowSouth;
uniform int darkAreaCount;
uniform vec4 darkAreas[8]; // West, north, east and south.
uniform vec4 darkAreaLight[8]; // Only x.
uniform vec4 haze; // Its color and the share of the picture that it covers. Zero without haze.
uniform vec2 hazeReach; // Where it begins and where it is thick.
uniform float contactShadow; // Opacity of a soft shadow on the floor. Zero for everything else.
uniform float emissive;
uniform sampler2D emissiveMap;
uniform sampler2D albedo;
uniform sampler2D overlayTexture;
uniform sampler2D metallicRoughnessMap;
uniform sampler2D normalMap;
uniform sampler2D reflectionPanorama;
uniform float panoramaReflection;
uniform vec4 modelMaterial;
uniform float cameraHeight;
uniform vec3 facing; // East and south. The last one is zero while the camera is level.
uniform int alphaMode;
uniform int overlayMode;
uniform bool translucentPass;
uniform float hologram; // Opacity of a picture made of light. Zero for everything else.
uniform vec3 colorKey;
uniform int shadingDistance;
uniform float brightness;
uniform float inverseDepthShading;
uniform float projectionScale;
uniform float minWallDistance;
uniform int pointLightCount;
uniform int pointLightShadow[MAX_POINT_LIGHTS]; // Which shadow map, or -1.
uniform sampler2DArrayShadow pointShadowMaps;
uniform float bounce; // Share of the light of a lamp that comes back from the room.
uniform float pointShadowScale; // The faces see a little beyond their edges.
uniform vec4 pointLightPositionRange[MAX_POINT_LIGHTS];
uniform vec4 pointLightColorIntensity[MAX_POINT_LIGHTS];
uniform vec4 pointLightCone[MAX_POINT_LIGHTS]; // Where it points and the cosine at its edge. Below -1 it lights everything.
uniform float flashlight; // Zero when it is off.
uniform vec4 flashlightPositionRange;
uniform vec3 flashlightDirection;
uniform sampler2DShadow solarShadowDepth;
uniform int floatingShadowCount;
uniform int floatingShadowLight[MAX_FLOATING_SHADOWS]; // The sun is -1.
uniform mat4 floatingShadowToClip[MAX_FLOATING_SHADOWS];
uniform vec4 floatingShadowShape[MAX_FLOATING_SHADOWS]; // Distance and radius of the machine, size of the light, scale.
uniform sampler2DArrayShadow floatingShadowMaps;
uniform mat4 solarToClip;
out vec4 color;
)" + solar::panoramaShader + R"(

const float pi = 3.14159265359;

vec3 pbrResponse(vec3 base, vec3 normal, vec3 light, vec3 view, float metallic, float roughness, float nDotL) {
    vec3 halfVector = normalize(light + view);
    float nDotV = max(0.001, dot(normal, view));
    float nDotH = max(0.0, dot(normal, halfVector));
    float vDotH = max(0.0, dot(view, halfVector));
    float a = roughness * roughness;
    float a2 = a * a;
    float d = nDotH * nDotH * (a2 - 1.0) + 1.0;
    float distribution = a2 / (pi * max(d * d, 1.0e-7));
    float k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
    float visibility = 1.0 / (4.0 * (nDotV * (1.0 - k) + k) * (nDotL * (1.0 - k) + k));
    vec3 f0 = mix(vec3(0.04), base, metallic);
    vec3 fresnel = f0 + (1.0 - f0) * pow(1.0 - vDotH, 5.0);
    return (1.0 - metallic) * (1.0 - fresnel) * base / pi + fresnel * distribution * visibility;
}

vec3 reflectedPanorama(vec3 reflection, float roughness) {
    vec2 uv = vec2(atan(reflection.z, reflection.x) / (2.0 * pi),
        0.5 - asin(clamp(reflection.y, -1.0, 1.0)) / pi);
    // The existing panoramic sky is LDR. A wider sample softens the reflection on rough finishes.
    vec2 spread = roughness * roughness * vec2(0.13, 0.09);
    vec3 srgb = 0.4 * sampleEnvironment(reflectionPanorama, uv, false)
        + 0.15 * (sampleEnvironment(reflectionPanorama, uv + vec2(spread.x, spread.y), false)
        + sampleEnvironment(reflectionPanorama, uv + vec2(-spread.x, spread.y), false)
        + sampleEnvironment(reflectionPanorama, uv + vec2(spread.x, -spread.y), false)
        + sampleEnvironment(reflectionPanorama, uv - spread, false));
    return pow(srgb, vec3(2.2));
}

float solarVisibility(float incidence, vec3 worldDx, vec3 worldDy) {
    vec3 projected = (solarToClip * vec4(worldPosition, 1.0)).xyz * 0.5 + 0.5;
    if (any(lessThan(projected, vec3(0.0))) || any(greaterThan(projected, vec3(1.0)))) return 1.0;
    vec2 texel = 1.0 / vec2(textureSize(solarShadowDepth, 0));
    float bias = max(0.00055, 0.0010 * (1.0 - incidence));
    // Offset each comparison along the receiver plane so filtering does not shadow a sloped surface by itself.
    vec3 dx = (solarToClip * vec4(worldDx, 0.0)).xyz;
    vec3 dy = (solarToClip * vec4(worldDy, 0.0)).xyz;
    float det = dx.x * dy.y - dx.y * dy.x;
    vec2 depthSlope = abs(det) > 1.0e-12
        ? clamp(vec2(dy.y * dx.z - dx.y * dy.z, dx.x * dy.z - dy.x * dx.z) / det, -6.0, 6.0)
        : vec2(0.0);
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec2 offset = vec2(x, y) * 1.25 * texel;
            lit += texture(solarShadowDepth, vec3(projected.xy + offset, projected.z + dot(depthSlope, offset) - bias));
        }
    }
    return lit / 9.0;
}

// The share of a lamp that a point sees. The edge of the shadow is soft.
float lampVisibility(int map, vec3 fromLamp, vec3 normal, float range) {
    float texel = 2.0 / (pointShadowScale * float(textureSize(pointShadowMaps, 0).x)); // At distance one.
    float away = length(fromLamp);
    // Step off the surface, by more where the light only grazes it.
    float incidence = clamp(-dot(normal, fromLamp) / away, 0.0, 1.0);
    vec3 d = fromLamp + normal * away * texel * (1.0 + 3.0 * (1.0 - incidence));
    vec3 size = abs(d);
    int face;
    vec3 projected; // Right, up and forward.
    if (size.x >= size.y && size.x >= size.z) {
        face = d.x > 0.0 ? 0 : 1;
        projected = vec3(d.x > 0.0 ? -d.z : d.z, -d.y, size.x);
    } else if (size.y >= size.z) {
        face = d.y > 0.0 ? 2 : 3;
        projected = vec3(d.x, d.y > 0.0 ? d.z : -d.z, size.y);
    } else {
        face = d.z > 0.0 ? 4 : 5;
        projected = vec3(d.z > 0.0 ? d.x : -d.x, -d.y, size.z);
    }
    vec2 uv = projected.xy / projected.z * pointShadowScale * 0.5 + 0.5;
    float depth = (length(d) - max(0.75, away * texel * 1.5)) / range;
    float layer = float(map * 6 + face);
    vec2 reach = vec2(1.9 / float(textureSize(pointShadowMaps, 0).x));
    float corners = 0.0;
    for (int i = 0; i < 4; ++i) {
        vec2 side = vec2(float(i & 1) * 2.0 - 1.0, float(i >> 1) * 2.0 - 1.0);
        corners += texture(pointShadowMaps, vec4(uv + side * reach, layer, depth));
    }
    if (corners < 0.001 || corners > 3.999) return corners * 0.25;
    float middle = 0.0;
    for (int i = 0; i < 4; ++i) {
        float side = float(i & 1) * 2.0 - 1.0;
        vec2 offset = i < 2 ? vec2(side, 0.0) : vec2(0.0, side);
        middle += texture(pointShadowMaps, vec4(uv + offset * reach, layer, depth));
    }
    return (corners + 2.0 * middle + 4.0 * texture(pointShadowMaps, vec4(uv, layer, depth))) / 16.0;
}

// The share of a light that floating machines let through. The farther they are from the surface, the softer their shadow.
float floatingVisibility(int light) {
    float visible = 1.0;
    for (int i = 0; i < floatingShadowCount; ++i) {
        if (floatingShadowLight[i] != light) continue;
        vec4 clip = floatingShadowToClip[i] * vec4(worldPosition, 1.0);
        if (clip.w <= 0.0) continue;
        vec3 at = clip.xyz / clip.w;
        vec4 shape = floatingShadowShape[i];
        if (max(abs(at.x), abs(at.y)) >= 1.0 || at.z < -1.0) continue;
        float beyond = max(0.0, light < 0 ? at.z * shape.y : clip.w - shape.x);
        float soft = shape.z * beyond * shape.w * (light < 0 ? 1.0 : 1.0 / (clip.w * shape.x));
        soft = clamp(soft, 1.5 / float(textureSize(floatingShadowMaps, 0).x), 0.16);
        vec2 uv = at.xy * 0.5 + 0.5;
        float depth = min(at.z * 0.5 + 0.5 - 0.01, 1.0);
        float lit = 0.0;
        for (int tap = 0; tap < 16; ++tap) {
            float turn = float(tap) * 2.39996;
            vec2 offset = vec2(cos(turn), sin(turn)) * sqrt((float(tap) + 0.5) / 16.0) * soft;
            lit += texture(floatingShadowMaps, vec4(uv + offset, float(i), depth));
        }
        vec2 inside = smoothstep(vec2(1.0), vec2(0.92), abs(at.xy));
        visible *= mix(1.0, lit / 16.0, inside.x * inside.y);
    }
    return visible;
}

vec2 surfaceUv; // Scanned surfaces can repeat inside a cell.
vec2 laterUv; // Of the second image of moving water, half a period later.
float laterShare = 0.0;

// Moves the image of water along the current. Two images take turns, so that neither is ever stretched far.
void moveWater(float time) {
    vec2 flow = mix(mix(flowNorth.xy, flowNorth.zw, texcoord.x), mix(flowSouth.xy, flowSouth.zw, texcoord.x), texcoord.y);
    const float period = 1.6;
    float first = fract(time / period), second = fract(time / period + 0.5);
    surfaceUv = texcoord - flow * (first - 0.5) * period;
    laterUv = texcoord - flow * (second - 0.5) * period + 0.37;
    laterShare = abs(1.0 - 2.0 * first);
}

vec4 surfaceTexture(sampler2D map) {
    vec4 value = texture(map, surfaceUv);
    return liquid > 0.0 ? mix(value, texture(map, laterUv), laterShare) : value;
}

float roomBrightness() {
    float light = brightness;
    for (int i = 0; i < darkAreaCount; ++i) {
        vec4 area = darkAreas[i];
        if (worldPosition.x > area.x && worldPosition.z > area.y && worldPosition.x < area.z && worldPosition.z < area.w) {
            light *= darkAreaLight[i].x;
        }
    }
    return light;
}

// Set by materialLight for the ambient light of rigged bodies.
vec3 bodyNormal;
vec3 bodyView;
vec2 bodyFinish; // Metallic and roughness.

float valueNoise(vec3 p) {
    vec3 cell = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float value = 0.0;
    for (int i = 0; i < 8; ++i) {
        vec3 corner = vec3(i & 1, (i >> 1) & 1, i >> 2);
        vec3 weight = mix(1.0 - f, f, corner);
        vec3 seed = fract((cell + corner) * vec3(0.1031, 0.1030, 0.0973));
        seed += dot(seed, seed.yxz + 33.33);
        value += weight.x * weight.y * weight.z * fract((seed.x + seed.y) * seed.z);
    }
    return value;
}

// Wounds spread over the body as it loses health: blood on the living, soot on machines.
float woundAt(vec3 p) {
    if (injury == 0.0) return 0.0;
    float field = 0.62 * valueNoise(p * 9.0) + 0.27 * valueNoise(p * 23.0 + 7.0) + 0.11 * valueNoise(p * 61.0);
    float edge = 0.80 - 0.25 * abs(injury);
    return smoothstep(edge, edge + 0.045, field);
}

// Light that reaches a body from the room: bright above, dim below, with a soft reflection.
vec3 bodyAmbient(vec3 base, vec3 light) {
    float open = occlusion;
    float up = 0.5 + 0.5 * bodyNormal.y;
    vec3 diffuse = light * mix(vec3(0.34, 0.33, 0.32), vec3(1.0), up * up * (3.0 - 2.0 * up)) * open;
    float nDotV = clamp(dot(bodyNormal, bodyView), 0.0, 1.0);
    vec3 mirrored = reflect(-bodyView, bodyNormal);
    float sharpness = 1.0 - bodyFinish.y;
    float room = mix(0.45, mix(0.12, 1.15, smoothstep(-0.25, 0.75, mirrored.y)), 0.4 + 0.6 * sharpness);
    // Analytic fit of the environment response for GGX (Karis, 2014).
    vec4 r = bodyFinish.y * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
    float a = min(r.x * r.x, exp2(-9.28 * nDotV)) * r.x + r.y;
    vec2 ab = vec2(-1.04, 1.04) * a + r.zw;
    vec3 specular = (mix(vec3(0.04), base, bodyFinish.x) * ab.x + ab.y) * room * light * open * open;
    // Metal keeps part of its diffuse gain, or it would go dark without a real environment.
    return base * (1.0 - 0.45 * bodyFinish.x) * diffuse + specular;
}

)" /* Visual Studio 2022 limits each literal to 16380 bytes. */ R"(
// modelMaterial.w selects no normals (0), glTF normals (1), packed wall detail (2) or scanned OpenGL normals (3).
// For scanned surfaces z also holds the number of repeats per cell.
vec3 materialLight(vec3 base, out float cavity) {
    cavity = 1.0;
    if (!rigged && modelMaterial.w < 1.5 && pointLightCount == 0 && flashlight <= 0.0
        && panoramaReflection <= 0.0 && !solarActive) {
        return vec3(0.0);
    }

    // Visible triangles give a surface normal from their world-space screen derivatives.
    // Evaluate this before the texture alpha test so neighboring fragments are available.
    vec3 dx = dFdx(worldPosition);
    vec3 dy = dFdy(worldPosition);
    vec3 surface = cross(dx, dy);
    vec3 normal = surface * inversesqrt(max(dot(surface, surface), 1.0e-12));
    // Static models keep the flat normal where the authored one points away from the viewer.
    if (dot(smoothNormal, smoothNormal) > 0.25 && (rigged || dot(smoothNormal, normal) > 0.0)) {
        normal = normalize(smoothNormal);
    }
    vec3 flatNormal = normal;
    bool pbr = modelMaterial.x >= 0.0;
    vec2 parameters = modelMaterial.xy;
    float reflectionOcclusion = 1.0;
    vec3 view = vec3(0.0);
    if (pbr) {
        view = normalize(vec3(-cameraOffset.x, cameraHeight - worldPosition.y, -cameraOffset.y));
        if (modelMaterial.z > 0.0) {
            vec3 packedProperties = surfaceTexture(metallicRoughnessMap).rgb;
            parameters *= packedProperties.bg;
            reflectionOcclusion = packedProperties.r;
            if (modelMaterial.w > 2.5) cavity = packedProperties.r;
        }
        parameters.y = clamp(parameters.y, 0.07, 1.0);
        if (modelMaterial.w > 0.0) {
            vec2 uvDx = dFdx(surfaceUv);
            vec2 uvDy = dFdy(surfaceUv);
            float det = uvDx.x * uvDy.y - uvDx.y * uvDy.x;
            if (abs(det) > 1.0e-9) {
                vec3 tangent = normalize((dx * uvDy.y - dy * uvDx.y) * sign(det));
                vec3 bitangent = cross(normal, tangent) * sign(det);
                vec4 detail = textureGrad(normalMap, surfaceUv, uvDx, uvDy);
                vec3 mapped = detail.rgb * 2.0 - 1.0;
                if (liquid > 0.0) {
                    // Small waves run over the large ones.
                    vec2 shiver = vec2(0.031, -0.043) * liquid;
                    mapped = mix(mapped, textureGrad(normalMap, laterUv, uvDx, uvDy).rgb * 2.0 - 1.0, laterShare) * vec3(1.5, 1.5, 1.0)
                        + (textureGrad(normalMap, surfaceUv * 2.7 + shiver, uvDx * 2.7, uvDy * 2.7).rgb * 2.0 - 1.0)
                        + (textureGrad(normalMap, laterUv * 2.7 - shiver, uvDx * 2.7, uvDy * 2.7).rgb * 2.0 - 1.0) * vec3(0.6, 0.6, 1.0);
                }
                if (modelMaterial.w > 2.5) {
                    // Architectural UVs increase downward. OpenGL normal maps use +Y up.
                    mapped.y = -mapped.y;
                } else if (modelMaterial.w > 1.5) {
                    mapped.z = sqrt(max(0.0, 1.0 - dot(mapped.xy, mapped.xy)));
                    cavity = detail.b;
                    parameters.y = max(detail.a, 0.07);
                }
                vec3 geometric = normal;
                normal = normalize(mat3(tangent, bitangent, normal) * mapped);
                if (modelMaterial.w > 1.5) {
                    // Ambient light arrives mostly from above, so relief shows away from lamps too.
                    cavity *= clamp(1.0 + 0.9 * dot(normal - geometric, vec3(0.33, 0.84, 0.43)), 0.35, 1.6);
                }
            }
        }
    }
    if (rigged) {
        float wound = woundAt(restPosition);
        parameters.y = mix(parameters.y, injury < 0.0 ? 0.85 : 0.24, wound); // Blood is wet, soot is dull.
        parameters.x *= 1.0 - wound;
        bodyNormal = normal;
        bodyView = view;
        bodyFinish = parameters;
    }
    vec3 result = vec3(0.0);
    if (pbr && panoramaReflection > 0.0 && reflectionOcclusion > 0.0) {
        vec3 f0 = mix(vec3(0.04), base, parameters.x);
        float grazing = pow(1.0 - clamp(dot(view, normal), 0.0, 1.0), 5.0);
        vec3 fresnel = mix(f0, vec3(1.0), grazing);
        float strength = panoramaReflection * reflectionOcclusion * (1.0 - 0.70 * parameters.y);
        vec3 mirrored = reflect(-view, normal);
        vec3 seen = reflectedPanorama(mirrored, parameters.y);
        if (normal.y > 0.9) {
            // Whatever stands around a puddle hides the low sky, and with it the colors of the sunset.
            seen = mix(dot(seen, vec3(0.21, 0.72, 0.07)) * vec3(0.72, 0.95, 1.30), seen, smoothstep(0.5, 0.95, mirrored.y));
            strength *= 0.35 + 0.65 * smoothstep(0.15, 0.75, mirrored.y);
        }
        result = seen * fresnel * strength;
    }
    if (solarActive) {
        float incidence = max(0.0, dot(normal, sunDirection));
        if (incidence > 0.0 && sunDirect.r > 0.0) {
            vec3 sunlight = sunDirect * incidence * solarVisibility(incidence, dx, dy) * floatingVisibility(-1);
            if (clouds.x >= 0.0) {
                // A cloud in front of the sun darkens this place, and moves on.
                vec2 place = sunDirection.xz / (sunDirection.y + 0.12) + worldPosition.xz * clouds.w;
                sunlight *= mix(1.0, 0.24, cloudDensity(place));
            }
            if (pbr) sunlight *= pi * pbrResponse(base, normal, sunDirection, view, parameters.x, parameters.y, incidence);
            result += sunlight;
        }
    }
    for (int i = 0; i < pointLightCount; ++i) {
        vec4 source = pointLightPositionRange[i];
        vec3 delta = source.xyz - worldPosition;
        // Divide before squaring to avoid overflow for a very large range.
        vec3 relative = delta / source.w;
        float fractionSquared = dot(relative, relative);
        if (fractionSquared < 1.0) {
            float incidence = clamp(dot(normal, delta) * inversesqrt(max(dot(delta, delta), 1.0e-4)), 0.0, 1.0);
            float attenuation = 1.0 - fractionSquared;
            vec4 tint = pointLightColorIntensity[i];
            vec4 cone = pointLightCone[i];
            if (cone.w > -1.5) tint.w *= smoothstep(cone.w, mix(cone.w, 1.0, 0.55), -dot(delta, cone.xyz) * inversesqrt(max(dot(delta, delta), 1.0e-4)));
            float returned = tint.w * bounce * attenuation * attenuation;
            // A beam is narrow and strong: what comes back from it stays in its room.
            if (cone.w > -1.5 && returned > 0.0 && pointLightShadow[i] >= 0) {
                returned *= lampVisibility(pointLightShadow[i], -delta, normalize(delta), source.w);
            }
            result += tint.rgb * returned * (pbr ? base : vec3(1.0));
            if (pointLightShadow[i] >= 0 && incidence > 0.0) {
                incidence *= lampVisibility(pointLightShadow[i], -delta, flatNormal, source.w);
            }
            if (incidence > 0.0) incidence *= floatingVisibility(i);
            // Nonzero 8-bit texels already saturate at this multiplier.
            vec3 contribution = (tint.rgb * incidence * attenuation * attenuation) * tint.w;
            if (pbr && incidence > 0.0) {
                vec3 direction = delta * inversesqrt(max(dot(delta, delta), 1.0e-4));
                contribution *= pi * pbrResponse(base, normal, direction, view, parameters.x, parameters.y, incidence);
            }
            result = min(vec3(255.0), result + contribution);
        }
    }
    if (flashlight > 0.0) {
        // A bright beam inside a wide, faint one. Nothing visible is in its shadow, because the player holds it.
        vec3 delta = flashlightPositionRange.xyz - worldPosition;
        float reach = length(delta) / flashlightPositionRange.w;
        vec3 direction = delta / max(length(delta), 1.0e-2);
        float aligned = dot(-direction, flashlightDirection);
        float beam = 0.24 * smoothstep(0.76, 0.93, aligned) + 0.76 * smoothstep(0.925, 0.985, aligned);
        float incidence = clamp(dot(normal, direction), 0.0, 1.0);
        if (reach < 1.0 && beam * incidence > 0.0) {
            float fade = 1.0 - reach * reach;
            vec3 contribution = vec3(1.0, 0.95, 0.84) * flashlight * beam * incidence * fade * fade / (1.0 + 6.0 * reach);
            if (pbr) contribution *= pi * pbrResponse(base, normal, direction, view, parameters.x, parameters.y, incidence);
            result += contribution;
        }
    }
    return result;
}

float distanceLight() {
    float depth = facing.z == 0.0 ? 1.0 / gl_FragCoord.w : max(dot(cameraOffset, facing.xy), 1.0);
    float projectedHeight;
    if (shadingDistance == 0) {
        // Walls use the projected height rounded down to whole rows.
        if (alphaMode == 0) {
            depth *= max(1.0, minWallDistance / max(length(cameraOffset), 0.001));
        }
        projectedHeight = floor(projectionScale / depth);
    } else if (shadingDistance == 1) {
        projectedHeight = projectionScale / max(length(cameraOffset), 0.001);
    } else {
        projectedHeight = projectionScale / max(depth, 1.0);
    }
    return min(1.0, projectedHeight * inverseDepthShading);
}

)" /* Another literal, for the same reason. */ R"(
// Light on something without a surface, like foam or smoke.
vec3 airLight() {
    vec3 light = vec3(roomBrightness() * 0.55);
    for (int i = 0; i < pointLightCount; ++i) {
        vec3 relative = (pointLightPositionRange[i].xyz - worldPosition) / pointLightPositionRange[i].w;
        float attenuation = max(0.0, 1.0 - dot(relative, relative));
        light += pointLightColorIntensity[i].rgb * pointLightColorIntensity[i].w * attenuation * attenuation * 0.42;
    }
    if (flashlight > 0.0) {
        vec3 delta = worldPosition - flashlightPositionRange.xyz;
        float away = length(delta);
        float reach = away / flashlightPositionRange.w;
        if (reach < 1.0) light += flashlight * 0.45 * smoothstep(0.80, 0.97, dot(delta / away, flashlightDirection)) * (1.0 - reach * reach) / (1.0 + 6.0 * reach);
    }
    return min(light, vec3(1.25));
}

// Across goes from -1 to 1 and along from zero, at the edge, to the length of the fall. The seed is the light of the vertex.
vec4 fallingWater(vec2 at, float time, float seed) {
    float along = at.y;
    float share = clamp(surfaceLight, 0.0, 1.0);
    float ragged = 0.16 * (valueNoise(vec3(along * 5.0 - time * 5.0, seed, sign(at.x) * 3.0)) - 0.2) * (0.4 + 1.6 * share);
    float body = smoothstep(1.0, 0.80, abs(at.x) + ragged);
    // The water speeds up as it falls: the streaks grow longer.
    float down = sqrt(along + 0.04) * 4.2 - time * 3.4;
    float coarse = valueNoise(vec3(at.x * 3.4, down * 1.1, 7.0));
    float fine = valueNoise(vec3(at.x * 11.0, down * 1.9, 11.0));
    float thread = valueNoise(vec3(at.x * 27.0, down * 1.3, 19.0));
    float white = 0.20 + 0.75 * smoothstep(0.35, 0.85, 0.45 * coarse + 0.35 * fine + 0.20 * thread) + 0.35 * share * share;
    float holes = smoothstep(0.10, 0.42, coarse * 0.6 + thread * 0.4 + 0.30 * (1.0 - share));
    float cover = body * holes * mix(0.62, 0.92, clamp(white, 0.0, 1.0));
    vec3 water = mix(vec3(0.20, 0.25, 0.20), vec3(0.86, 0.92, 0.86), clamp(white, 0.0, 1.0));
    return vec4(water * airLight() * cover, cover);
}

// Foam that spreads on the water, and with a seed above one the spray that rises from it.
vec4 landingFoam(vec2 at, float time, float seed) {
    float away = length(at);
    if (seed > 1.0) {
        float rise = valueNoise(vec3(at.x * 2.4, at.y * 2.2 - time * 2.6, 3.0)) * 0.6 + valueNoise(vec3(at.x * 7.0, at.y * 6.0 - time * 5.2, 5.0)) * 0.4;
        float mist = smoothstep(1.0, 0.0, away) * smoothstep(0.38, 0.85, rise) * 0.55;
        return vec4(vec3(0.85, 0.90, 0.86) * airLight() * mist, mist);
    }
    float angle = atan(at.y, at.x);
    vec3 outward = vec3(cos(angle) * 2.2, sin(angle) * 2.2, away * 3.2 - time * 1.5);
    float bubbles = valueNoise(outward * 1.7) * 0.55 + valueNoise(vec3(at * 7.0, time * 1.6)) * 0.45;
    float rings = 0.5 + 0.5 * sin(away * 21.0 - time * 7.5 + 2.0 * valueNoise(vec3(at * 2.0, time * 0.4)));
    float foam = smoothstep(1.0, 0.15, away) * (smoothstep(0.42 + 0.30 * away, 0.80, bubbles) + 0.16 * rings * (1.0 - away));
    foam = clamp(foam + smoothstep(0.34, 0.05, away) * 0.75, 0.0, 0.92);
    return vec4(vec3(0.82, 0.88, 0.80) * airLight() * foam, foam);
}

// The tail of the flame is at zero and the point of the missile at one.
vec4 missileColor(vec2 at) {
    float flame = 0.0;
    vec3 light = vec3(0.0);
    float tail = (0.34 - at.y) / 0.34;
    if (tail > 0.0 && tail < 1.0) {
        float width = 0.30 * (1.0 - tail) * (0.75 + 0.5 * valueNoise(vec3(at.y * 9.0 + plasma.y * 26.0, plasma.z, 1.0)));
        flame = smoothstep(width, width * 0.2, abs(at.x)) * (1.0 - tail);
        light = mix(vec3(1.0, 0.36, 0.06), vec3(1.0, 0.93, 0.70), flame) * flame * 1.6;
    }
    float glow = pow(max(0.0, 1.0 - length(vec2(at.x, (at.y - 0.30) * 2.0))), 2.5) * 0.55;
    light += vec3(1.0, 0.52, 0.16) * glow;
    float wide = at.y > 0.80 ? 0.115 * sqrt(max(0.0, 1.0 - (at.y - 0.80) / 0.20)) : at.y > 0.30 ? 0.115 : 0.0;
    if (at.y > 0.30 && at.y < 0.48) wide = mix(0.30, 0.115, (at.y - 0.30) / 0.18); // Fins.
    float body = wide > 0.0 ? smoothstep(wide, wide - 0.03, abs(at.x)) : 0.0;
    float round_ = sqrt(max(0.0, 1.0 - pow(at.x / 0.12, 2.0)));
    vec3 paint = at.y > 0.78 ? vec3(0.62, 0.10, 0.06) : at.y > 0.70 ? vec3(0.75, 0.62, 0.12) : vec3(0.30, 0.33, 0.27);
    vec3 shell = paint * (0.25 + 0.75 * round_) * (airLight() + 0.25);
    return vec4(mix(light, shell, body), max(body, flame * 0.4));
}

// Head on: the round nose in front of the fins, with the flame around them.
vec4 missileFront(vec2 at) {
    float away = length(at);
    float flicker = 0.85 + 0.3 * valueNoise(vec3(plasma.y * 24.0, plasma.z, 2.0));
    vec3 light = vec3(1.0, 0.55, 0.18) * pow(max(0.0, 1.0 - away * 2.0), 2.0) * 1.8 * flicker;
    vec2 turned = abs(vec2(at.x + at.y, at.x - at.y)) * 0.7071;
    float fins = smoothstep(0.022, 0.012, min(turned.x, turned.y)) * smoothstep(0.31, 0.29, away);
    float body = smoothstep(0.120, 0.105, away);
    float round_ = sqrt(max(0.0, 1.0 - away * away / 0.0144));
    vec3 paint = away < 0.085 ? vec3(0.62, 0.10, 0.06) : vec3(0.75, 0.62, 0.12);
    vec3 shell = mix(vec3(0.16, 0.18, 0.15), paint * (0.3 + 0.7 * round_), body) * (airLight() + 0.25);
    float solid = max(body, fins);
    return vec4(mix(light, shell, solid), solid);
}

// The colour is already multiplied by its opacity, so that light adds and soot covers.
vec4 plasmaColor() {
    vec3 glow = plasmaGlow;
    float away = length(texcoord);
    if (plasma.x < 1.5) {
        float halo = pow(max(0.0, 1.0 - away), 2.2);
        float core = smoothstep(0.42, 0.10, away);
        return vec4(glow * halo * 1.1 + mix(glow, vec3(1.0), 0.72) * core, core * 0.6);
    }
    if (plasma.x < 2.5) {
        float angle = atan(texcoord.y, texcoord.x);
        float ragged = 0.72 + 0.28 * valueNoise(vec3(cos(angle) * 3.5, sin(angle) * 3.5, plasma.z));
        float reach = ragged * (0.35 + 0.65 * sqrt(plasma.y));
        float fade = 1.0 - plasma.y;
        float ball = smoothstep(reach, reach * 0.25, away);
        return vec4((glow * ball + mix(glow, vec3(1.0), 0.78) * ball * ball * fade) * fade * fade * 1.4, 0.0);
    }
    float grain = valueNoise(vec3(texcoord * 4.0, plasma.z)) * 0.6 + valueNoise(vec3(texcoord * 13.0, plasma.z)) * 0.4;
    float shape = away + (grain - 0.5) * 0.45;
    float soot = smoothstep(0.92, 0.30, shape) * 0.93;
    float pit = smoothstep(0.34, 0.12, shape);
    float rim = smoothstep(0.16, 0.0, abs(shape - 0.42));
    float heat = exp(-plasma.y * 0.55);
    vec3 soil = mix(vec3(0.045, 0.043, 0.04), vec3(0.012), pit);
    vec3 embers = glow * (rim * heat * 1.1 + pit * exp(-plasma.y * 1.6) * 1.3);
    return vec4(soil * soot + embers * step(away, 1.0), soot * smoothstep(1.0, 0.9, away));
}

float hash(float n) { return fract(sin(n * 12.9898 + plasma.z * 3.17) * 43758.5453); }

)" /* Here too. */ R"(
// What bullets and explosions leave, and what is left of a window. Multiplied by the opacity like the plasma.
vec4 damageColor() {
    vec2 p = texcoord;
    float away = length(p);
    float angle = atan(p.y, p.x);
    if (plasma.x < 10.5) {
        float ragged = valueNoise(vec3(cos(angle) * 2.6, sin(angle) * 2.6, plasma.z)) - 0.5;
        float hole = smoothstep(0.36, 0.22, away + ragged * 0.16);
        float chip = smoothstep(0.80, 0.62, away + ragged * 0.75);
        float dust = smoothstep(1.0, 0.45, away) * 0.30;
        float edge = chip * (1.0 - hole) * smoothstep(-0.3, 0.7, dot(normalize(p + 1.0e-4), vec2(0.4, -0.9)));
        float cover = max(max(hole * 0.96, chip * 0.58), dust);
        return vec4(vec3(0.17, 0.16, 0.15) * edge * 0.55 + vec3(0.02) * chip, cover);
    }
    if (plasma.x < 11.5) {
        float grain = valueNoise(vec3(p * 3.2, plasma.z)) * 0.6 + valueNoise(vec3(p * 9.0, plasma.z)) * 0.4;
        float rays = valueNoise(vec3(cos(angle) * 7.0, sin(angle) * 7.0, plasma.z + 5.0));
        float shape = away * (0.80 + 0.45 * rays) + (grain - 0.5) * 0.35;
        float soot = smoothstep(0.92, 0.10, shape) * 0.88 * smoothstep(1.0, 0.86, max(abs(p.x), abs(p.y)));
        float heat = exp(-plasma.y * 0.9) * smoothstep(0.62, 0.80, grain) * smoothstep(0.55, 0.1, away);
        return vec4(vec3(0.020, 0.018, 0.016) * soot + vec3(1.0, 0.34, 0.06) * heat, soot);
    }
    if (plasma.x < 12.5) {
        float lines = 0.0;
        for (int i = 0; i < 11; ++i) {
            float n = float(i);
            float way = (n + hash(n)) * 6.28318 / 11.0 + sin(away * 9.0 + n * 2.0) * 0.07;
            float reach = 0.45 + 0.55 * hash(n + 20.0);
            float across = abs(sin(angle - way)) * away;
            lines = max(lines, step(0.0, cos(angle - way)) * smoothstep(0.018, 0.004, across) * smoothstep(reach, reach * 0.5, away));
        }
        for (int i = 0; i < 2; ++i) {
            float ring = 0.20 + 0.22 * float(i) + 0.05 * (abs(fract(angle * 1.75 + hash(float(i) + 40.0)) - 0.5) - 0.25);
            float part = step(0.42, valueNoise(vec3(cos(angle) * 2.0, sin(angle) * 2.0, plasma.z + float(i) * 7.0)));
            lines = max(lines, part * smoothstep(0.014, 0.003, abs(away - ring)) * 0.8);
        }
        float hole = smoothstep(0.065, 0.045, away);
        float frost = smoothstep(0.17, 0.05, away) * 0.45;
        float light = max(lines * 0.70, frost) * (1.0 - hole);
        return vec4(vec3(0.74, 0.80, 0.82) * light, max(light, hole * 0.9));
    }
    if (plasma.x < 13.5) {
        // The pane runs from -1 to 1 across, and plasma.y is half its height.
        vec2 inside = vec2(1.0, plasma.y) - abs(p);
        float edge = min(inside.x, inside.y);
        if (edge < 0.050) return vec4(vec3(0.030, 0.034, 0.038), 1.0);
        float glass = 0.0, rim = 0.0;
        for (int side = 0; side < 2; ++side) {
            float place = (side == 0 ? p.x * sign(p.y) : p.y * sign(p.x)) * 5.0 + (side == 0 ? 11.0 : 37.0) + sign(side == 0 ? p.y : p.x) * 90.0;
            float depth = side == 0 ? inside.y : inside.x;
            float tooth = floor(place), at = fract(place), peak = 0.25 + 0.5 * hash(tooth + 3.0);
            float height = 0.05 + 0.34 * hash(tooth) * hash(tooth + 9.0) * (at < peak ? at / peak : (1.0 - at) / (1.0 - peak));
            glass = max(glass, step(depth, height));
            rim = max(rim, smoothstep(0.012, 0.0, abs(depth - height)));
        }
        float light = glass * 0.13 + rim * 0.45;
        return vec4(vec3(0.72, 0.80, 0.82) * light, light);
    }
    float side = p.y > -0.7 ? 1.0 : 0.0;
    float width = (0.75 - p.y) * (0.35 + 0.35 * hash(1.0));
    float inner = side * step(abs(p.x + 0.2 * p.y), width);
    float glint = 0.30 + 0.45 * smoothstep(0.10, 0.0, width - abs(p.x + 0.2 * p.y));
    return vec4(vec3(0.74, 0.82, 0.84), 1.0) * inner * glint * plasma.y;
}

// Across is one at the side of the flame. Along is zero at its base and one at its tip.
vec4 candleFlame(vec2 at, float time, float seed) {
    float size = 0.90 + 0.20 * valueNoise(vec3(time * 5.0, seed * 91.0, 3.0));
    float y = at.y / size;
    float x = at.x + (valueNoise(vec3(time * 1.7, seed * 57.0, 0.0)) - 0.5) * 1.5 * max(y, 0.0) * y;
    float side = y > 0.0 && y < 1.0 ? 2.1 * sqrt(y) * (1.0 - y) : 0.0;
    float body = side > 0.0 ? smoothstep(1.0, 0.45, abs(x) / side) : 0.0;
    float heart = body * smoothstep(0.10, 0.42, y) * smoothstep(1.05, 0.55, y);
    vec3 light = mix(vec3(1.0, 0.50, 0.12), vec3(1.0, 0.93, 0.70), heart) * smoothstep(0.02, 0.30, y);
    light += vec3(0.10, 0.20, 0.75) * smoothstep(0.34, 0.05, y);
    vec2 away = vec2(at.x / 2.6, (at.y - 0.45) / 1.35);
    float halo = pow(max(0.0, 1.0 - length(away)), 2.6) * 0.42 * size;
    return vec4(light * body + vec3(1.0, 0.52, 0.18) * halo, body * 0.75);
}

vec4 fireFlame(vec2 at, float time, float seed) {
    float shift = seed * 41.0;
    vec3 rising = vec3(at.x * 1.1 + shift, at.y * 1.7 - time * 1.55, time * 0.45 + shift);
    float swirl = valueNoise(rising * 1.4);
    float fine = 0.62 * valueNoise(rising * 3.1 + 5.0) + 0.38 * valueNoise(rising * 6.7 + 9.0);
    float y = at.y;
    float x = at.x + (swirl - 0.5) * (0.35 + 1.35 * clamp(y, 0.0, 1.2));
    float height = 0.72 + 0.42 * valueNoise(vec3(time * 2.3, shift, 1.0));
    float up = clamp(y / height, 0.0, 1.6);
    // Wide a little above the base, then ever thinner, and torn apart by the air.
    float side = (0.62 + 0.55 * smoothstep(0.0, 0.22, up)) * pow(max(0.0, 1.0 - up * 0.72), 1.1);
    float heat = side - abs(x) - (fine - 0.36) * (0.45 + 1.55 * up) - 0.42 * up * up;
    float fire = smoothstep(0.0, 0.85, heat) * smoothstep(-0.10, 0.05, y);
    vec3 light = vec3(1.35 * sqrt(fire), 1.12 * fire, 0.62 * fire * fire * fire);

    float drift = (valueNoise(vec3(y * 1.3 - time * 0.5, shift, 4.0)) - 0.5) * 0.9 * y;
    float smoke = smoothstep(0.55, 1.15, y) * smoothstep(2.45, 1.35, y)
        * smoothstep(1.0, 0.15, abs(at.x - drift) / (0.55 + 0.38 * y))
        * smoothstep(0.30, 0.78, valueNoise(vec3(at.x * 1.7, y * 1.6 - time * 0.75, shift)) * 0.65 + fine * 0.35) * 0.36;
    vec3 soot = mix(vec3(0.20, 0.09, 0.04), vec3(0.055, 0.052, 0.055), smoothstep(0.7, 1.5, y));

    float sparks = 0.0;
    for (int i = 0; i < 5; ++i) {
        float own = fract(seed * 7.13 + float(i) * 0.379);
        float age = fract(time * (0.38 + 0.30 * own) + own * 5.0);
        float turn = floor(time * (0.38 + 0.30 * own) + own * 5.0);
        float aside = fract(sin(turn * 12.9 + own * 78.2) * 437.5) - 0.5;
        vec2 spark = vec2(aside * (0.5 + 1.5 * age) + 0.12 * sin(age * 17.0 + own * 6.0), 0.15 + age * 2.1);
        vec2 gap = (at - spark) * vec2(0.55, 1.0);
        sparks += smoothstep(0.028, 0.006, length(gap)) * (1.0 - age);
    }
    return vec4(light + soot * smoke * (1.0 - fire) + vec3(1.0, 0.55, 0.16) * sparks, max(fire * 0.72, smoke));
}

void main() {
    if (contactShadow > 0.0) {
        float fade = max(0.0, 1.0 - dot(texcoord, texcoord));
        color = vec4(0.0, 0.0, 0.0, contactShadow * fade * fade);
        return;
    }
    if (plasma.x > 9.5) {
        color = damageColor();
        return;
    }
    if (plasma.x > 6.5) {
        color = plasma.x > 7.1 ? missileFront(texcoord) : missileColor(texcoord);
        return;
    }
    if (plasma.x > 5.5) {
        color = landingFoam(texcoord, plasma.y, surfaceLight);
        return;
    }
    if (plasma.x > 4.5) {
        color = fallingWater(texcoord, plasma.y, plasma.z);
        return;
    }
    if (plasma.x > 3.5) {
        // The seed of a candle is above one.
        color = surfaceLight > 1.0 ? candleFlame(texcoord, plasma.y, surfaceLight - 1.0) : fireFlame(texcoord, plasma.y, surfaceLight);
        return;
    }
    if (plasma.x > 0.0) {
        color = plasmaColor();
        return;
    }
    if (hologram > 0.0) {
        color = texture(albedo, texcoord);
        color.a *= hologram;
        return;
    }
    surfaceUv = modelMaterial.w > 2.5 ? texcoord * modelMaterial.z : texcoord;
    if (liquid > 0.0) moveWater(liquid - 1.0);
    vec4 texel = surfaceTexture(albedo);
    if (alphaMode == 0) {
        texel.a = 1.0;
    } else if (alphaMode == 1) {
        bool keyed = all(lessThan(abs(texel.rgb - colorKey), vec3(0.5 / 255.0)));
        texel.a = keyed ? 0.0 : 1.0;
    }

    if (overlayMode != 0) {
        // The ray caster tiles an overlay using the base texture's pixel coordinates.
        ivec2 pixel = ivec2(texcoord * vec2(textureSize(albedo, 0)));
        vec4 overlay = texelFetch(overlayTexture, pixel % textureSize(overlayTexture, 0), 0);
        if (overlayMode == 1) {
            overlay.a = 1.0;
        }
        if (overlay.a > 0.0) {
            // Overlay coverage replaces a hole and produces an opaque mix over a base texel.
            texel = texel.a == 0.0 ? overlay : vec4(mix(texel.rgb, overlay.rgb, overlay.a), 1.0);
        }
    }

    bool pbr = modelMaterial.x >= 0.0;
    vec3 base = pbr ? pow(texel.rgb, vec3(2.2)) : texel.rgb;
    float cavity;
    if (rigged && injury != 0.0) {
        vec3 stain = injury < 0.0 ? base * 0.10 + 0.004 : mix(vec3(0.10, 0.004, 0.003), vec3(0.26, 0.012, 0.008), valueNoise(restPosition * 40.0));
        base = mix(base, stain, 0.92 * woundAt(restPosition));
    }
    vec3 localLight = materialLight(base, cavity);
    if (translucentPass ? (texel.a == 0.0 || texel.a == 1.0) : texel.a < 1.0) {
        discard;
    }
    if (pbr) {
        float ambient = roomBrightness() * surfaceLight;
        if (inverseDepthShading > 0.0) ambient *= distanceLight();
        vec3 ambientColor = solarActive ? sunAmbient : vec3(1.0);
        // Match the surrounding legacy walls' ambient gain in linear space.
        // Keep the existing glTF exposure and add direct highlights in linear light.
        vec3 fill = ambient * ambientColor;
        if (modelMaterial.w > 1.5) fill = pow(fill, vec3(2.2)) * cavity;
        if (emissive > 0.0) localLight += pow(texture(emissiveMap, texcoord).rgb, vec3(2.2)) * emissive;
        vec3 lit = rigged ? bodyAmbient(base, fill) + localLight * mix(1.0, occlusion, 0.5) : base * fill + localLight;
        texel.rgb = pow(clamp(lit, 0.0, 1.0), vec3(1.0 / 2.2));
    } else if (solarActive || darkAreaCount > 0 || brightness != 1.0 || inverseDepthShading > 0.0 || surfaceLight < 1.0
        || any(greaterThan(localLight, vec3(0.0)))) {
        float light = roomBrightness() * surfaceLight;
        if (inverseDepthShading > 0.0) {
            light *= distanceLight();
        }
        vec3 ambientColor = solarActive ? sunAmbient : vec3(1.0);
        texel.rgb = floor(clamp(texel.rgb * (light * ambientColor + localLight), 0.0, 1.0) * 255.0 + 0.0001) / 255.0;
    }
    if (haze.a > 0.0) {
        float away = length(vec3(cameraOffset.x, worldPosition.y - cameraHeight, cameraOffset.y));
        float thick = max(0.0, away - hazeReach.x) / (hazeReach.y - hazeReach.x);
        texel.rgb = mix(texel.rgb, haze.rgb, haze.a * (1.0 - exp(-2.5 * thick)));
    }
    color = texel;
})";

    linkProgram(resources.gl, resources.worldProgram, vertexSource.c_str(), fragmentSource.c_str());
}

void linkShadowProgram(DrawResources& resources)
{
    constexpr auto vertexSource = R"(#version 330 core
layout(location = 0) in vec3 position;
uniform mat4 lightToClip;
out vec3 worldPosition;
void main() {
    gl_Position = lightToClip * vec4(position, 1.0);
    worldPosition = position;
})";
    constexpr auto fragmentSource = R"(#version 330 core
in vec3 worldPosition;
uniform vec4 lightPositionRange;
void main() {
    gl_FragDepth = length(worldPosition - lightPositionRange.xyz) / lightPositionRange.w;
})";
    linkProgram(resources.gl, resources.shadowProgram, vertexSource, fragmentSource);
}

std::array<GLfloat, 16> shadowFaceMatrix(const std::array<GLfloat, 4>& source, std::size_t face)
{
    using Axis = std::array<float, 3>;
    // The cube map convention fixes the view axes for each +X, -X, +Y, -Y, +Z, -Z face.
    constexpr std::array<Axis, 6> forward{ {
        { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }
    } };
    constexpr std::array<Axis, 6> right{ {
        { 0, 0, -1 }, { 0, 0, 1 }, { 1, 0, 0 }, { 1, 0, 0 }, { 1, 0, 0 }, { -1, 0, 0 }
    } };
    constexpr std::array<Axis, 6> up{ {
        { 0, -1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 }, { 0, -1, 0 }, { 0, -1, 0 }
    } };
    const auto offset = [&source](const Axis& axis) {
        return -(axis[0] * source[0] + axis[1] * source[1] + axis[2] * source[2]);
    };
    const auto& f = forward[face];
    const auto& r = right[face];
    const auto& u = up[face];
    const auto farPlane = source[3];
    const auto nearPlane = std::min(1.0f, farPlane * 0.25f);
    constexpr auto zoom = 1.0f / (1.0f + 2.0f * kShadowMargin);
    const auto nearRatio = nearPlane / farPlane;
    const auto depthScale = (1.0f + nearRatio) / (1.0f - nearRatio);
    const auto depthOffset = -2.0f * nearPlane / (1.0f - nearRatio);
    return {
        r[0] * zoom, u[0] * zoom, f[0] * depthScale, f[0],
        r[1] * zoom, u[1] * zoom, f[1] * depthScale, f[1],
        r[2] * zoom, u[2] * zoom, f[2] * depthScale, f[2],
        offset(r) * zoom, offset(u) * zoom, offset(f) * depthScale + depthOffset, offset(f)
    };
}

void linkSolarShadowProgram(DrawResources& resources)
{
    constexpr auto vertexSource = R"(#version 330 core
layout(location = 0) in vec3 position;
uniform mat4 lightToClip;
uniform mat4 modelTransform;
void main() {
    gl_Position = lightToClip * modelTransform * vec4(position, 1.0);
})";
    constexpr auto fragmentSource = R"(#version 330 core
void main() {}
)";
    linkProgram(resources.gl, resources.solarShadowProgram, vertexSource, fragmentSource);
}

void linkFloatingShadowProgram(DrawResources& resources)
{
    const auto vertexSource = "#version 330 core\n#define MAX_BONES " + std::to_string(SpriteModelRig::kMaxBones) + R"(
layout(location = 0) in vec3 position;
layout(location = 4) in vec4 boneIndices;
layout(location = 5) in vec4 boneWeights;
uniform mat4x3 bones[MAX_BONES];
uniform mat4 lightToClip;
uniform mat4 modelTransform;
void main() {
    mat4x3 bone = bones[int(boneIndices.x)] * boneWeights.x + bones[int(boneIndices.y)] * boneWeights.y
        + bones[int(boneIndices.z)] * boneWeights.z + bones[int(boneIndices.w)] * boneWeights.w;
    gl_Position = lightToClip * modelTransform * vec4(bone * vec4(position, 1.0), 1.0);
})";
    linkProgram(resources.gl, resources.floatingShadowProgram, vertexSource.c_str(), "#version 330 core\nvoid main() {}\n");
}

// How a light sees a ball. The light is a place, or a direction toward the sun.
FloatingShadow floatingShadowFrom(const std::array<float, 3>& light, bool sun, const std::array<float, 3>& center, float radius)
{
    using Axis = std::array<float, 3>;
    const auto dot = [](const Axis& a, const Axis& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    const auto unit = [&](Axis a) {
        const auto length = std::sqrt(dot(a, a));
        return Axis{ a[0] / length, a[1] / length, a[2] / length };
    };
    const auto cross = [](const Axis& a, const Axis& b) {
        return Axis{ a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
    };
    constexpr float margin = 1.5f; // Room for the soft edge.
    const Axis toward = sun ? Axis{ -light[0], -light[1], -light[2] }
                            : Axis{ center[0] - light[0], center[1] - light[1], center[2] - light[2] };
    const auto distance = sun ? 0.0f : std::sqrt(dot(toward, toward));
    const auto f = unit(toward);
    const auto r = unit(cross(f, std::abs(f[1]) > 0.9f ? Axis{ 1, 0, 0 } : Axis{ 0, 1, 0 }));
    const auto u = cross(r, f);
    const auto& origin = sun ? center : light;
    FloatingShadow result;
    auto& m = result.toClip;
    const auto zoom = sun ? 1.0f / (radius * margin) : std::sqrt(distance * distance - radius * radius) / (radius * margin);
    const auto nearPlane = distance - radius, farPlane = distance + radius;
    // The middle of the ball is at depth zero for the sun, and between the planes for a lamp.
    const auto depthScale = sun ? 1.0f / radius : (farPlane + nearPlane) / (farPlane - nearPlane);
    const auto depthOffset = sun ? 0.0f : -2.0f * farPlane * nearPlane / (farPlane - nearPlane);
    for (std::size_t axis = 0; axis < 3; ++axis) {
        m[axis * 4] = r[axis] * zoom;
        m[axis * 4 + 1] = u[axis] * zoom;
        m[axis * 4 + 2] = f[axis] * depthScale;
        m[axis * 4 + 3] = sun ? 0.0f : f[axis];
    }
    m[12] = -dot(r, origin) * zoom;
    m[13] = -dot(u, origin) * zoom;
    m[14] = -dot(f, origin) * depthScale + depthOffset;
    m[15] = sun ? 1.0f : -dot(f, origin);
    result.shape = { distance, radius, 0.0f, 0.5f * zoom };
    return result;
}

// Corners and contacts get less of the light that comes from everywhere.
void linkOcclusionProgram(DrawResources& resources)
{
    constexpr auto vertexSource = R"(#version 330 core
const vec2 corners[3] = vec2[](vec2(-1, -1), vec2(3, -1), vec2(-1, 3));
void main() {
    gl_Position = vec4(corners[gl_VertexID], 0, 1);
}
)";
    constexpr auto fragmentSource = R"(#version 330 core
uniform sampler2D depthMap;
uniform vec2 depthRange; // Near and far planes.
uniform vec3 lens; // Horizontal and vertical focal lengths and the horizon.
uniform float reach; // World units.
out vec2 result;

float distanceAt(ivec2 pixel) {
    float z = texelFetch(depthMap, pixel, 0).r * 2.0 - 1.0;
    return 2.0 * depthRange.x * depthRange.y / (depthRange.y + depthRange.x - z * (depthRange.y - depthRange.x));
}

vec3 placeAt(ivec2 pixel, vec2 size) {
    float away = distanceAt(pixel);
    vec2 screen = (vec2(pixel) + 0.5) / size * 2.0 - 1.0;
    return vec3(screen.x / lens.x, (screen.y - lens.z) / lens.y, 1.0) * away;
}

vec3 slope(ivec2 pixel, ivec2 stepTo, vec3 here, vec2 size) {
    vec3 after = placeAt(min(pixel + stepTo, ivec2(size) - 1), size) - here;
    vec3 before = here - placeAt(max(pixel - stepTo, ivec2(0)), size);
    return abs(after.z) < abs(before.z) ? after : before;
}

void main() {
    vec2 size = vec2(textureSize(depthMap, 0));
    ivec2 pixel = min(ivec2(gl_FragCoord.xy) * 2, ivec2(size) - 1);
    vec3 here = placeAt(pixel, size);
    float radius = reach * lens.x * size.x * 0.5 / here.z; // In pixels.
    if (radius < 2.0) {
        result = vec2(1.0, here.z);
        return;
    }
    radius = min(radius, size.y * 0.25);
    vec3 normal = normalize(cross(slope(pixel, ivec2(1, 0), here, size), slope(pixel, ivec2(0, 1), here, size)));
    if (dot(normal, here) > 0.0) normal = -normal;
    // A different turn for each pixel of a 4x4 tile. The final pass averages one tile.
    ivec2 tile = ivec2(gl_FragCoord.xy) & 3;
    float turn = float((tile.x * 5 + tile.y * 3 + (tile.x ^ tile.y) * 7) & 15) / 16.0 * 6.28318530718;
    const int taps = 12;
    float sum = 0.0;
    for (int i = 0; i < taps; ++i) {
        float part = (float(i) + 0.5) / float(taps);
        float angle = turn + part * 7.0 * 6.28318530718;
        ivec2 at = pixel + ivec2(vec2(cos(angle), sin(angle)) * radius * part);
        if (any(lessThan(at, ivec2(0))) || any(greaterThanEqual(at, ivec2(size)))) continue;
        vec3 toward = placeAt(at, size) - here;
        float squared = dot(toward, toward);
        float fall = max(0.0, 1.0 - squared / (reach * reach));
        sum += fall * fall * max(0.0, dot(toward, normal) - 0.012 * here.z * 0.2 - 0.02 * reach) / sqrt(squared + 0.01);
    }
    result = vec2(clamp(1.0 - 4.2 * sum / float(taps), 0.0, 1.0), here.z);
})";
    linkProgram(resources.gl, resources.occlusionProgram, vertexSource, fragmentSource);
}

void linkCompositeProgram(DrawResources& resources)
{
    constexpr auto vertexSource = R"(#version 330 core
const vec2 corners[3] = vec2[](vec2(-1, -1), vec2(3, -1), vec2(-1, 3));
void main() {
    gl_Position = vec4(corners[gl_VertexID], 0, 1);
}
)";
    const auto fragmentSource = std::string(R"(#version 330 core
uniform sampler2D worldColor;
uniform sampler2D occlusionMap;
uniform bool occluded;
uniform sampler2D airMap;
uniform bool airy;
uniform sampler2D panorama;
uniform sampler2D weaponFrame;
uniform ivec4 weaponRect;
uniform ivec2 weaponViewport;
uniform bool weaponHasAlpha;
uniform int hasPanorama;
uniform bool panorama360;
uniform vec2 panoramaVerticalProjection;
uniform vec3 cameraRoll; // Cosine, sine, and width over height.
uniform vec2 cameraPitch; // Cosine and sine.
uniform vec4 skyHaze; // Thickest at the horizon.
uniform int rayOffset;
uniform int projectionWidth;
uniform int projectionHeight;
uniform bool panoramic;
uniform float radiansPerRay;
uniform float focalX;
uniform float firstRayAngle;
uniform float rayAngleStep;
out vec4 color;
)") + solar::panoramaShader + R"(
void main() {
    ivec2 frameSize = textureSize(worldColor, 0);
    // Compose upside down. The presenters want the top row first and OpenGL reads the bottom row first.
    vec2 point = vec2(gl_FragCoord.x, float(frameSize.y) - gl_FragCoord.y);
    ivec2 pixel = ivec2(point);
    ivec2 screenPixel = ivec2(pixel.x, frameSize.y - 1 - pixel.y);

    int column = pixel.x;
    if (!panoramic) {
        // The ray caster advances by a constant angle for every column.
        float angle = firstRayAngle + rayAngleStep * float(pixel.x);
        float sourceX = (0.5 + 0.5 * focalX * tan(angle)) * float(frameSize.x);
        column = clamp(int(sourceX), 0, frameSize.x - 1);
    }
    vec4 world = texelFetch(worldColor, ivec2(column, pixel.y), 0);
    if (occluded && world.a > 0.0) {
        ivec2 last = textureSize(occlusionMap, 0) - 1;
        ivec2 middle = min(ivec2(column, pixel.y) / 2, last);
        float away = texelFetch(occlusionMap, middle, 0).g;
        float open = 0.0, weights = 0.0;
        for (int i = 0; i < 16; ++i) {
            vec2 near = texelFetch(occlusionMap, clamp(middle + ivec2(i & 3, i >> 2) - 2, ivec2(0), last), 0).rg;
            float weight = max(0.001, 1.0 - abs(near.g - away) / (0.03 * away));
            open += near.r * weight;
            weights += weight;
        }
        // Lamps, screens and other bright places keep their light.
        float bright = max(world.r, max(world.g, world.b));
        world.rgb *= mix(open / weights, 1.0, smoothstep(0.55, 1.0, bright) * 0.8);
    }

    vec3 background = vec3(0.06, 0.08, 0.1);
    if (world.a < 1.0 && hasPanorama != 0 && panorama360) {
        float screenX = 2.0 * point.x / float(frameSize.x) - 1.0;
        float screenY = 2.0 * point.y / float(frameSize.y) - 1.0;
        vec2 turned = vec2(screenX * cameraRoll.z, screenY);
        screenX = (cameraRoll.x * turned.x + cameraRoll.y * turned.y) / cameraRoll.z;
        screenY = cameraRoll.x * turned.y - cameraRoll.y * turned.x;
        float height = (screenY - panoramaVerticalProjection.y) / panoramaVerticalProjection.x;
        float ahead = cameraPitch.x - cameraPitch.y * height;
        float angle = panoramic ? atan(screenX / focalX, ahead)
            : firstRayAngle + rayAngleStep * float(pixel.x);
        float heading = float(rayOffset) * radiansPerRay - (panoramic ? 0.0 : firstRayAngle);
        float elevation = panoramic
            ? atan(cameraPitch.y + cameraPitch.x * height, length(vec2(screenX / focalX, ahead)))
            : atan(height * cos(angle));
        vec2 uv = vec2((heading + angle) / 6.28318530718, 0.5 - elevation / 3.14159265359);
        background = sampleEnvironment(panorama, uv, true);
        background = mix(background, skyHaze.rgb, skyHaze.a * exp(-5.0 * max(0.0, elevation)));
    } else if (world.a < 1.0 && hasPanorama != 0) {
        // The panorama follows Texture::fillBuffer in the final viewport.
        ivec2 skySize = textureSize(panorama, 0);
        int ray = pixel.x;
        int row = screenPixel.y;
        if (panoramic) {
            float screenX = 2.0 * point.x / float(frameSize.x) - 1.0;
            ray = int(floor(atan(screenX / focalX) / radiansPerRay));
            row = screenPixel.y * projectionHeight / frameSize.y;
        }
        int tileWidth = min(projectionWidth, skySize.x);
        int x = ((ray + rayOffset) % tileWidth + tileWidth) % tileWidth;
        int y = row % skySize.y;
        background = texelFetch(panorama, ivec2(x, y), 0).rgb;
    }

    vec3 surface = world.rgb + (1.0 - world.a) * background;
    if (airy) {
        ivec2 last = textureSize(airMap, 0) - 1;
        ivec2 middle = min(ivec2(column, pixel.y) / 2, last);
        float away = texelFetch(airMap, middle, 0).a;
        vec3 light = vec3(0.0);
        float weights = 0.0;
        for (int i = 0; i < 16; ++i) {
            vec4 near = texelFetch(airMap, clamp(middle + ivec2(i & 3, i >> 2) - 2, ivec2(0), last), 0);
            float weight = max(0.02, 1.0 - abs(near.a - away) / (0.08 * away));
            light += near.rgb * weight;
            weights += weight;
        }
        light = 1.0 - exp(-light / weights);
        // Dust adds its light, and a bright background hides it.
        surface += light * (1.0 - 0.75 * clamp(surface, 0.0, 1.0));
    }
    ivec2 local = screenPixel - weaponRect.xy;
    if (all(lessThan(screenPixel, weaponViewport)) && all(greaterThanEqual(local, ivec2(0)))
        && all(lessThan(local, weaponRect.zw))) {
        // Match the software renderer's integer texel selection and alpha blend.
        ivec2 source = local * textureSize(weaponFrame, 0) / weaponRect.zw;
        ivec4 texel = ivec4(round(texelFetch(weaponFrame, source, 0) * 255.0));
        int alpha = weaponHasAlpha ? texel.a : (any(notEqual(texel, ivec4(0))) ? 255 : 0);
        if (alpha > 0) {
            ivec3 under = ivec3(round(clamp(surface, 0.0, 1.0) * 255.0));
            surface = vec3((texel.rgb * alpha + under * (255 - alpha)) / 255) / 255.0;
        }
    }
    color = vec4(surface, 1.0);
}
)";
    linkProgram(resources.gl, resources.compositeProgram, vertexSource, fragmentSource.c_str());
}

WorldMap::TextureLayer worldTextureLayer(const WorldMap& map, const WorldMeshSurface& quad)
{
    if (!quad.wallFace) {
        return { quad.textureKey, 0 };
    }

    const auto& face = *quad.wallFace;
    const auto* block = map.blockAtCell(face.row, face.column);
    if (!block || face.spanIndex >= block->walls.size()) {
        return { quad.textureKey, 0 };
    }
    return map.textureLayerForWallSpanAt(
        face.row, face.column, block->walls[face.spanIndex], face.face, face.interior);
}

const GpuTexture* loadWorldTexture(
    DrawResources& resources,
    const WorldMap& map,
    MapCell::TextureResourceKey key)
{
    const auto found = resources.textures.find(key);
    if (found != resources.textures.end()) {
        return &found->second;
    }

    const auto* texture = map.getTexture(key);
    if (!texture || texture->empty()) {
        return nullptr;
    }

    auto& cached = resources.textures[key];
    cached.hasAlpha = texture->hasAlpha();
    if (cached.hasAlpha) {
        const auto* pixels = texture->pixels();
        const auto count = static_cast<std::size_t>(texture->width()) * texture->height();
        cached.hasPartialAlpha = std::any_of(pixels, pixels + count, [](Color pixel) {
            const auto alpha = colorAlpha(pixel);
            return alpha > 0 && alpha < 255;
        });
    }
    glGenTextures(1, &cached.name);
    glBindTexture(GL_TEXTURE_2D, cached.name);
    const bool spherical = (MapCell::isTransparentTexture(key) && map.panorama360()) || key == map.solarSkyMask();
    const bool mipmapped = map.usesSurfaceTexture(key)
        || (map.usesModelTexture(key) && std::max(texture->width(), texture->height()) > 512);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
        mipmapped ? GL_LINEAR_MIPMAP_LINEAR : (spherical ? GL_LINEAR : GL_NEAREST));
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, spherical || mipmapped ? GL_LINEAR : GL_NEAREST);
    if (spherical) {
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, kClampToEdge);
    }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, texture->width(), texture->height(), 0,
        kBgra, GL_UNSIGNED_BYTE, texture->pixels()); // Texture loaders store BGRA.
    if (!spherical) { // Opaque surfaces sample every image through surfaceSampler.
        resources.gl.generateMipmap(GL_TEXTURE_2D);
    }
    if (const auto* finish = map.wallMaterial(key)) {
        const auto detail = buildWallDetail(*texture, *finish);
        glGenTextures(1, &cached.wallDetail);
        glBindTexture(GL_TEXTURE_2D, cached.wallDetail);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, texture->width(), texture->height(), 0,
            GL_RGBA, GL_UNSIGNED_BYTE, detail.data());
        resources.gl.generateMipmap(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, cached.name);
    }
    return &cached;
}

// Rigged models keep their rest pose on the GPU and the vertex shader moves it.
struct RiggedVertex {
    WorldModelVertex vertex;
    SpriteModelRig::Influence influence;
    float occlusion = 1.0f;
};

// Where a body is likely to touch the floor, and how much of it each bone carries.
struct ShadowPatches {
    struct Patch {
        std::size_t bone = 0;
        std::array<float, 3> center{};
        float share = 0;
        float radius = 0;
    };
    std::vector<Patch> body;
    std::vector<Patch> feet;
    std::vector<Patch> flashes; // Muzzle flashes, which only an attack shows.
};

ShadowPatches findShadowPatches(const WorldModelMesh& mesh, const SpriteModelRig& rig)
{
    // The parts hidden while idle are gore and muzzle flashes.
    const auto rest = rig.pose("idle", 0.0);
    ShadowPatches result;
    const auto gather = [&](std::vector<ShadowPatches::Patch>& patches, float ceiling) {
        std::vector<std::vector<std::array<float, 3>>> points(rig.boneCount);
        for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
            const auto& influence = rig.influences[i];
            const auto strongest = std::max_element(influence.weights.begin(), influence.weights.end()) - influence.weights.begin();
            const auto bone = static_cast<std::size_t>(influence.bones[strongest]);
            const auto& position = mesh.vertices[i].position;
            if (rest[bone] != SpriteModelRig::Bone{} && SpriteModelRig::transform(rest[bone], { position[0], position[1], position[2] })[1] < ceiling) {
                points[bone].push_back({ position[0], position[1], position[2] });
            }
        }
        for (std::size_t bone = 0; bone < points.size(); ++bone) {
            if (points[bone].size() < 8) {
                continue;
            }
            auto low = points[bone].front(), high = low;
            for (const auto& point : points[bone]) {
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    low[axis] = std::min(low[axis], point[axis]);
                    high[axis] = std::max(high[axis], point[axis]);
                }
            }
            const auto radius = 0.5f * std::max(high[0] - low[0], high[2] - low[2]);
            patches.push_back({ bone, { 0.5f * (low[0] + high[0]), 0.5f * (low[1] + high[1]), 0.5f * (low[2] + high[2]) },
                (high[0] - low[0]) * (high[1] - low[1] + 0.02f) * (high[2] - low[2]), radius });
        }
    };
    gather(result.body, 100.0f);
    gather(result.feet, 0.06f);
    if (const auto attack = rig.clips.find("attack"); attack != rig.clips.end()) {
        for (std::size_t bone = 0; bone < rig.boneCount; ++bone) {
            const bool flashes = rest[bone] == SpriteModelRig::Bone{}
                && std::any_of(attack->second.frames.begin(), attack->second.frames.end(),
                    [bone](const auto& frame) { return frame[bone] != SpriteModelRig::Bone{}; });
            std::array<float, 3> sum{};
            float count = 0;
            for (std::size_t i = 0; flashes && i < mesh.vertices.size(); ++i) {
                if (rig.influences[i].bones[0] == static_cast<float>(bone) && rig.influences[i].weights[0] > 0.5f) {
                    for (std::size_t axis = 0; axis < 3; ++axis) {
                        sum[axis] += mesh.vertices[i].position[axis];
                    }
                    ++count;
                }
            }
            if (count > 0) {
                result.flashes.push_back({ bone, { sum[0] / count, sum[1] / count, sum[2] / count } });
            }
        }
    }
    return result;
}

void setRiggedVertexLayout(const OpenGLFunctions& gl)
{
    const auto attribute = [&gl](GLuint location, GLint components, std::size_t offset) {
        gl.enableVertexAttribArray(location);
        gl.vertexAttribPointer(location, components, GL_FLOAT, GL_FALSE, sizeof(RiggedVertex),
            reinterpret_cast<const void*>(offset));
    };
    attribute(0, 3, offsetof(RiggedVertex, vertex) + offsetof(WorldModelVertex, position));
    attribute(1, 2, offsetof(RiggedVertex, vertex) + offsetof(WorldModelVertex, uv));
    attribute(3, 3, offsetof(RiggedVertex, vertex) + offsetof(WorldModelVertex, normal));
    attribute(4, 4, offsetof(RiggedVertex, influence) + offsetof(SpriteModelRig::Influence, bones));
    attribute(5, 4, offsetof(RiggedVertex, influence) + offsetof(SpriteModelRig::Influence, weights));
    attribute(6, 1, offsetof(RiggedVertex, occlusion));
}

void setVertexLayout(const OpenGLFunctions& gl)
{
    gl.enableVertexAttribArray(0);
    gl.vertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(WorldMeshVertex), nullptr);
    gl.enableVertexAttribArray(1);
    gl.vertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(WorldMeshVertex),
        reinterpret_cast<const void*>(offsetof(WorldMeshVertex, u)));
    gl.enableVertexAttribArray(2);
    gl.vertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(WorldMeshVertex),
        reinterpret_cast<const void*>(offsetof(WorldMeshVertex, light)));
    gl.enableVertexAttribArray(3);
    gl.vertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(WorldMeshVertex),
        reinterpret_cast<const void*>(offsetof(WorldMeshVertex, normal)));
}

struct SolarUniforms {
    GLint active = -1;
    GLint direction = -1;
    GLint direct = -1;
    GLint ambient = -1;
    GLint cityLights = -1;
    GLint clouds = -1;

    void locate(const OpenGLFunctions& gl, GLuint program)
    {
        active = gl.getUniformLocation(program, "solarActive");
        direction = gl.getUniformLocation(program, "sunDirection");
        direct = gl.getUniformLocation(program, "sunDirect");
        ambient = gl.getUniformLocation(program, "sunAmbient");
        cityLights = gl.getUniformLocation(program, "cityLights");
        clouds = gl.getUniformLocation(program, "clouds");
        gl.uniform1i(gl.getUniformLocation(program, "solarSkyMask"), 7);
        gl.uniform1i(gl.getUniformLocation(program, "cloudNoise"), 11);
    }

    // The clouds are their cover, where the wind has carried them, and their size on the ground.
    void update(const OpenGLFunctions& gl, const solar::Sun* sun, const std::array<GLfloat, 4>& sky) const
    {
        gl.uniform4fv(clouds, 1, sky.data());
        gl.uniform1i(active, sun != nullptr);
        if (sun) {
            const auto write = [&gl](GLint location, const solar::Vec3& values) {
                gl.uniform3f(location, values[0], values[1], values[2]);
            };
            write(direction, sun->direction);
            write(direct, sun->direct);
            write(ambient, sun->ambient);
            gl.uniform1f(cityLights, solar::cityLights(*sun));
        }
    }
};

} // namespace

struct OpenGLRenderer::Impl {
    std::unique_ptr<OpenGLSurface> surface = makeOpenGLSurface();
    OpenGLFunctions gl{ *surface };
    DrawResources resources{ gl };
    FrameBuffer frame;
    const WorldMap* world = nullptr;
    std::vector<ModelPose> poses;
    std::vector<ModelPose> solarPoses; // As they were in the cached shadow of the sun.
    std::vector<std::size_t> movingModels;
    std::vector<WorldDraw> worldDraws;
    std::vector<const WorldDraw*> shadowCasters;
    std::array<std::array<float, 4>, 4> viewPlanes{};
    std::array<float, 3> eye{};
    float zoomedPixels = 0.0f; // Size in the picture of one unit at a distance of one.
    float zoom = 1.0f; // Of a telescopic sight.
    GLsizei shadowLamps = 0;
    std::vector<GpuPointLight> pointLights;
    struct SolidDoor {
        const WorldDraw* draw;
        bool closed;
    };
    std::vector<SolidDoor> solidDoors;
    std::vector<GLint> shadowOwners; // Of every shadow map, the lamp it was drawn for.
    std::vector<GpuPointLight> frameLights; // Those that this picture shows.
    std::vector<air::Particle> particles; // Of this picture.
    bool airy = false; // Whether this picture has light in the air.
    std::vector<FloatingShadow> floatingShadows;
    const double wallProjectionScale;
    SolarUniforms worldSolarUniforms;
    SolarUniforms compositeSolarUniforms;
    float backdropReach = 0.0f; // Extends the view to the scenery around the map.
    solar::Vec3 solarBoundsCenter{};
    solar::Vec3 solarBoundsHalfExtents{};
    std::array<float, 16> solarToClip{};
    std::map<const WorldModelMesh*, WorldMeshSurface> spriteMeshes;
    std::map<const WorldModelMesh*, WorldMeshSurface> riggedMeshes;
    std::map<const WorldModelMesh*, ShadowPatches> shadowPatches;
    // An image with instruments, as it looks now.
    struct LiveImage {
        std::shared_ptr<const InstrumentPanel> panel;
        Texture canvas;
        std::vector<InstrumentPanel::Look> looks;
        double drawnAt = -1.0;
    };
    std::map<MapCell::TextureKey, LiveImage> liveImages;
    std::optional<int> cachedSolarMinute;
    GLint solarToClipLocation = -1;
    GLint solarShadowMatrixLocation = -1;
    GLint solarShadowModelLocation = -1;
    GLint matrixLocation = -1;
    GLint modelTransformLocation = -1;
    GLint alphaModeLocation = -1;
    GLint colorKeyLocation = -1;
    GLint overlayModeLocation = -1;
    GLint translucentPassLocation = -1;
    GLint hologramLocation = -1;
    GLint injuryLocation = -1;
    GLint contactShadowLocation = -1;
    GLint plasmaLocation = -1;
    GLint plasmaGlowLocation = -1;
    GLint liquidLocation = -1;
    GLint flowNorthLocation = -1;
    GLint flowSouthLocation = -1;
    GLint darkAreaCountLocation = -1;
    GLint hazeLocation = -1;
    GLint hazeReachLocation = -1;
    GLint skyHazeLocation = -1;
    GLint airyLocation = -1;
    GLint pointLightConeLocation = -1;
    std::array<GLint, 5> particleLocations{};
    std::array<GLint, 17> airLocations{};
    GLint darkAreasLocation = -1;
    GLint darkAreaLightLocation = -1;
    GLint cameraXZLocation = -1;
    GLint cameraHeightLocation = -1;
    GLint facingLocation = -1;
    GLint modelMaterialLocation = -1;
    GLint panoramaReflectionLocation = -1;
    GLint emissiveLocation = -1;
    GLint riggedLocation = -1;
    GLint bonesLocation = -1;
    bool pbrBound = false;
    bool smoothSurfaces = false;
    int antialiasing = 1;
    GLint shadingDistanceLocation = -1;
    GLint brightnessLocation = -1;
    GLint inverseDepthShadingLocation = -1;
    GLint minWallDistanceLocation = -1;
    GLint pointLightCountLocation = -1;
    GLint pointLightPositionRangeLocation = -1;
    GLint pointLightColorIntensityLocation = -1;
    GLint pointLightShadowLocation = -1;
    bool ambientOcclusion = false;
    GLint occludedLocation = -1;
    GLint bounceLocation = -1;
    std::array<GLint, 3> occlusionLocations{}; // Depth range, lens and reach.
    GLint floatingShadowCountLocation = -1;
    GLint floatingShadowLightLocation = -1;
    GLint floatingShadowToClipLocation = -1;
    GLint floatingShadowShapeLocation = -1;
    GLint casterToClipLocation = -1;
    GLint casterModelLocation = -1;
    GLint casterBonesLocation = -1;
    GLint flashlightLocation = -1;
    GLint flashlightPositionRangeLocation = -1;
    GLint flashlightDirectionLocation = -1;
    GLint shadowMatrixLocation = -1;
    GLint shadowSourceLocation = -1;
    GLint rayOffsetLocation = -1;
    GLint projectionWidthLocation = -1;
    GLint projectionHeightLocation = -1;
    GLint panoramicLocation = -1;
    GLint radiansPerRayLocation = -1;
    GLint hasPanoramaLocation = -1;
    GLint panorama360Location = -1;
    GLint panoramaVerticalLocation = -1;
    GLint cameraRollLocation = -1;
    GLint cameraPitchLocation = -1;
    GLint focalXLocation = -1;
    GLint firstRayAngleLocation = -1;
    GLint rayAngleStepLocation = -1;
    GLint weaponRectLocation = -1;
    GLint weaponViewportLocation = -1;
    GLint weaponHasAlphaLocation = -1;

    explicit Impl(double projectionScale) : wallProjectionScale(projectionScale)
    {
        linkWorldProgram(resources);
        const auto worldProgram = resources.worldProgram.name;
        matrixLocation = gl.getUniformLocation(worldProgram, "worldToClip");
        modelTransformLocation = gl.getUniformLocation(worldProgram, "modelTransform");
        alphaModeLocation = gl.getUniformLocation(worldProgram, "alphaMode");
        colorKeyLocation = gl.getUniformLocation(worldProgram, "colorKey");
        overlayModeLocation = gl.getUniformLocation(worldProgram, "overlayMode");
        translucentPassLocation = gl.getUniformLocation(worldProgram, "translucentPass");
        hologramLocation = gl.getUniformLocation(worldProgram, "hologram");
        injuryLocation = gl.getUniformLocation(worldProgram, "injury");
        contactShadowLocation = gl.getUniformLocation(worldProgram, "contactShadow");
        plasmaLocation = gl.getUniformLocation(worldProgram, "plasma");
        plasmaGlowLocation = gl.getUniformLocation(worldProgram, "plasmaGlow");
        liquidLocation = gl.getUniformLocation(worldProgram, "liquid");
        flowNorthLocation = gl.getUniformLocation(worldProgram, "flowNorth");
        flowSouthLocation = gl.getUniformLocation(worldProgram, "flowSouth");
        darkAreaCountLocation = gl.getUniformLocation(worldProgram, "darkAreaCount");
        hazeLocation = gl.getUniformLocation(worldProgram, "haze");
        hazeReachLocation = gl.getUniformLocation(worldProgram, "hazeReach");
        darkAreasLocation = gl.getUniformLocation(worldProgram, "darkAreas");
        darkAreaLightLocation = gl.getUniformLocation(worldProgram, "darkAreaLight");
        const auto overlayLocation = gl.getUniformLocation(worldProgram, "overlayTexture");
        cameraXZLocation = gl.getUniformLocation(worldProgram, "cameraXZ");
        cameraHeightLocation = gl.getUniformLocation(worldProgram, "cameraHeight");
        facingLocation = gl.getUniformLocation(worldProgram, "facing");
        modelMaterialLocation = gl.getUniformLocation(worldProgram, "modelMaterial");
        const auto metallicRoughnessMap = gl.getUniformLocation(worldProgram, "metallicRoughnessMap");
        const auto normalMap = gl.getUniformLocation(worldProgram, "normalMap");
        const auto reflectionPanorama = gl.getUniformLocation(worldProgram, "reflectionPanorama");
        panoramaReflectionLocation = gl.getUniformLocation(worldProgram, "panoramaReflection");
        emissiveLocation = gl.getUniformLocation(worldProgram, "emissive");
        const auto emissiveMap = gl.getUniformLocation(worldProgram, "emissiveMap");
        riggedLocation = gl.getUniformLocation(worldProgram, "rigged");
        bonesLocation = gl.getUniformLocation(worldProgram, "bones[0]");
        shadingDistanceLocation = gl.getUniformLocation(worldProgram, "shadingDistance");
        brightnessLocation = gl.getUniformLocation(worldProgram, "brightness");
        inverseDepthShadingLocation = gl.getUniformLocation(worldProgram, "inverseDepthShading");
        minWallDistanceLocation = gl.getUniformLocation(worldProgram, "minWallDistance");
        pointLightCountLocation = gl.getUniformLocation(worldProgram, "pointLightCount");
        pointLightPositionRangeLocation = gl.getUniformLocation(worldProgram, "pointLightPositionRange[0]");
        pointLightColorIntensityLocation = gl.getUniformLocation(worldProgram, "pointLightColorIntensity[0]");
        pointLightConeLocation = gl.getUniformLocation(worldProgram, "pointLightCone[0]");
        pointLightShadowLocation = gl.getUniformLocation(worldProgram, "pointLightShadow[0]");
        bounceLocation = gl.getUniformLocation(worldProgram, "bounce");
        floatingShadowCountLocation = gl.getUniformLocation(worldProgram, "floatingShadowCount");
        floatingShadowLightLocation = gl.getUniformLocation(worldProgram, "floatingShadowLight[0]");
        floatingShadowToClipLocation = gl.getUniformLocation(worldProgram, "floatingShadowToClip[0]");
        floatingShadowShapeLocation = gl.getUniformLocation(worldProgram, "floatingShadowShape[0]");
        const auto floatingShadowMapLocation = gl.getUniformLocation(worldProgram, "floatingShadowMaps");
        flashlightLocation = gl.getUniformLocation(worldProgram, "flashlight");
        flashlightPositionRangeLocation = gl.getUniformLocation(worldProgram, "flashlightPositionRange");
        flashlightDirectionLocation = gl.getUniformLocation(worldProgram, "flashlightDirection");
        const auto shadowMapLocation = gl.getUniformLocation(worldProgram, "pointShadowMaps");
        const auto projectionScaleLocation = gl.getUniformLocation(worldProgram, "projectionScale");
        if (matrixLocation < 0 || alphaModeLocation < 0 || colorKeyLocation < 0
            || overlayModeLocation < 0 || translucentPassLocation < 0 || hologramLocation < 0
            || injuryLocation < 0 || contactShadowLocation < 0 || plasmaLocation < 0 || plasmaGlowLocation < 0
            || liquidLocation < 0 || flowNorthLocation < 0 || flowSouthLocation < 0
            || darkAreaCountLocation < 0 || darkAreasLocation < 0 || darkAreaLightLocation < 0 || overlayLocation < 0
            || cameraHeightLocation < 0 || facingLocation < 0 || modelMaterialLocation < 0 || metallicRoughnessMap < 0 || normalMap < 0
            || reflectionPanorama < 0 || panoramaReflectionLocation < 0
            || emissiveLocation < 0 || emissiveMap < 0 || riggedLocation < 0 || bonesLocation < 0
            || cameraXZLocation < 0 || shadingDistanceLocation < 0 || brightnessLocation < 0
            || inverseDepthShadingLocation < 0 || minWallDistanceLocation < 0 || projectionScaleLocation < 0
            || pointLightCountLocation < 0 || pointLightPositionRangeLocation < 0 || pointLightColorIntensityLocation < 0
            || flashlightLocation < 0 || flashlightPositionRangeLocation < 0 || flashlightDirectionLocation < 0
            || pointLightShadowLocation < 0 || shadowMapLocation < 0
            || floatingShadowCountLocation < 0 || floatingShadowLightLocation < 0 || floatingShadowToClipLocation < 0
            || floatingShadowShapeLocation < 0 || floatingShadowMapLocation < 0) {
            throw std::runtime_error("Could not find the OpenGL world shader uniforms.");
        }
        gl.useProgram(worldProgram);
        worldSolarUniforms.locate(gl, worldProgram);
        solarToClipLocation = gl.getUniformLocation(worldProgram, "solarToClip");
        gl.uniform1i(gl.getUniformLocation(worldProgram, "solarShadowDepth"), 8);
        gl.uniform1i(overlayLocation, 1);
        gl.uniform1i(metallicRoughnessMap, 4);
        gl.uniform1i(normalMap, 5);
        gl.uniform1i(reflectionPanorama, 6);
        gl.uniform1i(emissiveMap, 9);
        const std::array<GLfloat, 4> legacyMaterial{ -1.0f, 1.0f, 0.0f, 0.0f };
        gl.uniform4fv(modelMaterialLocation, 1, legacyMaterial.data());
        gl.uniform1i(shadowMapLocation, 3);
        gl.uniform1i(floatingShadowMapLocation, 10);
        gl.uniform1f(gl.getUniformLocation(worldProgram, "pointShadowScale"), 1.0f / (1.0f + 2.0f * kShadowMargin));
        gl.uniform1f(projectionScaleLocation, static_cast<float>(wallProjectionScale));

        linkCompositeProgram(resources);
        const auto program = resources.compositeProgram.name;
        rayOffsetLocation = gl.getUniformLocation(program, "rayOffset");
        skyHazeLocation = gl.getUniformLocation(program, "skyHaze");
        projectionWidthLocation = gl.getUniformLocation(program, "projectionWidth");
        projectionHeightLocation = gl.getUniformLocation(program, "projectionHeight");
        panoramicLocation = gl.getUniformLocation(program, "panoramic");
        radiansPerRayLocation = gl.getUniformLocation(program, "radiansPerRay");
        hasPanoramaLocation = gl.getUniformLocation(program, "hasPanorama");
        panorama360Location = gl.getUniformLocation(program, "panorama360");
        panoramaVerticalLocation = gl.getUniformLocation(program, "panoramaVerticalProjection");
        cameraRollLocation = gl.getUniformLocation(program, "cameraRoll");
        cameraPitchLocation = gl.getUniformLocation(program, "cameraPitch");
        focalXLocation = gl.getUniformLocation(program, "focalX");
        firstRayAngleLocation = gl.getUniformLocation(program, "firstRayAngle");
        rayAngleStepLocation = gl.getUniformLocation(program, "rayAngleStep");
        const auto panoramaLocation = gl.getUniformLocation(program, "panorama");
        const auto weaponFrameLocation = gl.getUniformLocation(program, "weaponFrame");
        weaponRectLocation = gl.getUniformLocation(program, "weaponRect");
        weaponViewportLocation = gl.getUniformLocation(program, "weaponViewport");
        weaponHasAlphaLocation = gl.getUniformLocation(program, "weaponHasAlpha");
        if (rayOffsetLocation < 0 || projectionWidthLocation < 0 || projectionHeightLocation < 0
            || panorama360Location < 0 || panoramaVerticalLocation < 0 || cameraRollLocation < 0 || cameraPitchLocation < 0
            || panoramicLocation < 0 || radiansPerRayLocation < 0 || hasPanoramaLocation < 0
            || focalXLocation < 0 || firstRayAngleLocation < 0 || rayAngleStepLocation < 0
            || panoramaLocation < 0 || weaponFrameLocation < 0 || weaponRectLocation < 0
            || weaponViewportLocation < 0 || weaponHasAlphaLocation < 0) {
            throw std::runtime_error("Could not find the OpenGL composite shader uniforms.");
        }
        gl.useProgram(program);
        compositeSolarUniforms.locate(gl, program);
        gl.uniform1i(panoramaLocation, 1);
        gl.uniform1i(weaponFrameLocation, 2);
        gl.uniform1i(gl.getUniformLocation(program, "occlusionMap"), 5);
        occludedLocation = gl.getUniformLocation(program, "occluded");
        gl.uniform1i(gl.getUniformLocation(program, "airMap"), 12);
        airyLocation = gl.getUniformLocation(program, "airy");

        linkOcclusionProgram(resources);
        const auto occlusionProgram = resources.occlusionProgram.name;
        occlusionLocations = { gl.getUniformLocation(occlusionProgram, "depthRange"),
            gl.getUniformLocation(occlusionProgram, "lens"), gl.getUniformLocation(occlusionProgram, "reach") };
        gl.useProgram(occlusionProgram);
        gl.uniform1i(gl.getUniformLocation(occlusionProgram, "depthMap"), 0);
        linkAirPrograms();

        gl.genFramebuffers(1, &resources.worldFramebuffer);
        gl.bindFramebuffer(kFramebuffer, resources.worldFramebuffer);
        glGenTextures(1, &resources.worldColor);
        glBindTexture(GL_TEXTURE_2D, resources.worldColor);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl.framebufferTexture2D(kFramebuffer, kColorAttachment, GL_TEXTURE_2D, resources.worldColor, 0);
        const auto makeTarget = [&](GLuint& texture, GLenum attachment) {
            glGenTextures(1, &texture);
            glBindTexture(GL_TEXTURE_2D, texture);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            gl.framebufferTexture2D(kFramebuffer, attachment, GL_TEXTURE_2D, texture, 0);
        };
        makeTarget(resources.worldDepth, kDepthAttachment);
        gl.genFramebuffers(1, &resources.occlusionFramebuffer);
        gl.bindFramebuffer(kFramebuffer, resources.occlusionFramebuffer);
        makeTarget(resources.occlusion, kColorAttachment);
        gl.genFramebuffers(1, &resources.airFramebuffer);
        gl.bindFramebuffer(kFramebuffer, resources.airFramebuffer);
        makeTarget(resources.airLight, kColorAttachment);
        gl.genFramebuffers(1, &resources.particleFramebuffer);
        gl.bindFramebuffer(kFramebuffer, resources.particleFramebuffer);
        gl.framebufferTexture2D(kFramebuffer, kColorAttachment, GL_TEXTURE_2D, resources.worldColor, 0);

        gl.genFramebuffers(1, &resources.multisampleFramebuffer);
        gl.bindFramebuffer(kFramebuffer, resources.multisampleFramebuffer);
        gl.genRenderbuffers(static_cast<GLsizei>(resources.multisampleBuffers.size()), resources.multisampleBuffers.data());
        for (const auto [attachment, index] : { std::pair{ kColorAttachment, 0 }, { kDepthAttachment, 1 } }) {
            gl.bindRenderbuffer(kRenderbuffer, resources.multisampleBuffers[index]);
            gl.framebufferRenderbuffer(kFramebuffer, attachment, kRenderbuffer, resources.multisampleBuffers[index]);
        }
        gl.genFramebuffers(1, &resources.frameFramebuffer);
        gl.bindFramebuffer(kFramebuffer, resources.frameFramebuffer);
        gl.genRenderbuffers(1, &resources.frameColor);
        gl.bindRenderbuffer(kRenderbuffer, resources.frameColor);
        gl.framebufferRenderbuffer(kFramebuffer, kColorAttachment, kRenderbuffer, resources.frameColor);
        gl.bindFramebuffer(kFramebuffer, 0);

        gl.genSamplers(1, &resources.surfaceSampler);
        gl.samplerParameteri(resources.surfaceSampler, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        gl.samplerParameteri(resources.surfaceSampler, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        GLint anisotropy = 0; // Keeps floors sharp at grazing angles. Stays zero when unsupported.
        glGetIntegerv(kMaxTextureMaxAnisotropy, &anisotropy);
        if (glGetError() == GL_NO_ERROR && anisotropy > 1) {
            gl.samplerParameteri(resources.surfaceSampler, kTextureMaxAnisotropy, std::min(anisotropy, 8));
        }

        gl.genVertexArrays(1, &resources.vertexArray);
        gl.bindVertexArray(resources.vertexArray);
        gl.genBuffers(static_cast<GLsizei>(resources.buffers.size()), resources.buffers.data());
        gl.bindBuffer(kArrayBuffer, resources.buffers[0]);
        gl.bindBuffer(kElementArrayBuffer, resources.buffers[1]);
        setVertexLayout(gl);

        gl.genVertexArrays(1, &resources.spriteVertexArray);
        gl.bindVertexArray(resources.spriteVertexArray);
        gl.genBuffers(1, &resources.spriteBuffer);
        gl.bindBuffer(kArrayBuffer, resources.spriteBuffer);
        setVertexLayout(gl);

        gl.genVertexArrays(1, &resources.particleVertexArray);
        gl.bindVertexArray(resources.particleVertexArray);
        gl.genBuffers(1, &resources.particleBuffer);
        gl.bindBuffer(kArrayBuffer, resources.particleBuffer);
        const auto attribute = [&](GLuint index, GLint size, std::size_t offset) {
            gl.enableVertexAttribArray(index);
            gl.vertexAttribPointer(index, size, GL_FLOAT, GL_FALSE, sizeof(air::Vertex), reinterpret_cast<const void*>(offset));
        };
        attribute(0, 3, offsetof(air::Vertex, at));
        attribute(1, 2, offsetof(air::Vertex, uv));
        attribute(2, 4, offsetof(air::Vertex, color));
        attribute(3, 4, offsetof(air::Vertex, look));

        gl.genVertexArrays(1, &resources.riggedVertexArray);
        gl.bindVertexArray(resources.riggedVertexArray);
        gl.genBuffers(static_cast<GLsizei>(resources.riggedBuffers.size()), resources.riggedBuffers.data());
        gl.bindBuffer(kArrayBuffer, resources.riggedBuffers[0]);
        gl.bindBuffer(kElementArrayBuffer, resources.riggedBuffers[1]);
        setRiggedVertexLayout(gl);

        glDisable(GL_DITHER);
        glEnable(GL_DEPTH_TEST);
        glEnable(GL_CULL_FACE);
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    }

    void linkAirPrograms()
    {
        linkProgram(gl, resources.particleProgram, air::particleVertexShader, air::particleFragmentShader);
        const auto particle = resources.particleProgram.name;
        const std::array particleNames{ "worldToClip", "depthRange", "nearFade", "haze", "hazeReach" };
        for (std::size_t i = 0; i < particleNames.size(); ++i) {
            particleLocations[i] = gl.getUniformLocation(particle, particleNames[i]);
        }
        gl.useProgram(particle);
        gl.uniform1i(gl.getUniformLocation(particle, "depthMap"), 0);
        gl.uniform1i(gl.getUniformLocation(particle, "noiseMap"), 11);

        constexpr auto whole = R"(#version 330 core
const vec2 corners[3] = vec2[](vec2(-1, -1), vec2(3, -1), vec2(-1, 3));
void main() {
    gl_Position = vec4(corners[gl_VertexID], 0, 1);
}
)";
        const auto light = "#version 330 core\n#define MAX_BEAMS " + std::to_string(air::kMaxBeams) + air::lightFragmentShader;
        linkProgram(gl, resources.airProgram, whole, light.c_str());
        const auto program = resources.airProgram.name;
        const std::array names{ "depthRange", "lens", "roll", "eye", "rightward", "upward", "ahead", "cell", "time", "sunColor", "sunToward",
            "solarToClip", "beamCount", "beamFrom[0]", "beamToward[0]", "beamColor[0]", "beamShadow[0]" };
        static_assert(names.size() == std::tuple_size_v<decltype(airLocations)>);
        for (std::size_t i = 0; i < names.size(); ++i) {
            airLocations[i] = gl.getUniformLocation(program, names[i]);
        }
        gl.useProgram(program);
        gl.uniform1i(gl.getUniformLocation(program, "depthMap"), 0);
        gl.uniform1i(gl.getUniformLocation(program, "solarShadowDepth"), 8);
        gl.uniform1i(gl.getUniformLocation(program, "noiseMap"), 11);
        gl.uniform1i(gl.getUniformLocation(program, "pointShadowMaps"), 3);
        gl.uniform1f(gl.getUniformLocation(program, "pointShadowScale"), 1.0f / (1.0f + 2.0f * kShadowMargin));

        const auto noise = air::makeNoise();
        glGenTextures(1, &resources.noise);
        gl.activeTexture(kTexture11);
        glBindTexture(GL_TEXTURE_2D, resources.noise);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, kRg16, air::kNoiseSize, air::kNoiseSize, 0, kRg, GL_UNSIGNED_SHORT, noise.data());
        gl.activeTexture(kTexture0);
    }

    // Sprite models share the world's static buffers. They have no world surface, so
    // only visible sprites draw them and the cached shadow maps do not include them.
    void appendSpriteModels(const WorldMap& map, WorldMesh& mesh)
    {
        spriteMeshes.clear();
        const auto append = [&](const std::shared_ptr<const WorldModelMesh>& asset) {
            if (!asset || spriteMeshes.contains(asset.get())) {
                return;
            }
            const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
            const auto firstIndex = mesh.indices.size();
            for (const auto& [position, normal, uv] : asset->vertices) {
                const auto light = 0.68f + 0.32f * std::clamp(
                    -0.45f * normal[0] + 0.8f * normal[1] - 0.4f * normal[2], 0.0f, 1.0f);
                mesh.vertices.push_back({ position[0], position[1], position[2], uv[0], uv[1], light });
            }
            for (const auto index : asset->indices) {
                mesh.indices.push_back(base + index);
            }
            spriteMeshes.emplace(asset.get(),
                WorldMeshSurface{ asset->textureKey, firstIndex, false, {}, asset->indices.size() });
        };
        for (const auto& [spriteSet, model] : map.getSpriteModels()) {
            if (!model->rig) {
                append(model->mesh);
            }
            for (const auto& [animation, poses] : model->animations) {
                for (const auto& pose : poses) {
                    append(pose);
                }
            }
            for (const auto& fragment : model->fragments) {
                append(fragment.mesh);
            }
        }
    }

    void uploadRiggedModels(const WorldMap& map)
    {
        riggedMeshes.clear();
        shadowPatches.clear();
        std::vector<RiggedVertex> vertices;
        std::vector<std::uint32_t> indices;
        for (const auto& [spriteSet, model] : map.getSpriteModels()) {
            if (!model->rig || riggedMeshes.contains(model->mesh.get())) {
                continue;
            }
            const auto& mesh = *model->mesh;
            const auto base = static_cast<std::uint32_t>(vertices.size());
            riggedMeshes.emplace(&mesh,
                WorldMeshSurface{ mesh.textureKey, indices.size(), false, {}, mesh.indices.size() });
            for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
                vertices.push_back({ mesh.vertices[i], model->rig->influences[i],
                    model->rig->occlusion.empty() ? 1.0f : model->rig->occlusion[i] });
            }
            shadowPatches.emplace(&mesh, findShadowPatches(mesh, *model->rig));
            for (const auto index : mesh.indices) {
                indices.push_back(base + index);
            }
        }
        gl.bindVertexArray(resources.riggedVertexArray);
        gl.bindBuffer(kArrayBuffer, resources.riggedBuffers[0]);
        gl.bufferData(kArrayBuffer, vertices.size() * sizeof(RiggedVertex), vertices.data(), kStaticDraw);
        gl.bindBuffer(kElementArrayBuffer, resources.riggedBuffers[1]);
        gl.bufferData(kElementArrayBuffer, indices.size() * sizeof(std::uint32_t), indices.data(), kStaticDraw);
    }

    static std::array<float, 4> sphereAround(const WorldMesh& mesh, const WorldMeshSurface& surface)
    {
        std::array<float, 3> low, high;
        low.fill(std::numeric_limits<float>::max());
        high.fill(std::numeric_limits<float>::lowest());
        for (std::size_t i = 0; i < surface.indexCount; ++i) {
            const auto& vertex = mesh.vertices[mesh.indices[surface.firstIndex + i]];
            const std::array point{ vertex.x, vertex.y, vertex.z };
            for (std::size_t axis = 0; axis < point.size(); ++axis) {
                low[axis] = std::min(low[axis], point[axis]);
                high[axis] = std::max(high[axis], point[axis]);
            }
        }
        return { 0.5f * (low[0] + high[0]), 0.5f * (low[1] + high[1]), 0.5f * (low[2] + high[2]),
            0.5f * std::hypot(high[0] - low[0], high[1] - low[1], high[2] - low[2]) };
    }

    void findInstruments(const WorldMap& map)
    {
        liveImages.clear();
        for (const auto& model : map.getModels()) {
            if (!model.mesh->material || !model.mesh->material->instruments) {
                continue;
            }
            const auto& material = *model.mesh->material;
            const auto* glow = map.getTexture(material.emissiveTexture);
            const auto* parts = map.getTexture(material.instruments->partsTexture);
            if (glow && parts && material.instruments->fits(*glow, *parts)) {
                liveImages.try_emplace(material.emissiveTexture, LiveImage{ material.instruments, *glow, {}, -1.0 });
            }
        }
    }

    // Redraws the displays a few times per second, unless they are too far away to read.
    void updateInstruments(const RenderSceneView& scene)
    {
        const InstrumentReadings resting;
        const auto& readings = scene.instruments ? *scene.instruments : resting;
        const auto time = readings[InstrumentReadings::Time];
        for (auto& [key, image] : liveImages) {
            if (image.drawnAt >= 0.0 && std::abs(time - image.drawnAt) < kInstrumentSeconds) {
                continue;
            }
            const auto [x, z] = scene.camera.getPosition();
            const auto reach = kInstrumentReach * scene.map.getCellDx();
            const bool readable = std::any_of(scene.map.getModels().begin(), scene.map.getModels().end(), [&](const auto& model) {
                return model.mesh->material && model.mesh->material->emissiveTexture == key
                    && (model.backdrop || std::hypot(model.x - x, model.y - z) < reach + model.height);
            });
            // The model of a landing is far from its place, but the camera is on board.
            if (image.drawnAt >= 0.0 && !readable && scene.modelPoses.empty()) {
                continue;
            }
            const auto* texture = loadWorldTexture(resources, scene.map, key);
            const auto* glow = scene.map.getTexture(key);
            const auto* parts = scene.map.getTexture(image.panel->partsTexture);
            if (!texture || !glow || !parts) {
                continue;
            }
            image.drawnAt = time;
            const auto windows = image.panel->draw(readings, *glow, *parts, image.canvas, image.looks);
            if (windows.empty()) {
                continue;
            }
            glBindTexture(GL_TEXTURE_2D, texture->name);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(image.canvas.width()));
            for (const auto& window : windows) {
                glTexSubImage2D(GL_TEXTURE_2D, 0, window.x, window.y, window.width, window.height, kBgra, GL_UNSIGNED_BYTE,
                    image.canvas.pixels() + static_cast<std::size_t>(window.y) * image.canvas.width() + window.x);
            }
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            gl.generateMipmap(GL_TEXTURE_2D);
        }
    }

    static bool isBackdrop(const WorldMap& map, const WorldMeshSurface& surface)
    {
        return surface.modelIndex && map.getModels()[*surface.modelIndex].backdrop;
    }

    void uploadWorld(const WorldMap& map)
    {
        auto mesh = WorldMeshBuilder{}.build(map);
        cachedSolarMinute.reset();
        // The scenery around the map casts no shadows, so it does not widen their volume.
        backdropReach = 0.0f;
        auto bottom = std::numeric_limits<float>::max();
        auto top = std::numeric_limits<float>::lowest();
        for (const auto& surface : mesh.surfaces) {
            const bool backdrop = isBackdrop(map, surface);
            for (std::size_t i = 0; i < surface.indexCount; ++i) {
                const auto& vertex = mesh.vertices[mesh.indices[surface.firstIndex + i]];
                if (backdrop) {
                    backdropReach = std::max(backdropReach, std::hypot(vertex.x, vertex.y, vertex.z));
                } else {
                    bottom = std::min(bottom, vertex.y);
                    top = std::max(top, vertex.y);
                }
            }
        }
        if (map.solarSkyMask() && bottom <= top) {
            // Leave room for the animated arrival above the rooftop geometry.
            top += 3.0f * map.getCellDy();
            solarBoundsCenter = { map.getMaxX() * 0.5f, (bottom + top) * 0.5f, map.getMaxY() * 0.5f };
            solarBoundsHalfExtents = { solarBoundsCenter[0], (top - bottom) * 0.5f, solarBoundsCenter[2] };
        }
        appendSpriteModels(map, mesh);
        uploadRiggedModels(map);
        resources.clearTextures();
        findInstruments(map);
        gl.bindVertexArray(resources.vertexArray);
        gl.bindBuffer(kArrayBuffer, resources.buffers[0]);
        gl.bufferData(kArrayBuffer,
            mesh.vertices.size() * sizeof(WorldMeshVertex), mesh.vertices.data(), kStaticDraw);
        gl.bindBuffer(kElementArrayBuffer, resources.buffers[1]);
        gl.bufferData(kElementArrayBuffer,
            mesh.indices.size() * sizeof(std::uint32_t), mesh.indices.data(), kStaticDraw);
        worldDraws.clear();
        worldDraws.reserve(mesh.surfaces.size());
        for (const auto& quad : mesh.surfaces) {
            const auto& first = mesh.vertices[mesh.indices[quad.firstIndex]];
            const auto& opposite = mesh.vertices[mesh.indices[quad.firstIndex + 2]];
            const auto distance = first.y == opposite.y ? ShadingDistance::Horizontal : ShadingDistance::Wall;
            worldDraws.push_back({ quad, (first.x + opposite.x) * 0.5f, (first.z + opposite.z) * 0.5f, distance,
                sphereAround(mesh, quad) });
        }
        // At equal depth, an opaque wall takes precedence over a transparent face.
        std::stable_partition(worldDraws.begin(), worldDraws.end(), [](const WorldDraw& draw) {
            return !draw.surface.cutout;
        });
        solidDoors.clear();
        for (const auto& draw : worldDraws) {
            if (isSolidDoor(map, draw.surface)) solidDoors.push_back({ &draw, isClosed(map, draw.surface) });
        }
        pointLights.clear();
        GLint casters = 0;
        for (std::size_t index = 0; index < map.getModels().size(); ++index) {
            const auto& model = map.getModels()[index];
            if (const auto& light = model.light) {
                const auto y = map.modelBaseHeight(model) + model.height * light->heightFraction;
                pointLights.push_back({
                    { static_cast<float>(model.x), static_cast<float>(y), static_cast<float>(model.y),
                        static_cast<float>(light->range) },
                    { light->color[0], light->color[1], light->color[2], static_cast<float>(light->intensity) },
                    -1, light->range >= 1.0 ? casters++ : -1, index
                });
            }
        }
        for (const auto& beam : map.beams()) {
            if (beam.light > 0.0f) {
                pointLights.push_back({ { beam.at[0], beam.at[1], beam.at[2], beam.reach * 1.3f },
                    { beam.color[0], beam.color[1], beam.color[2], beam.light }, -1, casters++ });
            }
        }
        world = &map;
    }

    // The poses of the scene, and those of the leaves of the doors.
    void collectPoses(const RenderSceneView& scene)
    {
        poses.assign(scene.modelPoses.begin(), scene.modelPoses.end());
        const auto& models = scene.map.getModels();
        for (std::size_t index = 0; index < models.size(); ++index) {
            const auto& leaf = models[index];
            if (leaf.swingDegrees == 0.0) continue;
            const auto angle = scene.map.leafAngle(leaf) * std::numbers::pi / 180.0;
            const auto c = static_cast<float>(std::cos(angle));
            const auto s = static_cast<float>(std::sin(angle));
            const auto x = static_cast<float>(leaf.x);
            const auto z = static_cast<float>(leaf.y);
            poses.push_back({ index, { c, 0, s, 0, 0, 1, 0, 0, -s, 0, c, 0, x - c * x + s * z, 0, z - s * x - c * z, 1 } });
        }
        // What somebody has stepped on folds up. Then its remains come from below the floor and settle.
        for (const auto& object : scene.map.crushables()) {
            if (!object.seconds) continue;
            using Crushable = WorldMap::Crushable;
            const auto buried = static_cast<float>(Crushable::kBuriedCells * scene.map.getCellDy());
            const bool folded = *object.seconds >= Crushable::kFoldSeconds;
            const auto fold = static_cast<float>((std::min)(1.0, *object.seconds / Crushable::kFoldSeconds));
            const auto settled = static_cast<float>(std::clamp(
                (*object.seconds - Crushable::kFoldSeconds) / Crushable::kSettleSeconds, 0.0, 1.0));
            const auto place = [&](std::size_t index, float wide, float high, float lift) {
                const auto& model = models[index];
                const auto x = static_cast<float>(model.x), z = static_cast<float>(model.y);
                const auto base = static_cast<float>(scene.map.modelBaseHeight(model));
                poses.push_back({ index, { wide, 0, 0, 0, 0, high, 0, 0, 0, 0, wide, 0,
                    x - wide * x, base - high * base + lift, z - wide * z, 1 } });
            };
            place(object.model, 1.0f + 0.12f * fold, 1.0f - 0.68f * fold * fold, folded ? -buried : 0.0f);
            place(object.remains, 1.0f, 1.0f + 0.7f * (1.0f - settled) * (1.0f - settled), folded ? buried : 0.0f);
        }
    }

    // A door that lets no light through while it is closed. Doors of glass or bars, and leaves that swing, are not among them.
    static bool isSolidDoor(const WorldMap& map, const WorldMeshSurface& surface)
    {
        if (!surface.wallFace || !surface.wallFace->door) return false;
        const auto* image = map.getTexture(surface.textureKey);
        if (!image || image->empty()) return false;
        if (!image->hasAlpha()) return true;
        constexpr std::uint32_t kSteps = 16;
        std::uint32_t opaque = 0;
        for (std::uint32_t row = 0; row < kSteps; ++row) {
            for (std::uint32_t column = 0; column < kSteps; ++column) {
                const auto pixel = image->getPixel((2 * column + 1) * image->width() / (2 * kSteps), (2 * row + 1) * image->height() / (2 * kSteps));
                opaque += pixel >> 24 > 127;
            }
        }
        return opaque * 10 >= kSteps * kSteps * 9;
    }

    static bool isClosed(const WorldMap& map, const WorldMeshSurface& surface)
    {
        return map.doorOpenAmountAt(surface.wallFace->row, surface.wallFace->column) < 0.05;
    }

    // A door that opens or closes changes the shadows of the lamps around it.
    void followDoors(const WorldMap& map)
    {
        for (auto& door : solidDoors) {
            const bool closed = isClosed(map, door.draw->surface);
            if (door.closed == closed) continue;
            door.closed = closed;
            const auto& [x, y, z, radius] = door.draw->sphere;
            for (const auto& light : pointLights) {
                const auto& [lampX, lampY, lampZ, range] = light.positionRange;
                if (light.caster >= 0 && std::hypot(x - lampX, y - lampY, z - lampZ) < range + radius) {
                    std::replace(shadowOwners.begin(), shadowOwners.end(), light.caster, -1);
                }
            }
        }
    }

    // Every shadow map is out of date, because the map or what moves in it has changed.
    void forgetPointShadows()
    {
        movingModels.clear();
        for (const auto& pose : poses) {
            movingModels.push_back(pose.modelIndex);
        }
        shadowOwners.assign(std::min(kMaxPointLights, static_cast<std::size_t>(std::count_if(pointLights.begin(), pointLights.end(),
            [](const GpuPointLight& light) { return light.caster >= 0; }))), -1);
    }

    // A level can have more lamps than shadow maps. The maps go to the lamps of this picture, and stay with them while they can.
    void updatePointShadows(const WorldMap& map)
    {
        followDoors(map);
        std::array<bool, kMaxPointLights> kept{};
        for (auto& light : frameLights) {
            if (light.caster < 0) continue;
            const auto owner = std::find(shadowOwners.begin(), shadowOwners.end(), light.caster);
            if (owner == shadowOwners.end()) continue;
            light.shadow = static_cast<GLint>(owner - shadowOwners.begin());
            kept[static_cast<std::size_t>(light.shadow)] = true;
        }
        bool ready = false;
        std::size_t next = 0;
        for (auto& light : frameLights) {
            if (light.caster < 0 || light.shadow >= 0) continue;
            while (kept[next]) ++next;
            if (!ready) prepareShadowMaps(static_cast<GLsizei>(shadowOwners.size()));
            ready = true;
            light.shadow = static_cast<GLint>(next);
            shadowOwners[next] = light.caster;
            kept[next] = true;
            renderPointShadow(light);
        }
        if (ready) glEnable(GL_CULL_FACE);
    }

    const ModelPose* findPose(const WorldMeshSurface& surface) const
    {
        if (!surface.modelIndex) return nullptr;
        const auto pose = std::find_if(poses.begin(), poses.end(),
            [&](const auto& entry) { return entry.modelIndex == *surface.modelIndex; });
        return pose == poses.end() ? nullptr : &*pose;
    }

    void updateSolarShadow(const RenderSceneView& scene, int minute, const solar::Sun& sun)
    {
        if (cachedSolarMinute == minute && std::equal(poses.begin(), poses.end(), solarPoses.begin(), solarPoses.end(),
                [](const auto& a, const auto& b) { return a.modelIndex == b.modelIndex && a.transform == b.transform; })) {
            return;
        }

        gl.activeTexture(kTexture8);
        if (!resources.solarShadowDepth) {
            linkSolarShadowProgram(resources);
            const auto program = resources.solarShadowProgram.name;
            solarShadowMatrixLocation = gl.getUniformLocation(program, "lightToClip");
            solarShadowModelLocation = gl.getUniformLocation(program, "modelTransform");
            gl.genFramebuffers(1, &resources.solarShadowFramebuffer);
            glGenTextures(1, &resources.solarShadowDepth);
            glBindTexture(GL_TEXTURE_2D, resources.solarShadowDepth);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, kTextureCompareMode, kCompareRefToTexture);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, kClampToEdge);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, kClampToEdge);
            glTexImage2D(GL_TEXTURE_2D, 0, kDepthComponent24, kSolarShadowSize, kSolarShadowSize,
                0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
            gl.bindFramebuffer(kFramebuffer, resources.solarShadowFramebuffer);
            gl.framebufferTexture2D(kFramebuffer, kDepthAttachment, GL_TEXTURE_2D, resources.solarShadowDepth, 0);
            glDrawBuffer(GL_NONE);
            glReadBuffer(GL_NONE);
            if (gl.checkFramebufferStatus(kFramebuffer) != kFramebufferComplete) {
                throw std::runtime_error("Could not allocate the OpenGL solar shadow map.");
            }
        }
        gl.activeTexture(kTexture0);
        gl.bindFramebuffer(kFramebuffer, resources.solarShadowFramebuffer);
        gl.bindVertexArray(resources.vertexArray);
        glViewport(0, 0, kSolarShadowSize, kSolarShadowSize);
        glClear(GL_DEPTH_BUFFER_BIT);
        glDisable(GL_CULL_FACE);
        gl.useProgram(resources.solarShadowProgram.name);
        solarToClip = solar::shadowMatrix(sun.direction, solarBoundsCenter, solarBoundsHalfExtents);
        gl.uniformMatrix4fv(solarShadowMatrixLocation, 1, GL_FALSE, solarToClip.data());
        gl.uniformMatrix4fv(solarShadowModelLocation, 1, GL_FALSE, kIdentityModelTransform.data());
        for (const auto& draw : worldDraws) {
            const auto& surface = draw.surface;
            if (surface.cutout || !surface.textureKey || MapCell::isTransparentTexture(surface.textureKey)
                || (surface.wallFace && surface.wallFace->door) || isBackdrop(scene.map, surface)) {
                continue;
            }
            const auto* pose = findPose(surface);
            if (pose) gl.uniformMatrix4fv(solarShadowModelLocation, 1, GL_FALSE, pose->transform.data());
            drawSurface(surface);
            if (pose) gl.uniformMatrix4fv(solarShadowModelLocation, 1, GL_FALSE, kIdentityModelTransform.data());
        }
        glEnable(GL_CULL_FACE);
        cachedSolarMinute = minute;
        solarPoses = poses;
    }

    void prepareShadowMaps(GLsizei lamps)
    {
        gl.activeTexture(kTexture3);
        if (!resources.shadowMaps) {
            linkShadowProgram(resources);
            shadowMatrixLocation = gl.getUniformLocation(resources.shadowProgram.name, "lightToClip");
            shadowSourceLocation = gl.getUniformLocation(resources.shadowProgram.name, "lightPositionRange");
            gl.genFramebuffers(1, &resources.shadowFramebuffer);
            glGenTextures(1, &resources.shadowMaps);
            glBindTexture(kTexture2DArray, resources.shadowMaps);
            glTexParameteri(kTexture2DArray, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(kTexture2DArray, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(kTexture2DArray, GL_TEXTURE_WRAP_S, kClampToEdge);
            glTexParameteri(kTexture2DArray, GL_TEXTURE_WRAP_T, kClampToEdge);
            glTexParameteri(kTexture2DArray, kTextureCompareMode, kCompareRefToTexture);
        }
        glBindTexture(kTexture2DArray, resources.shadowMaps);
        if (shadowLamps != lamps) {
            gl.texImage3D(kTexture2DArray, 0, kDepthComponent24, kShadowSize, kShadowSize, lamps * 6,
                0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
            shadowLamps = lamps;
        }
        gl.activeTexture(kTexture0);
        gl.bindVertexArray(resources.vertexArray);
        gl.bindFramebuffer(kFramebuffer, resources.shadowFramebuffer);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        glViewport(0, 0, kShadowSize, kShadowSize);
        glDisable(GL_CULL_FACE);
        gl.useProgram(resources.shadowProgram.name);
    }

    void renderPointShadow(const GpuPointLight& light)
    {
        const auto& [lampX, lampY, lampZ, range] = light.positionRange;
        shadowCasters.clear();
        for (const auto& draw : worldDraws) {
            const auto& surface = draw.surface;
            // Opaque walls still cast a static shadow when their material is animated.
            const bool solid = !surface.cutout && surface.textureKey != 0
                && !MapCell::isTransparentTexture(surface.textureKey);
            const bool door = surface.wallFace && surface.wallFace->door;
            const bool closedDoor = door && std::any_of(solidDoors.begin(), solidDoors.end(),
                [&draw](const SolidDoor& entry) { return entry.draw == &draw && entry.closed; });
            // Posed geometry is excluded from the cached shadow until it settles.
            const bool moving = surface.modelIndex && std::find(movingModels.begin(), movingModels.end(),
                *surface.modelIndex) != movingModels.end();
            const auto& [x, y, z, radius] = draw.sphere;
            if ((closedDoor || (solid && !door)) && surface.modelIndex != light.emitter && !moving && !isBackdrop(*world, surface)
                && std::hypot(x - lampX, y - lampY, z - lampZ) < range + radius) {
                shadowCasters.push_back(&draw);
            }
        }
        gl.uniform4fv(shadowSourceLocation, 1, light.positionRange.data());
        for (GLenum face = 0; face < 6; ++face) {
            gl.framebufferTextureLayer(kFramebuffer, kDepthAttachment, resources.shadowMaps, 0,
                light.shadow * 6 + static_cast<GLint>(face));
            if (gl.checkFramebufferStatus(kFramebuffer) != kFramebufferComplete) {
                throw std::runtime_error("Could not allocate the OpenGL point-light shadow map.");
            }
            glClear(GL_DEPTH_BUFFER_BIT);
            const auto matrix = shadowFaceMatrix(light.positionRange, face);
            gl.uniformMatrix4fv(shadowMatrixLocation, 1, GL_FALSE, matrix.data());
            const std::array ahead{ matrix[3], matrix[7], matrix[11] };
            for (const auto* draw : shadowCasters) {
                const auto& [x, y, z, radius] = draw->sphere;
                // Skips what lies behind the lamp as this face looks.
                if (ahead[0] * (x - lampX) + ahead[1] * (y - lampY) + ahead[2] * (z - lampZ) > -radius) {
                    drawSurface(draw->surface);
                }
            }
        }
    }

    void setViewWeapon(const RenderSceneView& scene, int width, int height, bool panoramic)
    {
        const auto viewportWidth = panoramic ? width : std::min(width, scene.camera.getXProjRes());
        const auto viewportHeight = panoramic ? height : std::min(height, scene.camera.getYProjRes());
        const auto placement = scene.viewWeapon
            ? scene.viewWeapon->framePlacement(viewportWidth, viewportHeight)
            : std::nullopt;
        if (!placement) {
            gl.uniform4i(weaponRectLocation, 0, 0, 0, 0);
            return;
        }
        const auto& [texture, x, y, weaponWidth, weaponHeight] = *placement;
        gl.activeTexture(kTexture2);
        resources.bindWeaponTexture(texture);
        gl.activeTexture(kTexture0);
        gl.uniform4i(weaponRectLocation, x, y, weaponWidth, weaponHeight);
        gl.uniform2i(weaponViewportLocation, viewportWidth, viewportHeight);
        gl.uniform1i(weaponHasAlphaLocation, texture->hasAlpha());
    }

    void measureOcclusion(const RenderSceneView& scene, const CameraProjection& projection, int width, int height)
    {
        gl.bindFramebuffer(kFramebuffer, resources.occlusionFramebuffer);
        glViewport(0, 0, (width + 1) / 2, (height + 1) / 2);
        gl.useProgram(resources.occlusionProgram.name);
        gl.bindVertexArray(resources.vertexArray);
        glBindTexture(GL_TEXTURE_2D, resources.worldDepth);
        gl.uniform2f(occlusionLocations[0], kNearPlane, farPlaneOf(scene.map, backdropReach));
        gl.uniform3f(occlusionLocations[1], projection.focalX, projection.focalY, projection.horizon);
        gl.uniform1f(occlusionLocations[2], 0.26f * static_cast<float>(scene.map.getCellDx()));
        glDisable(GL_DEPTH_TEST);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glEnable(GL_DEPTH_TEST);
        glViewport(0, 0, width, height);
        gl.activeTexture(kTexture5);
        glBindTexture(GL_TEXTURE_2D, resources.occlusion);
        gl.activeTexture(kTexture0);
    }

    // The haze takes the color of the daylight.
    static std::array<GLfloat, 4> hazeOf(const WorldMap& map, const solar::Sun* sun)
    {
        const auto& haze = map.haze();
        if (haze.full <= 0.0f) {
            return {};
        }
        std::array<GLfloat, 4> result{ haze.color[0], haze.color[1], haze.color[2], haze.strength };
        for (std::size_t i = 0; sun && i < 3; ++i) {
            result[i] = std::min(1.0f, result[i] * std::sqrt(std::clamp(sun->ambient[i] + 0.5f * sun->direct[i], 0.0f, 1.0f)));
        }
        return result;
    }

    // The planes at the left, right, top and bottom of the picture. Points inside have a positive distance from each.
    void updateView(const std::array<GLfloat, 16>& clip, const RenderSceneView& scene, float focalY, int height)
    {
        for (std::size_t i = 0; i < viewPlanes.size(); ++i) {
            const auto axis = i / 2;
            const auto sign = i % 2 ? -1.0f : 1.0f;
            auto& plane = viewPlanes[i];
            for (std::size_t column = 0; column < 4; ++column) {
                plane[column] = clip[4 * column + 3] + sign * clip[4 * column + axis];
            }
            const auto length = std::hypot(plane[0], plane[1], plane[2]);
            for (auto& value : plane) {
                value /= length;
            }
        }
        const auto [x, z] = scene.camera.getPosition();
        eye = { static_cast<float>(x), static_cast<float>(scene.map.getCellDy() * scene.camera.getCenterProj()
            + scene.map.groundHeightAt(x, z)), static_cast<float>(z) };
        zoomedPixels = 0.5f * std::abs(focalY) * static_cast<float>(height);
        zoom = scene.viewWeapon ? static_cast<float>(scene.viewWeapon->zoom()) : 1.0f;
    }

    bool inView(const std::array<float, 4>& sphere) const noexcept
    {
        return std::all_of(viewPlanes.begin(), viewPlanes.end(), [&](const auto& plane) {
            return plane[0] * sphere[0] + plane[1] * sphere[1] + plane[2] * sphere[2] + plane[3] > -sphere[3];
        });
    }

    // Leaves out what is outside the picture, smaller than a pixel, or a detail too far away to matter.
    bool worthDrawing(const WorldMap& map, const WorldMeshSurface& surface, const std::array<float, 4>& sphere) const
    {
        if (!inView(sphere)) {
            return false;
        }
        if (!surface.modelIndex) {
            return true;
        }
        const auto away = std::hypot(sphere[0] - eye[0], sphere[1] - eye[1], sphere[2] - eye[2]) - sphere[3];
        const auto limit = static_cast<float>(map.getModels()[*surface.modelIndex].visibleDistance);
        return (limit <= 0.0f || away < limit * zoom) && (away <= 0.0f || sphere[3] * zoomedPixels > away);
    }

    void compositeFrame(const RenderSceneView& scene, const CameraProjection& projection,
        int width, int height, bool panoramic, const solar::Sun* sun)
    {
        gl.bindFramebuffer(kFramebuffer, resources.frameFramebuffer);
        gl.useProgram(resources.compositeProgram.name);
        compositeSolarUniforms.update(gl, sun, cloudsOf(scene));
        gl.bindVertexArray(resources.vertexArray);
        const auto* panorama = loadWorldTexture(resources, scene.map, MapCell::TRANSPARENT_TEXTURE_KEY);
        gl.activeTexture(kTexture1);
        glBindTexture(GL_TEXTURE_2D, panorama ? panorama->name : 0);
        gl.activeTexture(kTexture0);
        glBindTexture(GL_TEXTURE_2D, resources.worldColor);

        gl.uniform1i(occludedLocation, ambientOcclusion && panoramic);
        gl.uniform1i(airyLocation, airy);
        gl.uniform1i(hasPanoramaLocation, panorama != nullptr);
        const auto haze = hazeOf(scene.map, sun);
        gl.uniform4fv(skyHazeLocation, 1, haze.data());
        gl.uniform1i(panorama360Location, scene.map.panorama360());
        gl.uniform2f(panoramaVerticalLocation, projection.focalY, projection.horizon);
        gl.uniform3f(cameraRollLocation, std::cos(projection.roll), std::sin(projection.roll), projection.aspect);
        gl.uniform2f(cameraPitchLocation, projection.pitchCosine, projection.pitchSine);
        const auto& camera = scene.camera;
        gl.uniform1i(rayOffsetLocation, camera.getAlpha() + (panoramic ? camera.degHalfVisual() : 0));
        gl.uniform1i(projectionWidthLocation, camera.getXProjRes());
        gl.uniform1i(projectionHeightLocation, camera.getYProjRes());
        gl.uniform1i(panoramicLocation, panoramic);
        gl.uniform1f(radiansPerRayLocation, static_cast<float>(2.0 * std::numbers::pi / camera.deg360()));
        gl.uniform1f(focalXLocation, projection.focalX);
        gl.uniform1f(firstRayAngleLocation, projection.firstRayAngle);
        gl.uniform1f(rayAngleStepLocation, projection.rayAngleStep);
        setViewWeapon(scene, width, height, panoramic);
        glDisable(GL_DEPTH_TEST);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glEnable(GL_DEPTH_TEST);
    }

    // Gunfire lights up the shooter and the room for an instant.
    void addMuzzleLights(const WorldMap& map, const Sprite& sprite, std::vector<GpuPointLight>& lights) const
    {
        const auto patches = shadowPatches.find(sprite.model->mesh.get());
        if (patches == shadowPatches.end() || patches->second.flashes.empty()) {
            return;
        }
        const auto bones = sprite.modelPose();
        const auto transform = placeModel(map, sprite);
        for (const auto& flash : patches->second.flashes) {
            if (bones[flash.bone] == SpriteModelRig::Bone{}) {
                continue;
            }
            const auto at = SpriteModelRig::transform(bones[flash.bone], flash.center);
            const auto& [red, green, blue] = sprite.model->rig->flashColor;
            GpuPointLight light{ { 0, 0, 0, map.getCellDx() * 2.4f }, { red, green, blue, 1.5f } };
            for (std::size_t axis = 0; axis < 3; ++axis) {
                light.positionRange[axis] = transform[axis] * at[0] + transform[4 + axis] * at[1]
                    + transform[8 + axis] * at[2] + transform[12 + axis];
            }
            lights.push_back(light);
        }
    }

    static void addPlasmaLights(const WorldMap& map, const Plasma& plasma, std::vector<GpuPointLight>& lights)
    {
        const auto add = [&](const Plasma::Point& at, float cells, float intensity) {
            lights.push_back({ { static_cast<float>(at[0]), static_cast<float>(at[1]), static_cast<float>(at[2]),
                map.getCellDx() * cells }, { 0.22f, 1.0f, 0.46f, intensity } });
        };
        const auto fire = [&](const Plasma::Point& at, float cells, float intensity) {
            add(at, cells, intensity);
            lights.back().colorIntensity = { 1.0f, 0.56f, 0.20f, intensity };
        };
        const auto glow = [&](const Plasma::Point& at, const Plasma::Point& color, float cells, float intensity) {
            add(at, cells, intensity);
            lights.back().colorIntensity = { static_cast<float>(color[0]) + 0.05f, static_cast<float>(color[1]), static_cast<float>(color[2]) + 0.04f, intensity };
        };
        for (const auto& bolt : plasma.bolts) {
            bolt.missile() ? fire(bolt.at, 2.2f, 1.3f) : glow(bolt.at, bolt.color, 1.8f, 1.1f);
        }
        for (const auto& burst : plasma.bursts) {
            if (burst.blast > 0.0) {
                // A flash, then the glow of the fire.
                const auto age = static_cast<float>(burst.age);
                const auto left = std::max(0.0f, 1.0f - age / static_cast<float>(Plasma::kBlastSeconds));
                if (left > 0.0f) {
                    fire(burst.at, 5.5f, 4.5f * std::exp(-9.0f * age) + 2.4f * left * left * (1.0f + 0.25f * std::sin(age * 47.0f)));
                }
                continue;
            }
            glow(burst.at, burst.color, 2.4f, 1.8f * static_cast<float>(1.0 - burst.age / Plasma::kBurstSeconds));
        }
    }

    static float inverseDepthShading(const OpenGLLighting& lighting)
    {
        return lighting.depthShading > 0.0 ? static_cast<float>(1.0 / std::max(1.0, lighting.depthShading)) : 0.0f;
    }

    static double runningSeconds(const RenderSceneView& scene) noexcept
    {
        return scene.instruments ? (*scene.instruments)[InstrumentReadings::Time] : 0.0;
    }

    static std::array<GLfloat, 4> cloudsOf(const RenderSceneView& scene)
    {
        const auto& clouds = scene.map.clouds();
        if (clouds.most <= 0.0f) {
            return { -1.0f, 0.0f, 0.0f, 0.0f };
        }
        const auto time = runningSeconds(scene);
        return { air::cloudCover(clouds, time), static_cast<float>(std::fmod(time * 0.0016, 64.0)), static_cast<float>(std::fmod(time * 0.0007, 64.0)),
            1.0f / (16.0f * static_cast<float>(scene.map.getCellDx())) };
    }

    static float sceneSeconds(const RenderSceneView& scene) noexcept
    {
        // The noise of the shader needs small numbers.
        return scene.instruments ? static_cast<float>(std::fmod((*scene.instruments)[InstrumentReadings::Time], 600.0)) : 0.0f;
    }

    // The light of a fire is never still.
    static float flicker(const RenderSceneView& scene, std::size_t modelIndex)
    {
        const auto& flames = scene.map.getModels()[modelIndex].mesh->flames;
        if (flames.empty()) {
            return 1.0f;
        }
        const auto time = sceneSeconds(scene);
        const auto own = static_cast<float>(modelIndex % 97) * 1.7f;
        const auto wave = 0.45f * std::sin(time * 9.1f + own) + 0.33f * std::sin(time * 14.7f + own * 2.3f)
            + 0.22f * std::sin(time * 23.9f + own * 3.1f);
        return 1.0f + (flames.front().steady ? 0.06f : 0.20f) * wave;
    }

    static bool floats(const Sprite& sprite) noexcept
    {
        return sprite.visible && sprite.scale * sprite.growth > 0.0 && sprite.model && sprite.model->mesh
            && sprite.model->hover && sprite.model->rig && sprite.activeAnimation != "death";
    }

    // The jet below a floating machine that moves.
    static void addThrusterLight(const WorldMap& map, const Sprite& sprite, std::vector<GpuPointLight>& lights)
    {
        const auto place = placeModel(map, sprite);
        const auto thrust = static_cast<float>(std::min(sprite.thrust, 1.0));
        const auto wave = 1.0f + 0.07f * std::sin(static_cast<float>(std::fmod(sprite.modelClockSeconds, 60.0)) * 41.0f);
        lights.push_back({ { place[12] + 0.04f * place[4], place[13] + 0.04f * place[5], place[14] + 0.04f * place[6],
            map.getCellDx() * (0.9f + 0.6f * thrust) }, { 0.30f, 0.72f, 1.0f, 1.5f * thrust * wave } });
    }

    // The nearest machines take the shadows, each for the lamps that reach it best.
    void updateFloatingShadows(const RenderSceneView& scene, const solar::Sun* sun)
    {
        floatingShadows.clear();
        const auto [cameraX, cameraZ] = scene.camera.getPosition();
        const auto cell = static_cast<float>(scene.map.getCellDx());
        std::vector<std::pair<double, const Sprite*>> casters;
        for (const auto& sprite : scene.sprites) {
            const auto away = std::hypot(sprite.x - cameraX, sprite.y - cameraZ);
            if (floats(sprite) && away < 14.0 * cell) casters.push_back({ away, &sprite });
        }
        std::sort(casters.begin(), casters.end());
        for (const auto& [away, sprite] : casters) {
            const auto placement = placeModel(scene.map, *sprite);
            const auto size = static_cast<float>(sprite->scale * sprite->growth) * sprite->model->scale;
            const std::array center{ placement[12] + 0.5f * placement[4], placement[13] + 0.5f * placement[5],
                placement[14] + 0.5f * placement[6] };
            const auto radius = 0.75f * size;
            std::vector<FloatingShadow> found;
            if (sun && sun->direct[0] > 0.0f) {
                auto shadow = floatingShadowFrom({ static_cast<float>(sun->direction[0]), static_cast<float>(sun->direction[1]),
                    static_cast<float>(sun->direction[2]) }, true, center, radius);
                shadow.shape[2] = 0.02f; // Wider than the real sun, like the edges of its other shadows.
                found.push_back(shadow);
            }
            std::vector<std::pair<float, std::size_t>> lamps;
            for (std::size_t i = 0; i < frameLights.size(); ++i) {
                const auto& [x, y, z, range] = frameLights[i].positionRange;
                const auto distance = std::hypot(x - center[0], y - center[1], z - center[2]);
                const auto left = 1.0f - distance * distance / (range * range);
                const auto strength = left > 0.0f ? frameLights[i].colorIntensity[3] * left * left : 0.0f;
                if (distance > 1.4f * radius && strength > 0.02f) lamps.push_back({ -strength, i });
            }
            std::sort(lamps.begin(), lamps.end());
            for (const auto& [strength, i] : lamps) {
                if (found.size() == 4) break;
                const auto& at = frameLights[i].positionRange;
                auto shadow = floatingShadowFrom({ at[0], at[1], at[2] }, false, center, radius);
                shadow.light = static_cast<GLint>(i);
                shadow.shape[2] = 0.07f * cell;
                found.push_back(shadow);
            }
            const auto bones = found.empty() ? std::vector<SpriteModelRig::Bone>{} : sprite->modelPose();
            for (const auto& shadow : found) {
                if (floatingShadows.size() == kMaxFloatingShadows) return;
                drawFloatingShadow(shadow, *sprite, placement, bones);
            }
        }
    }

    void drawFloatingShadow(const FloatingShadow& shadow, const Sprite& sprite, const std::array<float, 16>& placement,
        const std::vector<SpriteModelRig::Bone>& bones)
    {
        const auto surface = riggedMeshes.find(sprite.model->mesh.get());
        if (surface == riggedMeshes.end()) return;
        if (!resources.floatingShadowMaps) {
            linkFloatingShadowProgram(resources);
            const auto program = resources.floatingShadowProgram.name;
            casterToClipLocation = gl.getUniformLocation(program, "lightToClip");
            casterModelLocation = gl.getUniformLocation(program, "modelTransform");
            casterBonesLocation = gl.getUniformLocation(program, "bones[0]");
            gl.genFramebuffers(1, &resources.floatingShadowFramebuffer);
            glGenTextures(1, &resources.floatingShadowMaps);
            gl.activeTexture(kTexture10);
            glBindTexture(kTexture2DArray, resources.floatingShadowMaps);
            glTexParameteri(kTexture2DArray, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(kTexture2DArray, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(kTexture2DArray, GL_TEXTURE_WRAP_S, kClampToEdge);
            glTexParameteri(kTexture2DArray, GL_TEXTURE_WRAP_T, kClampToEdge);
            glTexParameteri(kTexture2DArray, kTextureCompareMode, kCompareRefToTexture);
            gl.texImage3D(kTexture2DArray, 0, kDepthComponent24, kFloatingShadowSize, kFloatingShadowSize,
                static_cast<GLsizei>(kMaxFloatingShadows), 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
            gl.activeTexture(kTexture0);
        }
        gl.bindFramebuffer(kFramebuffer, resources.floatingShadowFramebuffer);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        gl.framebufferTextureLayer(kFramebuffer, kDepthAttachment, resources.floatingShadowMaps, 0,
            static_cast<GLint>(floatingShadows.size()));
        if (gl.checkFramebufferStatus(kFramebuffer) != kFramebufferComplete) {
            throw std::runtime_error("Could not allocate the OpenGL shadow map of a floating machine.");
        }
        glViewport(0, 0, kFloatingShadowSize, kFloatingShadowSize);
        glClear(GL_DEPTH_BUFFER_BIT);
        glDisable(GL_CULL_FACE);
        gl.useProgram(resources.floatingShadowProgram.name);
        gl.uniformMatrix4fv(casterToClipLocation, 1, GL_FALSE, shadow.toClip.data());
        gl.uniformMatrix4fv(casterModelLocation, 1, GL_FALSE, placement.data());
        gl.uniformMatrix4x3fv(casterBonesLocation, static_cast<GLsizei>(bones.size()), GL_FALSE, bones.front().data());
        gl.bindVertexArray(resources.riggedVertexArray);
        drawSurface(surface->second);
        gl.bindVertexArray(resources.vertexArray);
        glEnable(GL_CULL_FACE);
        floatingShadows.push_back(shadow);
    }

    void setFloatingShadows()
    {
        const auto count = static_cast<GLsizei>(floatingShadows.size());
        gl.uniform1i(floatingShadowCountLocation, count);
        if (count == 0) return;
        std::array<GLint, kMaxFloatingShadows> owners{};
        std::array<GLfloat, kMaxFloatingShadows * 16> matrices{};
        std::array<GLfloat, kMaxFloatingShadows * 4> shapes{};
        for (std::size_t i = 0; i < floatingShadows.size(); ++i) {
            const auto& shadow = floatingShadows[i];
            owners[i] = shadow.light;
            std::copy(shadow.toClip.begin(), shadow.toClip.end(), matrices.begin() + static_cast<std::ptrdiff_t>(i * 16));
            std::copy(shadow.shape.begin(), shadow.shape.end(), shapes.begin() + static_cast<std::ptrdiff_t>(i * 4));
        }
        gl.uniform1iv(floatingShadowLightLocation, count, owners.data());
        gl.uniformMatrix4fv(floatingShadowToClipLocation, count, GL_FALSE, matrices.data());
        gl.uniform4fv(floatingShadowShapeLocation, count, shapes.data());
        gl.activeTexture(kTexture10);
        glBindTexture(kTexture2DArray, resources.floatingShadowMaps);
        gl.activeTexture(kTexture0);
    }

    void setLighting(const RenderSceneView& scene, OpenGLLighting lighting)
    {
        const auto [x, z] = scene.camera.getPosition();
        const auto wallMinimum = std::max(1.0, std::min(scene.map.getCellDx(), scene.map.getCellDy()) / 16.0);
        gl.uniform2f(cameraXZLocation, static_cast<float>(x), static_cast<float>(z));
        gl.uniform1f(cameraHeightLocation, static_cast<float>(
            scene.map.getCellDy() * scene.camera.getCenterProj() + scene.map.groundHeightAt(x, z)));
        gl.uniform1f(brightnessLocation, static_cast<float>(std::clamp(lighting.brightness, 0.05, 2.0)));
        std::array<GLfloat, 4 * WorldMap::kMaxDarkAreas> dark{}, darkLight{};
        const auto& areas = scene.map.darkAreas();
        for (std::size_t i = 0; i < areas.size(); ++i) {
            const auto& area = areas[i];
            const std::array edges{ area.minX, area.minZ, area.maxX, area.maxZ };
            std::copy(edges.begin(), edges.end(), dark.begin() + static_cast<std::ptrdiff_t>(4 * i));
            darkLight[4 * i] = area.light;
        }
        if (!areas.empty()) {
            gl.uniform4fv(darkAreasLocation, static_cast<GLsizei>(areas.size()), dark.data());
            gl.uniform4fv(darkAreaLightLocation, static_cast<GLsizei>(areas.size()), darkLight.data());
        }
        gl.uniform1i(darkAreaCountLocation, static_cast<GLint>(areas.size()));
        gl.uniform1f(inverseDepthShadingLocation, inverseDepthShading(lighting));
        gl.uniform1f(minWallDistanceLocation, static_cast<float>(wallMinimum));
        setPointLights();
        setFloatingShadows();
    }

    void collectLights(const RenderSceneView& scene)
    {
        const auto [x, z] = scene.camera.getPosition();
        auto& lights = frameLights;
        lights = pointLights;
        for (auto& light : lights) {
            if (light.emitter != kNoEmitter) light.colorIntensity[3] *= flicker(scene, light.emitter);
        }
        // The lamps with a beam come last, in the order of the map.
        auto beamLight = lights.end() - std::count_if(scene.map.beams().begin(), scene.map.beams().end(), [](const auto& beam) { return beam.light > 0.0f; });
        for (const auto& beam : scene.map.beams()) {
            if (beam.light > 0.0f) {
                const auto now = air::beamAt(beam, runningSeconds(scene));
                beamLight->cone = { now.toward[0], now.toward[1], now.toward[2], std::cos(0.5f * beam.angle) };
                beamLight->colorIntensity[3] *= now.strength;
                ++beamLight;
            }
        }
        for (const auto& pose : scene.modelPoses) {
            for (auto& light : lights) {
                if (light.emitter == pose.modelIndex) {
                    const auto rest = light.positionRange;
                    for (std::size_t axis = 0; axis < 3; ++axis) {
                        light.positionRange[axis] = pose.transform[axis] * rest[0] + pose.transform[4 + axis] * rest[1]
                            + pose.transform[8 + axis] * rest[2] + pose.transform[12 + axis];
                    }
                    light.caster = -1; // Its shadow map belongs to the place where it rests.
                }
            }
        }
        for (const auto& sprite : scene.sprites) {
            if (sprite.visible && sprite.model && sprite.model->rig && sprite.activeAnimation == "attack"
                && !scene.map.blocksLineOfSight({ static_cast<double>(x), static_cast<double>(z) }, { sprite.x, sprite.y })) {
                addMuzzleLights(scene.map, sprite, lights);
            }
            if (floats(sprite) && sprite.thrust > 0.01) {
                addThrusterLight(scene.map, sprite, lights);
            }
        }
        if (scene.plasma) {
            addPlasmaLights(scene.map, *scene.plasma, lights);
        }
        if (lights.size() > kMaxPointLights) {
            const auto distanceToInfluence = [x, z](const GpuPointLight& light) {
                const auto& [lightX, lightY, lightZ, range] = light.positionRange;
                return std::hypot(lightX - x, lightZ - z) - range;
            };
            std::partial_sort(lights.begin(), lights.begin() + kMaxPointLights, lights.end(),
                [&distanceToInfluence](const GpuPointLight& a, const GpuPointLight& b) {
                    return distanceToInfluence(a) < distanceToInfluence(b);
                });
            lights.resize(kMaxPointLights);
        }
    }

    void setPointLights()
    {
        const auto& lights = frameLights;
        const auto count = lights.size();
        gl.uniform1i(pointLightCountLocation, static_cast<GLint>(count));
        if (count == 0) {
            return;
        }
        if (std::any_of(lights.begin(), lights.end(), [](const GpuPointLight& light) { return light.shadow >= 0; })) {
            gl.activeTexture(kTexture3);
            glBindTexture(kTexture2DArray, resources.shadowMaps);
            gl.activeTexture(kTexture0);
        }
        std::array<GLint, kMaxPointLights> shadows{};
        std::array<GLfloat, kMaxPointLights * 4> positions;
        std::array<GLfloat, kMaxPointLights * 4> colors;
        std::array<GLfloat, kMaxPointLights * 4> cones;
        for (std::size_t i = 0; i < count; ++i) {
            shadows[i] = lights[i].shadow;
            std::copy(lights[i].positionRange.begin(), lights[i].positionRange.end(), positions.begin() + i * 4);
            std::copy(lights[i].colorIntensity.begin(), lights[i].colorIntensity.end(), colors.begin() + i * 4);
            std::copy(lights[i].cone.begin(), lights[i].cone.end(), cones.begin() + i * 4);
        }
        gl.uniform1iv(pointLightShadowLocation, static_cast<GLsizei>(count), shadows.data());
        gl.uniform4fv(pointLightPositionRangeLocation, static_cast<GLsizei>(count), positions.data());
        gl.uniform4fv(pointLightColorIntensityLocation, static_cast<GLsizei>(count), colors.data());
        gl.uniform4fv(pointLightConeLocation, static_cast<GLsizei>(count), cones.data());
    }

    // The beam meets the middle of the picture. The hand holds the lamp a little below and to the right of the eyes.
    void setFlashlight(const RenderSceneView& scene, std::pair<float, float> heading, const CameraProjection& projection)
    {
        gl.uniform1f(flashlightLocation, static_cast<GLfloat>(4.8 * scene.flashlight));
        if (scene.flashlight <= 0.0) {
            return;
        }
        const auto [forwardX, forwardZ] = heading;
        const auto cell = static_cast<float>(scene.map.getCellDx());
        const auto [x, z] = scene.camera.getPosition();
        const auto eye = static_cast<float>(scene.map.getCellDy() * scene.camera.getCenterProj() + scene.map.groundHeightAt(x, z));
        const auto climb = projection.climb;
        constexpr float aside = 0.10f, below = 0.12f, meeting = 2.5f; // In cells.
        const std::array<GLfloat, 4> position{ static_cast<float>(x) - forwardZ * aside * cell, eye - below * cell,
            static_cast<float>(z) + forwardX * aside * cell, 9.0f * cell };
        const std::array<GLfloat, 3> toward{ static_cast<float>(x) + forwardX * meeting * cell - position[0],
            eye + climb * meeting * cell - position[1], static_cast<float>(z) + forwardZ * meeting * cell - position[2] };
        const auto length = std::hypot(toward[0], toward[1], toward[2]);
        gl.uniform4fv(flashlightPositionRangeLocation, 1, position.data());
        gl.uniform3f(flashlightDirectionLocation, toward[0] / length, toward[1] / length, toward[2] / length);
    }

    void bindMaterial(const DrawMaterial& material)
    {
        const bool pbr = material.pbr[0] >= 0.0f;
        if (pbr || pbrBound) {
            gl.uniform4fv(modelMaterialLocation, 1, material.pbr.data());
            gl.uniform1f(panoramaReflectionLocation, material.panoramaReflection);
            gl.uniform1f(emissiveLocation, material.emissive != 0 ? material.emissiveStrength : 0.0f);
            pbrBound = pbr;
        }
        if (pbr) {
            gl.activeTexture(kTexture4);
            glBindTexture(GL_TEXTURE_2D, material.metallicRoughness);
            gl.activeTexture(kTexture5);
            glBindTexture(GL_TEXTURE_2D, material.normal);
            gl.activeTexture(kTexture9);
            glBindTexture(GL_TEXTURE_2D, material.emissive);
            gl.activeTexture(kTexture0);
        }
        glBindTexture(GL_TEXTURE_2D, material.albedo);
        // Color keys need exact texels, and cutouts and billboards stay crisp.
        gl.bindSampler(0, smoothSurfaces && material.alphaMode == AlphaMode::Opaque ? resources.surfaceSampler : 0);
        gl.uniform1i(alphaModeLocation, static_cast<GLint>(material.alphaMode));
        gl.uniform1i(shadingDistanceLocation, static_cast<GLint>(material.shadingDistance));
        if (material.alphaMode == AlphaMode::ColorKey) {
            // Match the software renderer's packed RGB comparison on BGRA textures.
            const auto key = material.colorKey;
            gl.uniform3f(colorKeyLocation, colorBlue(key) / 255.0f,
                colorGreen(key) / 255.0f, colorRed(key) / 255.0f);
        }
        gl.uniform1i(overlayModeLocation, static_cast<GLint>(material.overlayMode));
        if (material.overlay != 0) {
            gl.activeTexture(kTexture1);
            glBindTexture(GL_TEXTURE_2D, material.overlay);
            gl.activeTexture(kTexture0);
        }
    }

    void drawSurface(const WorldMeshSurface& surface)
    {
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(surface.indexCount), GL_UNSIGNED_INT,
            reinterpret_cast<const void*>(surface.firstIndex * sizeof(std::uint32_t)));
    }

    void bindSpriteBuffers()
    {
        gl.bindVertexArray(resources.spriteVertexArray);
        gl.bindBuffer(kArrayBuffer, resources.spriteBuffer);
    }

    void drawBillboard(const Billboard& corners)
    {
        gl.bufferData(kArrayBuffer, sizeof(corners), corners.data(), kStreamDraw);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, static_cast<GLsizei>(corners.size()));
    }

    void applyModelMaterial(
        const WorldMap& map, const WorldModelMesh& mesh, DrawMaterial& material, bool reflections)
    {
        const auto& pbr = mesh.material;
        if (!pbr) {
            return;
        }
        const auto* packed = pbr->metallicRoughnessTexture ? loadWorldTexture(resources, map, pbr->metallicRoughnessTexture) : nullptr;
        const auto* normal = pbr->normalTexture ? loadWorldTexture(resources, map, pbr->normalTexture) : nullptr;
        material.pbr = { pbr->metallic, pbr->roughness, packed ? 1.0f : 0.0f, normal ? 1.0f : 0.0f };
        material.panoramaReflection = reflections ? pbr->panoramaReflection : 0.0f;
        material.metallicRoughness = packed ? packed->name : 0;
        material.normal = normal ? normal->name : 0;
        const auto* emissive = pbr->emissiveTexture ? loadWorldTexture(resources, map, pbr->emissiveTexture) : nullptr;
        material.emissive = emissive ? emissive->name : 0;
    }

    static std::array<float, 16> placeModel(const WorldMap& map, const Sprite& sprite)
    {
        const auto& model = *sprite.model;
        const auto size = static_cast<float>(sprite.scale * sprite.growth) * model.scale;
        auto yaw = static_cast<float>(sprite.modelFacingRadians.value_or(sprite.facingRadians)) + model.yawDegrees * std::numbers::pi_v<float> / 180.0f;
        if (model.hover && model.hover->turnSeconds > 0.0f) {
            yaw += static_cast<float>(std::fmod(sprite.modelClockSeconds / model.hover->turnSeconds, 1.0) * 2.0 * std::numbers::pi);
        }
        const auto c = std::cos(yaw) * size;
        const auto s = std::sin(yaw) * size;
        const auto ground = sprite.followsGround ? map.groundHeightAt(sprite.x, sprite.y) : 0.0;
        auto hover = 0.0f;
        if (model.hover) {
            hover = model.hover->elevation + model.hover->amplitude * static_cast<float>(
                std::sin(sprite.modelClockSeconds / model.hover->seconds * 2.0 * std::numbers::pi));
        }
        // The body leans about the point where it stands.
        const auto pitch = static_cast<float>(sprite.motion.leanForward);
        const auto roll = static_cast<float>(sprite.motion.leanSide);
        const auto cp = std::cos(pitch), sp = std::sin(pitch), cr = std::cos(roll), sr = std::sin(roll);
        return {
            c * cr + s * sp * sr, -size * cp * sr, s * cr - c * sp * sr, 0,
            c * sr - s * sp * cr, size * cp * cr, s * sr + c * sp * cr, 0,
            -s * cp, -size * sp, c * cp, 0,
            static_cast<float>(sprite.x), static_cast<float>(sprite.verticalOffset + ground) + hover * size,
            static_cast<float>(sprite.y), 1
        };
    }

    void drawSpriteModels(const RenderSceneView& scene, bool reflections)
    {
        gl.bindVertexArray(resources.vertexArray);
        std::vector<BodyPose> poses;
        bool drawn = false;
        for (const auto& sprite : scene.sprites) {
            if (!sprite.visible || sprite.scale * sprite.growth <= 0.0 || !sprite.model) {
                continue;
            }
            const auto& model = *sprite.model;
            const auto placement = placeModel(scene.map, sprite);
            const auto size = static_cast<float>(sprite.scale * sprite.growth) * model.scale;
            if (!inView({ placement[12], placement[13] + 0.5f * size, placement[14], 3.0f * size })) {
                continue;
            }
            const auto draw = [&](const WorldModelMesh& mesh, const std::array<float, 16>& transform) {
                const bool rigged = model.rig && &mesh == model.mesh.get();
                const auto& surfaces = rigged ? riggedMeshes : spriteMeshes;
                const auto surface = surfaces.find(&mesh);
                const auto* texture = surface == surfaces.end()
                    ? nullptr : loadWorldTexture(resources, scene.map, mesh.textureKey);
                if (!texture) {
                    return;
                }
                auto material = makeMaterial(*texture, false, nullptr, ShadingDistance::Wall);
                applyModelMaterial(scene.map, mesh, material, reflections);
                if (sprite.activeAnimation == "death") {
                    // The eyes go out.
                    material.emissiveStrength *= 1.0f - static_cast<float>(std::clamp(sprite.animationTimeSeconds - 0.4, 0.0, 1.0));
                }
                bindMaterial(material);
                gl.uniformMatrix4fv(modelTransformLocation, 1, GL_FALSE, transform.data());
                if (rigged) {
                    const auto& bones = poses.emplace_back(BodyPose{ &sprite, transform, sprite.modelPose() }).bones;
                    gl.uniform1i(riggedLocation, true);
                    gl.uniform1f(injuryLocation, static_cast<float>(model.rig->machine ? -sprite.injury : sprite.injury));
                    gl.uniformMatrix4x3fv(bonesLocation, static_cast<GLsizei>(bones.size()), GL_FALSE, bones.front().data());
                    gl.bindVertexArray(resources.riggedVertexArray);
                    // Its own shadow map is too coarse for the machine itself.
                    if (model.hover) gl.uniform1i(floatingShadowCountLocation, 0);
                    drawSurface(surface->second);
                    if (model.hover) gl.uniform1i(floatingShadowCountLocation, static_cast<GLint>(floatingShadows.size()));
                    gl.bindVertexArray(resources.vertexArray);
                    gl.uniform1i(riggedLocation, false);
                }
                else {
                    drawSurface(surface->second);
                }
                drawn = true;
            };
            const auto* pose = model.rig
                ? model.mesh.get() : model.meshForFrame(sprite.activeAnimation, sprite.animationFrameIndex);
            if (const auto growth = model.growth(sprite.modelTimeSeconds); pose && growth > 0.0f) {
                auto transform = placement;
                transform[5] *= growth;
                draw(*pose, transform);
            }
            for (const auto& fragment : model.fragments) {
                const auto local = SpriteModel::fragmentTransform(fragment, sprite.modelTimeSeconds);
                std::array<float, 16> transform{};
                for (std::size_t column = 0; column < 4; ++column) {
                    for (std::size_t row = 0; row < 4; ++row) {
                        for (std::size_t i = 0; i < 4; ++i) {
                            transform[column * 4 + row] += placement[i * 4 + row] * local[column * 4 + i];
                        }
                    }
                }
                draw(*fragment.mesh, transform);
            }
        }
        if (drawn) {
            gl.uniformMatrix4fv(modelTransformLocation, 1, GL_FALSE, kIdentityModelTransform.data());
        }
        drawContactShadows(scene, poses);
    }

    struct BodyPose {
        const Sprite* sprite = nullptr;
        std::array<float, 16> transform{};
        std::vector<SpriteModelRig::Bone> bones;
    };

    // Bodies darken the floor below them, most of all where they touch it.
    void drawContactShadows(const RenderSceneView& scene, const std::vector<BodyPose>& poses)
    {
        if (poses.empty()) {
            return;
        }
        bindSpriteBuffers();
        glEnable(GL_BLEND);
        gl.blendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        for (const auto& [sprite, transform, bones] : poses) {
            const auto size = static_cast<float>(sprite->scale) * sprite->model->scale;
            const auto& patches = shadowPatches.at(sprite->model->mesh.get());
            const auto groundAt = [&](float x, float z) {
                // A machine that floats stands on nothing. Its shadow is on the floor itself.
                return static_cast<float>((sprite->followsGround ? scene.map.groundHeightAt(x, z) : 0.0)
                    + (sprite->model->hover ? 0.0 : sprite->verticalOffset));
            };
            const auto place = [&](const ShadowPatches::Patch& patch) {
                const auto local = SpriteModelRig::transform(bones[patch.bone], patch.center);
                std::array<float, 3> world{};
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    world[axis] = transform[axis] * local[0] + transform[4 + axis] * local[1]
                        + transform[8 + axis] * local[2] + transform[12 + axis];
                }
                return world;
            };
            // The axes are half extents along the floor.
            const auto draw = [&](float x, float z, std::array<float, 2> u, std::array<float, 2> v, float opacity) {
                if (opacity <= 0.01f) {
                    return;
                }
                const auto corner = [&](float a, float b) -> Billboard::value_type {
                    const auto cx = x + u[0] * a + v[0] * b, cz = z + u[1] * a + v[1] * b;
                    return { cx, groundAt(cx, cz) + size * 0.006f, cz, a, b };
                };
                gl.uniform1f(contactShadowLocation, opacity);
                drawBillboard(Billboard{ { corner(-1, -1), corner(-1, 1), corner(1, -1), corner(1, 1) } });
            };

            // An ellipse around the whole body also fits it when it lies on the floor.
            float total = 0, meanX = 0, meanZ = 0, height = 0, xx = 0, xz = 0, zz = 0;
            for (const auto& patch : patches.body) {
                auto at = place(patch);
                height += patch.share * (at[1] - groundAt(at[0], at[2])) / size;
                at[0] -= transform[12]; // Keeps the squares precise far from the origin.
                at[2] -= transform[14];
                const auto spread = patch.radius * size * 0.6f;
                total += patch.share;
                meanX += patch.share * at[0];
                meanZ += patch.share * at[2];
                xx += patch.share * (at[0] * at[0] + spread * spread);
                zz += patch.share * (at[2] * at[2] + spread * spread);
                xz += patch.share * at[0] * at[2];
            }
            if (total <= 0.0f) {
                continue;
            }
            meanX /= total;
            meanZ /= total;
            xx = xx / total - meanX * meanX;
            zz = zz / total - meanZ * meanZ;
            xz = xz / total - meanX * meanZ;
            const auto middle = 0.5f * (xx + zz);
            const auto gap = std::sqrt(0.25f * (xx - zz) * (xx - zz) + xz * xz);
            const auto angle = 0.5f * std::atan2(2.0f * xz, xx - zz);
            const auto spread = sprite->model->hover ? 0.4f * std::max(height / total - 0.5f, 0.0f) * size : 0.0f;
            const auto longAxis = 2.3f * std::sqrt(std::max(middle + gap, 0.0f)) + 0.05f * size + spread;
            const auto shortAxis = 2.3f * std::sqrt(std::max(middle - gap, 0.0f)) + 0.05f * size + spread;
            draw(transform[12] + meanX, transform[14] + meanZ, { std::cos(angle) * longAxis, std::sin(angle) * longAxis },
                { -std::sin(angle) * shortAxis, std::cos(angle) * shortAxis },
                std::clamp(0.72f - 0.3f * height / total, 0.2f, 0.6f));
            for (const auto& patch : patches.feet) {
                const auto at = place(patch);
                const auto lift = (at[1] - groundAt(at[0], at[2])) / size - patch.center[1];
                const auto radius = patch.radius * size * 1.7f + 0.02f * size;
                draw(at[0], at[2], { radius, 0 }, { 0, radius }, 0.6f * std::clamp(1.0f - lift / 0.14f, 0.0f, 1.0f));
            }
        }
        gl.uniform1f(contactShadowLocation, 0.0f);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        gl.bindVertexArray(resources.vertexArray);
    }

    void drawSprites(
        const RenderSceneView& scene, std::pair<float, float> heading, std::vector<BlendedDraw>& blended)
    {
        if (scene.sprites.empty()) {
            return;
        }
        bindSpriteBuffers();
        const auto cameraX = scene.camera.getX();
        const auto cameraY = scene.camera.getY();
        const auto [forwardX, forwardZ] = heading;

        for (const auto& sprite : scene.sprites) {
            if (!sprite.visible || sprite.scale <= 0.0 || sprite.model || sprite.blast) {
                continue;
            }

            const auto* spriteFrame = sprite.frameForCamera(cameraX, cameraY);
            if (!spriteFrame) {
                continue;
            }
            const auto* texture = loadWorldTexture(resources, scene.map, spriteFrame->textureKey);
            if (!texture) {
                continue;
            }

            const auto x = static_cast<float>(sprite.x);
            const auto z = static_cast<float>(sprite.y);
            const auto ground = sprite.followsGround ? scene.map.groundHeightAt(sprite.x, sprite.y) : 0.0;
            const auto bottom = static_cast<float>(sprite.verticalOffset + ground);
            const auto size = static_cast<float>(sprite.scale);
            const auto rightX = -forwardZ * size * 0.5f;
            const auto rightZ = forwardX * size * 0.5f;
            const Billboard corners{{
                { x - rightX, bottom,        z - rightZ, 0, 1 },
                { x + rightX, bottom,        z + rightZ, 1, 1 },
                { x - rightX, bottom + size, z - rightZ, 0, 0 },
                { x + rightX, bottom + size, z + rightZ, 1, 0 },
            }};
            const auto material = makeMaterial(*texture, true, nullptr, ShadingDistance::Sprite, sprite.transparentColor);
            bindMaterial(material);
            drawBillboard(corners);
            if (texture->hasPartialAlpha) {
                blended.push_back({ x * forwardX + z * forwardZ, material, corners });
            }
        }
    }

    void drawBlended(std::vector<BlendedDraw>& blended)
    {
        if (blended.empty()) {
            return;
        }
        // Sort by projected center depth. The camera position subtracts the same offset for every draw.
        std::stable_sort(blended.begin(), blended.end(), [](const auto& left, const auto& right) {
            return left.depth > right.depth;
        });

        gl.uniform1i(translucentPassLocation, true);
        glEnable(GL_BLEND);
        // Accumulate premultiplied color and coverage for compositing over the panorama.
        gl.blendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        for (const auto& draw : blended) {
            bindMaterial(draw.material);
            if (const auto* corners = std::get_if<Billboard>(&draw.geometry)) {
                bindSpriteBuffers();
                drawBillboard(*corners);
            }
            else {
                gl.bindVertexArray(resources.vertexArray);
                drawSurface(std::get<WorldMeshSurface>(draw.geometry));
            }
        }
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // A picture along the path, turned toward the camera. From the front only its light and the round nose remain.
    template <typename Draw>
    static void drawMissile(const Plasma::Bolt& bolt, const Plasma::Point& eye, double cell, double seconds, const Draw& draw)
    {
        const auto length = [](const Plasma::Point& p) { return std::max(1.0e-6, std::hypot(p[0], p[1], p[2])); };
        const auto across = [](const Plasma::Point& a, const Plasma::Point& b) {
            return Plasma::Point{ a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
        };
        const auto scaled = [](Plasma::Point p, double factor) {
            for (auto& value : p) value *= factor;
            return p;
        };
        const auto ahead = scaled(bolt.velocity, 1.0 / length(bolt.velocity));
        const Plasma::Point view{ bolt.at[0] - eye[0], bolt.at[1] - eye[1], bolt.at[2] - eye[2] };
        auto side = across(ahead, scaled(view, 1.0 / length(view)));
        const auto seen = std::hypot(side[0], side[1], side[2]); // The sine of the angle between path and view.
        const auto size = cell * 0.30; // From the tail of the flame to the point.
        if (seen < 0.35) {
            const auto flat = (std::max)(1.0e-6, std::hypot(view[0], view[2]));
            draw(7.25f, seconds, bolt.at, { -view[2] / flat, 0.0, view[0] / flat }, { 0.0, 1.0, 0.0 },
                { size * 0.5, size * 0.5, size * 0.5, size * 0.5 }, size);
            return;
        }
        side = scaled(side, 1.0 / seen);
        const auto& up = ahead;
        auto at = bolt.at;
        for (std::size_t axis = 0; axis < at.size(); ++axis) {
            at[axis] -= up[axis] * size * 0.65;
        }
        draw(7.0f, seconds, at, side, up, { size * 0.5, size * 0.5, size * 0.3, size }, size);
    }

    void drawPlasma(const RenderSceneView& scene, std::pair<float, float> heading, const CameraProjection& projection)
    {
        const auto* plasma = scene.plasma;
        if (!plasma || (plasma->marks.empty() && plasma->bolts.empty() && plasma->bursts.empty()
                && plasma->shards.empty() && scene.map.brokenGlass().empty())) {
            return;
        }
        glEnable(GL_BLEND);
        gl.blendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        bindSpriteBuffers();
        const auto draw = [&](float kind, double age, const Plasma::Point& at, const Plasma::Point& side,
                              const Plasma::Point& up, const std::array<double, 4>& reach, double radius) {
            const auto corner = [&](double across, double along) {
                const auto place = [&](std::size_t axis) {
                    return static_cast<float>(at[axis] + side[axis] * across + up[axis] * along);
                };
                return WorldMeshVertex{ place(0), place(1), place(2),
                    static_cast<float>(across / radius), static_cast<float>(along / radius) };
            };
            gl.uniform3f(plasmaLocation, kind, static_cast<float>(age),
                static_cast<float>(std::fmod(std::abs(at[0] + at[1] + at[2]), 97.0)));
            drawBillboard({ { corner(-reach[0], -reach[2]), corner(reach[1], -reach[2]),
                corner(-reach[0], reach[3]), corner(reach[1], reach[3]) } });
        };

        const auto tint = [&](const Plasma::Point& color) {
            gl.uniform3f(plasmaGlowLocation, static_cast<float>(color[0]), static_cast<float>(color[1]), static_cast<float>(color[2]));
        };

        // The burns lie on the surfaces themselves.
        const auto culling = glIsEnabled(GL_CULL_FACE);
        glDisable(GL_CULL_FACE); // Glass shows its damage on both sides.
        for (const auto& pane : scene.map.brokenGlass()) {
            const bool alongX = pane.east - pane.west > pane.south - pane.north;
            const auto half = (alongX ? pane.east - pane.west : pane.south - pane.north) * 0.5;
            const auto rise = (pane.top - pane.bottom) * 0.5;
            draw(13.0f, rise / half, { (pane.west + pane.east) * 0.5, (pane.bottom + pane.top) * 0.5, (pane.north + pane.south) * 0.5 },
                alongX ? Plasma::Point{ 1.0, 0.0, 0.0 } : Plasma::Point{ 0.0, 0.0, 1.0 }, { 0.0, 1.0, 0.0 }, { half, half, rise, rise }, half);
        }
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(-2.0f, -2.0f);
        for (const auto& mark : plasma->marks) {
            auto at = mark.at;
            for (std::size_t axis = 0; axis < at.size(); ++axis) {
                at[axis] += mark.normal[axis] * 0.3;
            }
            const auto kind = mark.stain == Plasma::Stain::Bullet ? 10.0f : mark.stain == Plasma::Stain::Soot ? 11.0f
                : mark.stain == Plasma::Stain::Crack ? 12.0f : 3.0f;
            tint(mark.color);
            draw(kind, mark.age, at, mark.side, mark.up, mark.reach, mark.radius);
        }
        const Plasma::Point right{ -heading.second, 0.0, heading.first };
        for (const auto& shard : plasma->shards) {
            const auto c = std::cos(shard.angle), s = std::sin(shard.angle);
            auto at = shard.at;
            at[1] += shard.lying ? 0.6 : 0.0;
            const Plasma::Point side = shard.lying ? Plasma::Point{ c, 0.0, s } : Plasma::Point{ right[0] * c, s, right[2] * c };
            const Plasma::Point up = shard.lying ? Plasma::Point{ -s, 0.0, c } : Plasma::Point{ -right[0] * s, c, -right[2] * s };
            draw(14.0f, (std::min)(1.0, Plasma::kShardSeconds - shard.age), at, side, up,
                { shard.size, shard.size, shard.size, shard.size }, shard.size);
        }
        glDisable(GL_POLYGON_OFFSET_FILL);
        if (culling) {
            glEnable(GL_CULL_FACE);
        }

        const Plasma::Point up{ -heading.first * projection.pitchSine, projection.pitchCosine, -heading.second * projection.pitchSine };
        const auto light = [&](float kind, double age, const Plasma::Point& at, double radius) {
            draw(kind, age, at, right, up, { radius, radius, radius, radius }, radius);
        };
        const auto cell = static_cast<double>(scene.map.getCellDx());
        const auto [cameraX, cameraZ] = scene.camera.getPosition();
        const Plasma::Point eye{ cameraX,
            scene.map.getCellDy() * scene.camera.getCenterProj() + scene.map.groundHeightAt(cameraX, cameraZ), cameraZ };
        for (const auto& bolt : plasma->bolts) {
            if (bolt.missile()) {
                drawMissile(bolt, eye, cell, sceneSeconds(scene), draw);
                continue;
            }
            tint(bolt.color);
            const auto speed = std::hypot(bolt.velocity[0], bolt.velocity[1], bolt.velocity[2]);
            constexpr int tail = 5;
            for (int i = tail; i >= 0; --i) {
                auto at = bolt.at;
                for (std::size_t axis = 0; axis < at.size(); ++axis) {
                    at[axis] -= speed > 0.0 ? bolt.velocity[axis] / speed * cell * 0.045 * i : 0.0;
                }
                light(1.0f, 0.0, at, cell * 0.11 * (1.0 - 0.14 * i));
            }
        }
        for (const auto& burst : plasma->bursts) {
            if (burst.blast <= 0.0) {
                tint(burst.color);
                light(2.0f, burst.age / burst.seconds(), burst.at, cell * 0.32);
            }
        }
        gl.uniform3f(plasmaLocation, 0.0f, 0.0f, 0.0f);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // The light that reaches something in the air.
    air::Vec3 lightAt(const RenderSceneView& scene, const air::Vec3& at, float brightness, const solar::Sun* sun) const
    {
        for (const auto& area : scene.map.darkAreas()) {
            if (at[0] >= area.minX && at[0] <= area.maxX && at[2] >= area.minZ && at[2] <= area.maxZ) {
                brightness *= area.light;
            }
        }
        const auto cell = static_cast<float>(scene.map.getCellDx());
        const auto* block = scene.map.blockAtCell(static_cast<int>(at[2] / static_cast<float>(scene.map.getCellDy())), static_cast<int>(at[0] / cell));
        const bool open = !block || !block->ceiling.present;
        air::Vec3 light{};
        for (std::size_t i = 0; i < 3; ++i) {
            light[i] = brightness * (sun ? 0.75f * sun->ambient[i] + (open ? 0.45f * sun->direct[i] : 0.0f) : 0.60f);
        }
        for (const auto& lamp : frameLights) {
            const auto x = at[0] - lamp.positionRange[0], y = at[1] - lamp.positionRange[1], z = at[2] - lamp.positionRange[2];
            const auto squared = x * x + y * y + z * z;
            const auto left = 1.0f - squared / (lamp.positionRange[3] * lamp.positionRange[3]);
            if (left <= 0.0f) {
                continue;
            }
            auto strength = 0.42f * lamp.colorIntensity[3] * left * left;
            if (lamp.cone[3] > -1.5f) {
                const auto aligned = (x * lamp.cone[0] + y * lamp.cone[1] + z * lamp.cone[2]) / std::sqrt(std::max(squared, 1.0f));
                strength *= 1.6f * air::smooth(lamp.cone[3], 1.0f, aligned);
                if (strength > 0.0f && scene.map.blocksLineOfSight({ lamp.positionRange[0], lamp.positionRange[2] }, { at[0], at[2] })) {
                    continue;
                }
            }
            for (std::size_t i = 0; i < 3; ++i) {
                light[i] += strength * lamp.colorIntensity[i];
            }
        }
        for (auto& value : light) {
            value = std::min(value, 1.3f);
        }
        return light;
    }

    void collectParticles(const RenderSceneView& scene)
    {
        particles.clear();
        const auto cell = static_cast<float>(scene.map.getCellDx());
        const auto single = [](const Plasma::Point& p) { return air::Vec3{ static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2]) }; };
        const auto& vapors = scene.map.vapors();
        for (std::size_t i = 0; i < vapors.size(); ++i) {
            const auto& vapor = vapors[i];
            const auto half = 0.5f * vapor.rise;
            const std::array<float, 4> sphere{ vapor.at[0] + vapor.toward[0] * half + 0.5f * vapor.drift[0], vapor.at[1] + vapor.toward[1] * half,
                vapor.at[2] + vapor.toward[2] * half + 0.5f * vapor.drift[1], half + vapor.spread + 0.5f * std::hypot(vapor.drift[0], vapor.drift[1]) };
            if (inView(sphere) && std::hypot(sphere[0] - eye[0], sphere[2] - eye[2]) < 20.0f * cell * zoom) {
                air::addVapor(particles, vapor, i, runningSeconds(scene));
            }
        }
        if (!scene.plasma) {
            return;
        }
        for (const auto& puff : scene.plasma->smoke) {
            const auto age = static_cast<float>(puff.age / puff.seconds);
            auto at = single(puff.at);
            const auto seed = std::fmod(std::abs(at[0] + at[1] + at[2]), 61.0f);
            at[1] += cell * 0.10f * age;
            particles.push_back({ air::Kind::Puff, at, cell * (0.06f + 0.16f * std::sqrt(age)) * static_cast<float>(puff.size), { 0.55f, 0.53f, 0.51f },
                0.62f * (1.0f - age) * (1.0f - age), std::max(0.0f, 0.75f - 5.0f * age), seed });
        }
        for (const auto& burst : scene.plasma->bursts) {
            if (burst.blast <= 0.0) {
                continue;
            }
            const auto at = single(burst.at);
            const auto ground = static_cast<float>(scene.map.groundHeightAt(burst.at[0], burst.at[2]));
            const auto* block = scene.map.blockAtCell(static_cast<int>(burst.at[2] / scene.map.getCellDy()), static_cast<int>(burst.at[0] / scene.map.getCellDx()));
            const auto top = block && block->ceiling.present && block->ceiling.height > 0 ? static_cast<float>(block->ceiling.height) : at[1] + 40.0f * cell;
            air::addBlast(particles, at, std::clamp(static_cast<float>(burst.blast) * 0.45f, 0.38f * cell, 1.1f * cell), cell, ground, top,
                static_cast<float>(burst.age), static_cast<float>(burst.smokeSeconds));
        }
    }

    // Fire, smoke and steam. They read the depth of the finished picture, so that surfaces do not cut them.
    void drawParticles(const RenderSceneView& scene, const std::array<GLfloat, 16>& matrix, std::pair<float, float> heading,
        const CameraProjection& projection, float brightness, const solar::Sun* sun)
    {
        const air::Vec3 ahead{ heading.first * projection.pitchCosine, projection.pitchSine, heading.second * projection.pitchCosine };
        const air::Vec3 right{ -heading.second, 0.0f, heading.first };
        const air::Vec3 up{ -heading.first * projection.pitchSine, projection.pitchCosine, -heading.second * projection.pitchSine };
        const auto depth = [&](const air::Particle& p) {
            return (p.at[0] - eye[0]) * ahead[0] + (p.at[1] - eye[1]) * ahead[1] + (p.at[2] - eye[2]) * ahead[2];
        };
        std::erase_if(particles, [&](const auto& p) { return depth(p) < -p.radius; });
        std::sort(particles.begin(), particles.end(), [&](const auto& a, const auto& b) { return depth(a) > depth(b); });
        std::vector<air::Vertex> vertices;
        vertices.reserve(particles.size() * 6);
        const auto cell = static_cast<float>(scene.map.getCellDx());
        for (const auto& p : particles) {
            auto color = p.color;
            if (p.kind == air::Kind::Puff) {
                const auto light = lightAt(scene, p.at, brightness, sun);
                for (std::size_t i = 0; i < 3; ++i) color[i] *= light[i];
            }
            auto side = right, along = up;
            auto wide = p.radius, tall = p.radius;
            if (p.kind == air::Kind::Spark) {
                // A line along its path, turned toward the camera.
                const auto length = std::max(1.0e-3f, std::hypot(p.stretch[0], p.stretch[1], p.stretch[2]));
                for (std::size_t i = 0; i < 3; ++i) along[i] = p.stretch[i] / length;
                const air::Vec3 view{ p.at[0] - eye[0], p.at[1] - eye[1], p.at[2] - eye[2] };
                side = { along[1] * view[2] - along[2] * view[1], along[2] * view[0] - along[0] * view[2], along[0] * view[1] - along[1] * view[0] };
                const auto size = std::max(1.0e-3f, std::hypot(side[0], side[1], side[2]));
                for (auto& value : side) value /= size;
                tall = std::max(length, p.radius);
            }
            const auto corner = [&](float u, float v) {
                air::Vertex vertex{ p.at, { u, v }, { color[0], color[1], color[2], p.alpha },
                    { static_cast<float>(p.kind), p.heat, p.seed, std::max(0.02f * cell, p.kind == air::Kind::Spark ? 0.0f : 0.55f * p.radius) } };
                for (std::size_t i = 0; i < 3; ++i) vertex.at[i] += side[i] * u * wide + along[i] * v * tall;
                return vertex;
            };
            for (const auto& [u, v] : { std::pair{ -1.0f, -1.0f }, { 1.0f, -1.0f }, { -1.0f, 1.0f }, { -1.0f, 1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f } }) {
                vertices.push_back(corner(u, v));
            }
        }
        if (vertices.empty()) {
            return;
        }
        gl.bindFramebuffer(kFramebuffer, resources.particleFramebuffer);
        gl.useProgram(resources.particleProgram.name);
        glBindTexture(GL_TEXTURE_2D, resources.worldDepth);
        gl.uniformMatrix4fv(particleLocations[0], 1, GL_FALSE, matrix.data());
        gl.uniform2f(particleLocations[1], kNearPlane, farPlaneOf(scene.map, backdropReach));
        gl.uniform2f(particleLocations[2], 0.10f * cell, 0.75f * cell);
        const auto haze = hazeOf(scene.map, sun);
        gl.uniform4fv(particleLocations[3], 1, haze.data());
        gl.uniform2f(particleLocations[4], scene.map.haze().start, scene.map.haze().full);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        gl.blendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        gl.bindVertexArray(resources.particleVertexArray);
        gl.bindBuffer(kArrayBuffer, resources.particleBuffer);
        gl.bufferData(kArrayBuffer, static_cast<std::ptrdiff_t>(vertices.size() * sizeof(air::Vertex)), vertices.data(), kStreamDraw);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices.size()));
        glDisable(GL_BLEND);
        glEnable(GL_CULL_FACE);
        glEnable(GL_DEPTH_TEST);
    }

    // The rays of the sun and the beams of lamps. False when there is nothing to see.
    bool lightAir(const RenderSceneView& scene, const CameraProjection& projection, std::pair<float, float> heading, const solar::Sun* sun, int width, int height)
    {
        const auto cell = static_cast<float>(scene.map.getCellDx());
        std::vector<std::pair<float, const WorldBeam*>> shown;
        for (const auto& beam : scene.map.beams()) {
            const auto now = air::beamAt(beam, runningSeconds(scene));
            const auto half = 0.5f * beam.reach;
            const std::array<float, 4> sphere{ beam.at[0] + now.toward[0] * half, beam.at[1] + now.toward[1] * half, beam.at[2] + now.toward[2] * half,
                std::hypot(half, beam.radius + beam.reach * std::tan(0.5f * beam.angle)) };
            const auto away = std::hypot(sphere[0] - eye[0], sphere[2] - eye[2]) - sphere[3];
            if (beam.glow > 0.0f && inView(sphere) && away < 24.0f * cell) shown.push_back({ away, &beam });
        }
        std::sort(shown.begin(), shown.end());
        shown.resize(std::min(shown.size(), air::kMaxBeams));
        const auto rays = sun && sun->direct[0] > 0.0f ? scene.map.sunRays() : 0.0f;
        if (shown.empty() && rays <= 0.0f) {
            return false;
        }
        std::array<GLfloat, 4 * air::kMaxBeams> from{}, toward{}, color{};
        std::array<GLfloat, 2 * air::kMaxBeams> shadow{};
        for (std::size_t i = 0; i < shown.size(); ++i) {
            const auto& beam = *shown[i].second;
            // Walls stop the beam in the air too, with the shadow map of its lamp.
            const auto lamp = std::find_if(frameLights.begin(), frameLights.end(), [&beam](const GpuPointLight& light) {
                return light.shadow >= 0 && light.cone[3] > -1.5f && std::equal(beam.at.begin(), beam.at.end(), light.positionRange.begin());
            });
            shadow[2 * i] = lamp == frameLights.end() ? -1.0f : static_cast<GLfloat>(lamp->shadow);
            shadow[2 * i + 1] = lamp == frameLights.end() ? 1.0f : lamp->positionRange[3];
            const auto now = air::beamAt(beam, runningSeconds(scene));
            // One that is far away fades before it is left out.
            auto strength = beam.glow * now.strength * (1.0f - air::smooth(18.0f * cell, 24.0f * cell, shown[i].first));
            // Without a map, a lamp behind a wall would show through it.
            if (shadow[2 * i] < 0.0f && beam.light > 0.0f && scene.map.blocksLineOfSight({ eye[0], eye[2] }, { beam.at[0], beam.at[2] })) {
                strength = 0.0f;
            }
            for (std::size_t axis = 0; axis < 3; ++axis) {
                from[4 * i + axis] = beam.at[axis];
                toward[4 * i + axis] = now.toward[axis];
                color[4 * i + axis] = beam.color[axis] * strength;
            }
            from[4 * i + 3] = beam.reach;
            toward[4 * i + 3] = std::tan(0.5f * beam.angle);
            color[4 * i + 3] = beam.radius;
        }
        gl.bindFramebuffer(kFramebuffer, resources.airFramebuffer);
        glViewport(0, 0, (width + 1) / 2, (height + 1) / 2);
        gl.useProgram(resources.airProgram.name);
        gl.bindVertexArray(resources.vertexArray);
        glBindTexture(GL_TEXTURE_2D, resources.worldDepth);
        gl.uniform2f(airLocations[0], kNearPlane, farPlaneOf(scene.map, backdropReach));
        gl.uniform3f(airLocations[1], projection.focalX, projection.focalY, projection.horizon);
        gl.uniform3f(airLocations[2], std::cos(projection.roll), std::sin(projection.roll), projection.aspect);
        gl.uniform3f(airLocations[3], eye[0], eye[1], eye[2]);
        gl.uniform3f(airLocations[4], -heading.second, 0.0f, heading.first);
        gl.uniform3f(airLocations[5], -heading.first * projection.pitchSine, projection.pitchCosine, -heading.second * projection.pitchSine);
        gl.uniform3f(airLocations[6], heading.first * projection.pitchCosine, projection.pitchSine, heading.second * projection.pitchCosine);
        gl.uniform1f(airLocations[7], cell);
        gl.uniform1f(airLocations[8], sceneSeconds(scene));
        std::array<GLfloat, 4> sunlight{ 0.0f, 0.0f, 0.0f, rays };
        if (rays > 0.0f) {
            // At dusk the sun is weak, but the eyes are used to it.
            const auto most = std::max({ sun->direct[0], sun->direct[1], sun->direct[2] });
            for (std::size_t i = 0; i < 3; ++i) sunlight[i] = sun->direct[i] / std::sqrt(most);
        }
        gl.uniform4fv(airLocations[9], 1, sunlight.data());
        if (rays > 0.0f) {
            gl.uniform3f(airLocations[10], sun->direction[0], sun->direction[1], sun->direction[2]);
            gl.uniformMatrix4fv(airLocations[11], 1, GL_FALSE, solarToClip.data());
        }
        gl.uniform1i(airLocations[12], static_cast<GLint>(shown.size()));
        gl.uniform4fv(airLocations[13], static_cast<GLsizei>(air::kMaxBeams), from.data());
        gl.uniform4fv(airLocations[14], static_cast<GLsizei>(air::kMaxBeams), toward.data());
        gl.uniform4fv(airLocations[15], static_cast<GLsizei>(air::kMaxBeams), color.data());
        gl.uniform2fv(airLocations[16], static_cast<GLsizei>(air::kMaxBeams), shadow.data());
        gl.activeTexture(kTexture3);
        glBindTexture(kTexture2DArray, resources.shadowMaps);
        gl.activeTexture(kTexture0);
        glDisable(GL_DEPTH_TEST);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glEnable(GL_DEPTH_TEST);
        glViewport(0, 0, width, height);
        gl.activeTexture(kTexture12);
        glBindTexture(GL_TEXTURE_2D, resources.airLight);
        gl.activeTexture(kTexture0);
        return true;
    }

    // A curved sheet of water for each fall, with foam where it lands.
    void drawFalls(const RenderSceneView& scene)
    {
        using Point = std::array<float, 3>;
        std::vector<WorldMeshVertex> sheets, foam;
        const auto cell = static_cast<float>(scene.map.getCellDx());
        const auto [cameraX, cameraZ] = scene.camera.getPosition();
        for (const auto& model : scene.map.getModels()) {
            const auto angle = std::remainder(model.yawDegrees, 360.0) * std::numbers::pi / 180.0;
            const auto cs = static_cast<float>(std::cos(angle)), sn = static_cast<float>(std::sin(angle));
            const auto size = static_cast<float>(model.height);
            const auto floor = static_cast<float>(scene.map.modelBaseHeight(model));
            const auto place = [&](const Point& point) {
                return Point{ static_cast<float>(model.x) + size * (point[0] * cs - point[2] * sn), floor + size * point[1],
                    static_cast<float>(model.y) + size * (point[0] * sn + point[2] * cs) };
            };
            const auto rectangle = [](std::vector<WorldMeshVertex>& list, const std::array<WorldMeshVertex, 4>& corners) {
                for (const auto i : { 0, 1, 2, 2, 1, 3 }) {
                    list.push_back(corners[static_cast<std::size_t>(i)]);
                }
            };
            for (const auto& fall : model.mesh->falls) {
                const auto from = place(fall.from), to = place(fall.to);
                const auto dx = to[0] - from[0], dz = to[2] - from[2], drop = from[1] - to[1];
                const auto reach = std::hypot(dx, dz);
                const auto half = fall.width * size * 0.5f;
                const Point side{ -dz / reach, 0.0f, dx / reach };
                constexpr int steps = 12;
                const auto across = [&](int step, float edge) {
                    const auto t = static_cast<float>(step) / steps;
                    const auto wide = half * (1.0f + 0.22f * t) * edge;
                    // Along is in cells, so that every fall has streaks of the same size.
                    return WorldMeshVertex{ from[0] + dx * t + side[0] * wide, from[1] - drop * t * t, from[2] + dz * t + side[2] * wide,
                        edge, drop * t * t / cell, t };
                };
                for (int i = 0; i < steps; ++i) {
                    rectangle(sheets, { across(i, -1.0f), across(i, 1.0f), across(i + 1, -1.0f), across(i + 1, 1.0f) });
                }
                // On the water, a little above it.
                const auto spread = half * 2.6f;
                const auto flat = [&](float u, float v) {
                    return WorldMeshVertex{ to[0] + u * spread, to[1] + cell * 0.004f, to[2] + v * spread, u, v, 0.5f };
                };
                rectangle(foam, { flat(-1, -1), flat(1, -1), flat(-1, 1), flat(1, 1) });
                const auto viewX = to[0] - static_cast<float>(cameraX), viewZ = to[2] - static_cast<float>(cameraZ);
                const auto away = std::max(1.0f, std::hypot(viewX, viewZ));
                const auto spray = [&](float u, float v) {
                    const auto wide = half * 1.7f;
                    return WorldMeshVertex{ to[0] - viewZ / away * u * wide, to[1] + (v + 0.55f) * wide * 0.7f, to[2] + viewX / away * u * wide, u, v, 2.0f };
                };
                rectangle(foam, { spray(-1, -1), spray(1, -1), spray(-1, 1), spray(1, 1) });
            }
        }
        if (sheets.empty()) {
            return;
        }
        glEnable(GL_BLEND);
        gl.blendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        const auto culling = glIsEnabled(GL_CULL_FACE);
        glDisable(GL_CULL_FACE);
        bindSpriteBuffers();
        for (const auto& [kind, vertices] : { std::pair{ 6.0f, &foam }, std::pair{ 5.0f, &sheets } }) {
            gl.uniform3f(plasmaLocation, kind, sceneSeconds(scene), 0.0f);
            gl.bufferData(kArrayBuffer, static_cast<std::ptrdiff_t>(vertices->size() * sizeof(WorldMeshVertex)), vertices->data(), kStreamDraw);
            glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices->size()));
        }
        gl.uniform3f(plasmaLocation, 0.0f, 0.0f, 0.0f);
        if (culling) {
            glEnable(GL_CULL_FACE);
        }
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    // Each flame is a picture that turns around its own axis to face the camera.
    void drawFlames(const RenderSceneView& scene, std::pair<float, float> heading)
    {
        using Point = std::array<float, 3>;
        const auto [cameraX, cameraZ] = scene.camera.getPosition();
        const Point eye{ static_cast<float>(cameraX),
            static_cast<float>(scene.map.getCellDy() * scene.camera.getCenterProj() + scene.map.groundHeightAt(cameraX, cameraZ)),
            static_cast<float>(cameraZ) };
        struct Flame {
            float distance;
            std::array<WorldMeshVertex, 6> corners;
        };
        std::vector<Flame> flames;
        const auto& models = scene.map.getModels();
        for (std::size_t index = 0; index < models.size(); ++index) {
            const auto& model = models[index];
            if (model.mesh->flames.empty()) {
                continue;
            }
            const auto pose = std::find_if(poses.begin(), poses.end(), [&](const auto& entry) { return entry.modelIndex == index; });
            const auto angle = std::remainder(model.yawDegrees, 360.0) * std::numbers::pi / 180.0;
            const auto cs = static_cast<float>(std::cos(angle));
            const auto sn = static_cast<float>(std::sin(angle));
            const auto size = static_cast<float>(model.height);
            const auto floor = static_cast<float>(scene.map.modelBaseHeight(model));
            const auto place = [&](const Point& point) {
                const Point rest{ static_cast<float>(model.x) + size * (point[0] * cs - point[2] * sn), floor + size * point[1],
                    static_cast<float>(model.y) + size * (point[0] * sn + point[2] * cs) };
                if (pose == poses.end()) {
                    return rest;
                }
                Point moved{};
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    moved[axis] = pose->transform[axis] * rest[0] + pose->transform[4 + axis] * rest[1]
                        + pose->transform[8 + axis] * rest[2] + pose->transform[12 + axis];
                }
                return moved;
            };
            for (std::size_t i = 0; i < model.mesh->flames.size(); ++i) {
                const auto& flame = model.mesh->flames[i];
                const auto base = place(flame.base);
                const auto tip = place(flame.tip);
                const Point axis{ tip[0] - base[0], tip[1] - base[1], tip[2] - base[2] };
                const Point view{ base[0] - eye[0], base[1] - eye[1], base[2] - eye[2] };
                if (view[0] * heading.first + view[2] * heading.second < -3.0f * std::hypot(axis[0], axis[1], axis[2])) {
                    continue; // Behind the player.
                }
                Point side{ axis[1] * view[2] - axis[2] * view[1], axis[2] * view[0] - axis[0] * view[2],
                    axis[0] * view[1] - axis[1] * view[0] };
                const auto length = std::hypot(side[0], side[1], side[2]);
                if (length < 1.0e-4f) {
                    continue;
                }
                const auto half = flame.width * size * 0.5f / length;
                const auto seed = std::fmod(0.137f + static_cast<float>(index) * 0.618f + static_cast<float>(i) * 0.381f, 1.0f) * 0.98f + 0.01f;
                const auto reach = flame.steady ? 2.6f : 1.8f;
                const auto from = flame.steady ? -0.9f : -0.12f;
                const auto to = flame.steady ? 1.8f : 2.45f;
                const auto corner = [&](float across, float along) {
                    return WorldMeshVertex{ base[0] + axis[0] * along + side[0] * half * across,
                        base[1] + axis[1] * along + side[1] * half * across, base[2] + axis[2] * along + side[2] * half * across,
                        across, along, flame.steady ? 1.0f + seed : seed };
                };
                flames.push_back({ std::hypot(view[0], view[1], view[2]), { corner(-reach, from), corner(reach, from), corner(-reach, to),
                    corner(-reach, to), corner(reach, from), corner(reach, to) } });
            }
        }
        if (flames.empty()) {
            return;
        }
        std::sort(flames.begin(), flames.end(), [](const Flame& a, const Flame& b) { return a.distance > b.distance; });
        std::vector<WorldMeshVertex> vertices;
        vertices.reserve(flames.size() * 6);
        for (const auto& flame : flames) {
            vertices.insert(vertices.end(), flame.corners.begin(), flame.corners.end());
        }
        glEnable(GL_BLEND);
        gl.blendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        const auto culling = glIsEnabled(GL_CULL_FACE);
        glDisable(GL_CULL_FACE);
        bindSpriteBuffers();
        gl.uniform3f(plasmaLocation, 4.0f, sceneSeconds(scene), 0.0f);
        gl.bufferData(kArrayBuffer, static_cast<std::ptrdiff_t>(vertices.size() * sizeof(WorldMeshVertex)), vertices.data(), kStreamDraw);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices.size()));
        gl.uniform3f(plasmaLocation, 0.0f, 0.0f, 0.0f);
        if (culling) {
            glEnable(GL_CULL_FACE);
        }
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }

    void drawHologram(const RenderSceneView& scene, std::pair<float, float> heading)
    {
        const auto* hologram = scene.hologram;
        if (!hologram || !hologram->image || hologram->image->empty() || hologram->opacity <= 0.0) {
            return;
        }
        if (!resources.hologramTexture) {
            glGenTextures(1, &resources.hologramTexture);
        }
        const auto& image = *hologram->image;
        glBindTexture(GL_TEXTURE_2D, resources.hologramTexture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, kClampToEdge);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, kClampToEdge);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width(), image.height(), 0,
            kBgra, GL_UNSIGNED_BYTE, image.pixels());
        gl.bindSampler(0, 0);

        const auto [forwardX, forwardZ] = heading;
        const auto x = static_cast<float>(hologram->x);
        const auto z = static_cast<float>(hologram->y);
        const auto bottom = static_cast<float>(hologram->bottom);
        const auto top = bottom + static_cast<float>(hologram->height);
        const auto rightX = -forwardZ * static_cast<float>(hologram->width) * 0.5f;
        const auto rightZ = forwardX * static_cast<float>(hologram->width) * 0.5f;
        const Billboard corners{{
            { x - rightX, bottom, z - rightZ, 0, 1 },
            { x + rightX, bottom, z + rightZ, 1, 1 },
            { x - rightX, top,    z - rightZ, 0, 0 },
            { x + rightX, top,    z + rightZ, 1, 0 },
        }};
        gl.uniform1f(hologramLocation, static_cast<float>(std::min(hologram->opacity, 1.0)));
        glEnable(GL_BLEND);
        gl.blendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        bindSpriteBuffers();
        drawBillboard(corners);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        gl.uniform1f(hologramLocation, 0.0f);
    }

    const FrameBuffer& render(const RenderSceneView& scene, int width, int height,
        OpenGLLighting lighting, OpenGLProjection mode)
    {
        if (width <= 0 || height <= 0) {
            throw std::invalid_argument("OpenGL frame dimensions must be positive.");
        }
        surface->activate();
        collectPoses(scene);
        const auto samePoses = std::equal(poses.begin(), poses.end(),
            movingModels.begin(), movingModels.end(), [](const auto& pose, auto index) { return pose.modelIndex == index; });
        const bool changedWorld = world != &scene.map;
        if (changedWorld) {
            uploadWorld(scene.map);
        }
        if (changedWorld || !samePoses) {
            forgetPointShadows();
        }
        if (frame.width() != static_cast<std::uint32_t>(width)
            || frame.height() != static_cast<std::uint32_t>(height)) {
            frame.resize(width, height);
        }

        updateInstruments(scene);

        const auto* skyMask = scene.map.solarSkyMask() && scene.map.getTexture(MapCell::TRANSPARENT_TEXTURE_KEY)
            ? loadWorldTexture(resources, scene.map, scene.map.solarSkyMask()) : nullptr;
        std::optional<solar::Sun> sun;
        if (skyMask) {
            const auto minute = lighting.solarMinute;
            sun = solar::at(minute / 60.0);
            if (sun->direct[0] > 0.0f) {
                updateSolarShadow(scene, minute, *sun);
            }
            gl.activeTexture(kTexture7);
            glBindTexture(GL_TEXTURE_2D, skyMask->name);
            gl.activeTexture(kTexture8);
            glBindTexture(GL_TEXTURE_2D, resources.solarShadowDepth);
            gl.activeTexture(kTexture0);
        }
        const auto* activeSun = sun ? &*sun : nullptr;
        collectLights(scene);
        updatePointShadows(scene.map);
        updateFloatingShadows(scene, activeSun);
        smoothSurfaces = mode == OpenGLProjection::Panoramic;
        resources.bindWorldTarget(width, height, smoothSurfaces ? antialiasing : 1);
        gl.bindVertexArray(resources.vertexArray);
        glViewport(0, 0, width, height);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        gl.useProgram(resources.worldProgram.name);
        worldSolarUniforms.update(gl, activeSun, cloudsOf(scene));
        if (activeSun) gl.uniformMatrix4fv(solarToClipLocation, 1, GL_FALSE, solarToClip.data());
        setLighting(scene, lighting);
        const auto haze = hazeOf(scene.map, activeSun);
        gl.uniform4fv(hazeLocation, 1, haze.data());
        gl.uniform2f(hazeReachLocation, scene.map.haze().start, scene.map.haze().full);
        const bool occluded = ambientOcclusion && mode == OpenGLProjection::Panoramic;
        gl.uniform1f(bounceLocation, occluded ? 0.10f : 0.0f);
        const bool reflectiveModels = scene.map.panorama360()
            && std::any_of(scene.map.getModels().begin(), scene.map.getModels().end(), [](const auto& model) {
                return model.mesh->material && model.mesh->material->panoramaReflection > 0.0f;
            });
        const auto* reflectionPanorama = reflectiveModels
            ? loadWorldTexture(resources, scene.map, MapCell::TRANSPARENT_TEXTURE_KEY) : nullptr;
        if (reflectionPanorama) {
            gl.activeTexture(kTexture6);
            glBindTexture(GL_TEXTURE_2D, reflectionPanorama->name);
            gl.activeTexture(kTexture0);
        }
        gl.uniformMatrix4fv(modelTransformLocation, 1, GL_FALSE, kIdentityModelTransform.data());
        gl.uniform1i(translucentPassLocation, false);
        const auto heading = cameraHeading(scene.camera);
        const auto [forwardX, forwardZ] = heading;
        const auto projection = cameraProjection(scene, wallProjectionScale, width, height, mode);
        const auto matrix = worldToClip(scene, heading, projection, backdropReach);
        gl.uniformMatrix4fv(matrixLocation, 1, GL_FALSE, matrix.data());
        updateView(matrix, scene, projection.focalY, height);
        gl.uniform3f(facingLocation, forwardX, forwardZ, projection.pitchSine);
        setFlashlight(scene, heading, projection);
        std::vector<BlendedDraw> blended;
        for (const auto& [quad, centerX, centerZ, shadingDistance, sphere] : worldDraws) {
            const auto [baseKey, overlayKey] = worldTextureLayer(scene.map, quad);
            if (!baseKey || MapCell::isTransparentTexture(baseKey)) {
                continue;
            }
            const auto* pose = findPose(quad);
            if (!pose && !worthDrawing(scene.map, quad, sphere)) {
                continue;
            }

            const auto* base = loadWorldTexture(resources, scene.map, baseKey);
            if (!base) {
                throw std::runtime_error("Missing OpenGL texture key " + std::to_string(baseKey));
            }
            const auto* overlay = overlayKey && !MapCell::isTransparentTexture(overlayKey)
                ? loadWorldTexture(resources, scene.map, overlayKey)
                : nullptr;
            auto material = makeMaterial(*base, quad.cutout, overlay, shadingDistance);
            if (quad.modelIndex) {
                applyModelMaterial(scene.map, *scene.map.getModels()[*quad.modelIndex].mesh, material, reflectionPanorama);
                if (activeSun && isBackdrop(scene.map, quad)) {
                    material.emissiveStrength *= solar::cityLights(*activeSun);
                }
            } else if (!overlay) {
                if (const auto* finish = scene.map.surfaceMaterial(baseKey)) {
                    const auto* normal = loadWorldTexture(resources, scene.map, finish->normalTexture);
                    const auto* arm = loadWorldTexture(resources, scene.map, finish->armTexture);
                    if (normal && arm) {
                        material.pbr = { 1.0f, 1.0f, static_cast<GLfloat>(finish->repeat), 3.0f };
                        material.normal = normal->name;
                        material.metallicRoughness = arm->name;
                    }
                } else if (base->wallDetail && !quad.cutout && shadingDistance == ShadingDistance::Wall) {
                    material.pbr = { 0.0f, 1.0f, 0.0f, 2.0f };
                    material.normal = base->wallDetail;
                }
            }
            bindMaterial(material);
            if (pose) {
                gl.uniformMatrix4fv(modelTransformLocation, 1, GL_FALSE, pose->transform.data());
            }
            const bool backdrop = isBackdrop(scene.map, quad);
            if (backdrop) gl.uniform1f(inverseDepthShadingLocation, 0.0f); // Meant for rooms.
            if (quad.flow) {
                const auto& flow = *quad.flow;
                gl.uniform1f(liquidLocation, 1.0f + sceneSeconds(scene));
                gl.uniform4fv(flowNorthLocation, 1, flow[0].data());
                gl.uniform4fv(flowSouthLocation, 1, flow[2].data());
            }
            drawSurface(quad);
            if (quad.flow) gl.uniform1f(liquidLocation, 0.0f);
            if (backdrop) gl.uniform1f(inverseDepthShadingLocation, inverseDepthShading(lighting));
            if (pose) {
                gl.uniformMatrix4fv(modelTransformLocation, 1, GL_FALSE, kIdentityModelTransform.data());
            }
            if (quad.cutout && (base->hasPartialAlpha || (overlay && overlay->hasPartialAlpha))) {
                blended.push_back({ centerX * forwardX + centerZ * forwardZ, material, quad });
            }
        }

        drawSpriteModels(scene, reflectionPanorama);
        drawSprites(scene, heading, blended);
        drawBlended(blended);
        drawFalls(scene);
        drawFlames(scene, heading);
        drawPlasma(scene, heading, projection);
        drawHologram(scene, heading);
        gl.bindSampler(0, 0);
        collectParticles(scene);
        resources.resolveWorldTarget(occluded || !particles.empty());
        if (occluded) {
            measureOcclusion(scene, projection, width, height);
        }
        airy = occluded && lightAir(scene, projection, heading, activeSun, width, height);
        drawParticles(scene, matrix, heading, projection, static_cast<float>(std::clamp(lighting.brightness, 0.05, 2.0)), activeSun);
        compositeFrame(scene, projection, width, height, mode == OpenGLProjection::Panoramic, activeSun);

        glReadBuffer(kColorAttachment);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(0, 0, width, height, kBgra, GL_UNSIGNED_BYTE, frame.data());
        const auto error = glGetError();
        if (error != GL_NO_ERROR) {
            throw std::runtime_error("OpenGL drawing or readback failed (error " + std::to_string(error) + ").");
        }
        return frame;
    }
};

OpenGLRenderer::OpenGLRenderer(double wallProjectionScale)
    : m_impl(std::make_unique<Impl>(wallProjectionScale))
{
}
OpenGLRenderer::~OpenGLRenderer() = default;

const FrameBuffer& OpenGLRenderer::render(const RenderSceneView& scene, int width, int height,
    OpenGLLighting lighting, OpenGLProjection projection)
{
    return m_impl->render(scene, width, height, lighting, projection);
}

void OpenGLRenderer::setAntialiasing(int samples)
{
    m_impl->surface->activate();
    GLint maximum = 1;
    glGetIntegerv(kMaxSamples, &maximum);
    m_impl->antialiasing = std::clamp(samples, 1, std::max(1, static_cast<int>(maximum)));
}

void OpenGLRenderer::setAmbientOcclusion(bool enabled) noexcept
{
    m_impl->ambientOcclusion = enabled;
}

void OpenGLRenderer::invalidateWorld() noexcept
{
    m_impl->world = nullptr;
}

std::string OpenGLRenderer::driverDescription() const
{
    m_impl->surface->activate();
    const auto* version = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    const auto* renderer = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    return std::string(version ? version : "unknown version") + " on "
        + (renderer ? renderer : "unknown renderer");
}
