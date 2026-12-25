#include "StdAfx.h"
#include "place/EliteDetector.h"
#include "item/player_hud.h"
#include "Include/xrRender/UIRender.h"
#include "xrUICore/XML/UIXmlInitBase.h"
#include "xrUICore/XML/xrUIXmlParser.h"
#include "xrUICore/Static/UIStatic.h"
#include "place/ui/ArtefactDetectorUI.h"
#include "item/Artefact.h"
#include "object/GameObject.h"
#include "item/HudItem.h"
#include "xrUICore/ui_base.h"
#include "xrUICore/ui_defs.h"
#include "xrUICore/Windows/UIWindow.h"
#include "place/CustomZone.h"

static const shared_str& artefact_sign()
{
    static const shared_str sign = "af_sign";
    return sign;
}

void CEliteDetector::CreateUI()
{
    m_ui.reset(xr_new<CUIArtefactDetectorElite>());
    ui().construct(this);
}

CUIArtefactDetectorElite& CEliteDetector::ui() { return static_cast<CUIArtefactDetectorElite&>(*m_ui); }

shared_str CEliteDetector::SignOf(const CArtefact&) const { return artefact_sign(); }

void CEliteDetector::UpdateAf()
{
    ui().Clear();
    EachArtefact([this](const ArtefactsInReach::Found& found, float)
    {
        ui().RegisterItemToDraw(found.thing->Position(), SignOf(*found.thing));
    });
}

bool CEliteDetector::render_item_3d_ui_query() { return IsWorking(); }
void CEliteDetector::render_item_3d_ui()
{
    R_ASSERT(HudItemData());
    inherited::render_item_3d_ui();
    ui().Draw();
}

void fix_ws_wnd_size(CUIWindow* w, float kx)
{
    Fvector2 p = w->GetWndSize();
    p.x /= kx;
    w->SetWndSize(p);

    p = w->GetWndPos();
    p.x /= kx;
    w->SetWndPos(p);

    CUIWindow::WINDOW_LIST::iterator it = w->GetChildWndList().begin();
    CUIWindow::WINDOW_LIST::iterator it_e = w->GetChildWndList().end();

    for (; it != it_e; ++it)
    {
        CUIWindow* w2 = *it;
        fix_ws_wnd_size(w2, kx);
    }
}

void CUIArtefactDetectorElite::construct(CEliteDetector* p)
{
    m_parent = p;
    CUIXml uiXml;
    uiXml.Load(CONFIG_PATH, UI_PATH, UI_PATH_DEFAULT, "ui_detector_artefact.xml");

    string512 buff;
    xr_strcpy(buff, p->ui_xml_tag());

    CUIXmlInitBase::InitWindow(uiXml, buff, 0, this);

    m_wrk_area = xr_new<CUIWindow>("Work area");

    xr_sprintf(buff, "%s:wrk_area", p->ui_xml_tag());

    CUIXmlInitBase::InitWindow(uiXml, buff, 0, m_wrk_area);
    m_wrk_area->SetAutoDelete(true);
    AttachChild(m_wrk_area);

    xr_sprintf(buff, "%s", p->ui_xml_tag());
    XML_NODE pStoredRoot = uiXml.GetLocalRoot();
    uiXml.SetLocalRoot(uiXml.NavigateToNode(buff, 0));

    const int num = uiXml.GetNodesNum(buff, 0, "palette");
    if (num > 0)
    {
        for (int idx = 0; idx < num; ++idx)
        {
            CUIStatic* S = xr_new<CUIStatic>("Palette");
            shared_str name = uiXml.ReadAttrib("palette", idx, "id");
            m_palette[name] = S;
            CUIXmlInitBase::InitStatic(uiXml, "palette", idx, S);
            S->SetAutoDelete(true);
            m_wrk_area->AttachChild(S);
            S->SetCustomDraw(true);
        }
    }
    else
    {
        CUIStatic* S = xr_new<CUIStatic>("Palette");
        m_palette[artefact_sign()] = S;
        CUIXmlInitBase::InitStatic(uiXml, artefact_sign().c_str(), 0, S);
        S->SetAutoDelete(true);
        m_wrk_area->AttachChild(S);
        S->SetCustomDraw(true);
    }
    uiXml.SetLocalRoot(pStoredRoot);

    Fvector _map_attach_p = pSettings->r_fvector3(m_parent->cNameSect(), "ui_p");
    Fvector _map_attach_r = pSettings->r_fvector3(m_parent->cNameSect(), "ui_r");

    _map_attach_r.mul(PI / 180.f);
    m_map_attach_offset.setHPB(_map_attach_r.x, _map_attach_r.y, _map_attach_r.z);
    m_map_attach_offset.translate_over(_map_attach_p);
}

