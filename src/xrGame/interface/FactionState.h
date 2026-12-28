// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "xrScriptEngine/script_space_forward.hpp"
#include "xrScriptEngine/ScriptExporter.hpp"

// How a faction fares in the war of factions: `pda.fill_faction_state` of the scripts writes it.
class FactionState
{
public:
    static constexpr int WarStates = 5;

    FactionState() = default;
    explicit FactionState(const shared_str& faction) : id(faction) {}

    // The goodwill to the player, then what the scripts say.
    void Fill();

    shared_str id, name, icon, icon_big, target, target_desc, location;
    shared_str war_state[WarStates], war_state_hint[WarStates];
    int member_count{}, bonus{}, actor_goodwill{};
    float resource{}, power{};

    template <shared_str FactionState::*Of>
    pcstr Read() const
    {
        return (this->*Of).c_str();
    }
    template <shared_str FactionState::*Of>
    void Write(pcstr value)
    {
        this->*Of = value;
    }
    template <shared_str (FactionState::*Of)[WarStates], int Number>
    pcstr ReadOne() const
    {
        return (this->*Of)[Number].c_str();
    }
    template <shared_str (FactionState::*Of)[WarStates], int Number>
    void WriteOne(pcstr value)
    {
        (this->*Of)[Number] = value;
    }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

// The same by its older name, for the scripts that speak of it.
class FractionState
{
public:
    shared_str id, name, icon, icon_big, target, target_desc, location;
    int member_count{}, state_vs{}, bonus{}, actor_goodwill{};
    float resource{}, power{};

    template <shared_str FractionState::*Of>
    pcstr Read() const
    {
        return (this->*Of).c_str();
    }
    template <shared_str FractionState::*Of>
    void Write(pcstr value)
    {
        this->*Of = value;
    }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};
