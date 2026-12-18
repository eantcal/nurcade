// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "OpenGLSurface.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <stdexcept>

namespace {

class WglSurface final : public OpenGLSurface {
public:
    WglSurface()
    {
        try {
            create();
        }
        catch (...) {
            release();
            throw;
        }
    }

    ~WglSurface() override { release(); }

    void activate() override
    {
        if (wglGetCurrentContext() != m_context && !wglMakeCurrent(m_dc, m_context)) {
            throw std::runtime_error("Could not activate the OpenGL context.");
        }
    }

    Procedure procedure(const char* name) const noexcept override
    {
        const auto address = wglGetProcAddress(name);
        const auto value = reinterpret_cast<std::uintptr_t>(address);
        return value <= 3 || value == ~std::uintptr_t{0} ? nullptr : reinterpret_cast<Procedure>(address);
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
            WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, instance, nullptr);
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
        const auto createContext = reinterpret_cast<CreateContext>(procedure("wglCreateContextAttribsARB"));
        if (!createContext) {
            throw std::runtime_error("The driver cannot create modern OpenGL contexts.");
        }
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

    HWND m_window = nullptr;
    HDC m_dc = nullptr;
    HGLRC m_context = nullptr;
};

} // namespace

std::unique_ptr<OpenGLSurface> makeOpenGLSurface()
{
    return std::make_unique<WglSurface>();
}
