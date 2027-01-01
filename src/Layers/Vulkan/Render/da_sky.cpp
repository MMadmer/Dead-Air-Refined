// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// da_sky.h. The model's table is made once and holds every height of the sun. Where the sun stands in a picture is found when
// the picture comes up. The cubes are made anew when the moment has moved by what the eye may see: the big one a face a
// frame, so that no frame pays for the whole of it, and all at once for other pictures.
#include "stdafx.h"
#include "da_sky.h"
#include "Blender.h"
#include "ResourceManager.h"
#include "xrCore/Tuning.h"
#include "xrEngine/env/EnvironmentFrame.h"

#include <bit>

namespace xray::render
{
namespace
{
constexpr u32 kSkyFaces = 6;
constexpr u32 kSkyMips = 6; // of a cube: what one dispatch of da_sky_now.cs makes
constexpr u32 kSkyGroup = 32; // texels a side of what one group of it makes

// configs\engine\sky_reflected.ltx
struct SkySizes
{
    Ivector2 side, blurred_side;
    float redrawn_after;

    void Read(const Tuning::Section& in)
    {
        in(side, "side", int(kSkyGroup), 4096);
        in(blurred_side, "blurred_side", int(kSkyGroup), 4096);
        for (int* const texels : {&side.x, &side.y, &blurred_side.x, &blurred_side.y})
            *texels = int(std::bit_floor(u32(*texels)));
        in(redrawn_after, "redrawn_after");
    }
};
const Tuning::Table<SkySizes> g_sizes{"engine_sky_reflected"};

enum SkyElement : u32
{
    skyMultiple,
    skyModel,
    skyShares,
    skyFit,
    skyNow,
    skyNowSmall
};

// A texture a pass writes and the shaders read by its name.
struct SkyTable
{
    gvk::Resource* texture{};
    gvk::UnorderedAccessView* view{};
    ref_texture named;

    // A flat one without a depth.
    bool Make(pcstr name, gvk::Format format, u32 width, u32 height, u32 depth = 0);
    void Release();
};

struct SkyCube
{
    gvk::Texture2D* texture{};
    gvk::UnorderedAccessView* mips[kSkyMips]{};
    u32 side{};
    ref_texture pictures[2]; // it is made of
    ref_texture named[2]; // the shaders mix

