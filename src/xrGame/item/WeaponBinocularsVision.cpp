#include "StdAfx.h"
#include "item/WeaponBinocularsVision.h"
#include "xrUICore/Windows/UIFrameWindow.h"
#include "object/entity_alive.h"
#include "object/visual_memory_manager.h"
#include "object/relation_registry.h"
#include "Common/object_broker.h"

#include "xrEngine/IGame_Persistent.h"
#include "object/Entity.h"
#include "object/GameObject.h"
#include "item/InventoryOwner.h"
#include "object/IPlayer.h"
#include "base/alife_space.h"
#include "xrUICore/ui_defs.h"
#include "xrUICore/uiabstract.h"
#include "xrUICore/Windows/UIWindow.h"
#include "xrCore/Tuning.h"

namespace
{
struct BinocularMarks
{
    shared_str texture;
    float texture_size, corner; // pixels
    float locked_within;
    u32 seeking_opacity, found_opacity;
    u32 enemy, neutral, friendly;

    void Read(const Tuning::Section& in)
    {
        const auto color = [&in](u32& value, pcstr key) {
            std::array<u32, 4> parts{};
            in(parts, key, 0, 255);
            value = color_rgba(parts[0], parts[1], parts[2], parts[3]);
        };
        in(texture, "texture");
        in(texture_size, "texture_size", 1.f);
        in(corner, "corner", 1.f);
        in(locked_within, "locked_within", EPS_L);
        in(seeking_opacity, "seeking_opacity", 0, 255);
        in(found_opacity, "found_opacity", 0, 255);
        color(enemy, "enemy");
        color(neutral, "neutral");
        color(friendly, "friend");
    }
};
const Tuning::Table<BinocularMarks> g_binocular_marks{"engine_binocular_marks"};
} // namespace

struct FindVisObjByObject
{
    const IGameObject* O;
    FindVisObjByObject(const IGameObject* o) : O(o) {}
    bool operator()(const SBinocVisibleObj* vis) { return (O == vis->m_object); }
};

void SBinocVisibleObj::create_default(u32 color)
{
    const BinocularMarks& look = *g_binocular_marks;
    const float corner = look.corner, size = look.texture_size;

    Frect r = {{0, 0}, {corner, corner}};
    m_lt.InitTexture(look.texture.c_str());
    m_lt.SetWndRect(r);
    m_lt.SetAlignment(waCenter);
    m_lb.InitTexture(look.texture.c_str());
    m_lb.SetWndRect(r);
    m_lb.SetAlignment(waCenter);
    m_rt.InitTexture(look.texture.c_str());
    m_rt.SetWndRect(r);
    m_rt.SetAlignment(waCenter);
    m_rb.InitTexture(look.texture.c_str());
    m_rb.SetWndRect(r);
    m_rb.SetAlignment(waCenter);

    m_lt.SetTextureRect(Frect().set(0, 0, corner, corner));
    m_lb.SetTextureRect(Frect().set(0, size - corner, corner, size));
    m_rt.SetTextureRect(Frect().set(size - corner, 0, size, corner));
    m_rb.SetTextureRect(Frect().set(size - corner, size - corner, size, size));

    u32 clr = subst_alpha(color, look.seeking_opacity);
    m_lt.SetTextureColor(clr);
    m_lb.SetTextureColor(clr);
    m_rt.SetTextureColor(clr);
    m_rb.SetTextureColor(clr);

    cur_rect.set(0, 0, UI_BASE_WIDTH, UI_BASE_HEIGHT);

    m_flags.zero();
}

void SBinocVisibleObj::Draw()
{
    if (m_flags.test(flVisObjNotValid))
        return;

    m_lt.Draw();
    m_lb.Draw();
    m_rt.Draw();
    m_rb.Draw();
}

