// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#pragma once

#include "SceneLoader.h"
#include "ViewWeapon.h"

#include <array>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Where the weapon files come from and who hears about the broken ones.
struct ArsenalSource {
    std::string directory; // Weapon files are relative to it. Ends with a separator unless empty.
    std::function<std::shared_ptr<Texture>(const std::string& file, int width, int height)> loadTexture;
    std::function<void(const std::string& message)> reportError;
    double ammo = 1.0; // How many rounds the weapons carry, compared with their files.
};

// Nothing when the file cannot be read or has no idle animation.
std::optional<ViewWeapon> loadViewWeapon(const std::string& file, const ArsenalSource& source);

// The weapons of the player, the one in hand and its trigger.
class Arsenal {
public:
    struct Entry {
        std::string file;
        ViewWeapon weapon;
        bool unlocked = true;
    };

    // What a level change or a checkpoint keeps.
    struct State {
        struct Entry {
            std::string file;
            bool unlocked = true;
            int ammoInMagazine = 0;
            int reserveAmmo = 0;
        };
        std::vector<Entry> entries;
        std::string activeFile;
    };

    struct Controls {
        bool fire = false;
        bool reload = false;
        bool aim = false; // Looks through the telescopic sight, or stops.
        std::array<bool, 9> select{};
        bool unarmed = false; // Puts the weapon away.
    };

    struct Action {
        bool fired = false;
        bool fireSound = false; // Automatic weapons do not start their sound at every shot.
        bool reloaded = false;
    };

    void load(const SceneLoader::Scene& scene, const ArsenalSource& source);

    const std::vector<Entry>& entries() const noexcept { return m_entries; }
    std::size_t activeIndex() const noexcept { return m_active; }

    // True when the player holds a weapon of the arsenal.
    bool armed() const noexcept { return m_active < m_entries.size(); }

    // The weapon in hand, or the bare hands. Null when the world has no bare hands either.
    const ViewWeapon* active() const noexcept;

    // Takes an unlocked weapon in hand.
    bool equip(std::size_t index) noexcept;

    State state() const;
    void restore(const State& state);

    enum class Pickup {
        Unknown, // The player cannot carry this weapon.
        Unlocked,
        Refilled,
        Full
    };
    // Unlocks the weapon, or refills it when the player already has it. Equips it when the player is unarmed,
    // or a new one when asked to.
    Pickup pickUp(const std::string& file, bool equipNew = false);
    // Display name of a weapon of the arsenal, or empty.
    std::string displayName(const std::string& file) const;
    bool hasScope(const std::string& file) const;

    // Refills the weapon in hand, or else one that ran out, which returns to the hand.
    // Returns the refilled weapon, or null when none needs ammunition.
    const ViewWeapon* refill() noexcept;

    bool unlockAll() noexcept; // True when something changed.
    enum class Refill { NoAmmoWeapon, Full, Refilled };
    Refill refillAll() noexcept;

    // Handles the keys of one simulation step. The caller applies the shot of active().
    Action operate(const Controls& controls);

    // Animates the weapon in hand and puts it away when its last round is gone.
    // Returns true when an empty magazine has been replaced.
    bool advance(double deltaSeconds, bool playerIsMoving) noexcept;

private:
    static constexpr std::size_t kNone = static_cast<std::size_t>(-1);

    ViewWeapon* hand() noexcept;
    std::size_t find(const std::string& file) const;
    bool equipFirstUnlocked() noexcept;
    bool putAway() noexcept;
    void replaceEmptyWeapon() noexcept;
    bool reload() noexcept;

    std::vector<Entry> m_entries;
    std::size_t m_active = kNone;
    std::size_t m_last = kNone; // Weapon held before the hands were bare.
    std::optional<ViewWeapon> m_bareHands;
    Controls m_previous;
    bool m_reloadPending = false;
    bool m_emptied = false; // The weapon in hand has fired its last round.
};
