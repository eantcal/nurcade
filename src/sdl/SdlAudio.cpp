// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "SdlAudio.h"

#include "OggVorbisDecoder.h"
#include "TextCompare.h"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <utility>

SdlAudio::SdlAudio()
{
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        m_device = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
    }
    if (m_device == 0) {
        std::cerr << "Playing without sound: " << SDL_GetError() << '\n';
    }
}

SdlAudio::~SdlAudio()
{
    m_voices.clear();
    m_music.reset();
    SDL_CloseAudioDevice(m_device);
}

std::optional<SdlAudio::Clip> SdlAudio::decode(const std::string& file)
{
    Clip clip;
    const auto extension = lowerCopy(std::filesystem::path(file).extension().string());
    if (extension == ".wav") {
        Uint8* samples = nullptr;
        Uint32 size = 0;
        if (!SDL_LoadWAV(file.c_str(), &clip.format, &samples, &size)) {
            return std::nullopt;
        }
        clip.samples.assign(samples, samples + size);
        SDL_free(samples);
        return clip;
    }
    if (extension == ".ogg" || extension == ".oga") {
        std::vector<short> samples;
        if (!decodeVorbisFile(file, samples, clip.format.channels, clip.format.freq)) {
            return std::nullopt;
        }
        clip.format.format = SDL_AUDIO_S16;
        const auto* bytes = reinterpret_cast<const Uint8*>(samples.data());
        clip.samples.assign(bytes, bytes + samples.size() * sizeof(short));
        return clip;
    }
    return std::nullopt;
}

const SdlAudio::Clip* SdlAudio::clip(const std::string& file)
{
    const auto [entry, added] = m_clips.try_emplace(file);
    if (added) {
        entry->second = decode(file);
        if (!entry->second) {
            std::cerr << "Cannot play the sound " << file << '\n';
        }
    }
    return entry->second ? &*entry->second : nullptr;
}

SdlAudio::Stream SdlAudio::start(const Clip& clip, int volumePercent)
{
    Stream stream(SDL_CreateAudioStream(&clip.format, nullptr));
    // The device gives the stream its output format, so it comes before the samples.
    if (!stream || !SDL_SetAudioStreamGain(stream.get(), static_cast<float>(std::clamp(volumePercent, 0, 100)) / 100.0f)
        || !SDL_BindAudioStream(m_device, stream.get())
        || !SDL_PutAudioStreamData(stream.get(), clip.samples.data(), static_cast<int>(clip.samples.size()))) {
        std::cerr << "Cannot play a sound: " << SDL_GetError() << '\n';
        return nullptr;
    }
    return stream;
}

bool SdlAudio::playEffect(const std::string& file, int volumePercent, std::stop_token stop)
{
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error)) {
        return false;
    }
    if (m_device != 0 && m_effectsEnabled && !stop.stop_requested()) {
        if (const auto* sound = clip(file)) {
            if (auto stream = start(*sound, volumePercent)) {
                SDL_FlushAudioStream(stream.get()); // Nothing follows.
                m_voices.push_back({ std::move(stream), std::move(stop) });
            }
        }
    }
    return true;
}

void SdlAudio::startMusic()
{
    m_music.reset();
    if (m_device == 0 || !m_musicEnabled || m_musicFile.empty()) {
        return;
    }
    if (const auto* music = clip(m_musicFile)) {
        m_music = start(*music, m_musicVolume);
    }
}

void SdlAudio::playMusic(const std::string& file, bool loop, int volumePercent)
{
    if (m_music && file == m_musicFile && loop == m_musicLoops) {
        setMusicVolume(volumePercent); // The same music goes on from one level to the next.
        return;
    }
    m_musicFile = file;
    m_musicLoops = loop;
    m_musicVolume = std::clamp(volumePercent, 0, 100);
    startMusic();
}

void SdlAudio::update()
{
    std::erase_if(m_voices, [](const Voice& voice) {
        return voice.stop.stop_requested() || SDL_GetAudioStreamQueued(voice.stream.get()) <= 0;
    });
    if (!m_music || !m_musicLoops) {
        return;
    }
    // Queue the next round early, so there is no gap.
    const auto& music = *clip(m_musicFile);
    if (SDL_GetAudioStreamQueued(m_music.get()) < static_cast<int>(music.samples.size())) {
        SDL_PutAudioStreamData(m_music.get(), music.samples.data(), static_cast<int>(music.samples.size()));
    }
}

void SdlAudio::toggleEffects()
{
    m_effectsEnabled = !m_effectsEnabled;
    if (!m_effectsEnabled) {
        m_voices.clear();
    }
}

void SdlAudio::toggleMusic()
{
    m_musicEnabled = !m_musicEnabled;
    startMusic();
}

void SdlAudio::setMusicVolume(int percent)
{
    m_musicVolume = std::clamp(percent, 0, 100);
    if (m_music) {
        SDL_SetAudioStreamGain(m_music.get(), static_cast<float>(m_musicVolume) / 100.0f);
    }
}
