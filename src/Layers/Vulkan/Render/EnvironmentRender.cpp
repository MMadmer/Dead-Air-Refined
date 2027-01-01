#include "stdafx.h"

#include "EnvironmentRender.h"

#include "Blender.h"
#include "ResourceManager.h"
#include "da_sky.h"

#include "xrCore/Tuning.h"
#include "xrEngine/env/EnvironmentFrame.h"
#include "xrEngine/xrHemisphere.h"
#include "xrEngine/xr_efflensflare.h"

namespace xray::render
{
//////////////////////////////////////////////////////////////////////////
// half box def
static Fvector3 hbox_verts[24] =
{
    {-1.f,   -1.f, -1.f}, { -1.f, -1.01f, -1.f}, // down
    { 1.f,   -1.f, -1.f}, {  1.f, -1.01f, -1.f}, // down
    {-1.f,   -1.f,  1.f}, { -1.f, -1.01f,  1.f}, // down
    { 1.f,   -1.f,  1.f}, {  1.f, -1.01f,  1.f}, // down
    {-1.f,    1.f, -1.f}, { -1.f,  1.f,   -1.f},
    { 1.f,    1.f, -1.f}, {  1.f,  1.f,   -1.f},
    {-1.f,    1.f,  1.f}, { -1.f,  1.f,    1.f},
    { 1.f,    1.f,  1.f}, {  1.f,  1.f,    1.f},
    {-1.f, -0.01f, -1.f}, { -1.f, -1.f,   -1.f}, // half
    { 1.f, -0.01f, -1.f}, {  1.f, -1.f,   -1.f}, // half
    { 1.f, -0.01f,  1.f}, {  1.f, -1.f,    1.f}, // half
    {-1.f, -0.01f,  1.f}, { -1.f, -1.f,    1.f}  // half
};

static u16 hbox_faces[20 * 3] =
{
    0,   2,  3,
    3,   1,  0,
    4,   5,  7,
    7,   6,  4,
    0,   1,  9,
    9,   8,  0,
    8,   9,  5,
    5,   4,  8,
    1,   3, 10,
    10,  9,  1,
    9,  10,  7,
    7,   5,  9,
    3,   2, 11,
    11, 10,  3,
    10, 11,  6,
    6,   7, 10,
    2,   0,  8,
    8,  11,  2,
    11,  8,  4,
    4,   6, 11
};

#pragma pack(push, 1)
struct v_skybox
{
    Fvector3 p;
    u32 color;
    Fvector3 uv[2];

    void set(Fvector3& _p, u32 _c, Fvector3& _tc)
    {
        p = _p;
        color = _c;
        uv[0] = _tc;
        uv[1] = _tc;
    }
};
constexpr u32 v_skybox_fvf = gvk::FVF_XYZ | gvk::FVF_DIFFUSE | gvk::FVF_TEX2 | gvk::FVF_TEXCOORDSIZE3(0) | gvk::FVF_TEXCOORDSIZE3(1);
struct v_clouds
{
    Fvector3 p;
    u32 color;
    u32 intensity;
    void set(const Fvector3& _p, u32 _c, u32 _i)
    {
        p = _p;
        color = _c;
        intensity = _i;
    }
};
const u32 v_clouds_fvf = gvk::FVF_XYZ | gvk::FVF_DIFFUSE | gvk::FVF_SPECULAR;
#pragma pack(pop)

class CBlender_skybox : public IBlender
{
public:
    pcstr getComment() override { return "INTERNAL: combiner"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }

