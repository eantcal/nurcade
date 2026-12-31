// This file is part of nuRCADE. Licensed under the MIT License. See COPYING.
#pragma once

#include "HudCanvas.h"
#include "Texture.h"

#include <nlohmann/json_fwd.hpp>

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <vector>

// A message that somebody left. The player finds it in a drive or at a terminal, and the guide shows it page by page.
struct Recording {
    struct Page {
        std::string heading;
        std::string text; // Shown letter by letter while the guide reads it.
        std::string picture; // Relative to the world. May be empty.
    };

    std::string title;
    std::string subtitle;
    std::vector<Page> pages;
    // Where the file breaks off, from 0 to 1. The last page falls apart before its end.
    double readable = 1.0;
    std::string found; // The message when the player takes it.
    std::string after; // What the guide says at the end.
    std::string objective; // Set when the mission needs it.
    std::string hint; // How the guide leads to it. Empty repeats the objective.
    std::string keyId; // A key for whoever listens.
    bool revealsNodes = false; // Nobody knows about the nodes of the mission before.

    bool damaged() const noexcept { return readable < 1.0; }
    bool needed() const noexcept { return !objective.empty(); }
};

using Recordings = std::map<std::string, Recording>;

Recordings readRecordings(const nlohmann::json& world); // The object "recordings" of a world.

// What the projection of a page needs from the player program.
class HologramTools {
public:
    virtual ~HologramTools() = default;
    // Paints on a black image, that keeps its size.
    virtual void draw(Texture& image, const std::function<void(HudCanvas&)>& paint) = 0;
    virtual const Texture* picture(const std::string& file) = 0; // May be null.
};

// Goes through the pages at the pace of the voice.
class RecordingPlayer {
public:
    void start(const Recording& recording);
    void stop() noexcept { m_recording = {}; m_stage = Stage::Idle; }

    bool active() const noexcept { return m_stage != Stage::Idle; } // Until the last words after the pages.
    bool showing() const noexcept { return m_stage == Stage::Pages || m_stage == Stage::Breaking; }

    // Returns what the guide has to say now, or nothing.
    std::string advance(double seconds);

    void paint(Texture& image, HologramTools& tools) const;

    static double readingSeconds(const std::string& text); // In the language of the player.

private:
    enum class Stage { Idle, Pages, Breaking, After };

    Recording m_recording;
    Stage m_stage = Stage::Idle;
    std::size_t m_page = 0;
    double m_elapsed = 0.0; // On this page or stage.
    double m_clock = 0.0;
    bool m_spoken = false;
};

inline constexpr int kRecordingWidth = 512;
inline constexpr int kRecordingHeight = 576;
