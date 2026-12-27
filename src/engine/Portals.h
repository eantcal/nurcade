// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include <map>
#include <string>

class Combat;
struct ActorScene;
struct RuntimeSpriteInfo;

// Passages that a sprite, such as an alien node, keeps open until it is destroyed.
// Actors with a portal wait out of sight and come through one at a time. Other sprites
// with a portal are the passage itself, seen only while it is open.
class Portals {
public:
    static constexpr double kNoticeCells = 6.0;
    static constexpr double kFirstArrivalSeconds = 1.4;
    static constexpr double kNextArrivalSeconds = 4.5;

    void clear() { m_countdowns.clear(); } // For a new level. The ledger remembers the open passages.
    void update(const ActorScene& scene, Combat& combat, double deltaSeconds);

private:
    bool noticed(const ActorScene& scene, const RuntimeSpriteInfo& source) const;
    void open(const ActorScene& scene, Combat& combat, const RuntimeSpriteInfo& source);
    // True when somebody came through.
    bool admitNext(const ActorScene& scene, Combat& combat, const std::string& source) const;

    std::map<std::string, double> m_countdowns; // Seconds until the next arrival, by name of the source.
};
