// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the player means by his look: the ray of the crosshair, the object it lies on and what that offers, and the item
// his hands would take. Found once a frame, right after the camera; whoever wants any of it asks here.
#pragma once

#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/ObjectRef.h"

#include <span>

class CActor;
class CFrustum;
class CGameObject;
class CInventoryItem;
class ISpatial;

class InteractionFocus
{
public:
    explicit InteractionFocus(CActor& holder) : m_holder(holder) {}

    // The items within `around` metres of him are found as well; 0: nobody wants them.
    void Update(float around);
    // He sees and means nothing.
    void Clear();

    // What the crosshair points at, however far it is; without an object that is gone since.
    [[nodiscard]] collide::rq_result Ray() const;
    // The object it lies on, near enough for what it offers.
    [[nodiscard]] CGameObject* Object() const { return m_object; }
    // The words for it; no value: nothing is shown.
    [[nodiscard]] shared_str Tip() const { return m_object ? m_tip : shared_str{}; }
    // The item the Use key takes.
    [[nodiscard]] CInventoryItem* Item() const { return m_item; }
    // Those he sees around him, for whoever updates the focus and only until he does anything else.
    [[nodiscard]] std::span<CInventoryItem* const> ItemsAround() const { return m_around; }

private:
    CActor& m_holder;

    collide::rq_result m_ray{nullptr, 0.f, -1};
    ObjectRef<IGameObject> m_pointed; // the object of the ray
    ObjectRef<CGameObject> m_object;
    ObjectRef<CInventoryItem> m_item;
    shared_str m_tip;

    collide::rq_results m_hits;
    xr_vector<ISpatial*> m_near;
    xr_vector<CInventoryItem*> m_around;

    void Look();
    void FindObject();
    void FindItem(float around);
    // Nothing between the eyes and its middle hides it.
    [[nodiscard]] bool IsSeen(IGameObject& object);
};
