#pragma once
#include "item/CustomDetector.h"
#include "place/detector_ranks.h"
#include "place/zones_in_reach.h"

class CArtefact;

class CUIArtefactDetectorElite;

class CEliteDetector : public CCustomDetector
{
    using inherited = CCustomDetector;

public:
    CEliteDetector() : inherited(g_detector_ranks->elite) {}
    void render_item_3d_ui() override;
    bool render_item_3d_ui_query() override;
    virtual LPCSTR ui_xml_tag() const { return "elite"; }
protected:
    void UpdateAf() override;
    void CreateUI() override;
    CUIArtefactDetectorElite& ui();
    // The picture of the palette an artefact is shown by.
    virtual shared_str SignOf(const CArtefact& artefact) const;
};

class CScientificDetector : public CEliteDetector
{
    using inherited = CEliteDetector;

public:
    void Load(LPCSTR section) override;
    void OnH_B_Independent(bool just_before_destroy) override;
    void shedule_Update(u32 dt) override;
    LPCSTR ui_xml_tag() const override { return "scientific"; }
protected:
    void UpdateAf() override;
    shared_str SignOf(const CArtefact& artefact) const override;
    ZonesInReach m_zones;
};
