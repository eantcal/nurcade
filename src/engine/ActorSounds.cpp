// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "ActorSounds.h"

#include "Player.h"
#include "Sprite.h"
#include "SpriteCollection.h"

#include <algorithm>
#include <cmath>
#include <utility>

void ActorSounds::play(const std::string& file, int volumePercent, std::stop_token stop) const
{
    if (m_output && !file.empty()) {
        m_output(file, volumePercent, std::move(stop));
    }
}

double ActorSounds::gain(const ActorScene& scene, const Sprite& sprite, Kind kind) const
{
    return scene.map.actorSoundGain(scene.player.getPosition(), { sprite.x, sprite.y }, kind);
}

void ActorSounds::playEffect(const ActorScene& scene, const SpriteActor& actor, const Sprite& sprite,
    const char* file, int volume, Kind kind) const
{
    const auto scaled = static_cast<int>(std::lround(volume * gain(scene, sprite, kind)));
    if (scaled > 0) {
        play(file, scaled, kind == Kind::Shot ? actor.shotStop.get_token() : actor.soundStop.get_token());
    }
}

double ActorSounds::randomSeconds(double low, double high)
{
    return std::uniform_real_distribution{ low, high }(m_random);
}

bool ActorSounds::playEvent(const ActorScene& scene, const Sprite& sprite, const std::string& event,
    std::stop_token stop, Kind kind)
{
    if (!sprite.model) {
        return false;
    }
    const auto found = sprite.model->sounds.find(event);
    if (found == sprite.model->sounds.end()) {
        return false;
    }
    const bool grunt = event == "hurt" || (event == "attack" && kind == Kind::Local);
    if (grunt && speechSecondsRemaining > 0.0) {
        return false;
    }
    const auto& variants = found->second;
    // Never the same recording twice in a row.
    auto pick = (std::min)(static_cast<std::size_t>(randomSeconds(0.0, static_cast<double>(variants.size()))),
        variants.size() - 1);
    if (const auto last = m_lastPicks.find(&variants); last != m_lastPicks.end() && last->second == pick) {
        pick = (pick + 1) % variants.size();
    }
    m_lastPicks[&variants] = pick;
    const auto& sound = variants[pick];
    const auto volume = static_cast<int>(std::lround(sound.volume * gain(scene, sprite, kind)));
    if (volume > 0) {
        // Leave room for the demo's short combat grunts before starting another line.
        if (grunt || event == "death") {
            m_gruntSecondsRemaining = (std::max)(m_gruntSecondsRemaining, event == "death" ? 1.8 : 1.0);
        }
        const bool underSpeech = event == "death" && speechSecondsRemaining > 0.0;
        play(sound.file, underSpeech ? (volume + 1) / 2 : volume, std::move(stop));
    }
    return true;
}

void ActorSounds::playHurt(const ActorScene& scene, SpriteActor& actor, const Sprite& sprite)
{
    if (actor.hurtSoundSecondsRemaining <= 0.0 && playEvent(scene, sprite, "hurt", actor.soundStop.get_token())) {
        actor.hurtSoundSecondsRemaining = 0.45;
        actor.voiceSecondsRemaining = (std::max)(actor.voiceSecondsRemaining, 1.5);
    }
}

void ActorSounds::updateAudibility(const ActorScene& scene, std::vector<SpriteActor>& actors) const
{
    for (auto& actor : actors) {
        const auto* sprite = scene.sprites.get(actor.spriteIndex);
        const auto updateChannel = [&](std::stop_source& channel, Kind kind) {
            if (!sprite || gain(scene, *sprite, kind) <= 0.0) {
                channel.request_stop();
            }
            else if (!actor.dead && channel.stop_requested()) {
                channel = {};
            }
        };
        updateChannel(actor.soundStop, Kind::Local);
        if (actor.rangedAttack) {
            updateChannel(actor.shotStop, Kind::Shot);
        }
    }
}

// One actor talks at a time, so that the lines stay intelligible.
bool ActorSounds::speak(const ActorScene& scene, const SpriteActor& actor, const Sprite& sprite,
    const std::string& event)
{
    constexpr double lineSeconds = 3.5;
    if (speechSecondsRemaining > 0.0 || m_gruntSecondsRemaining > 0.0 || gain(scene, sprite) <= 0.0
        || !playEvent(scene, sprite, event, actor.soundStop.get_token(), Kind::Speech)) {
        return false;
    }
    speechSecondsRemaining = lineSeconds;
    return true;
}

