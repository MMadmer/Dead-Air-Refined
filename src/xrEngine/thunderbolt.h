// Rain.h: interface for the CRain class.
//
//////////////////////////////////////////////////////////////////////

#pragma once

#include "env/Lightning.h"
#include "env/WeatherFrame.h"
#include "Include/xrRender/FactoryPtr.h"
#include "Include/xrRender/LensFlareRender.h"
#include "Include/xrRender/ThunderboltRender.h"

// refs
class CLAItem;
class CEnvDescriptorMixer;

namespace env
{
class Wind;
} // namespace env

struct SThunderboltDesc
{
    // sound
    ref_sound snd;
    // gradient
    struct SFlare
    {
        float fOpacity{};
        Fvector2 fRadius{};
        shared_str shader;
        shared_str texture;

        FactoryPtr<IFlareRender> m_pFlare;

        SFlare() = default;
        SFlare(float opacity, Fvector2 radius, pcstr sh, pcstr tex)
            : fOpacity(opacity), fRadius(radius), shader(sh), texture(tex)
        {
            m_pFlare->CreateShader(shader.c_str(), texture.c_str());
        }
        ~SFlare()
        {
            m_pFlare->DestroyShader();
        }

        void ed_show_params(); // ImGui editor
        void save(CInifile* config) const;
    };
    SFlare* m_GradientTop;
    SFlare* m_GradientCenter;
    shared_str name;
    const CLAItem* color_anim;

public:
    SThunderboltDesc(const CInifile& pIni, shared_str const& sect);
    ~SThunderboltDesc();
    static SFlare* create_gradient(pcstr gradient_name, const CInifile& config, shared_str const& sect);
    void ed_show_params(); // ImGui editor
    void save(CInifile* config) const;
};

struct SThunderboltCollection
{
    xr_vector<SThunderboltDesc*> palette;
    shared_str section;

    SThunderboltCollection(const shared_str& sect, CInifile const* pIni, CInifile const* thunderbolts);
    ~SThunderboltCollection();

    // Null for a collection without a bolt.
    SThunderboltDesc* GetRandomDesc(RandomStream& dice) const
    {
        return palette.empty() ? nullptr : palette[dice.randI(int(palette.size()))];
    }

    void ed_show_params(); // ImGui editor
    void save(CInifile* config) const;
};

// The lightning of the weather: the authored bolts, colours, sounds and periods, and the storm that rolls discharges of
// them (env/Lightning.h).
class CEffect_Thunderbolt
{
    xr_vector<SThunderboltCollection*> collections;
    FactoryPtr<IThunderboltRender> m_pRender;

    // The discharge that lasts, and the authored bolt it is lit, drawn and heard as; none between two.
    SThunderboltDesc* m_bolt{};
    env::Discharge m_discharge;
    u32 m_number{}; // of the discharge, from the start of the program
    float m_age{};
    Fvector m_color{}; // the light of this instant

    // The storm draws from dice of its own, which the weather's clock seeds as it begins: the same storm comes again.
    RandomStream m_dice;
    float m_heading{}; // of its cell: the bolts strike about it, and it wanders from one to the next
    float m_next{}; // when the next one comes
    bool m_storm{};

    CInifile* m_thunderbolt_collections_config{};
    CInifile* m_thunderbolts_config{};

    // params
    static constexpr float MAX_DIST_FACTOR = 0.95f;
    Fvector2 p_var_alt;
    float p_min_dist;
    float p_tilt;
    float p_second_prop;
    float p_sky_color;
    float p_sun_color;
    float p_fog_color;

private:
    static bool RayPick(const Fvector& s, const Fvector& d, float& range);
    void Strike(const CEnvDescriptorMixer& weather, env::Wind& wind);

public:
    CEffect_Thunderbolt();
    ~CEffect_Thunderbolt();

    // `clock` is the weather's, seconds of the day.
    void OnFrame(const CEnvDescriptorMixer& weather, float clock, env::Wind& wind);
    // What the discharge gives the frame: its light, and its shares of the weather's colours.
    env::LightningFrame Light(const env::WeatherFrame& weather) const;
    void Render();

    // For whoever draws the channel: null when there is none to look at.
    const SThunderboltDesc* Bolt() const { return m_bolt && !m_discharge.hidden ? m_bolt : nullptr; }
    const env::Discharge& Discharge() const { return m_discharge; }
    float Share() const { return m_age / m_discharge.life; } // of its life
    const Fvector& Color() const { return m_color; }

    SThunderboltCollection* AppendDef(const shared_str& sect);

    [[nodiscard]]
    auto& GetCollections() { return collections; }

    void ED_ShowParams(); // ImGui editor
    void save();
};
