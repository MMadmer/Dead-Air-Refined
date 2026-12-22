#pragma once
#include "inventory_item_object.h"
#include "xrEngine/Feel_Touch.h"
#include "HudSound.h"
#include "CustomZone.h"
#include "Artefact.h"
#include "ai_sounds.h"

class CCustomZone;
class CInventoryOwner;
class CLAItem;

struct ITEM_TYPE
{
    Fvector2 freq; // min,max
    HUD_SOUND_ITEM detect_snds;

    shared_str zone_map_location;
    shared_str nightvision_particle;
};

//описание зоны, обнаруженной детектором
struct ITEM_INFO
{
    ITEM_TYPE* curr_ref;
    float snd_time;
    //текущая частота работы датчика
    float cur_period;
    // particle for night-vision mode
    CParticlesObject* pParticle;

    ITEM_INFO();
    ~ITEM_INFO();
};

template <typename K>
class CDetectList : public Feel::Touch
{
protected:
    using TypesMap = xr_map<shared_str, ITEM_TYPE>;
    using TypesMapIt = typename TypesMap::iterator;
    TypesMap m_TypesMap;

public:
    using ItemsMap = xr_map<K*, ITEM_INFO>;
    using ItemsMapIt = typename ItemsMap::iterator;
    ItemsMap m_ItemInfos;

protected:
    void feel_touch_new(IGameObject* O) override
    {
        K* pK = smart_cast<K*>(O);
        R_ASSERT(pK);
        TypesMapIt it = m_TypesMap.find(O->cNameSect());
        R_ASSERT(it != m_TypesMap.end());
        m_ItemInfos[pK].snd_time = 0.0f;
        m_ItemInfos[pK].curr_ref = &(it->second);
    }
    void feel_touch_delete(IGameObject* O) override
    {
        K* pK = smart_cast<K*>(O);
        R_ASSERT(pK);
        m_ItemInfos.erase(pK);
    }

public:
    void destroy()
    {
        TypesMapIt it = m_TypesMap.begin();
        for (; it != m_TypesMap.end(); ++it)
            HUD_SOUND_ITEM::DestroySound(it->second.detect_snds);
    }
    void clear()
    {
        m_ItemInfos.clear();
        Feel::Touch::feel_touch.clear();
    }
    virtual void load(LPCSTR sect, LPCSTR prefix)
    {
        u32 i = 1;
        string256 temp;
        do
        {
            xr_sprintf(temp, "%s_class_%d", prefix, i);
            if (pSettings->line_exist(sect, temp))
            {
                shared_str item_sect = pSettings->r_string(sect, temp);

                m_TypesMap.insert(std::make_pair(item_sect, ITEM_TYPE()));
                ITEM_TYPE& item_type = m_TypesMap[item_sect];

                xr_sprintf(temp, "%s_freq_%d", prefix, i);
                item_type.freq = pSettings->r_fvector2(sect, temp);

                xr_sprintf(temp, "%s_sound_%d_", prefix, i);
                HUD_SOUND_ITEM::LoadSound(sect, temp, item_type.detect_snds, SOUND_TYPE_ITEM);

                ++i;
            }
            else
                break;

        } while (true);
    }
};

class CAfList : public CDetectList<CArtefact>
{
protected:
    bool feel_touch_contact(IGameObject* O) override;

public:
    CAfList() : m_af_rank(0) {}
    int m_af_rank;
};

class CUIArtefactDetectorBase;

class CCustomDetector : public CHudItemObject
{
    using inherited = CHudItemObject;

protected:
    CUIArtefactDetectorBase* m_ui;
    bool m_bFastAnimMode;
    bool m_bNeedActivation;

public:
    CCustomDetector();
    ~CCustomDetector() override;

    bool net_Spawn(CSE_Abstract* DC) override;
    void net_Destroy() override;
    void Load(LPCSTR section) override;

    void OnH_A_Chield() override;
    void OnH_B_Independent(bool just_before_destroy) override;

    void shedule_Update(u32 dt) override;
    void UpdateCL() override;

    bool IsWorking();

    void OnMoveToSlot(const SInvItemPlace& prev) override;
    void OnMoveToRuck(const SInvItemPlace& prev) override;

    void OnActiveItem() override;
    void OnHiddenItem() override;
    void OnStateSwitch(u32 S, u32 oldState) override;
    void OnAnimationEnd(u32 state) override;
    void UpdateXForm() override;

    void ToggleDetector(bool bFastMode);
    void HideDetector(bool bFastMode);
    void ShowDetector(bool bFastMode);
    float m_fAfDetectRadius;
    bool CheckCompatibility(CHudItem* itm) override;

    enum EDetectorStates
    {
        eIdleZoom = eLastBaseState + 1,
    };

    u32 ef_detector_type() const override { return 1; };
protected:
    bool CheckCompatibilityInt(CHudItem* itm, u16* slot_to_activate);
    void TurnDetectorInternal(bool b);
    void UpdateNightVisionMode(bool b_off);
    void UpdateVisibility();
    virtual void UpfateWork();
    virtual void UpdateAf(){};
    virtual void CreateUI(){};

    bool m_bWorking;
    float m_fAfVisRadius;
    float m_fDecayRate; //Alundaio
    CAfList m_artefacts;

    ref_light m_light;
    CLAItem* m_light_anim;
    u16 m_light_bone;
    shared_str m_light_bone_name;
    shared_str m_light_texture;
    float m_light_range;
    float m_light_brightness;
    float m_light_angle;
    bool m_light_enabled;
    bool m_light_volumetric;
    bool m_light_shadow;
    bool m_light_spot;
    Fcolor m_light_color;

    bool m_particles_enabled;
    bool m_hud_particles_enabled;
    u16 m_particles_bone;
    shared_str m_particles_bone_name;
    shared_str m_particles_name;
    CParticlesObject* m_hud_particles;

    void UpdateHudParticles(bool active);
    void UpdateDeviceEffects();
    bool UsesActorTorchLightProxy();
};

class CZoneList : public CDetectList<CCustomZone>
{
protected:
    bool feel_touch_contact(IGameObject* O) override;

public:
    CZoneList();
    ~CZoneList() override;
}; // class CZoneList