void ActorSounds::updateVoices(const ActorScene& scene, std::vector<SpriteActor>& actors, double deltaSeconds)
{
    m_gruntSecondsRemaining = (std::max)(0.0, m_gruntSecondsRemaining - deltaSeconds);
    speechSecondsRemaining = (std::max)(0.0, speechSecondsRemaining - deltaSeconds);
    for (auto& actor : actors) {
        const auto* sprite = scene.sprites.get(actor.spriteIndex);
        if (!sprite || !sprite->visible || actor.dead || !sprite->model || sprite->model->sounds.empty()) {
            continue;
        }
        actor.hurtSoundSecondsRemaining = (std::max)(0.0, actor.hurtSoundSecondsRemaining - deltaSeconds);
        const bool hunting = actor.state == ActorState::Chasing || actor.state == ActorState::Attacking
            || sprite->activeAnimation == "attack";
        if (hunting) {
            const bool noticed = actor.alertSecondsRemaining <= 0.0;
            actor.alertSecondsRemaining = 8.0;
            if (noticed && speak(scene, actor, *sprite, "alert")) {
                actor.voiceSecondsRemaining = randomSeconds(5.0, 9.0);
                continue;
            }
        }
        else {
            actor.alertSecondsRemaining = (std::max)(0.0, actor.alertSecondsRemaining - deltaSeconds);
        }
        if (actor.voiceSecondsRemaining <= 0.0) {
            actor.voiceSecondsRemaining = randomSeconds(2.0, 10.0);
        }
        actor.voiceSecondsRemaining -= deltaSeconds;
        if (actor.voiceSecondsRemaining <= 0.0) {
            const bool spoke = speak(scene, actor, *sprite, "voice");
            actor.voiceSecondsRemaining = !spoke ? randomSeconds(2.0, 5.0)
                : hunting ? randomSeconds(6.0, 10.0) : randomSeconds(10.0, 18.0);
        }
    }
}

void ActorSounds::updateWalk(const ActorScene& scene, std::vector<SpriteActor>& actors) const
{
    for (auto& actor : actors) {
        const auto* sprite = scene.sprites.get(actor.spriteIndex);
        if (!sprite || !sprite->visible || actor.dead || !sprite->model || sprite->model->walkSounds.empty()
            || sprite->activeAnimation != "walk") {
            actor.nextWalkSoundFrame = 0;
            continue;
        }
        std::size_t frameCount = 0;
        double frameSeconds = 0.0;
        bool loop = true;
        if (sprite->model->rig) {
            const auto& walk = sprite->model->rig->clip("walk");
            frameCount = walk.frames.size() - 1;
            frameSeconds = frameCount > 0 ? walk.seconds / static_cast<double>(frameCount) : 0.0;
            loop = walk.loop;
        }
        else if (const auto* walk = sprite->animation("walk")) {
            frameCount = walk->frameSets.size();
            frameSeconds = walk->frameDurationMs / 1000.0;
            loop = walk->loop;
        }
        if (frameCount == 0 || frameSeconds <= 0.0) {
            continue;
        }
        const auto elapsedFrames = static_cast<std::size_t>(sprite->animationTimeSeconds / frameSeconds);
        const auto frame = loop ? elapsedFrames : (std::min)(elapsedFrames, frameCount - 1);
        if (frame < actor.nextWalkSoundFrame) {
            continue;
        }
        // If several frames elapsed, play at most the latest occurrence of each cue.
        const auto first = (std::max)(actor.nextWalkSoundFrame, frame - (std::min)(frame, frameCount - 1));
        actor.nextWalkSoundFrame = frame + 1;
        const auto loudness = gain(scene, *sprite);
        if (loudness <= 0.0) {
            continue;
        }
        for (const auto& cue : sprite->model->walkSounds) {
            if (cue.frame >= frameCount) {
                continue;
            }
            const auto age = (frame % frameCount + frameCount - cue.frame) % frameCount;
            if (age <= frame - first) {
                const auto volume = static_cast<int>(std::lround(cue.volume * loudness));
                if (volume > 0) {
                    play(cue.file, volume, actor.soundStop.get_token());
                }
            }
        }
    }
}
