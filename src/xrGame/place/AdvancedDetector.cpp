#include "StdAfx.h"
#include "place/AdvancedDetector.h"
#include "place/ui/ArtefactDetectorUI.h"
#include "Include/xrRender/Kinematics.h"
#include "item/player_hud.h"
#include "item/Artefact.h"
#include "object/GameObject.h"
#include "item/HudItem.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\detectors.ltx
struct DetectorNeedle
{
    shared_str bone;
    u32 steps;

    void Read(const Tuning::Section& in)
    {
        in(bone, "bone");
        in(steps, "steps", 1);
    }
};
const Tuning::Table<DetectorNeedle> g_detector_needle{"engine_detector_needle"};
} // namespace

void CAdvancedDetector::CreateUI()
{
    m_ui.reset(xr_new<CUIArtefactDetectorAdv>());
    ui().construct(this);
}

CUIArtefactDetectorAdv& CAdvancedDetector::ui() { return static_cast<CUIArtefactDetectorAdv&>(*m_ui); }

void CAdvancedDetector::UpdateAf()
{
    Fvector direction{};
    if (const CArtefact* const nearest = ListenForArtefacts().artefact)
        direction.sub(nearest->Position(), Device.vCameraPosition).normalize_safe();
    ui().PointAt(direction);
}

void CUIArtefactDetectorAdv::construct(CAdvancedDetector* p)
{
    m_parent = p;
    m_target_dir.set(0, 0, 0);
    m_cur_y_rot = 0.0f;
    m_bid = u16(-1);
}

void CUIArtefactDetectorAdv::update()
{
    if (!m_parent->HudItemData() || m_bid == u16(-1))
        return;
    inherited::update();
    attachable_hud_item* itm = m_parent->HudItemData();
    R_ASSERT(itm);

    BOOL b_visible = !fis_zero(m_target_dir.magnitude());
    if (b_visible != itm->m_model->LL_GetBoneVisible(m_bid))
        itm->m_model->LL_SetBoneVisible(m_bid, b_visible, TRUE);

    if (!b_visible)
        return;

    Fvector dest;
    Fmatrix Mi;
    Mi.invert(itm->m_item_transform);
    Mi.transform_dir(dest, m_target_dir);

    float dest_y_rot = -dest.getH();

    m_cur_y_rot = angle_inertion_var(m_cur_y_rot, dest_y_rot, PI_DIV_4, PI_MUL_4, PI_MUL_2, Device.fTimeDelta);
    TurnNeedle();
}
void CAdvancedDetector::on_a_hud_attach()
{
    inherited::on_a_hud_attach();
    ui().DeclareNeedle();
}

void CAdvancedDetector::on_b_hud_detach()
{
    inherited::on_b_hud_detach();
    ui().ReleaseNeedle();
}

void CUIArtefactDetectorAdv::DeclareNeedle()
{
    attachable_hud_item* itm = m_parent->HudItemData();
    R_ASSERT(itm);
    m_bid = itm->m_model->LL_BoneID(g_detector_needle->bone);
    m_needle = itm->m_model->AddLayer({.bone = m_bid, .kind = poses::LayerKind::BoneTurn});
    if (!m_needle)
    {
        m_bid = BI_NONE;
        Msg("! Detector: no '%s' in the model, the needle will not work", g_detector_needle->bone.c_str());
        return;
    }

    float p, b;
    itm->m_model->LL_GetTransform(m_bid).getHPB(m_cur_y_rot, p, b);
    TurnNeedle();
}

void CUIArtefactDetectorAdv::TurnNeedle()
{
    m_parent->HudItemData()->m_model->SetLayer(m_needle, Fmatrix().rotateY(CurrentYRotation()));
}

void CUIArtefactDetectorAdv::ReleaseNeedle()
{
    attachable_hud_item* itm = m_parent->HudItemData();
    R_ASSERT(itm);
    itm->m_model->RemoveLayer(m_needle);
}

float CUIArtefactDetectorAdv::CurrentYRotation() const
{
    float one = PI_MUL_2 / float(g_detector_needle->steps);
    float ret = fmod(m_cur_y_rot, one);
    return (m_cur_y_rot - ret);
}
