// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Layers/Vulkan/Image/gvk_image.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/Environment.h"
#include "Layers/Vulkan/Backend/GpuTimers.h"

namespace xray::render::RENDER_NAMESPACE
{
// Where the map sits this frame: world XZ of its centre and its edge length in metres. The
// da_cloud_map binder hands these to every shader that samples the map.
float g_da_cloud_map_center_x = 0.f;
float g_da_cloud_map_center_z = 0.f;
float g_da_cloud_map_extent = 16000.f;

// The cloud deck field, once per frame: for every texel of a square of the deck plane around
// the camera, the field's density, its coverage and its detail. The sun passes read it per lit
// pixel, the shafts per march sample, the deck per sky pixel - each as one texture fetch where
// they used to evaluate six octaves of noise. 1024x1024 texels of six noise reads is nothing;
// the same reads per screen pixel per pass were fourteen milliseconds.
void CRenderTarget::phase_cloud_map()
{
    if (!s_cloud_map || !rt_cloud_map || !g_pGamePersistent)
        return;

    PIX_EVENT(DA_phase_cloud_map);

    // Snap the centre to the texel grid so the map's contents do not swim under the camera:
    // the field is evaluated in world space, so a snapped centre only moves which texels
    // exist, never what they hold.
    const float texel = g_da_cloud_map_extent / 1024.f;
    const Fvector& eye = Device.vCameraPosition;
    const float center_x = floorf(eye.x / texel) * texel;
    const float center_z = floorf(eye.z / texel) * texel;
    // Half the rows a frame, the other half on the next: the field drifts with the wind by a hundredth of a 15 m texel
    // in a frame, so the half a frame older differs from the fresh one by far less than a grey level. The whole map is
    // drawn when the centre moves a texel (the halves must hold one centre), after a frame without the pass, and into a
    // target made anew (cloud_map_frame is the target's own).
    const bool whole = cloud_map_frame + 1 != Device.dwFrame || center_x != g_da_cloud_map_center_x ||
        center_z != g_da_cloud_map_center_z;
    cloud_map_frame = Device.dwFrame;
    cloud_map_half ^= 1;
    const u32 half = cloud_map_half;
    g_da_cloud_map_center_x = center_x;
    g_da_cloud_map_center_z = center_z;

    u_setrt(RCache, rt_cloud_map, nullptr, nullptr, (gvk::DepthStencilView*)nullptr);
    // u_setrt binds the target but leaves the viewport alone (the stock passes set their own);
    // without this the quad rasterizes at screen size and only its top-left lands in the target.
    RCache.SetViewport({ 0.f, 0.f, float(rt_cloud_map->dwWidth), float(rt_cloud_map->dwHeight), 0.f, 1.f });
    RCache.set_Stencil(FALSE);
    RCache.set_Z(FALSE);
    RCache.set_CullMode(CULL_NONE);
    RCache.set_ColorWriteEnable();

    u32 Offset = 0;
    FVF::TL* pv = (FVF::TL*)RImplementation.Vertex.Lock(4, g_combine->vb_stride, Offset);
    pv->set(-1.f, 1.f, 0.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(-1.f, -1.f, 0.f, 0.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, 1.f, 1.f, 1.f, 0u, 0.f, 0.f); pv++;
    pv->set(1.f, -1.f, 1.f, 0.f, 0u, 0.f, 0.f); pv++;
    RImplementation.Vertex.Unlock(4, g_combine->vb_stride);

    RCache.set_Element(s_cloud_map->E[0]);
    RCache.set_Geometry(g_combine);
    const int map_w = int(rt_cloud_map->dwWidth), map_h = int(rt_cloud_map->dwHeight);
    Irect rows;
    rows.set(0, half ? map_h / 2 : 0, map_w, half ? map_h : map_h / 2);
    if (!whole)
        RCache.set_Scissor(&rows);
    RCache.Render(gvk::PT_TRIANGLELIST, Offset, 0, 4, 0, 2);
    if (!whole)
        RCache.set_Scissor(nullptr);

    // Back to the device-sized viewport for whatever renders next.
    u_setrt_scene_base(RCache);

    // The sun's column: the texel the camera-to-sun ray hits, copied to a staging texture and
    // read back a frame later (no stall), so the engine knows how much deck stands between the
    // player and the sun - the lens flare and the sun sprite fade with it.
    auto& env = g_pGamePersistent->Environment();
    Fvector to_sun = env.CurrentEnv.sun_dir;
    to_sun.invert();
    if (to_sun.y > 0.05f)
    {
        auto* ctx = HW.get_context(RCache.context_id);
        for (auto& tex : cloud_readback)
        {
            if (tex)
                continue;
            gvk::Texture2DDesc desc{};
            desc.Width = 1;
            desc.Height = 1;
            desc.MipLevels = 1;
            desc.ArraySize = 1;
            desc.Format = gvk::FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.Usage = gvk::USAGE_STAGING;
            desc.CPUAccessFlags = gvk::CPU_ACCESS_READ;
            HW.pDevice->CreateTexture2D(&desc, nullptr, &tex);
        }
        static u32 slot = 0;
        if (cloud_readback[0] && cloud_readback[1])
        {
            const float t = (env.eff_cloud_altitude - eye.y) / to_sun.y;
            const float hx = eye.x + to_sun.x * t;
            const float hz = eye.z + to_sun.z * t;
            const float ux = (hx - g_da_cloud_map_center_x) / g_da_cloud_map_extent + 0.5f;
            const float uz = (hz - g_da_cloud_map_center_z) / g_da_cloud_map_extent + 0.5f;
            if (ux > 0.f && ux < 1.f && uz > 0.f && uz < 1.f)
            {
                const u32 px = std::min<u32>(u32(ux * float(rt_cloud_map->dwWidth)), rt_cloud_map->dwWidth - 1);
                const u32 py = std::min<u32>(u32(uz * float(rt_cloud_map->dwHeight)), rt_cloud_map->dwHeight - 1);
                const gvk::Box box{px, py, 0, px + 1, py + 1, 1};
                ctx->CopySubresourceRegion(cloud_readback[slot], 0, 0, 0, 0, rt_cloud_map->pSurface, 0, &box);
                // The other slot holds last frame's texel: read it without waiting.
                gvk::MappedSubresource mapped{};
                if (SUCCEEDED(ctx->Map(cloud_readback[slot ^ 1], 0, gvk::MAP_READ, gvk::MAP_FLAG_DO_NOT_WAIT, &mapped)))
                {
                    const u8 a = static_cast<const u8*>(mapped.pData)[3];
                    ctx->Unmap(cloud_readback[slot ^ 1], 0);
                    const float target = float(a) / 255.f;
                    env.cloud_sun_visibility += (target - env.cloud_sun_visibility) * 0.15f;
                }
                slot ^= 1;
            }
            else
                env.cloud_sun_visibility += (1.f - env.cloud_sun_visibility) * 0.15f;
        }
    }
    else
        env.cloud_sun_visibility = 1.f;
}

namespace
{
namespace img = gvk::image;

// The image library's formats are the numbers of gvk::Format.
img::Format to_image_format(gvk::Format format) { return static_cast<img::Format>(static_cast<u32>(format)); }

// The top level of a render target read back at once, in its own pixel format.
bool read_back(gvk::Texture2D* source, img::Image& out)
{
    gvk::Texture2DDesc description;
    source->GetDesc(&description);
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.SampleDesc.Count = 1;
    description.SampleDesc.Quality = 0;
    description.Usage = gvk::USAGE_STAGING;
    description.BindFlags = 0;
    description.CPUAccessFlags = gvk::CPU_ACCESS_READ;
    description.MiscFlags = 0;

    gvk::Texture2D* staging = nullptr;
    if (FAILED(HW.pDevice->CreateTexture2D(&description, nullptr, &staging)))
        return false;

    gvk::Context* context = HW.get_context(CHW::IMM_CTX_ID);
    context->CopySubresourceRegion(staging, 0, 0, 0, 0, source, 0, nullptr);
    bool copied = false;
    gvk::MappedSubresource mapped;
    if (SUCCEEDED(context->Map(staging, 0, gvk::MAP_READ, 0, &mapped)))
    {
        const img::ImageView view{ to_image_format(description.Format), description.Width, description.Height,
            mapped.RowPitch, static_cast<const u8*>(mapped.pData) };
        copied = img::copy_image(view, out).ok();
        context->Unmap(staging, 0);
    }
    _RELEASE(staging);
    return copied;
}

// A picture as a PNG file at a full path of the fs.
bool save_png(const img::ImageView& picture, pcstr path)
{
    std::vector<u8> encoded;
    if (!img::write_png(picture, encoded))
        return false;
    IWriter* file = FS.w_open(path);
    if (!file)
        return false;
    file->w(encoded.data(), encoded.size());
    FS.w_close(file);
    return true;
}
} // namespace

// Diagnostic (r__cloud_map_dump): the map as a PNG next to the screenshots, so a "no clouds
// overhead" report can be checked against what the field actually holds around the camera.
void CRenderTarget::dump_cloud_map()
{
    if (!rt_cloud_map || !rt_cloud_map->pSurface)
        return;
    img::Image image;
    if (!read_back(rt_cloud_map->pSurface, image))
    {
        Log("! cloud map dump: capture failed");
        return;
    }
    string_path path;
    FS.update_path(path, "$screenshots$", "cloud_map.png");
    // the file writer makes no folder: a fresh app data has no screenshots folder yet
    VerifyPath(path);
    const bool saved = save_png(image.view(), path);
    Msg("* cloud map dump -> %s (%s) centre=(%.0f, %.0f) extent=%.0f", path, saved ? "ok" : "FAILED",
        g_da_cloud_map_center_x, g_da_cloud_map_center_z, g_da_cloud_map_extent);

    // The march buffer too (half-res RGBA16F -> 8-bit, alpha dropped: the colour is what shows).
    if (rt_clouds[0] && rt_clouds[0]->pSurface)
    {
        img::Image march, converted;
        if (read_back(rt_clouds[0]->pSurface, march) &&
            img::convert_image(march.view(), img::Format::B8G8R8X8_Unorm, converted))
        {
            static u32 dump_index = 0; string64 dump_name; xr_sprintf(dump_name, "cloud_march_%u.png", dump_index++); FS.update_path(path, "$screenshots$", dump_name);
            const bool saved2 = save_png(converted.view(), path);
            Msg("* cloud march dump -> %s (%s)", path, saved2 ? "ok" : "FAILED");
            // The transmittance too, as grey: white = clear sky, black = opaque cloud.
            img::Image tgrey, tconv;
            const img::Result transformed = img::transform_scanlines(march.view(),
                [](float* out, const float* in, uint32_t w, uint32_t) {
                    for (uint32_t x = 0; x < w; ++x)
                    {
                        const float transmittance = in[x * 4 + 3];
                        out[x * 4 + 0] = out[x * 4 + 1] = out[x * 4 + 2] = transmittance;
                        out[x * 4 + 3] = 1.f;
                    }
                }, tgrey);
            if (transformed && img::convert_image(tgrey.view(), img::Format::B8G8R8X8_Unorm, tconv))
            {
                xr_sprintf(dump_name, "cloud_march_t_%u.png", dump_index - 1);
                FS.update_path(path, "$screenshots$", dump_name);
                save_png(tconv.view(), path);
            }
        }
    }
}

void da_dump_cloud_map()
{
    if (RImplementation.Target)
        RImplementation.Target->dump_cloud_map();
}
} // namespace xray::render::RENDER_NAMESPACE
