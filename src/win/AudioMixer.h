// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "SoundFile.h"

#include <memory>
#include <stop_token>
#include <string>

// One output for the whole player. The music and every effect have a track and a volume of their own.
// Safe to call from any thread.
class AudioMixer {
public:
    static AudioMixer& instance();

    AudioMixer(const AudioMixer&) = delete;
    AudioMixer& operator=(const AudioMixer&) = delete;

    bool playEffect(std::shared_ptr<const PcmSound> sound, int volumePercent,
        std::stop_token stop = {}, std::string* error = nullptr);

    // Replaces the previous music. Without an audio output it starts as soon as there is one.
    bool playMusic(std::shared_ptr<const PcmSound> sound, bool loop, int volumePercent, std::string* error = nullptr);
    void setMusicVolume(int volumePercent);
    void stopMusic();

    // True when Windows has refused to open the output for a few seconds. Never waits.
    bool silent() const noexcept;

private:
    struct Impl;

    AudioMixer();
    ~AudioMixer() = delete; // Lives until the process ends, because other globals use it while they go away.

    std::unique_ptr<Impl> m_impl;
};
