#include "StdAfx.h"
#include "place/SimpleDetector.h"
#include "place/ui/ArtefactDetectorUI.h"
#include "Include/xrRender/Kinematics.h"
#include "xrEngine/LightAnimLibrary.h"
#include "item/player_hud.h"
#include "item/firedeps.h"
#include "item/HudItem.h"
#include "object/light_fixture.h"

void CSimpleDetector::CreateUI()
{
    m_ui.reset(xr_new<CUIArtefactDetectorSimple>());
    ui().construct(this);
}

CUIArtefactDetectorSimple& CSimpleDetector::ui() { return static_cast<CUIArtefactDetectorSimple&>(*m_ui); }

void CSimpleDetector::UpdateAf()
{
    if (const NearestArtefact nearest = ListenForArtefacts(); nearest.signalled)
        ui().Flash(true, nearest.share);
}

void CUIArtefactDetectorSimple::construct(CSimpleDetector* p)
{
    m_parent = p;
    m_flash_bone = BI_NONE;
    m_on_off_bone = BI_NONE;
    Flash(false, 0.0f);
}

CUIArtefactDetectorSimple::~CUIArtefactDetectorSimple() = default;

void CUIArtefactDetectorSimple::Flash(bool bOn, float fRelPower)
{
    if (!m_parent->HudItemData() || m_flash_bone == BI_NONE)
        return;

    IKinematics* K = m_parent->HudItemData()->m_model;
    R_ASSERT(K);
    if (bOn)
    {
        K->LL_SetBoneVisible(m_flash_bone, TRUE, TRUE);
        m_turn_off_flash_time = Device.dwTimeGlobal + iFloor(fRelPower * 1000.0f);
    }
    else
    {
        K->LL_SetBoneVisible(m_flash_bone, FALSE, TRUE);
        m_turn_off_flash_time = 0;
    }
    m_flash_light.set(bOn);
}

void CUIArtefactDetectorSimple::setup_internals()
{
    R_ASSERT(!m_lights_initialized);
    m_lights_initialized = true;

    const shared_str& hudSection = m_parent->HudItemData()->m_sect_name;
    const auto create = [&](LightFixture& fixture, pcstr range_key, const LightFixture::Stand& stand)
    {
        const float range = pSettings->r_float(hudSection, range_key);
        if (range <= 0.f)
            return;
        IRender_Light& light = fixture.create(IRender_Light::POINT);
        light.set_shadow(false);
        fixture.set_range(range);
        light.set_hud_mode(true);
        fixture.follow(stand);
    };
    using Stand = LightFixture::Stand;
    create(m_flash_light, "flash_light_range", Stand::Of<&CUIArtefactDetectorSimple::FlashPlace>(this));
    create(m_on_off_light, "onoff_light_range", Stand::Of<&CUIArtefactDetectorSimple::OnOffPlace>(this));
    if (m_on_off_light.main.render)
        m_on_off_light.set_color(LALib.FindItem("det_on_off"), 1.f);
    m_on_off_light.set(true);

    IKinematics* K = m_parent->HudItemData()->m_model;
    R_ASSERT(K);

    R_ASSERT(m_flash_bone == BI_NONE);
    R_ASSERT(m_on_off_bone == BI_NONE);

    m_flash_bone = K->LL_BoneID("light_bone_2");
    m_on_off_bone = K->LL_BoneID("light_bone_1");

    if (m_flash_bone != BI_NONE)
        K->LL_SetBoneVisible(m_flash_bone, FALSE, TRUE);
    if (m_on_off_bone != BI_NONE)
        K->LL_SetBoneVisible(m_on_off_bone, TRUE, TRUE);
}

void CUIArtefactDetectorSimple::update()
{
    inherited::update();

    if (m_parent->HudItemData())
    {
        if (!m_lights_initialized)
            setup_internals();

        if (m_turn_off_flash_time && m_turn_off_flash_time < Device.dwTimeGlobal)
            Flash(false, 0.0f);
    }
}

Fmatrix CUIArtefactDetectorSimple::FlashPlace()
{
    firedeps fd;
    if (attachable_hud_item* item = m_parent->HudItemData())
    {
        item->setup_firedeps(fd);
        m_flash_place.c = fd.vLastFP;
    }
    return m_flash_place;
}

Fmatrix CUIArtefactDetectorSimple::OnOffPlace()
{
    firedeps fd;
    if (attachable_hud_item* item = m_parent->HudItemData())
    {
        item->setup_firedeps(fd);
        m_on_off_place.c = fd.vLastFP2;
    }
    return m_on_off_place;
}