    bool Make(u32 wanted);
    void Release();
};

struct SkyNow
{
    ref_shader shader;
    SkyTable model; // for good
    SkyTable fit;
    SkyCube big;
    SkyCube little;
    bool shown{};
    bool anew{}; // other pictures than the last run had
    bool reflected{};
    bool failed{};
    // What the cubes are made for, and the big one's next face to be made for it.
    Fvector4 sun{};
    Fvector4 drawn{};
    u32 face{kSkyFaces};
};
SkyNow g_sky_now;

class CBlender_da_sky : public IBlender
{
public:
    LPCSTR getComment() override { return "INTERNAL: the sky of the moment"; }
    BOOL canBeDetailed() override { return FALSE; }
    BOOL canBeLMAPped() override { return FALSE; }
    void Compile(CBlender_Compile& C) override
    {
        IBlender::Compile(C);
        static constexpr pcstr passes[] = {
            "da_sky_multiple", "da_sky_model", "da_sky_shares", "da_sky_fit", "da_sky_now", "da_sky_now"};
        C.r_ComputePass(passes[C.iElement]);
        const bool of_small = C.iElement == skyNowSmall;
        C.r_Texture("s_sky0", of_small ? "$user$sky_small0" : "$user$sky_picture0");
        C.r_Texture("s_sky1", of_small ? "$user$sky_small1" : "$user$sky_picture1");
        C.r_Texture("s_sky_multiple", "$user$sky_multiple");
        C.r_Texture("s_sky_light", "$user$sky_light");
        C.r_Texture("s_sky_model", da_sky_model_rt);
        C.r_Texture("s_sky_fit", da_sky_fit_rt);
        C.r_SamplerState("smp_rtlinear");
        C.r_End();
    }
};

bool SkyTable::Make(pcstr name, gvk::Format format, u32 width, u32 height, u32 depth)
{
    constexpr u32 use = gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS;
    bool made;
    if (depth)
    {
        gvk::Texture3DDesc desc{};
        desc.Width = width;
        desc.Height = height;
        desc.Depth = depth;
        desc.MipLevels = 1;
        desc.Format = format;
        desc.Usage = gvk::USAGE_DEFAULT;
        desc.BindFlags = use;
        gvk::Texture3D* volume = nullptr;
        made = gvk::Succeeded(HW.pDevice->CreateTexture3D(&desc, nullptr, &volume));
        texture = volume;
    }
    else
    {
        gvk::Texture2DDesc desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = format;
        desc.Usage = gvk::USAGE_DEFAULT;
        desc.BindFlags = use;
        gvk::Texture2D* flat = nullptr;
        made = gvk::Succeeded(HW.pDevice->CreateTexture2D(&desc, nullptr, &flat));
        texture = flat;
    }
    if (!made || gvk::Failed(HW.pDevice->CreateUnorderedAccessView(texture, nullptr, &view)))
        return false;
    named = RImplementation.Resources->_CreateTexture(name);
    named->surface_set(texture);
    return true;
}

void SkyTable::Release()
{
    if (named)
        named->surface_set(nullptr);
    named = nullptr;
    _RELEASE(view);
    _RELEASE(texture);
}

bool SkyCube::Make(u32 wanted)
{
    if (side >= wanted)
        return true;
    Release();
    gvk::Texture2DDesc desc{};
    desc.Width = desc.Height = wanted;
    desc.MipLevels = kSkyMips;
    desc.ArraySize = kSkyFaces;
    desc.SampleDesc.Count = 1;
    desc.Format = gvk::FORMAT_R11G11B10_FLOAT;
    desc.Usage = gvk::USAGE_DEFAULT;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE | gvk::BIND_UNORDERED_ACCESS;
    desc.MiscFlags = gvk::RESOURCE_MISC_TEXTURECUBE;
    bool made = gvk::Succeeded(HW.pDevice->CreateTexture2D(&desc, nullptr, &texture));
    for (u32 mip = 0; made && mip < kSkyMips; ++mip)
    {
        gvk::UnorderedAccessViewDesc view{};
        view.Format = desc.Format;
        view.ViewDimension = gvk::UAV_DIMENSION_TEXTURE2DARRAY;
        view.Texture2DArray.MipSlice = mip;
        view.Texture2DArray.ArraySize = kSkyFaces;
        made = gvk::Succeeded(HW.pDevice->CreateUnorderedAccessView(texture, &view, &mips[mip]));
    }
    if (!made)
    {
        Release();
        return false;
    }
    side = wanted;
    return true;
}

void SkyCube::Release()
{
    for (ref_texture& name : named)
        if (name)
            name->surface_set(nullptr);
    for (gvk::UnorderedAccessView*& view : mips)
        _RELEASE(view);
    _RELEASE(texture);
    side = 0;
}

template <size_t outputs>
void sky_dispatch(CBackend& cmd, SkyElement element, gvk::UnorderedAccessView* const (&out)[outputs], u32 x, u32 y, u32 z,
    const auto& constants)
{
    cmd.set_Element(g_sky_now.shader->E[element]);
    constants();
    gvk::Context* ctx = HW.get_context(cmd.context_id);
    gvk::UnorderedAccessView* none[outputs]{};
    u32 initial[outputs];
    std::fill(std::begin(initial), std::end(initial), ~0u);
    ctx->CSSetUnorderedAccessViews(0, outputs, out, initial);
    cmd.Compute(x, y, z);
    ctx->CSSetUnorderedAccessViews(0, outputs, none, initial);
}

// The model's table (DA_SKY_MODEL_SIZE of da_sky_model.h), by way of the light the air scatters more than once.
bool sky_make_model(CBackend& cmd, SkyNow& s)
{
    if (s.model.texture)
        return true;
    constexpr gvk::Format format = gvk::FORMAT_R16G16B16A16_FLOAT;
    SkyTable multiple, light;
    const bool made = multiple.Make("$user$sky_multiple", format, 32, 32) && light.Make("$user$sky_light", format, 32, 32, 48) &&
        s.model.Make(da_sky_model_rt, format, 32, 32, 48) && s.fit.Make(da_sky_fit_rt, gvk::FORMAT_R32G32B32A32_FLOAT, 2, 1);
    if (made)
    {
        const auto nothing = [] {};
        sky_dispatch(cmd, skyMultiple, {multiple.view}, 4, 4, 1, nothing);
        sky_dispatch(cmd, skyModel, {light.view}, 8, 8, 12, nothing);
        sky_dispatch(cmd, skyShares, {s.model.view}, 1, 1, 48, nothing);
    }
    multiple.Release();
    light.Release();
    return made;
}

void sky_make_cube(CBackend& cmd, const SkyNow& s, const SkyCube& cube, u32 face, u32 faces)
{
    const u32 groups = cube.side / kSkyGroup;
    const bool dome = &cube == &s.big;
    sky_dispatch(cmd, dome ? skyNow : skyNowSmall, cube.mips, groups, groups, faces, [&]
    {
        cmd.set_c("da_sky_sun", s.sun);
        cmd.set_c("da_sky_drawn", s.drawn);
        cmd.set_c("da_sky_cube", float(cube.side), dome ? 1.f : 0.f, float(face), 0.f);
    });
}

// A side for a cube of these pictures: theirs, a power of two that groups and mips divide.
u32 sky_side(const SkyCube& cube, const Ivector2& between)
{
    const u32 theirs = std::max(cube.pictures[0]->get_Width(), cube.pictures[1]->get_Width());
    return std::clamp(std::bit_ceil(theirs), u32(between.x), u32(between.y));
}

// The place of a height of the sun in the model's table (DA_SKY_MODEL_LOWEST).
float sky_layer(float height)
{
    constexpr float lowest = -0.4472136f;
    const float t = std::copysign(std::sqrt(std::abs(height) / PI_DIV_2), height);
    return clampr((t - lowest) / (1.f - lowest), 0.f, 1.f);
}

// Far enough from what the cubes are made for to be seen: a tenth of a degree, or a step of an eight-bit colour.
bool sky_moved(const SkyNow& s, const Fvector4& sun, const Fvector4& drawn)
{
    const auto turned = [after = g_sizes->redrawn_after](float a, float b) { return std::abs(a - b) > after; };
    return turned(sun.x, s.sun.x) || turned(sun.y, s.sun.y) || turned(sun.z, s.sun.z) ||
        std::abs(sun.w - s.sun.w) > 1.f / 256.f || turned(drawn.z, s.drawn.z) || turned(drawn.w, s.drawn.w);
}

void sky_name(SkyCube& cube, const std::array<pcstr, 2>& pictures, const std::array<pcstr, 2>& names)
{
    for (u32 i = 0; i < 2; ++i)
    {
        cube.pictures[i] = RImplementation.Resources->_CreateTexture(pictures[i]);
        cube.named[i] = RImplementation.Resources->_CreateTexture(names[i]);
    }
}
} // namespace

void da_sky_level_load()
{
    static CBlender_da_sky blender;
    g_sky_now.shader.create(&blender, "r2" DELIMITER "da_sky");
}

void da_sky_show(const ref_texture (&pictures)[2], const ref_texture (&copies)[2], bool anew, bool reflected)
{
    SkyNow& s = g_sky_now;
    if (!s.big.named[0])
    {
        sky_name(s.big, {"$user$sky_picture0", "$user$sky_picture1"}, {r2_T_sky0, r2_T_sky1});
        sky_name(s.little, {"$user$sky_small0", "$user$sky_small1"}, {r2_T_envs0, r2_T_envs1});
    }
    const auto take = [](SkyCube& cube, const ref_texture (&from)[2])
    {
        for (u32 i = 0; i < 2; ++i)
        {
            gvk::Resource* surface = from[i]->surface_get();
            cube.pictures[i]->surface_set(surface);
            _RELEASE(surface);
        }
    };
    take(s.big, pictures);
    take(s.little, copies);
    s.anew |= anew || !s.shown;
    s.shown = true;
    s.reflected = reflected;
}

void da_sky_clear()
{
    SkyNow& s = g_sky_now;
    for (SkyCube* cube : {&s.big, &s.little})
    {
        cube->Release();
        for (ref_texture& picture : cube->pictures)
            if (picture)
                picture->surface_set(nullptr);
    }
    s.shown = false;
}

void da_sky_run(CBackend& cmd)
{
    SkyNow& s = g_sky_now;
    if (!s.shown || !s.shader || s.failed)
        return;
    if (!sky_make_model(cmd, s) || !s.big.Make(sky_side(s.big, g_sizes->side)) || !s.little.Make(sky_side(s.little, g_sizes->blurred_side)))
    {
        Msg("! [sky] no room for the sky's cubes: nothing reflects it");
        s.failed = true;
        return;
    }

    const env::WeatherFrame& weather = env::frame().weather;
    const Fvector4 sun = da_sky_sun(weather), drawn = da_sky_drawn(weather);
    const bool anew = s.anew || drawn.x != s.drawn.x || drawn.y != s.drawn.y;
    if (anew)
        sky_dispatch(cmd, skyFit, {s.fit.view}, 2, 1, 1, [&] { cmd.set_c("da_sky_drawn", drawn); });
    if (anew || (s.face == kSkyFaces && sky_moved(s, sun, drawn)))
    {
        s.sun = sun;
        s.drawn = drawn;
        s.face = 0;
        sky_make_cube(cmd, s, s.little, 0, kSkyFaces);
    }
    if (s.face < kSkyFaces)
    {
        const u32 faces = anew ? kSkyFaces : 1;
        sky_make_cube(cmd, s, s.big, s.face, faces);
        s.face += faces;
    }
    s.anew = false;
    for (u32 i = 0; i < 2; ++i)
    {
        s.big.named[i]->surface_set(s.big.texture);
        s.little.named[i]->surface_set(s.reflected ? s.little.texture : nullptr);
    }
}

void da_sky_destroy()
{
    SkyNow& s = g_sky_now;
    da_sky_clear();
    s.model.Release();
    s.fit.Release();
    s = {};
}

Fvector4 da_sky_sun(const env::WeatherFrame& weather)
{
    const env::SkySun& sun = weather.sky_sun;
    return {sun.side.x, sun.side.y, sky_layer(sun.height), weather.weight};
}

Fvector4 da_sky_drawn(const env::WeatherFrame& weather)
{
    const auto painted = [&](u32 i)
    {
        const std::optional<float>& height = weather.sky_sun.painted[i];
        return height ? sky_layer(*height) : -1.f;
    };
    return {painted(0), painted(1), std::cos(weather.sky_rotation), std::sin(weather.sky_rotation)};
}
} // namespace xray::render
