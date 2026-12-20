// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// Decoded samples, ready for the mixer.
struct PcmSound {
    std::vector<std::uint8_t> bytes;
    int channels = 0;
    int sampleRate = 0;
    int bitsPerSample = 16;
};

// Reads Ogg Vorbis, WAV, MP3, WMA and AAC files. Every file is decoded once and then kept.
// Safe to call from any thread. Returns null when the file cannot be decoded.
std::shared_ptr<const PcmSound> loadSoundFile(const std::string& path, std::string* error = nullptr);

// MIDI files hold notes instead of samples. Only MCI plays them.
bool isSampledSoundFile(const std::string& path);
