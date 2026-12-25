// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What one creature has in its view. The eye is a part of its owner; Sight (sight.h) looks through it beside the picture,
// and the owner reads what was found in its next update on the thread of the game.
#pragma once

#include "xrEngine/ObjectRef.h"
#include "xrCore/xrCore.h"
#include "xrCommon/xr_vector.h"
#include "xrEngine/Feel_Touch.h"

class IGameObject;

namespace Perception
{
class Sight;

// What a thing in the view is to the owner of the eye.
enum class Notice : u8
{
    Nothing,
    Look, // rays go to it
    Kin // the owner learns from it by being near: no rays
};

// The owner's side. Sight asks many owners at once, except where it is said otherwise: nothing here writes but to the
// owner's own eye.
class Watcher
{
public:
    struct Rays
    {
        float threshold; // the least share of the light that is still a sight
        u32 flags; // CDB::OPT_CULL or CDB::OPT_FULL_TEST, which also meets the back faces bullets hit
        const IGameObject* carrier{}; // what the owner sits on: no obstacle to his own eyes
    };

    virtual ~Watcher() = default;

    [[nodiscard]] virtual bool eye_open() const = 0;
    // Brings the eye to where the body has it this frame.
    virtual Fvector eye_place() = 0;
    // The matrix of what is seen from there.
    [[nodiscard]] virtual Fmatrix eye_view() = 0;
    [[nodiscard]] virtual Rays eye_rays() = 0;
    // One after another.
    [[nodiscard]] virtual Notice eye_notices(IGameObject& object) = 0;
    // One after another: whom to look at again between two looks, null for nobody.
    [[nodiscard]] virtual const IGameObject* eye_keeps_on() { return nullptr; }
};

class Eye final
{
    friend class Sight;

public:
    static constexpr u16 no_bone = u16(-1);

    // The last face of the level that let nothing through: what hid a body a moment ago mostly still does.
    struct Wall
    {
        Fvector verts[3];
        u32 ground; // CDB::MODEL::terrain_serial() it is of
        bool known;
    };

    struct Target
    {
        ObjectRef<IGameObject> object; // empty once it is gone; the next look takes the target out
        u16 id;
        u16 bone; // the looked at one; no_bone: a point of the box around the object
        bool aimed; // the point is of this body
        bool seen;
        Fvector local; // the point in the space of the bone or of the box
        Fvector point; // where the last ray went, in the world
        float share; // of the light the last ray got through, 0 for less than the threshold
        Wall wall;
    };

    Eye(IGameObject* owner, Watcher& watcher);
    ~Eye();
    Eye(const Eye&) = delete;
    Eye& operator=(const Eye&) = delete;

    // Forgets everything, and what was asked of Sight.
    void clear();

    // In the order of the numbers of the objects.
    [[nodiscard]] const xr_vector<Target>& targets() const { return m_targets; }
    [[nodiscard]] const Target* target(const IGameObject* object) const;
    [[nodiscard]] bool sees(const IGameObject* object) const;
    void seen(xr_vector<IGameObject*>& found) const;
    // Of the light the last ray to the object got through; 0 for one that is not seen.
    [[nodiscard]] float share(const IGameObject* object) const;

    // The kin the last look met. Whoever has learnt from them takes them out.
    xr_vector<ObjectRef<IGameObject>>& kin() { return m_kin; }

private:
    IGameObject* const m_owner;
    Watcher& m_watcher;
    Sight* m_asked{}; // waits there

    xr_vector<Target> m_targets;
    xr_vector<ObjectRef<IGameObject>> m_met; // by the last look, in the order of the numbers
    xr_vector<ObjectRef<IGameObject>> m_kin;

    u32 m_turn{}; // of the rays, for the random sequence
    bool m_rays_next{};

    void take_met();
};
} // namespace Perception
