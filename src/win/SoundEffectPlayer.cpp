// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2018
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#include "SoundEffectPlayer.h"
#include "AudioMixer.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <sstream>
#include <utility>

namespace {
std::atomic<unsigned> g_nextEffectAlias { 1 };

DWORD CALLBACK runBackgroundTask(LPVOID parameter)
{
    std::unique_ptr<std::function<void()>> task(
        static_cast<std::function<void()>*>(parameter));
    try {
        (*task)();
    }
    catch (...) {
    }

    return 0;
}

bool queueBackgroundTask(std::function<void()> task, std::string* error)
{
    auto context = std::make_unique<std::function<void()>>(std::move(task));
    if (!QueueUserWorkItem(
            runBackgroundTask,
            context.get(),
            WT_EXECUTEDEFAULT)) {
        if (error != nullptr) {
            *error = "Could not queue sound effect on the Windows thread pool.";
        }
        return false;
    }

    context.release();
    return true;
}

// MCI plays the notes of a MIDI file and blocks until the end.
void playMidi(const std::string& path, int volumePercent)
{
    const auto alias = "nurcade_effect_" + std::to_string(g_nextEffectAlias++);
    const auto send = [](const std::string& command) {
        return mciSendStringA(command.c_str(), nullptr, 0, nullptr) == 0;
    };
    if (!send("open \"" + path + "\" type sequencer alias " + alias)) {
        return;
    }
    if (send("setaudio " + alias + " volume to " + std::to_string(std::clamp(volumePercent, 0, 100) * 10))) {
        send("play " + alias + " wait");
    }
    send("close " + alias);
}
}

bool SoundEffectPlayer::playOnce(
    const std::string& path,
    int volumePercent,
    std::string* error,
    std::stop_token stop)
{
    if (path.empty()) {
        if (error != nullptr) {
            *error = "Sound effect path is empty.";
        }
        return false;
    }

    if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (error != nullptr) {
            *error = "Sound effect file not found: " + path;
        }
        return false;
    }

    if (isSampledSoundFile(path)) {
        // Decoding and starting a track stay off the game thread.
        return queueBackgroundTask(
            [path, volumePercent, stop = std::move(stop)] {
                if (!stop.stop_requested()) {
                    AudioMixer::instance().playEffect(loadSoundFile(path), volumePercent, stop);
                }
            },
            error);
    }

    if (stop.stop_possible()) {
        if (error != nullptr) {
            *error = "This sound effect format does not support cancellation: " + path;
        }
        return false;
    }
    return queueBackgroundTask([path, volumePercent] { playMidi(path, volumePercent); }, error);
}
