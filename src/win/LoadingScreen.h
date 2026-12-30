// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <mutex>
#include <string>
#include <thread>

#include <windows.h>

// Covers a window while its own thread is busy loading. A second thread draws it, so it keeps moving.
class LoadingScreen {
public:
    // The first picture is already visible on return.
    LoadingScreen(HWND window, HICON icon, std::string title);
    LoadingScreen(const LoadingScreen&) = delete;
    LoadingScreen& operator=(const LoadingScreen&) = delete;
    // The last picture stays until something else draws on the window.
    ~LoadingScreen() = default;

    // Call it from the thread of the window, also to tell Windows that the program still responds.
    void report(double fraction, const std::string& stage);

    static void draw(HDC dc, int width, int height, HICON icon, const std::string& title,
        double fraction, const std::string& stage, double seconds);

private:
    void present(double fraction, double seconds);

    HWND m_window;
    HICON m_icon;
    std::string m_title;
    std::mutex m_mutex;
    double m_fraction = 0.0;
    std::string m_stage = "Starting";
    std::jthread m_painter; // Last, because it uses the others.
};
