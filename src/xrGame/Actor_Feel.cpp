#include "StdAfx.h"
#include "Actor.h"
#include "Weapon.h"
#include "MercuryBall.h"
#include "Inventory.h"
#include "character_info.h"
#include "xrEngine/xr_level_controller.h"
#include "CustomZone.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "ui/UIMainIngameWnd.h"
#include "GameUI.h"
#include "Grenade.h"
#include "WeaponRPG7.h"
#include "ExplosiveRocket.h"
#include "game_cl_base.h"
#include "Level.h"
#include "clsid_game.h"
#include "HUDManager.h"

#define PICKUP_INFO_COLOR 0xFFDDDDDD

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
    CCustomZone* custom_zone = smart_cast<CCustomZone*>(O);
    if (!custom_zone)
        return (true);

    Fsphere sphere;
    Center(sphere.P);
    sphere.R = 0.1f;
    if (custom_zone->inside(sphere))
        return (true);

    return (false);
}

ICF static bool info_trace_callback(collide::rq_result& result, LPVOID params)
{
    BOOL& bOverlaped = *(BOOL*)params;
    if (result.O)
    {
        if (Level().CurrentEntity() == result.O)
        { // ignore self-actor
            return TRUE;
        }
        else
        { // check obstacle flag
            if (result.O->GetSpatialData().type & STYPE_OBSTACLE)
                bOverlaped = TRUE;

            return TRUE;
        }
    }
    else
    {
        //получить треугольник и узнать его материал
        CDB::TRI* T = Level().ObjectSpace.GetStaticTris() + result.element;
        const SGameMtl* mtl = GMLib.GetMaterialByIdx(T->material);
        if (mtl && mtl->Flags.is(SGameMtl::flPassable))
            return TRUE;
    }
    bOverlaped = TRUE;
    return FALSE;
}

BOOL CActor::CanPickItem(const CFrustum& frustum, const Fvector& from, IGameObject* item)
{
    if (!item->getVisible())
        return FALSE;

    BOOL bOverlaped = FALSE;
    Fvector dir, to;
    item->Center(to);
    float range = dir.sub(to, from).magnitude();
    if (range > 0.25f)
    {
        if (frustum.testSphere_dirty(to, item->Radius()))
        {
            dir.div(range);
            collide::ray_defs RD(from, dir, range, CDB::OPT_CULL, collide::rqtBoth);
            VERIFY(!fis_zero(RD.dir.square_magnitude()));
            RQR.r_clear();
            Level().ObjectSpace.RayQuery(RQR, RD, info_trace_callback, &bOverlaped, nullptr, item);
        }
    }
    return !bOverlaped;
}

void CActor::PickUp(u16 id)
{
    // the same object is not taken twice while the event is under way
    Level().m_feel_deny.feel_touch_deny(Level().Objects.net_Find(id), 1000);

    Level().Post({ GE_OWNERSHIP_TAKE, ID(), GameEvent::Object{ id } });
}

void CActor::PickupModeUpdate()
{
    if (!m_bPickupMode)
        return; // kUSE key pressed

    //подбирание объекта
    if (m_pObjectWeLookingAt && m_pObjectWeLookingAt->cast_inventory_item() &&
        m_pObjectWeLookingAt->cast_inventory_item()->Useful() && m_pUsableObject &&
        m_pUsableObject->nonscript_usable() && !Level().m_feel_deny.is_object_denied(m_pObjectWeLookingAt))
    {
        m_pUsableObject->use(this);
        PickUp(m_pObjectWeLookingAt->ID());
    }

    feel_touch_update(Position(), m_fPickupInfoRadius);

    CFrustum frustum;
    frustum.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);

    for (IGameObject* object : feel_touch)
    {
        if (CanPickItem(frustum, Device.vCameraPosition, object))
            PickupInfoDraw(object);
    }
}