    void Compile(CBlender_Compile& C) override
    {
        C.r_Pass("sky2", "sky2", FALSE, TRUE, FALSE);
        // The scene's alpha is the share of the sky, 1 since the clear (CRenderTarget::phase_combine).
        C.r_ColorWriteEnable(true, true, true, false);
        C.r_Texture("s_sky0", "$null");
        C.r_Texture("s_sky1", "$null");
        C.r_Texture("s_sky_model", da_sky_model_rt);
        C.r_Texture("s_sky_fit", da_sky_fit_rt);
        C.r_SamplerState("smp_rtlinear");
        // C.r_Sampler_rtf		("s_tonemap",	"$user$tonemap"	);	//. hack
        C.r_Texture("s_tonemap", "$user$tonemap"); //. hack
        C.PassSET_ZB(FALSE, FALSE);
        C.r_End();
    }
};


void CEnvironmentRender::Pictures::Take(const env::SkyPictures& wanted)
{
    if (sky && wanted == names)
        return;
    names = wanted;
    const std::pair<ref_texture*, pcstr> taken[] = {
        {&sky, names.sky.c_str()}, {&sky_env, names.sky_env.c_str()}, {&clouds, names.clouds.c_str()}};
    for (const auto& [texture, name] : taken)
    {
        R_ASSERT2(name && name[0], "A key of the weather names no texture for its sky, the sky's small copy or its clouds");
        texture->create_unloaded(name);
        R_ASSERT3(*texture, "Failed to create weather texture resource", name);
    }
}

bool CEnvironmentRender::Pictures::Load(bool now)
{
    if (!Device.b_is_Ready)
        return false;
    bool all = true;
    for (CTexture* t : {sky._get(), sky_env._get(), clouds._get()})
    {
        if (now)
        {
            if (!t->flags.bLoaded)
                t->Load();
        }
        // (A sky kept outside the sky folder is a streamed texture: the whole of it is what the dome takes.)
        else if (!t->LoadAhead() || !t->Prepare())
        {
            all = false;
            continue;
        }
        R_ASSERT3(t->stream_surface(), "Failed to load weather texture resource", t->cName.c_str());
    }
    return all;
}

CEnvironmentRender::CEnvironmentRender()
{
    tonemap.create(r2_RT_luminance_cur);

    CBlender_skybox b_skybox;
    sh_2sky.create(&b_skybox, "skybox_2t");
    sh_2geom.create(v_skybox_fvf, RImplementation.Vertex.Buffer(), RImplementation.Index.Buffer());
    clouds_sh.create("clouds", "null");
    clouds_geom.create(v_clouds_fvf, RImplementation.Vertex.Buffer(), RImplementation.Index.Buffer());

    const auto& sky2_constants = sh_2sky->E[0]->passes[0]->constants;
    const auto& clouds_constants = clouds_sh->E[0]->passes[0]->constants;

    // Just let texture stages be 0 if constants are missing
    if (sky2_constants)
    {
        if (const auto C = sky2_constants->get(c_ssky0)._get())
            tsky0_tstage = C->samp.index;

        if (const auto C = sky2_constants->get(c_ssky1)._get())
            tsky1_tstage = C->samp.index;
    }
    if (clouds_constants)
    {
        if (const auto C = clouds_constants->get(c_sclouds0)._get())
            tclouds0_tstage = C->samp.index;

        if (const auto C = clouds_constants->get(c_sclouds1)._get())
            tclouds1_tstage = C->samp.index;
    }

    const auto take_tables = [](const ref_shader& shader, STextureList& tables) {
        for (const auto& [stage, texture] : *shader->E[0]->passes[0]->T)
        {
            if (!texture)
                continue;
            for (pcstr name : {r2_RT_luminance_cur, da_sky_model_rt, da_sky_fit_rt})
                if (0 == xr_strcmp(texture->cName, name))
                    tables.emplace_back(stage, texture);
        }
    };
    take_tables(sh_2sky, sky_tables);
    take_tables(clouds_sh, clouds_tables);
}

void CEnvironmentRender::Clear()
{
    for (Pictures* pictures : {&shown[0], &shown[1], &wanted[0], &wanted[1], &ahead})
        *pictures = {};
    sky_r_textures.clear();
    clouds_r_textures.clear();
    da_sky_clear();
}

bool CEnvironmentRender::Show(const env::SkyPictures& first, const env::SkyPictures& second, const env::SkyPictures* next)
{
    const auto up = [&] { return shown[0].sky && shown[0].names == first && shown[1].names == second; };
    // The pair before the one after it: what was read ahead for the pair is still held then.
    if (!up())
    {
        wanted[0].Take(first);
        wanted[1].Take(second);
    }
    if (next)
    {
        ahead.Take(*next);
        ahead.Load(false);
    }
    else
        ahead = {};

    bool anew = false;
    if (!up())
    {
        const bool now = !shown[0].sky;
        const bool first_there = wanted[0].Load(now), second_there = wanted[1].Load(now);
        if (first_there && second_there)
        {
            shown[0] = wanted[0];
            shown[1] = wanted[1];
            anew = true;
        }
    }
    if (shown[0].sky)
        Bind(anew);
    return up();
}

void CEnvironmentRender::Bind(bool anew)
{
    sky_r_textures.clear();
    sky_r_textures.insert(sky_r_textures.end(), sky_tables.begin(), sky_tables.end());
    sky_r_textures.emplace_back(tsky0_tstage, shown[0].sky);
    sky_r_textures.emplace_back(tsky1_tstage, shown[1].sky);

    clouds_r_textures.clear();
    clouds_r_textures.insert(clouds_r_textures.end(), clouds_tables.begin(), clouds_tables.end());
    clouds_r_textures.emplace_back(tclouds0_tstage, shown[0].clouds);
    clouds_r_textures.emplace_back(tclouds1_tstage, shown[1].clouds);

    da_sky_show({shown[0].sky, shown[1].sky}, {shown[0].sky_env, shown[1].sky_env}, anew,
        !g_pGamePersistent->OnRenderPPUI_query());
}

void CEnvironmentRender::RenderSky(const env::WeatherFrame& weather, CLensFlare& sun)
{
    RImplementation.rmFar(RCache);

    // draw sky box
    Fmatrix mSky;
    mSky.rotateY(weather.sky_rotation);
    mSky.translate_over(Device.vCameraPosition);

    u32 i_offset, v_offset;
    // u32 is declared as R8G8B8A8 (BufferUtils.cpp) and the sky shader reads
    // the colour unswizzled, so the byte order has to be written the way the shader expects:
    // blue first. Packing the "correct" way handed the shader the sky's R and B swapped.
    // The flash of a discharge is in it, for a dome that lights up whole; the game's own takes it out (sky2.vs).
    const Fvector3 color = Fvector3().add(weather.sky_color, env::frame().lightning.sky);
    u32 C = color_rgba(iFloor(color.z * 255.f), iFloor(color.y * 255.f), iFloor(color.x * 255.f), iFloor(weather.weight * 255.f));

    // Fill index buffer
    u16* pib = RImplementation.Index.Lock(20 * 3, i_offset);
    memcpy(pib, hbox_faces, 20 * 3 * 2);
    RImplementation.Index.Unlock(20 * 3);

    // Fill vertex buffer
    v_skybox* pv = (v_skybox*)RImplementation.Vertex.Lock(12, sh_2geom.stride(), v_offset);
    for (u32 v = 0; v < 12; v++)
        pv[v].set(hbox_verts[v * 2], C, hbox_verts[v * 2 + 1]);
    RImplementation.Vertex.Unlock(12, sh_2geom.stride());

    // Render
    RCache.set_xform_world(mSky);
    RCache.set_Geometry(sh_2geom);
    RCache.set_Shader(sh_2sky);
    RCache.set_Textures(&sky_r_textures);
    RCache.Render(gvk::PT_TRIANGLELIST, v_offset, 0, 12, i_offset, 20);

    // Sun
    RImplementation.rmNormal(RCache);
    //
    // This hack is done to make sure that the state is set for sure:
    // The state may be not set by RCache if the state is changed using API SetRenderState() function before
    // and the RCache flag will remain unchanged to it's old value.
    //
    RCache.set_Z(FALSE);
    RCache.set_Z(TRUE);
    sun.Render(TRUE, FALSE, FALSE);
    RCache.set_Z(FALSE);
}

struct CloudLayers
{
    float dome_radius, dome_height, first_heading, second_heading;

