// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The man the player kills with a knife, as the player sees him and as he takes hold of him. People answer it
// (creature/ai/stalker/ai_stalker_held.cpp).
#pragma once

class CEntityAlive;
class IGameObject;
struct KnifeKill;
struct SHit;

class KnifePrey
{
public:
    struct Grip
    {
        const KnifeKill* kill{};
        u16 by{};
        u32 began{}; // of the clock of the game
        Fmatrix place{Fidentity}; // his pose is told from it
        bool mirrored{};
        bool low{}; // he sits or squats
        bool cries{}; // as the blade goes in: he was ready for a fight and saw who comes
        bool doomed{};
        bool dies{}; // of the blow that is dealt to him now
    };

    [[nodiscard]] virtual CEntityAlive& body() = 0;
    [[nodiscard]] virtual bool can_be_held() const = 0;
    [[nodiscard]] virtual bool held() const = 0;
    // In danger, or with an enemy in mind.
    [[nodiscard]] virtual bool is_alert() = 0;

    virtual void hold(const Grip& grip) = 0;
    // The blade is in him.
    virtual void doom() = 0;
    // The blow he dies of. Nobody is told of the blade before it: neither the scripts nor the brain nor his squad.
    virtual void finish(SHit& blow) = 0;
    virtual void let_go() = 0;

protected:
    ~KnifePrey() = default;
};

// Nullptr when it is no man.
[[nodiscard]] KnifePrey* knife_prey(IGameObject& who);
