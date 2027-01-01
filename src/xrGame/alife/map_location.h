// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "base/alife_space.h"
#include "xrAICore/Navigation/game_graph_space.h"

#include <optional>

class CSE_ALifeDynamicObject;
class MapSpotStyles;

// Names a map location: a slot in the list of them and which use of the slot it is. Once the location is gone the name
// finds nothing, however long it is kept.
class MapLocationId
{
public:
    static constexpr u32 SlotBits{20};
    static constexpr u32 MaxSlot{(1u << SlotBits) - 1};
    static constexpr u32 MaxGeneration{(1u << (32 - SlotBits)) - 1};

    constexpr MapLocationId() = default;
    constexpr MapLocationId(u32 slot, u32 generation) : m_value(generation << SlotBits | slot) {}

    constexpr u32 slot() const { return m_value & MaxSlot; }
    constexpr u32 generation() const { return m_value >> SlotBits; }

    constexpr explicit operator bool() const { return m_value != 0; }
    constexpr bool operator==(const MapLocationId&) const = default;

private:
    u32 m_value{}; // generations start with 1, so no name is 0
};

// The kinds of marks the player may put away, all of a kind together. The others stay on his maps.
enum class MarkKind : u8
{
    Other,
    Treasure,
    QuestPerson,
    SecondaryTask,
    PrimaryObject,
};

// A mark on the maps over an object of the game: what it says and when it is shown. What its type looks like is
// map_spot_style.h's, the windows that draw it belong to the maps (xrInterface/Views/Pda/UIMapSpots.h).
class CMapLocation
{
public:
    // Written into saves as they are.
    enum ELocationFlags : u32
    {
        eSerializable = (1 << 0),
        eHideInOffline = (1 << 1),
        eTTL = (1 << 2),
        ePosToActor = (1 << 3),
        ePointerEnabled = (1 << 4),
        eSpotEnabled = (1 << 5),
        eCollidable = (1 << 6),
        eHintEnabled = (1 << 7),
        eUserDefined = (1 << 8),
    };

    static constexpr u16 NoObject{u16(-1)};

    // With somebody to relate to, the look follows what the object is to him: a friend, an enemy, a body.
    CMapLocation(const shared_str& type, u16 object_id, u16 relates_to = NoObject);

    MapLocationId Id() const { return m_id; }
    // Grows with every location added: the order of the list.
    u32 Number() const { return m_number; }
    u16 ObjectID() const { return m_object_id; }
    // The type it was added as: what it is found and saved by.
    const shared_str& Type() const { return m_type; }
    MarkKind Kind() const { return m_kind; }

    // Takes the look of a type and what the type says of every location of it.
    void Wear(MapSpotStyles& styles, const shared_str& type);
    void Wear(MapSpotStyles& styles) { Wear(styles, m_shown_type); }
    // The same for a location out of a save, which has its flags and its hint already.
    void Restore(MapSpotStyles& styles);
    u16 Style() const { return m_style; }

    // False once there is nothing left to mark: the time is over or the simulation does not know the object.
    bool Refresh(MapSpotStyles& styles, u32 now);
    void RestartTTL(const MapSpotStyles& styles);

    bool IsRelation() const { return m_relates_to != NoObject; }
    bool RelationVisible() const { return m_relation_visible; }
    // Of dwTimeContinual: when there was first something to see of it.
    u32 Appeared() const { return m_appeared; }

    bool HintEnabled() const { return m_flags.test(eHintEnabled); }
    pcstr GetHint() const;
    void SetHint(const shared_str& hint);

    u32 Flags() const { return m_flags.get(); }

    // The mark by itself. Whether the maps show it is the map manager's to say: its kind may be put away.
    bool SpotEnabled() const { return m_flags.test(eSpotEnabled); }
    void EnableSpot() { m_flags.set(eSpotEnabled, true); }
    void DisableSpot() { m_flags.set(eSpotEnabled, false); }

    bool PointerEnabled() const { return SpotEnabled() && m_flags.test(ePointerEnabled); }
    void EnablePointer() { m_flags.set(ePointerEnabled, true); }
    void DisablePointer() { m_flags.set(ePointerEnabled, false); }

    bool IsUserDefined() const { return m_flags.test(eUserDefined); }
    void SetUserDefinedFlag(bool state) { m_flags.set(eUserDefined, state); }

    bool Serializable() const { return m_flags.test(eSerializable); }
    void SetSerializable(bool state) { m_flags.set(eSerializable, state); }

    bool Collidable() const { return m_flags.test(eCollidable); }
    bool HiddenOffline() const { return m_flags.test(eHideInOffline); }

    // The task it belongs to, saved with it.
    const shared_str& OwnerTask() const { return m_owner_task; }
    void SetOwnerTask(const shared_str& id) { m_owner_task = id; }

    // The game time a spot with a timer counts down to.
    ALife::_TIME_ID TimerFinish() const { return m_timer_finish; }
    void SetTimerFinish(ALife::_TIME_ID time) { m_timer_finish = time; }

    // The colour a script gave the spot of the level map; without one it has its own.
    std::optional<u32> SpotColor() const { return m_spot_color; }
    void SetSpotColor(u32 color) { m_spot_color = color; }

    CSE_ALifeDynamicObject* ServerObject() const;
    // The level the object is on.
    const shared_str& GetLevelName();
    Fvector GetPosition() const;
    Fvector2 GetDirection() const;

    void save(IWriter& stream) const;
    static CMapLocation load(IReader& stream);

private:
    friend class MapLocationList;

    bool RefreshRelation(MapSpotStyles& styles, CSE_ALifeDynamicObject& object);
    const shared_str& LevelNameOf(const CSE_ALifeDynamicObject& object);

    shared_str m_type;
    shared_str m_shown_type;
    shared_str m_hint;
    shared_str m_owner_task;
    shared_str m_level_name;
    ALife::_TIME_ID m_timer_finish{};
    flags32 m_flags{};
    std::optional<u32> m_spot_color;
    MapLocationId m_id;
    u32 m_number{};
    u32 m_expires{}; // of dwTimeGlobal
    u32 m_relation_due{};
    u32 m_appeared;
    u16 m_style{};
    u16 m_object_id;
    u16 m_relates_to;
    MarkKind m_kind; // of the type it was added as
    GameGraph::_GRAPH_ID m_level_vertex{GameGraph::_GRAPH_ID(-1)}; // the game vertex the name of the level is of
    bool m_hint_of_style{}; // the hint is its type's own, not one a script, a task or a save gave
    bool m_relation_visible{};
};