void SBinocVisibleObj::Update()
{
    const BinocularMarks& look = *g_binocular_marks;
    m_flags.set(flVisObjNotValid, true);

    IGameObject* const object = m_object;
    if (!object || !object->Visual())
        return;

    Fbox b = object->Visual()->getVisData().box;

    Fmatrix xform;
    xform.mul(Device.mFullTransform, object->XFORM());
    Fvector2 mn = {flt_max, flt_max}, mx = {flt_min, flt_min};

    for (u32 k = 0; k < 8; ++k)
    {
        Fvector p;
        b.getpoint(k, p);
        xform.transform(p);
        mn.x = _min(mn.x, p.x);
        mn.y = _min(mn.y, p.y);
        mx.x = _max(mx.x, p.x);
        mx.y = _max(mx.y, p.y);
    }
    static Frect screen_rect = {{-1.0f, -1.0f}, {1.0f, 1.0f}};

    Frect new_rect;
    new_rect.lt = mn;
    new_rect.rb = mx;

    if (FALSE == screen_rect.intersected(new_rect))
        return;
    if (new_rect.in(screen_rect.lt) && new_rect.in(screen_rect.rb))
        return;

    std::swap(mn.y, mx.y);
    mn.x = (1.f + mn.x) / 2.f * UI_BASE_WIDTH;
    mx.x = (1.f + mx.x) / 2.f * UI_BASE_WIDTH;
    mn.y = (1.f - mn.y) / 2.f * UI_BASE_HEIGHT;
    mx.y = (1.f - mx.y) / 2.f * UI_BASE_HEIGHT;

    if (mx.x - mn.x < look.corner)
        mx.x = mn.x + look.corner;

    if (mx.y - mn.y < look.corner)
        mx.y = mn.y + look.corner;

    if (m_flags.is(flTargetLocked))
    {
        cur_rect.lt.set(mn);
        cur_rect.rb.set(mx);
    }
    else
    {
        cur_rect.lt.x += (mn.x - cur_rect.lt.x) * m_upd_speed * Device.fTimeDelta;
        cur_rect.lt.y += (mn.y - cur_rect.lt.y) * m_upd_speed * Device.fTimeDelta;
        cur_rect.rb.x += (mx.x - cur_rect.rb.x) * m_upd_speed * Device.fTimeDelta;
        cur_rect.rb.y += (mx.y - cur_rect.rb.y) * m_upd_speed * Device.fTimeDelta;
        if (mn.similar(cur_rect.lt, look.locked_within) && mx.similar(cur_rect.rb, look.locked_within))
        {
            // target locked
            m_flags.set(flTargetLocked, true);
            u32 clr = subst_alpha(m_lt.GetTextureColor(), look.found_opacity);

            //-----------------------------------------------------
            IPlayer* const player = the_player();
            if (player)
            {
                //-----------------------------------------------------

                CInventoryOwner* const our_inv_owner = &player->carrier();
                CInventoryOwner* others_inv_owner = smart_cast<CInventoryOwner*>(object);
                const bool monster = object->cast_base_monster();

                if (others_inv_owner && !monster)
                {
                    switch (RELATION_REGISTRY().GetRelationType(others_inv_owner, our_inv_owner))
                    {
                    case ALife::eRelationTypeEnemy: clr = look.enemy; break;
                    case ALife::eRelationTypeNeutral: clr = look.neutral; break;
                    case ALife::eRelationTypeFriend: clr = look.friendly; break;
                    default: break;
                    }
                }
            }

            m_lt.SetTextureColor(clr);
            m_lb.SetTextureColor(clr);
            m_rt.SetTextureColor(clr);
            m_rb.SetTextureColor(clr);
        }
    }

    m_lt.SetWndPos(Fvector2().set((cur_rect.lt.x), (cur_rect.lt.y)));
    m_lb.SetWndPos(Fvector2().set((cur_rect.lt.x), (cur_rect.rb.y)));
    m_rt.SetWndPos(Fvector2().set((cur_rect.rb.x), (cur_rect.lt.y)));
    m_rb.SetWndPos(Fvector2().set((cur_rect.rb.x), (cur_rect.rb.y)));

    m_flags.set(flVisObjNotValid, false);
}

CBinocularsVision::CBinocularsVision(const shared_str& sect) { Load(sect); }
CBinocularsVision::~CBinocularsVision() { delete_data(m_active_objects); }
void CBinocularsVision::Update()
{
    //-----------------------------------------------------
    IPlayer* const player = the_player();
    if (!player)
        return;
    //-----------------------------------------------------
    const CVisualMemoryManager::VISIBLES& vVisibles = player->body().visual_memory()->objects();

    VIS_OBJECTS_IT it = m_active_objects.begin();
    for (; it != m_active_objects.end(); ++it)
        (*it)->m_flags.set(flVisObjNotValid, true);

    CVisualMemoryManager::VISIBLES::const_iterator v_it = vVisibles.begin();
    for (; v_it != vVisibles.end(); ++v_it)
    {
        const IGameObject* _object_ = (*v_it).m_object;
        if (!_object_ || !player->body().visual_memory()->visible_right_now(smart_cast<const CGameObject*>(_object_)))
            continue;

        IGameObject* object_ = const_cast<IGameObject*>(_object_);

        CEntityAlive* EA = smart_cast<CEntityAlive*>(object_);
        if (!EA || !EA->g_Alive())
            continue;

        FindVisObjByObject f(object_);
        VIS_OBJECTS_IT found;
        found = std::find_if(m_active_objects.begin(), m_active_objects.end(), f);

        if (found != m_active_objects.end())
        {
            (*found)->m_flags.set(flVisObjNotValid, false);
        }
        else
        {
            m_active_objects.push_back(xr_new<SBinocVisibleObj>());
            SBinocVisibleObj* new_vis_obj = m_active_objects.back();
            new_vis_obj->m_flags.set(flVisObjNotValid, false);
            new_vis_obj->m_object = object_;
            new_vis_obj->create_default(m_frame_color.get());
            new_vis_obj->m_upd_speed = m_rotating_speed;

            m_sounds.PlaySound("found_snd", Fvector().set(0, 0, 0), nullptr, true);
        }
    }
    // Who is not seen, and who is there no more.
    std::erase_if(m_active_objects, [](SBinocVisibleObj* visObj) {
        if (!visObj->m_flags.test(flVisObjNotValid))
            return false;
        xr_delete(visObj);
        return true;
    });

    it = m_active_objects.begin();
    for (; it != m_active_objects.end(); ++it)
    {
        SBinocVisibleObj* visObj = (*it);

        const bool bLocked = visObj->m_flags.test(flTargetLocked);

        (*it)->Update();

        if (bLocked != visObj->m_flags.test(flTargetLocked))
            m_sounds.PlaySound("catch_snd", Fvector().set(0, 0, 0), nullptr, true);
    }
}

void CBinocularsVision::Draw()
{
    VIS_OBJECTS_IT it = m_active_objects.begin();
    for (; it != m_active_objects.end(); ++it)
        (*it)->Draw();
}

void CBinocularsVision::Load(const shared_str& section)
{
    m_rotating_speed = pSettings->r_float(section, "vis_frame_speed");
    m_frame_color = pSettings->r_fcolor(section, "vis_frame_color");
    m_sounds.LoadSound(section.c_str(), "found_snd", "found_snd", false, SOUND_TYPE_NO_SOUND);
    m_sounds.LoadSound(section.c_str(), "catch_snd", "catch_snd", false, SOUND_TYPE_NO_SOUND);
}
