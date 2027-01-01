#include "StdAfx.h"
#include "player/Actor.h"
#include "xrEngine/xr_level_controller.h"
#include "item/inventory_item.h"
#include "player/InteractionFocus.h"
#include "player/PlayerData.h"
#include "xrEngine/GameFont.h"
#include "xrUICore/ui_base.h"
#include "item/Grenade.h"
#include "object/Level.h"
#include "level/Actor_Flags.h"
#include "item/Explosive.h"
#include "base/game_event.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "item/item_events.h"
#include "item/Missile.h"
#include "object/PhysicsShellHolder.h"
#include "object/Screen.h"
#include "object/script_game_object.h"
#include "object/space_restrictor.h"
#include "xrCDB/xr_area.h"
#include "xrEngine/CustomHUD.h"
#include "xrEngine/Feel_Touch.h"
#include "xrEngine/IGame_Level.h"
#include "xrEngine/xr_object_list.h"
#include "base/xrMessages.h"
#include "xrUICore/FontManager/FontManager.h"

namespace
{
// configs\engine\player.ltx
struct PlayerItemNameData
{
    shared_str font;
    float size;
    std::array<u32, 3> color;

    void Read(const Tuning::Section& in)
    {
        in(font, "font");
        in(size, "size");
        in(color, "color", 0, 255);
    }
    u32 color_of_text() const { return color_rgba(color[0], color[1], color[2], 255); }
};
const Tuning::Table<PlayerItemNameData> g_player_item_name{"engine_player_item_name"};
} // namespace

void CActor::feel_touch_new(IGameObject* O)
{
    CPhysicsShellHolder* sh = smart_cast<CPhysicsShellHolder*>(O);
    if (sh && sh->character_physics_support())
        m_feel_touch_characters++;
}

void CActor::feel_touch_delete(IGameObject* O)
{
    CPhysicsShellHolder* sh = smart_cast<CPhysicsShellHolder*>(O);
    if (sh && sh->character_physics_support())
        m_feel_touch_characters--;
}

bool CActor::feel_touch_contact(IGameObject* O)
{
    CInventoryItem* item = smart_cast<CInventoryItem*>(O);
    CInventoryOwner* inventory_owner = smart_cast<CInventoryOwner*>(O);

    if (item && item->Useful() && !item->object().H_Parent())
        return true;

    if (inventory_owner && inventory_owner != smart_cast<CInventoryOwner*>(this))
    {
        return true;
    }

    return (false);
}

bool CActor::feel_touch_on_contact(IGameObject* O)
{
    const CSpaceRestrictor* const custom_zone = anomaly_of(O);
    if (!custom_zone)
        return (true);

    Fsphere sphere;
    Center(sphere.P);
    sphere.R = g_player->in_zone;
    if (custom_zone->inside(sphere))
        return (true);

    return (false);
}

void CActor::PickUp(u16 id)
{
    // the same object is not taken twice while the event is under way
    Level().m_feel_deny.feel_touch_deny(Level().Objects.net_Find(id), g_player->touch_rest_taken);

    Level().Post({ GE_OWNERSHIP_TAKE, ID(), GameEvent::Object{ id } });
}

void CActor::TakeFocusedItem()
{
    for (CInventoryItem* const around : m_focus.ItemsAround())
        DrawItemName(*around);
    CInventoryItem* const item = m_focus.Item();
    if (!item)
        return;
    if (psHUD_Flags.test(HUD_CROSSHAIR_ITEM))
        DrawItemName(*item);
    if (!m_bPickupMode)
        return;
    // Asked once for a press of the key, not on every frame it is held.
    if (!item_events::may_take(*this, *item))
    {
        m_bPickupMode = false;
        return;
    }

    CGameObject& object = item->object();
    object.use(this);
    if (const auto& listener = callback(GameObject::eTakeItemFromGround))
        listener(object.lua_game_object());
    PickUp(object.ID());
    if (!psActorFlags.test(AF_MULTI_ITEM_PICKUP))
        m_bPickupMode = false;
}

void CActor::DrawItemName(CInventoryItem& item)
{
    Fvector4 on_screen;
    Device.mFullTransform.transform(on_screen, item.object().Position());
    if (on_screen.z < 0.f || on_screen.w < 0.f || _abs(on_screen.x) > 1.f || _abs(on_screen.y) > 1.f)
        return;

    CGameFont* const font = UI().Font().Find(g_player_item_name->font.c_str(), g_player_item_name->size);
    font->SetAligment(CGameFont::alCenter);
    font->SetColor(g_player_item_name->color_of_text());
    font->Out((1.f + on_screen.x) * 0.5f * Device.dwWidth, (1.f - on_screen.y) * 0.5f * Device.dwHeight,
        item.NameShort());
}

void CActor::feel_sound_new(IGameObject* who, int /*type*/, const CSound_UserDataPtr& /*user_data*/,
    const Fvector& /*position*/, float power)
{
    if (who == this)
        m_snd_noise = _max(m_snd_noise, power);
}

void CActor::Feel_Grenade_Update(float rad)
{
    // Find all nearest objects
    Fvector pos_actor;
    Center(pos_actor);

    q_nearest.clear();
    g_pGameLevel->ObjectSpace.GetNearest(q_nearest, pos_actor, rad, nullptr);

    xr_vector<IGameObject*>::iterator it_b = q_nearest.begin();
    xr_vector<IGameObject*>::iterator it_e = q_nearest.end();

    // select only grenade
    for (; it_b != it_e; ++it_b)
    {
        if ((*it_b)->getDestroy())
            continue; // Don't touch candidates for destroy

        CGrenade* grn = smart_cast<CGrenade*>(*it_b);
        if (!grn || grn->Initiator() == ID() || grn->Useful())
        {
            continue;
        }
        if (grn->time_from_begin_throw() < m_fFeelGrenadeTime)
        {
            continue;
        }
        screen::mark_grenade(*grn);
    } // for it

    screen::turn_grenade_marks(pos_actor);
}