#include "xrEngine/CameraBase.h"
BOOL g_b_COD_PickUpMode = TRUE;
void CActor::PickupModeUpdate_COD()
{
    if (Level().CurrentViewEntity() != this)
        return;

    if (!g_Alive() || eacFirstEye != cam_active || !g_b_COD_PickUpMode)
    {
        CurrentGameUI()->UIMainIngameWnd->SetPickUpItem(nullptr);
        return;
    };

    CFrustum frustum;
    frustum.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);

    ISpatialResult.clear();
    const Fvector pickupQueryHalfSize{2.0f, 2.0f, 2.0f};
    // CGameObject centers its spatial sphere on Center(), so this box cannot reject an item within 2 m.
    g_pGamePersistent->SpatialSpace.q_box(ISpatialResult, STYPE_COLLIDEABLE, Position(), pickupQueryHalfSize);

    float maxlen = 1000.0f;
    CInventoryItem* pNearestItem = nullptr;

    for (u32 o_it = 0; o_it < ISpatialResult.size(); o_it++)
    {
        ISpatial* spatial = ISpatialResult[o_it];
        Fsphere& spatialSphere = spatial->GetSpatialData().sphere;
        u32 frustumMask = frustum.getMask();
        if (fcvNone == frustum.testSphere(spatialSphere.P, spatialSphere.R, frustumMask))
            continue;

        CInventoryItem* pIItem = smart_cast<CInventoryItem*>(spatial->dcast_GameObject());

        if (!pIItem)
            continue;
        if (pIItem->object().H_Parent())
            continue;
        if (!pIItem->CanTake())
            continue;
        if (smart_cast<CExplosiveRocket*>(&pIItem->object()))
            continue;

        CGrenade* pGrenade = smart_cast<CGrenade*>(spatial->dcast_GameObject());
        if (pGrenade && !pGrenade->Useful())
            continue;

        CMissile* pMissile = smart_cast<CMissile*>(spatial->dcast_GameObject());
        if (pMissile && !pMissile->Useful())
            continue;

        Fvector A, B, tmp;
        pIItem->object().Center(A);
        if (A.distance_to_sqr(Position()) > 4)
            continue;

        const CameraPose& view = cam_Active()->pose;
        const Fvector forward = view.forward();
        tmp.sub(A, view.position);
        B.mad(view.position, forward, tmp.dotproduct(forward));
        float len = B.distance_to_sqr(A);
        if (len > 1)
            continue;

        if (maxlen > len && !pIItem->object().getDestroy())
        {
            maxlen = len;
            pNearestItem = pIItem;
        };
    }

    if (pNearestItem)
    {
        CFrustum frustum;
        frustum.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);
        if (!CanPickItem(frustum, Device.vCameraPosition, &pNearestItem->object()))
            pNearestItem = nullptr;
    }
    if (pNearestItem && pNearestItem->cast_game_object())
    {
        if (Level().m_feel_deny.is_object_denied(pNearestItem->cast_game_object()))
            pNearestItem = nullptr;
    }
    if (pNearestItem && pNearestItem->cast_game_object())
    {
        if (!pNearestItem->cast_game_object()->getVisible())
            pNearestItem = nullptr;
    }

    CurrentGameUI()->UIMainIngameWnd->SetPickUpItem(pNearestItem);

    if (pNearestItem)
    {
        if (psHUD_Flags.test(HUD_CROSSHAIR_ITEM))
            PickupInfoDraw(pNearestItem->cast_game_object());

        if (psHUD_Flags.test(HUD_CROSSHAIR_NEAREST))
        {
            HUD().SetCrosshairDisp(0.0f);
            HUD().ShowCrosshair(true);
        }
    }
    else if (psHUD_Flags.test(HUD_CROSSHAIR_NEAREST))
    {
        HUD().ShowCrosshair(false);
    }

    if (pNearestItem && m_bPickupMode)
    {
        CGameObject* pUsableObject = smart_cast<CGameObject*>(pNearestItem);
        if (pUsableObject && (!m_pUsableObject))
            pUsableObject->use(this);

        if (const auto& listener = callback(GameObject::eTakeItemFromGround))
            listener(pNearestItem->object().lua_game_object());

        //подбирание объекта
        PickUp(pNearestItem->object().ID());

        if (!psActorFlags.test(AF_MULTI_ITEM_PICKUP))
            m_bPickupMode = false;
    }
};

void CActor::Check_for_AutoPickUp()
{
    // mp only
    if (!psActorFlags.test(AF_AUTOPICKUP))
        return;
}

void CActor::PickupInfoDraw(IGameObject* object)
{
    LPCSTR draw_str = nullptr;

    CInventoryItem* item = smart_cast<CInventoryItem*>(object);
    if (!item)
        return;

    Fmatrix res;
    res.mul(Device.mFullTransform, object->XFORM());
    Fvector4 v_res;
    Fvector shift;

    draw_str = item->NameShort();
    shift.set(0, 0, 0);

    res.transform(v_res, shift);

    if (v_res.z < 0 || v_res.w < 0)
        return;
    if (v_res.x < -1.f || v_res.x > 1.f || v_res.y < -1.f || v_res.y > 1.f)
        return;

    float x = (1.f + v_res.x) / 2.f * (Device.dwWidth);
    float y = (1.f - v_res.y) / 2.f * (Device.dwHeight);

    UI().Font().pFontLetterica16Russian->SetAligment(CGameFont::alCenter);
    UI().Font().pFontLetterica16Russian->SetColor(PICKUP_INFO_COLOR);
    UI().Font().pFontLetterica16Russian->Out(x, y, draw_str);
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
        if (HUD().AddGrenade_ForMark(grn))
        {
        }
    } // for it

    HUD().Update_GrenadeView(pos_actor);
}
