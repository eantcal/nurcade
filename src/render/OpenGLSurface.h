// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <memory>

// Owns an OpenGL 3.3 core context. Frames are drawn offscreen, so it shows no window.
class OpenGLSurface {
public:
    using Procedure = void (*)();

    OpenGLSurface() = default;
    OpenGLSurface(const OpenGLSurface&) = delete;
    OpenGLSurface& operator=(const OpenGLSurface&) = delete;
    virtual ~OpenGLSurface() = default;

    virtual void activate() = 0;
    // Requires the active context. Returns null when the driver lacks the procedure.
    virtual Procedure procedure(const char* name) const noexcept = 0;
};

// Implemented by each platform library. The returned context is active.
std::unique_ptr<OpenGLSurface> makeOpenGLSurface();
