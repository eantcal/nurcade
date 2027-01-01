// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "AudioMixer.h"

#include <windows.h>
#include <combaseapi.h>
#include <wrl/client.h>
#include <xaudio2.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <list>
#include <mutex>
#include <optional>
#include <sstream>
#include <thread>
#include <utility>

namespace {
constexpr ULONGLONG kRetryMs = 2000;
constexpr ULONGLONG kSilentMs = 5000; // A change of device takes less.

float gain(int volumePercent) noexcept
{
    return static_cast<float>(std::clamp(volumePercent, 0, 100)) / 100.0f;
}

struct DestroyVoice {
    void operator()(IXAudio2Voice* voice) const noexcept { voice->DestroyVoice(); }
};

struct Track {
    std::shared_ptr<const PcmSound> sound; // The voice reads these samples.
    std::unique_ptr<IXAudio2SourceVoice, DestroyVoice> voice;
    // Destroyed first. It waits for a running call, so the voice is still there.
    std::unique_ptr<std::stop_callback<std::function<void()>>> onStop;

    bool finished() const noexcept
    {
        XAUDIO2_VOICE_STATE state{};
        voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        return state.BuffersQueued == 0;
    }
};

struct DeviceWatch : IXAudio2EngineCallback {
    std::atomic_bool lost { false };

    void STDMETHODCALLTYPE OnProcessingPassStart() override {}
    void STDMETHODCALLTYPE OnProcessingPassEnd() override {}
    void STDMETHODCALLTYPE OnCriticalError(HRESULT) override { lost = true; }
};
}

struct AudioMixer::Impl {
    struct Music {
        std::shared_ptr<const PcmSound> sound;
        bool loop = true;
        int volumePercent = 100;
    };

    bool check(HRESULT result, const char* action, std::string* error)
    {
        if (SUCCEEDED(result)) {
            return true;
        }
        if (error != nullptr) {
            std::ostringstream text;
            text << action << " failed: HRESULT 0x" << std::hex << static_cast<unsigned long>(result);
            *error = text.str();
        }
        return false;
    }

    // Opens the output on first use, and again after its device went away.
    bool ready(std::string* error)
    {
        if (engine && !watch.lost) {
            return true;
        }
        const auto now = GetTickCount64();
        if (lastAttempt != 0 && now - lastAttempt < kRetryMs) {
            if (error != nullptr) {
                *error = "No audio output.";
            }
            return false;
        }
        lastAttempt = now;
        close();
        if (!comReady) {
            CO_MTA_USAGE_COOKIE cookie{};
            comReady = SUCCEEDED(CoIncrementMTAUsage(&cookie));
        }
        IXAudio2MasteringVoice* created = nullptr;
        if (!check(XAudio2Create(&engine), "Opening the audio engine", error)
            || !check(engine->CreateMasteringVoice(&created), "Opening the audio output", error)) {
            close();
            if (silentSince == 0) {
                silentSince = now;
            }
            keepTrying();
            return false;
        }
        silentSince = 0;
        output.reset(created);
        engine->RegisterForCallbacks(&watch);
        watch.lost = false;
        if (music) {
            musicTrack = start(music->sound, music->volumePercent, music->loop, nullptr);
        }
        return true;
    }

