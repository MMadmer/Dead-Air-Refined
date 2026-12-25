#pragma once
#include "SoundLayers.h"
#include "xrCore/AnyButLast.h"
#include "xrEngine/Feel_Touch.h"

// What a sound is for: what the creatures take it for, and the rule of its use (dead_air_x64_sound_rules.ltx). Without
// one its name and type tell.
struct HudSoundUse
{
    int type;
    pcstr rule;

    HudSoundUse(int type = sg_SourceType, pcstr rule = "") : type(type), rule(rule) {}
};

struct HUD_SOUND_ITEM
{
    HUD_SOUND_ITEM() : m_activeSnd(nullptr), m_b_exclusive(false) {}
    static void LoadSound(LPCSTR section, LPCSTR line, ref_sound& hud_snd, HudSoundUse use = {},
        float* volume = nullptr, float* delay = nullptr, const CInifile& ini = *pSettings);

    static void LoadSound(LPCSTR section, LPCSTR line, HUD_SOUND_ITEM& hud_snd, HudSoundUse use = {},
        const CInifile& ini = *pSettings);

    static void DestroySound(HUD_SOUND_ITEM& hud_snd);

    static void PlaySound(HUD_SOUND_ITEM& snd, const Fvector& position, const IGameObject* parent, bool hud_mode,
        bool looped = false, u8 index = u8(-1), const CSoundLayers::Own& own = {});

    static void StopSound(HUD_SOUND_ITEM& snd);

    ICF BOOL playing()
    {
        if (m_activeSnd)
            return m_activeSnd->snd._feedback() ? TRUE : FALSE;
        else
            return FALSE;
    }

    ICF void set_position(const Fvector& pos)
    {
        if (m_activeSnd)
        {
            if (m_activeSnd->snd._feedback() && !m_activeSnd->snd._feedback()->is_2D())
                m_activeSnd->snd.set_position(pos);
            else
                m_activeSnd = nullptr;
        }
    }

    struct SSnd
    {
        ref_sound snd;
        float delay; //задержка перед проигрыванием
        float volume; //громкость
    };
    shared_str m_alias;
    SSnd* m_activeSnd;
    bool m_b_exclusive;
    xr_vector<SSnd> sounds;
    AnyButLast takes;

    bool operator==(LPCSTR alias) const { return 0 == xr_stricmp(m_alias.c_str(), alias); }
};

class HUD_SOUND_COLLECTION
{

public:
    ~HUD_SOUND_COLLECTION();

    HUD_SOUND_COLLECTION() : m_alias(nullptr) {};
    shared_str m_alias; //Alundaio: For use when it's part of a layered Collection

    xr_vector<HUD_SOUND_ITEM> m_sound_items; //Alundaio: made public

    HUD_SOUND_ITEM* FindSoundItem(LPCSTR alias, bool b_assert); //AVO: made public to check if sound is loaded

    void PlaySound(LPCSTR alias, const Fvector& position, const IGameObject* parent, bool hud_mode, bool looped = false,
        u8 index = u8(-1), const CSoundLayers::Own& own = {});

    void StopSound(LPCSTR alias);

    void LoadSound(LPCSTR section, LPCSTR line, LPCSTR alias, bool exclusive = false, HudSoundUse use = {},
        const CInifile& ini = *pSettings);

    // Moves what plays in the world.
    void SetPosition(const Fvector& pos);
    void StopAllSounds();
};

//Alundaio:
class HUD_SOUND_COLLECTION_LAYERED
{
    xr_vector<HUD_SOUND_COLLECTION> m_sound_layered_items;
    // What one of its sounds is heard as beside itself; none for a sound that is layers itself.
    struct Around
    {
        shared_str alias;
        std::shared_ptr<const CSoundLayers> layers;
        float echoed{ -flt_max };
    };
    Around m_around;

public:
    HUD_SOUND_ITEM* FindSoundItem(pcstr alias, bool b_assert);

    void PlaySound(pcstr alias, const Fvector& position, const IGameObject* parent,
        bool hud_mode, bool looped = false, u8 index = u8(-1));

    void StopSound(pcstr alias);
    void StopAllSounds();

    void LoadSound(pcstr section, pcstr line, pcstr alias, bool exclusive = false, HudSoundUse use = {});
    void LoadSound(CInifile const* ini, pcstr section, pcstr line, pcstr alias,
        bool exclusive = false, HudSoundUse use = {});
    // The section of CSoundLayers it is of is its rule's, unless the line `<line>_layers` beside names another one or
    // `named` does.
    void LoadAround(CInifile const* ini, pcstr section, pcstr line, pcstr alias, pcstr named = nullptr);
};
//-Alundaio
