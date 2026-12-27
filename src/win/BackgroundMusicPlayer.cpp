// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#include "BackgroundMusicPlayer.h"
#include "AudioMixer.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <atomic>
#include <sstream>

namespace {
std::atomic<unsigned> g_nextAlias { 1 };

std::string mciErrorText(MCIERROR error)
{
    char text[256] = { 0 };
    if (mciGetErrorStringA(error, text, sizeof(text))) {
        return text;
    }

    std::ostringstream stream;
    stream << "MCI error " << error;
    return stream.str();
}

bool sendMci(const std::string& command, std::string* error)
{
    const auto result = mciSendStringA(command.c_str(), nullptr, 0, nullptr);
    if (result == 0) {
        return true;
    }

    if (error != nullptr) {
        *error = mciErrorText(result) + " [" + command + "]";
    }

    return false;
}

int clampVolumePercent(int volumePercent) noexcept
{
    if (volumePercent < 0) {
        return 0;
    }

    if (volumePercent > 100) {
        return 100;
    }

    return volumePercent;
}

int volumePercentToMci(int volumePercent) noexcept
{
    return clampVolumePercent(volumePercent) * 10;
}
}

BackgroundMusicPlayer::BackgroundMusicPlayer()
{
    std::ostringstream alias;
    alias << "nurcade_music_" << g_nextAlias++;
    m_alias = alias.str();
}

BackgroundMusicPlayer::~BackgroundMusicPlayer()
{
    stop();
}

bool BackgroundMusicPlayer::play(
    const std::string& path,
    bool loop,
    int volumePercent,
    std::string* error)
{
    stop();
    m_volumePercent = clampVolumePercent(volumePercent);

    if (path.empty()) {
        return true;
    }

    if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (error != nullptr) {
            *error = "Background music file not found: " + path;
        }
        return false;
    }

    if (isSampledSoundFile(path)) {
        if (!AudioMixer::instance().playMusic(loadSoundFile(path, error), loop, m_volumePercent, error)) {
            return false;
        }
        m_backend = Backend::Mixer;
        m_open = true;
        m_path = path;
        return true;
    }

    const auto openCommand =
        "open \"" + path + "\"" + " type sequencer alias " + m_alias;
    if (!sendMci(openCommand, error)) {
        return false;
    }

    m_open = true;
    m_backend = Backend::Mci;
    m_path = path;

    if (!setVolumePercent(m_volumePercent, error)) {
        stop();
        return false;
    }

    const auto playCommand =
        "play " + m_alias + (loop ? " repeat" : std::string());
    if (!sendMci(playCommand, error)) {
        stop();
        return false;
    }

    return true;
}

bool BackgroundMusicPlayer::setVolumePercent(
    int volumePercent,
    std::string* error)
{
    m_volumePercent = clampVolumePercent(volumePercent);
    if (!m_open) {
        return true;
    }

    if (m_backend == Backend::Mixer) {
        AudioMixer::instance().setMusicVolume(m_volumePercent);
        return true;
    }

    const auto command =
        "setaudio " + m_alias + " volume to "
        + std::to_string(volumePercentToMci(m_volumePercent));
    return sendMci(command, error);
}

void BackgroundMusicPlayer::stop() noexcept
{
    if (!m_open) {
        return;
    }

    if (m_backend == Backend::Mixer) {
        AudioMixer::instance().stopMusic();
        m_open = false;
        m_backend = Backend::None;
        m_path.clear();
        return;
    }

    const auto stopCommand = "stop " + m_alias;
    mciSendStringA(stopCommand.c_str(), nullptr, 0, nullptr);

    const auto closeCommand = "close " + m_alias;
    mciSendStringA(closeCommand.c_str(), nullptr, 0, nullptr);

    m_open = false;
    m_backend = Backend::None;
    m_path.clear();
}
