// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Who is in which of the volumes that listen for it (docs/dead-air/ENGINE_ARCHITECTURE.md, "Who is inside"). A thing that
// moves is tried against the volumes along its way, a volume that moves against the things it reaches, and what has come
// of it is told once a frame. It knows nothing of what the things and the volumes are. The game thread's alone.
#pragma once

#include "Common/math/Volume.h"
#include "xrEngine/Feel_Touch.h"

#include <span>

class TriggerWorld;

// A volume that is told who comes into it and who leaves.
class TriggerVolume
{
    friend class TriggerWorld;

public:
    TriggerVolume() = default;
    TriggerVolume(const TriggerVolume&) = delete;
    virtual ~TriggerVolume();

    // Those inside whom it takes, in the order they came.
    [[nodiscard]] const Feel::Touched& visitors() const { return m_visitors; }
    [[nodiscard]] bool watches() const { return m_world; }
    // Everybody is out of it at once, and it is not told. It hears of nobody until it looks again.
    void stop_watching();

protected:
    // Whether it wants to hear of a thing that touches it.
    virtual bool takes(IGameObject* thing) = 0;
    virtual void entered(IGameObject* thing) = 0;
    // Once for each that entered, also for one that is about to be destroyed: it is whole still.
    virtual void left(IGameObject* thing) = 0;

private:
    TriggerWorld* m_world{};
    size_t m_lane{}; // of its box among those of the world
    const Volume* m_shape{};
    Fmatrix m_place{};
    u16 m_id{};
    Feel::Touched m_visitors;
    // Where it was last looked around it. One that has moved is known what is about it further than it reaches, and is
    // looked around again when it has gone that far.
    Fsphere m_looked{};
    bool m_roams{};
    // All that touch it, those it does not take as well, and those that are a step too short to be told of away from it;
    // of one that has moved, all where it was looked.
    xr_vector<ObjectHandle> m_near;

    [[nodiscard]] bool touches(const Fsphere& ball, float spare = 0.f) const;
    [[nodiscard]] bool is_near(const Fsphere& ball) const;
    // Whether the straight way goes through it.
    [[nodiscard]] bool crossed(const Fvector& from, const Fvector& to) const;
    [[nodiscard]] bool holds(const IGameObject* thing) const;
    void gone(IGameObject* thing);
};

class TriggerWorld
{
public:
    // What the world has to know of the things.
    class Things
    {
    public:
        // The ball round a thing. False for one that nobody can meet now.
        virtual bool ball_of(IGameObject* thing, Fsphere& ball) const = 0;
        // Adds all the things that a ball may touch.
        virtual void around(const Fsphere& ball, xr_vector<ObjectHandle>& found) const = 0;

    protected:
        ~Things() = default;
    };

    explicit TriggerWorld(const Things& things) : m_things(things) {}
    TriggerWorld(const TriggerWorld&) = delete;

    // The volume, which has the id of its object and stands at the object's place, looks who is inside: at the things it
    // knows, and at all around it when it looks for the first time or from a new place. The shape outlives its watch.
    void look(TriggerVolume& volume, u16 id, const Volume& shape, const Fmatrix& place);
    // The thing has left a place, whether for another one or for none, or has come to its first.
    void moved(ObjectHandle thing, const Fsphere& from);
    // Tells the volumes, in the order of their ids: each first who came, then who left, both by the ids of the things. What
    // they answer to it with - a move, a look, a spawn - is told of the next time.
    void settle();

private:
    friend class TriggerVolume;

    struct Way
    {
        ObjectHandle thing;
        Fsphere from;
    };
    struct Look
    {
        TriggerVolume* volume;
        bool around;
    };
    struct Meeting
    {
        TriggerVolume* volume; // null once it has stopped watching
        u16 id;
        ObjectHandle thing;
        bool passed; // the thing went through and is beyond by now
    };
    // The boxes of four volumes.
    struct Boxes
    {
        float low[3][4]{};
        float high[3][4]{};

        void set(size_t lane, const Fbox& box);
    };

    const Things& m_things;
    xr_vector<TriggerVolume*> m_volumes;
    // All of a level's are tried in a row: there are some hundreds, and a tree over them would take as long to walk.
    xr_vector<Boxes> m_boxes;

    xr_vector<Way> m_ways;
    xr_vector<Look> m_looks;
    xr_vector<Meeting> m_meetings;
    xr_vector<ObjectHandle> m_found;

    template <typename Function>
    void each_in(const Fbox& reach, const Function& function) const;
    void follow(const Way& way);
    void look_round(TriggerVolume& volume, bool around);
    void tell(std::span<const Meeting> meetings);
    void forget(TriggerVolume& volume);
};