    // The output can be missing for a while, as when headphones are plugged in. The sound comes back with it.
    void keepTrying()
    {
        if (watching) {
            return;
        }
        watching = true;
        std::thread([this] {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                std::lock_guard lock(mutex);
                if (music || silentSince != 0) {
                    ready(nullptr);
                }
            }
        }).detach(); // The mixer lives as long as the process.
    }

    void close() noexcept
    {
        effects.clear();
        musicTrack.reset();
        output.reset();
        engine.Reset();
    }

    std::optional<Track> start(const std::shared_ptr<const PcmSound>& sound, int volumePercent, bool loop, std::string* error)
    {
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = static_cast<WORD>(sound->channels);
        format.nSamplesPerSec = static_cast<DWORD>(sound->sampleRate);
        format.wBitsPerSample = static_cast<WORD>(sound->bitsPerSample);
        format.nBlockAlign = static_cast<WORD>(format.nChannels * format.wBitsPerSample / 8);
        format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;

        Track track;
        track.sound = sound;
        IXAudio2SourceVoice* created = nullptr;
        if (!check(engine->CreateSourceVoice(&created, &format), "Creating an audio track", error)) {
            return std::nullopt;
        }
        track.voice.reset(created);

        XAUDIO2_BUFFER buffer{};
        buffer.AudioBytes = static_cast<UINT32>(sound->bytes.size() - sound->bytes.size() % format.nBlockAlign);
        buffer.pAudioData = sound->bytes.data();
        buffer.Flags = XAUDIO2_END_OF_STREAM;
        buffer.LoopCount = loop ? XAUDIO2_LOOP_INFINITE : 0;
        if (!check(created->SetVolume(gain(volumePercent)), "Setting the volume", error)
            || !check(created->SubmitSourceBuffer(&buffer), "Playing a sound", error)
            || !check(created->Start(), "Playing a sound", error)) {
            return std::nullopt;
        }
        return track;
    }

    std::mutex mutex;
    DeviceWatch watch;
    Microsoft::WRL::ComPtr<IXAudio2> engine;
    std::unique_ptr<IXAudio2MasteringVoice, DestroyVoice> output;
    std::list<Track> effects;
    std::optional<Track> musicTrack;
    std::optional<Music> music; // To start it again on a new device.
    ULONGLONG lastAttempt = 0;
    std::atomic<ULONGLONG> silentSince { 0 }; // The first refusal, or zero while the output works.
    bool comReady = false;
    bool watching = false;
};

AudioMixer::AudioMixer()
    : m_impl(std::make_unique<Impl>())
{
}

AudioMixer& AudioMixer::instance()
{
    static auto* const mixer = new AudioMixer;
    return *mixer;
}

bool AudioMixer::playEffect(
    std::shared_ptr<const PcmSound> sound, int volumePercent, std::stop_token stop, std::string* error)
{
    if (!sound || stop.stop_requested()) {
        return sound != nullptr;
    }
    std::lock_guard lock(m_impl->mutex);
    if (!m_impl->ready(error)) {
        return false;
    }
    m_impl->effects.remove_if([](const Track& track) { return track.finished(); });
    auto track = m_impl->start(sound, volumePercent, false, error);
    if (!track) {
        return false;
    }
    if (stop.stop_possible()) {
        auto* const voice = track->voice.get();
        track->onStop = std::make_unique<std::stop_callback<std::function<void()>>>(std::move(stop), [voice] {
            voice->Stop();
            voice->FlushSourceBuffers();
        });
    }
    m_impl->effects.push_back(std::move(*track));
    return true;
}

bool AudioMixer::playMusic(std::shared_ptr<const PcmSound> sound, bool loop, int volumePercent, std::string* error)
{
    if (!sound) {
        return false;
    }
    std::lock_guard lock(m_impl->mutex);
    m_impl->musicTrack.reset();
    m_impl->music.reset();
    m_impl->keepTrying();
    if (!m_impl->ready(nullptr)) {
        m_impl->music = { std::move(sound), loop, volumePercent };
        return true;
    }
    m_impl->musicTrack = m_impl->start(sound, volumePercent, loop, error);
    if (!m_impl->musicTrack) {
        return false;
    }
    m_impl->music = { std::move(sound), loop, volumePercent };
    return true;
}

void AudioMixer::setMusicVolume(int volumePercent)
{
    std::lock_guard lock(m_impl->mutex);
    if (m_impl->music) {
        m_impl->music->volumePercent = volumePercent;
    }
    if (m_impl->musicTrack) {
        m_impl->musicTrack->voice->SetVolume(gain(volumePercent));
    }
}

bool AudioMixer::silent() const noexcept
{
    const auto since = m_impl->silentSince.load();
    return since != 0 && GetTickCount64() - since >= kSilentMs;
}

void AudioMixer::stopMusic()
{
    std::lock_guard lock(m_impl->mutex);
    m_impl->music.reset();
    m_impl->musicTrack.reset();
}