void CUIArtefactDetectorElite::update()
{
    inherited::update();
    CUIWindow::Update();
}

void CUIArtefactDetectorElite::Draw()
{
    Fmatrix LM;
    GetUILocatorMatrix(LM);
    // the screen of a mirrored detector reads as it is, its dots on the side their artefacts are
    Frect screen;
    GetAbsoluteRect(screen);
    hud_unmirror_canvas(LM, screen);

    IUIRender::ePointType bk = UI().m_currentPointType;

    UI().m_currentPointType = IUIRender::pttLIT;

    GEnv.UIRender->SetWorld(LM);

    CUIWindow::Draw();

    Fvector2 wrk_sz = m_wrk_area->GetWndSize();
    Fvector2 rp;
    m_wrk_area->GetAbsolutePos(rp);

    Fmatrix M, Mc;
    float h, p;
    Device.vCameraDirection.getHP(h, p);
    Mc.setHPB(h, 0, 0);
    Mc.c.set(Device.vCameraPosition);
    M.invert(Mc);

    UI().ScreenFrustumLIT().CreateFromRect(Frect().set(rp.x, rp.y, wrk_sz.x, wrk_sz.y));

    xr_vector<SDrawOneItem>::const_iterator it = m_items_to_draw.begin();
    xr_vector<SDrawOneItem>::const_iterator it_e = m_items_to_draw.end();
    for (; it != it_e; ++it)
    {
        Fvector p = (*it).pos;
        Fvector pt3d;
        M.transform_tiny(pt3d, p);
        float kz = wrk_sz.y / m_parent->Reach();
        pt3d.x *= kz;
        pt3d.z *= kz;

        pt3d.x += wrk_sz.x / 2.0f;
        pt3d.z -= wrk_sz.y;

        Fvector2 pos;
        pos.set(pt3d.x, -pt3d.z);
        pos.sub(rp);
        if (true /* r.in(pos)*/)
        {
            (*it).pStatic->SetWndPos(pos);
            (*it).pStatic->Draw();
        }
    }

    UI().m_currentPointType = bk;
}

void CUIArtefactDetectorElite::GetUILocatorMatrix(Fmatrix& _m)
{
    Fmatrix trans = m_parent->HudItemData()->m_item_transform;
    IKinematics* model = m_parent->HudItemData()->m_model;
    const u16 bid = model->LL_BoneID("cover");
    Fmatrix cover_bone;
    if (bid == BI_NONE || bid >= model->LL_BoneCount()) // OOB transform read otherwise
        cover_bone.identity();
    else
        cover_bone = model->LL_GetTransform(bid);
    _m.mul(trans, cover_bone);
    _m.mulB_43(m_map_attach_offset);
}

void CUIArtefactDetectorElite::Clear() { m_items_to_draw.clear(); }
void CUIArtefactDetectorElite::RegisterItemToDraw(const Fvector& p, const shared_str& palette_idx)
{
    const auto [sign, unknown] = m_palette.try_emplace(palette_idx, nullptr);
    if (unknown)
        Msg("! Detector '%s' has no picture for [%s]", m_parent->cNameSect().c_str(), palette_idx.c_str());
    if (sign->second)
        m_items_to_draw.emplace_back(sign->second, p);
}

void CScientificDetector::Load(LPCSTR section)
{
    inherited::Load(section);
    m_zones.load(section, "zone");
}

shared_str CScientificDetector::SignOf(const CArtefact& artefact) const { return artefact.cNameSect(); }

void CScientificDetector::UpdateAf()
{
    inherited::UpdateAf();
    for (const ZonesInReach::Found& found : m_zones)
        ui().RegisterItemToDraw(found.thing->Position(), found.thing->cNameSect());
}

void CScientificDetector::shedule_Update(u32 dt)
{
    inherited::shedule_Update(dt);

    if (IsWorking())
        m_zones.look_around(H_Parent()->Position(), Reach());
}

void CScientificDetector::OnH_B_Independent(bool just_before_destroy)
{
    inherited::OnH_B_Independent(just_before_destroy);

    m_zones.clear();
}
