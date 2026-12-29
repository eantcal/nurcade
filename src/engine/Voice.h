// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <optional>
#include <span>
#include <string_view>
#include <vector>

// Who speaks. One voice model reads for everybody, and the style makes each of them different.
enum class Voice {
    Guide,
    Pilot, // A cyborg.
    Player,
    Captive, // The person to rescue.
    Doctor // An old man.
};

struct VoiceStyle {
    double tempo = 1.0; // Of the speech, whatever the pitch.
    double pitch = 1.0;
    bool machine = false; // Rings like metal, through a small loudspeaker.

    // The speed to ask from the model. Playing its samples faster or slower sets the pitch and the rest of the tempo.
    double modelSpeed() const noexcept { return tempo / pitch; }
    int playbackRate(int sampleRate) const noexcept { return static_cast<int>(sampleRate * pitch + 0.5); }
};

VoiceStyle voiceStyle(Voice voice) noexcept;
std::optional<Voice> voiceFromName(std::string_view name) noexcept; // "guide", "pilot", "player", "captive" or "doctor".

// From samples between -1 and 1 to 16 bits, with the sound of the style. The rate is the one of the playback.
std::vector<short> shapeVoice(std::span<const float> samples, int playbackRate, const VoiceStyle& style);
