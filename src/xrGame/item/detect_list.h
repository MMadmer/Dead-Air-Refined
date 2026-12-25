// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What an instrument has in its reach and how it sounds for each thing: a section names the kinds it answers for, each
// with a sound of its own and the time between two of its signals.
#pragma once

#include "item/Artefact.h"
#include "object/HudSound.h"
#include "item/detector_signal.h"
#include "xrEngine/Feel_Touch.h"

class CCustomZone;

class DetectListBase : public Feel::Touch
{
public:
    struct Kind
    {
        Fvector2 periods{};
        HUD_SOUND_ITEM sound;
    };

    DetectListBase() = default;
    ~DetectListBase() override;
    DetectListBase(const DetectListBase&) = delete;
    DetectListBase& operator=(const DetectListBase&) = delete;

    // `<prefix>_class_1`, the section of a thing, with its `<prefix>_freq_1` and `<prefix>_sound_1_`, and so on.
    void load(pcstr section, pcstr prefix);

protected:
    Kind* kind_of(const IGameObject& object);

private:
    xr_map<shared_str, Kind> m_kinds;
};

template <typename Thing>
class DetectList : public DetectListBase
{
public:
    struct Found
    {
        Thing* thing;
        Kind* kind;
        detector::SignalClock signal;
    };

    void look_around(Fvector place, const float reach) { feel_touch_update(place, reach); }
    void clear()
    {
        m_found.clear();
        feel_touch_clear();
    }

    [[nodiscard]] auto begin() { return m_found.begin(); }
    [[nodiscard]] auto end() { return m_found.end(); }

protected:
    void feel_touch_new(IGameObject* object) override
    {
        m_found.push_back({smart_cast<Thing*>(object), kind_of(*object)});
    }
    void feel_touch_delete(IGameObject* object) override
    {
        std::erase_if(m_found, [thing = smart_cast<Thing*>(object)](const Found& found) { return found.thing == thing; });
    }

private:
    xr_vector<Found> m_found;
};

class ArtefactsInReach final : public DetectList<CArtefact>
{
public:
    // Those of a higher rank are not found.
    explicit ArtefactsInReach(const u8 rank) : m_rank(rank) {}

protected:
    bool feel_touch_contact(IGameObject* object) override;

private:
    const u8 m_rank;
};

class ZonesInReach final : public DetectList<CCustomZone>
{
protected:
    bool feel_touch_contact(IGameObject* object) override;
};
