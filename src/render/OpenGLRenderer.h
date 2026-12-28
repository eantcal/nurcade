// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <memory>
#include <string>

class FrameBuffer;
struct RenderSceneView;

struct OpenGLLighting {
    double brightness = 1.0;
    double depthShading = 0.0; // Zero disables distance attenuation.
    int solarMinute = 8 * 60; // Minute of day on worlds with a solar sky mask.
};

enum class OpenGLProjection { Legacy, Panoramic };

class OpenGLRenderer {
public:
    // Use the same wall projection scale as the software renderer for this viewport.
    explicit OpenGLRenderer(double wallProjectionScale);
    ~OpenGLRenderer();

    OpenGLRenderer(const OpenGLRenderer&) = delete;
    OpenGLRenderer& operator=(const OpenGLRenderer&) = delete;

    // Draws world surfaces and billboard sprites with cutouts and returns a top-down BGRA frame for the presenter.
    const FrameBuffer& render(const RenderSceneView& scene, int width, int height,
        OpenGLLighting lighting = {}, OpenGLProjection projection = OpenGLProjection::Legacy);
    // Samples per pixel for the panoramic projection. One disables antialiasing.
    void setAntialiasing(int samples);
    // In the panoramic projection, darkens corners and contacts and lets the light of lamps bounce. Off at first.
    void setAmbientOcclusion(bool enabled) noexcept;
    void invalidateWorld() noexcept;
    std::string driverDescription() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};
