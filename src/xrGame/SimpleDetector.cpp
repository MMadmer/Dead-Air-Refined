#include "StdAfx.h"
#include "SimpleDetector.h"
#include "ui/ArtefactDetectorUI.h"
#include "Include/xrRender/Kinematics.h"
#include "xrEngine/LightAnimLibrary.h"
#include "player_hud.h"

CSimpleDetector::CSimpleDetector() { m_artefacts.m_af_rank = 1; }
CSimpleDetector::~CSimpleDetector() {}
void CSimpleDetector::CreateUI()
{
    R_ASSERT(!m_ui);
    m_ui = xr_new<CUIArtefactDetectorSimple>();
    ui().construct(this);
}

CUIArtefactDetectorSimple& CSimpleDetector::ui() { return *((CUIArtefactDetectorSimple*)m_ui); }
void CSimpleDetector::UpdateAf()
{
    if (m_artefacts.m_ItemInfos.size() == 0)
        return;

    CAfList::ItemsMapIt it_b = m_artefacts.m_ItemInfos.begin();
    CAfList::ItemsMapIt it_e = m_artefacts.m_ItemInfos.end();
    CAfList::ItemsMapIt it = it_b;
    float min_dist = flt_max;

    Fvector detector_pos = Position();

    for (; it_b != it_e; ++it_b) // only nearest
    {
        CArtefact* pAf = it_b->first;
        if (pAf->H_Parent())
            continue;

        float d = detector_pos.distance_to(pAf->Position());
        if (d < min_dist)
        {
            min_dist = d;
            it = it_b;
        }
        if (pAf->CanBeInvisible())
        {
            if (d < m_fAfVisRadius)
                pAf->SwitchVisibility(true);
        }
    }

    ITEM_INFO& af_info = it->second;

    ITEM_TYPE* item_type = af_info.curr_ref;

    float dist = min_dist;

    float fRelPow = (dist / m_fAfDetectRadius);
    clamp(fRelPow, 0.f, 1.f);

    //определить текущую частоту срабатывания сигнала
    af_info.cur_period = item_type->freq.x + (item_type->freq.y - item_type->freq.x) * (fRelPow * fRelPow);

    float min_snd_freq = 0.9f;
    float max_snd_freq = 1.4f;

    float snd_freq = min_snd_freq + (max_snd_freq - min_snd_freq) * (1.0f - fRelPow);

    if (af_info.snd_time > af_info.cur_period)
    {
        af_info.snd_time = 0;
        HUD_SOUND_ITEM::PlaySound(item_type->detect_snds, Fvector().set(0, 0, 0), this, true, false);
        ui().Flash(true, fRelPow);
        if (item_type->detect_snds.m_activeSnd)
            item_type->detect_snds.m_activeSnd->snd.set_frequency(snd_freq);
    }
    else
        af_info.snd_time += Device.fTimeDelta;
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
