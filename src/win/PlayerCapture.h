// Part of nuRCADE. Licensed under the MIT License, see COPYING.
#pragma once

#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

class FrameBuffer;

// Saves what the player sees as PNG photos and GIF recordings, on its own thread.
class PlayerCapture {
public:
    // Without a folder, files go to Pictures\nuRCADE in the user folder. A game sets its own name.
    explicit PlayerCapture(std::filesystem::path folder = {}) : m_folder(std::move(folder)) {}
    ~PlayerCapture();
    void setName(const std::string& name) { m_name = std::filesystem::path(std::u8string(name.begin(), name.end())).wstring(); }
    void photo() { m_photo = true; }
    void toggle();
    bool recording() const { return m_record; }
    void submit(const FrameBuffer&, int width, int height);
    void overlay(HDC, int x, int y);
    void finish();

private:
    enum class Action { Photo, Start, Frame, Stop };
    struct Job {
        Action action;
        ULONGLONG time;
        UINT width = 0, height = 0;
        std::vector<unsigned> pixels;
        unsigned recording = 0;
    };
    void run();
    void enqueue(Job job);
    void recycle(std::vector<unsigned>&& pixels);
    const std::filesystem::path m_folder;
    std::wstring m_name = L"nuRCADE"; // Of the folder and of the files. Set before the first picture.
    std::mutex m_mutex;
    std::condition_variable m_ready;
    std::deque<Job> m_jobs;
    std::vector<std::vector<unsigned>> m_spare; // Allocating big pictures would slow the game down.
    bool m_done = false;
    std::thread m_worker;
    bool m_photo = false, m_record = false, m_started = false;
    unsigned m_recording = 0; // Number of the current or last one.
    std::atomic<unsigned> m_failedRecording = 0;
    ULONGLONG m_next = 0, m_until = 0;
    const char* m_message = nullptr;
    std::atomic<const char*> m_result{nullptr};
};

