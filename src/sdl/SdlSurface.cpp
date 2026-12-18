// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "OpenGLSurface.h"

#include <SDL3/SDL.h>

#include <stdexcept>
#include <string>

namespace {

[[noreturn]] void fail(const char* action)
{
    throw std::runtime_error(std::string(action) + ": " + SDL_GetError());
}

class SdlSurface final : public OpenGLSurface {
public:
    SdlSurface()
    {
        if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
            fail("Could not start the SDL video system");
        }
        try {
            create();
        }
        catch (...) {
            release();
            throw;
        }
    }

    ~SdlSurface() override { release(); }

    void activate() override
    {
        // SDL's own renderer may have activated another context since the last frame.
        if (SDL_GL_GetCurrentContext() != m_context && !SDL_GL_MakeCurrent(m_window, m_context)) {
            fail("Could not activate the OpenGL context");
        }
    }

    Procedure procedure(const char* name) const noexcept override
    {
        return SDL_GL_GetProcAddress(name);
    }

private:
    void create()
    {
        SDL_GL_ResetAttributes();
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        m_window = SDL_CreateWindow("nuRCADE OpenGL surface", 16, 16, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        if (!m_window) {
            fail("Could not create the hidden OpenGL window");
        }
        m_context = SDL_GL_CreateContext(m_window);
        if (!m_context) {
            fail("The driver could not create an OpenGL 3.3 core context");
        }
        SDL_GL_ResetAttributes();
        activate();
    }

    void release() noexcept
    {
        if (m_context) {
            SDL_GL_DestroyContext(m_context);
        }
        if (m_window) {
            SDL_DestroyWindow(m_window);
        }
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }

    SDL_Window* m_window = nullptr;
    SDL_GLContext m_context = nullptr;
};

} // namespace

std::unique_ptr<OpenGLSurface> makeOpenGLSurface()
{
    return std::make_unique<SdlSurface>();
}
