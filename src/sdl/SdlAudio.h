// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <SDL3/SDL.h>

#include <map>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

// Plays the effects and the music of a world. Silent when there is no audio device.
class SdlAudio {
public:
    SdlAudio();
    SdlAudio(const SdlAudio&) = delete;
    SdlAudio& operator=(const SdlAudio&) = delete;
    ~SdlAudio();

    // Returns false when the file does not exist. WAV and Ogg Vorbis files play.
    bool playEffect(const std::string& file, int volumePercent, std::stop_token stop = {});
    void playMusic(const std::string& file, bool loop, int volumePercent); // An empty name means silence.

    // Call it at every frame.
    void update();

    bool effectsEnabled() const noexcept { return m_effectsEnabled; }
    void toggleEffects();
    bool musicEnabled() const noexcept { return m_musicEnabled; }
    void toggleMusic();
    bool hasMusic() const noexcept { return !m_musicFile.empty(); }
    int musicVolume() const noexcept { return m_musicVolume; }
    void setMusicVolume(int percent);

private:
    struct Clip {
        SDL_AudioSpec format{};
        std::vector<Uint8> samples;
    };
    struct DestroyStream {
        void operator()(SDL_AudioStream* stream) const noexcept { SDL_DestroyAudioStream(stream); }
    };
    using Stream = std::unique_ptr<SDL_AudioStream, DestroyStream>;
    struct Voice {
        Stream stream;
        std::stop_token stop;
    };

    static std::optional<Clip> decode(const std::string& file);
    const Clip* clip(const std::string& file); // Null when it cannot be read. Reports that once.
    Stream start(const Clip& clip, int volumePercent);
    void startMusic();

    SDL_AudioDeviceID m_device = 0;
    std::map<std::string, std::optional<Clip>> m_clips;
    std::vector<Voice> m_voices;

    Stream m_music;
    std::string m_musicFile;
    bool m_musicLoops = true;
    int m_musicVolume = 80;
    bool m_effectsEnabled = true;
    bool m_musicEnabled = true;
};
