// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "HudCanvas.h"

#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <windows.h>

// Covers a window while its own thread is busy loading. A second thread draws it, so it keeps moving.
class LoadingScreen {
public:
    // The first picture is already visible on return.
    // A logo much wider than high already shows the title.
    LoadingScreen(HWND window, std::shared_ptr<Texture> logo, std::string title);
    LoadingScreen(const LoadingScreen&) = delete;
    LoadingScreen& operator=(const LoadingScreen&) = delete;
    // The last picture stays until something else draws on the window.
    ~LoadingScreen() = default;

    // Call it from the thread of the window, also to tell Windows that the program still responds.
    void report(double fraction, const std::string& stage);

private:
    void draw(HDC dc, int width, int height, double fraction, const std::string& stage, double seconds);
    void present(double fraction, double seconds);

    HWND m_window;
    std::shared_ptr<Texture> m_logo;
    Texture m_logoPicture; // In the size of the last picture.
    HudRect m_logoArea;
    std::string m_title;
    std::mutex m_mutex;
    double m_fraction = 0.0;
    std::string m_stage = "Starting";
    std::jthread m_painter; // Last, because it uses the others.
};
