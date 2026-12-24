#pragma once
#include "xrUICore/Windows/UIFrameLineWnd.h"
#include "light_fixture.h"

class CUIStatic;
class CUIFrameLineWnd;
class CUIDetectorWave;
class CSimpleDetector;
class CAdvancedDetector;
class CEliteDetector;
class CUIXml;

class XR_NOVTABLE CUIArtefactDetectorBase
{
public:
    virtual ~CUIArtefactDetectorBase();
    virtual void update() {}
};

inline CUIArtefactDetectorBase::~CUIArtefactDetectorBase() = default;

class CUIDetectorWave final : public CUIFrameLineWnd
{
    using inherited = CUIFrameLineWnd;

protected:
    float m_curr_v{};
    float m_step{};

public:
    CUIDetectorWave() : CUIFrameLineWnd(CUIDetectorWave::GetDebugType()) {}

    void InitFromXML(CUIXml& xml, LPCSTR path);
    void SetVelocity(float v);
    void Update() override;

    pcstr GetDebugType() override { return "CUIDetectorWave"; }
};

class CUIArtefactDetectorSimple final : public CUIArtefactDetectorBase
{
    using inherited = CUIArtefactDetectorBase;

    CSimpleDetector* m_parent;
    u16 m_flash_bone;
    u16 m_on_off_bone;
    u32 m_turn_off_flash_time;
    bool m_lights_initialized{};

    LightFixture m_flash_light;
    LightFixture m_on_off_light;
    void setup_internals();
    // Where the hands hold them; in no hands they stay where they were.
    Fmatrix FlashPlace();
    Fmatrix OnOffPlace();
    Fmatrix m_flash_place{Fidentity};
    Fmatrix m_on_off_place{Fidentity};

public:
    ~CUIArtefactDetectorSimple() override;
    void update() override;
    void Flash(bool bOn, float fRelPower);

    void construct(CSimpleDetector* p);
};

class CUIArtefactDetectorElite final : public CUIArtefactDetectorBase, public CUIWindow
{
    using inherited = CUIArtefactDetectorBase;

    CUIWindow* m_wrk_area{};

    xr_map<shared_str, CUIStatic*> m_palette;

    struct SDrawOneItem
    {
        SDrawOneItem(CUIStatic* s, const Fvector& p) : pStatic(s), pos(p) {}
        CUIStatic* pStatic;
        Fvector pos;
    };
    xr_vector<SDrawOneItem> m_items_to_draw;
    CEliteDetector* m_parent{};
    Fmatrix m_map_attach_offset;

    void GetUILocatorMatrix(Fmatrix& _m);

public:
    CUIArtefactDetectorElite() : CUIWindow(CUIArtefactDetectorElite::GetDebugType()) {}

    void update() override;
    void Draw() override;

    void construct(CEliteDetector* p);
    void Clear();
    void RegisterItemToDraw(const Fvector& p, const shared_str& palette_idx);

    pcstr GetDebugType() override { return "CUIArtefactDetectorElite"; }
};

class CUIArtefactDetectorAdv final : public CUIArtefactDetectorBase
{
    using inherited = CUIArtefactDetectorBase;

    CAdvancedDetector* m_parent{};
    Fvector m_target_dir;
    float m_cur_y_rot;
    float m_curr_ang_speed;
    u16 m_bid;
    poses::LayerId m_needle{};

public:
    void update() override;
    void construct(CAdvancedDetector* p);
    void SetValue(const float v1, const Fvector& v2);
    float CurrentYRotation() const;
    void DeclareNeedle();
    void TurnNeedle();
    void ReleaseNeedle();
};
