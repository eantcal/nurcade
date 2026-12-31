// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "Voice.h"

#include <algorithm>
#include <cmath>
#include <numbers>

VoiceStyle voiceStyle(Voice voice, Language language) noexcept
{
    switch (voice) {
    case Voice::Pilot:
        return { .tempo = 0.96, .pitch = 0.80, .machine = true };
    case Voice::Player:
        return { .tempo = 1.04, .pitch = 0.87 };
    case Voice::Captive:
        // In Italian a woman reads, also for the guide.
        return language == Language::Italian ? VoiceStyle{ .tempo = 0.97, .pitch = 1.07 }
                                             : VoiceStyle{ .tempo = 0.98, .pitch = 1.17 };
    case Voice::CaptiveMan:
        return { .tempo = 1.0, .pitch = 1.05 };
    case Voice::Doctor:
        return { .tempo = 0.90, .pitch = 0.94 };
    case Voice::Guide:
        break;
    }
    return {};
}

VoiceModel voiceModel(Voice voice, Language language) noexcept
{
    if (language == Language::English) {
        return { "en_GB-alan-medium", "" };
    }
    if (voice == Voice::Guide || voice == Voice::Captive) {
        return { "it_IT-paola-medium", "it_IT-paola-medium/", 0.5f, 0.333f, 1.25f };
    }
    return { "it_IT-riccardo-x_low", "it_IT-riccardo-x_low/", 0.667f, 0.8f, 1.65f };
}

std::optional<Voice> voiceFromName(std::string_view name) noexcept
{
    if (name == "guide") {
        return Voice::Guide;
    }
    if (name == "pilot") {
        return Voice::Pilot;
    }
    if (name == "player") {
        return Voice::Player;
    }
    if (name == "captive") {
        return Voice::Captive;
    }
    if (name == "captive_man") {
        return Voice::CaptiveMan;
    }
    if (name == "doctor") {
        return Voice::Doctor;
    }
    return std::nullopt;
}

std::vector<short> shapeVoice(std::span<const float> samples, int playbackRate, const VoiceStyle& style, float gain)
{
    std::vector<float> sound(samples.size());
    std::transform(samples.begin(), samples.end(), sound.begin(), [gain](float sample) { return sample * gain; });
    if (style.machine && playbackRate > 0) {
        constexpr double ringHz = 52.0;
        constexpr double lowCutHz = 220.0;
        constexpr double highCutHz = 3600.0;
        const auto turn = 2.0 * std::numbers::pi / playbackRate;
        const auto low = 1.0 - std::exp(-turn * lowCutHz);
        const auto high = 1.0 - std::exp(-turn * highCutHz);
        const auto delay = static_cast<std::size_t>(playbackRate * 0.011); // A short tube.
        double rumble = 0.0;
        double smooth = 0.0;
        for (std::size_t i = 0; i < sound.size(); ++i) {
            const auto ringing = sound[i] * (0.62 + 0.38 * std::sin(turn * ringHz * static_cast<double>(i)));
            rumble += low * (ringing - rumble);
            smooth += high * (ringing - rumble - smooth);
            const auto echo = i >= delay ? 0.42 * sound[i - delay] : 0.0;
            sound[i] = static_cast<float>(std::tanh(1.9 * smooth + echo));
        }
    }
    std::vector<short> result(sound.size());
    std::transform(sound.begin(), sound.end(), result.begin(), [](float sample) {
        return static_cast<short>(std::clamp(sample, -1.0f, 1.0f) * 32767.0f);
    });
    return result;
}
