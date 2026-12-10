// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <memory>
#include <string>

class FrameBuffer;
struct RenderSceneView;

class OpenGLRenderer {
public:
    OpenGLRenderer();
    ~OpenGLRenderer();

    OpenGLRenderer(const OpenGLRenderer&) = delete;
    OpenGLRenderer& operator=(const OpenGLRenderer&) = delete;

    // Draws world surfaces and billboard sprites with cutouts and returns a top-down BGRA frame for the Windows presenter.
    const FrameBuffer& render(const RenderSceneView& scene, int width, int height);
    void invalidateWorld() noexcept;
    std::string driverDescription() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};