    void Read(const Tuning::Section& in)
    {
        in(dome_radius, "dome_radius", 0.01f);
        in(dome_height, "dome_height", 0.001f);
        in(first_heading, "first_heading");
        in(second_heading, "second_heading");
    }
};
static const Tuning::Table<CloudLayers> g_cloud_layers{"engine_cloud_layers"};

void CEnvironmentRender::RenderClouds(const env::WeatherFrame& weather)
{
    if (!clouds_sh)
        return;

    RImplementation.rmFar(RCache);

    const CloudLayers& tuned = *g_cloud_layers;
    Fmatrix mXFORM, mScale;
    mScale.scale(tuned.dome_radius, tuned.dome_height, tuned.dome_radius);
    mXFORM.rotateY(weather.clouds_rotation);
    mXFORM.mulB_43(mScale);
    mXFORM.translate_over(Device.vCameraPosition);

    Fvector wd0, wd1;
    Fvector4 wind_dir;
    wd0.setHP(deg2rad(tuned.first_heading), 0);
    wd1.setHP(deg2rad(tuned.second_heading), 0);
    wind_dir.set(wd0.x, wd0.z, wd1.x, wd1.z).mul(0.5f).add(0.5f).mul(255.f);
    u32 i_offset, v_offset;
    // Byte order as the vertex declaration reads it (R8G8B8A8, see RenderSky): the stock
    // packing handed the shader the two layer directions with x and z crossed between the
    // layers, so the two cloud sheets drifted roughly opposite ways instead of 22 degrees apart.
    u32 C0 = color_rgba(iFloor(wind_dir.w), iFloor(wind_dir.y), iFloor(wind_dir.x), iFloor(wind_dir.z));
    u32 C1 = color_rgba(iFloor(weather.clouds_color.z * 255.f), iFloor(weather.clouds_color.y * 255.f),
        iFloor(weather.clouds_color.x * 255.f), iFloor(weather.clouds_color.w * 255.f));

    const std::span<const Fvector> dome = xrHemisphereVertices();
    const std::span<const u16> faces = xrHemisphereIndices();
    const u32 dome_count = u32(dome.size());
    const u32 index_count = u32(faces.size());

    // Fill index buffer
    u16* pib = RImplementation.Index.Lock(index_count, i_offset);
    memcpy(pib, faces.data(), faces.size_bytes());
    RImplementation.Index.Unlock(index_count);

    // Fill vertex buffer
    v_clouds* pv = (v_clouds*)RImplementation.Vertex.Lock(dome_count, clouds_geom.stride(), v_offset);
    for (u32 v = 0; v < dome_count; ++v)
        pv[v].set(dome[v], C0, C1);
    RImplementation.Vertex.Unlock(dome_count, clouds_geom.stride());

    // Render
    RCache.set_xform_world(mXFORM);
    RCache.set_Geometry(clouds_geom);
    RCache.set_Shader(clouds_sh);
    RCache.set_Textures(&clouds_r_textures);
    RCache.Render(gvk::PT_TRIANGLELIST, v_offset, 0, dome_count, i_offset, index_count / 3);

    RImplementation.rmNormal(RCache);
}

CEnvironmentRender::~CEnvironmentRender()
{
    Clear();
    tonemap->surface_set(nullptr);
}
} // namespace xray::render
