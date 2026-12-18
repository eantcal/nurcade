// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "ActorSystem.h"
#include "WorldMap.h"

#include <cstddef>
#include <functional>
#include <random>
#include <stop_token>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

struct Sprite;
struct SpriteModelSound;

// Decides which sounds actors make and how loud they are. The player program does the playing.
class ActorSounds {
public:
    using Kind = WorldMap::ActorSound;
    // Receives a file relative to the world and a volume in percent.
    using Output = std::function<void(const std::string& file, int volumePercent, std::stop_token stop)>;

    explicit ActorSounds(Output output = {})
        : m_output(std::move(output))
    {
    }

    void play(const std::string& file, int volumePercent = 100, std::stop_token stop = {}) const;

    // Fades with the distance and behind walls.
    double gain(const ActorScene& scene, const Sprite& sprite, Kind kind = Kind::Local) const;

    void playEffect(const ActorScene& scene, const SpriteActor& actor, const Sprite& sprite,
        const char* file, int volume, Kind kind) const;

    // Returns false when the actor's model has no sound for the event.
    bool playEvent(const ActorScene& scene, const Sprite& sprite, const std::string& event,
        std::stop_token stop, Kind kind = Kind::Local);

    void playHurt(const ActorScene& scene, SpriteActor& actor, const Sprite& sprite);

    // Interrupts longer clips when a door closes or the listener moves out of range.
    void updateAudibility(const ActorScene& scene, std::vector<SpriteActor>& actors) const;

    // Actors talk now and then while roaming, more often while hunting, and once on noticing the player.
    void updateVoices(const ActorScene& scene, std::vector<SpriteActor>& actors, double deltaSeconds);

    void updateWalk(const ActorScene& scene, std::vector<SpriteActor>& actors) const;

    void reset() noexcept { speechSecondsRemaining = m_gruntSecondsRemaining = 0.0; }

    double speechSecondsRemaining = 0.0; // Somebody, possibly the guide, is talking.

private:
    bool speak(const ActorScene& scene, const SpriteActor& actor, const Sprite& sprite, const std::string& event);
    double randomSeconds(double low, double high);

    Output m_output;
    double m_gruntSecondsRemaining = 0.0;
    std::minstd_rand m_random{ std::random_device{}() };
    std::unordered_map<const std::vector<SpriteModelSound>*, std::size_t> m_lastPicks;
};
