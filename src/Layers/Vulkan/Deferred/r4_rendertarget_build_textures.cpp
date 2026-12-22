#include "stdafx.h"

#include "Layers/Vulkan/Image/gvk_image.h"
#include "smaa_luts.h"
#include "gtao_noise.h"

namespace xray::render::RENDER_NAMESPACE
{
// The image library's formats are the numbers of gvk::Format.
static gvk::image::Format to_image_format(gvk::Format format)
{
    return static_cast<gvk::image::Format>(static_cast<u32>(format));
}

static void generate_jitter(u32* dest, u32 elem_count)
{
    const int cmax = 8;
    svector<Ivector2, cmax> samples;
    while (samples.size() < elem_count * 2)
    {
        Ivector2 test;
        test.set(::Random.randI(0, 256), ::Random.randI(0, 256));
        BOOL valid = TRUE;
        for (u32 t = 0; t < samples.size(); t++)
        {
            int dist = _abs(test.x - samples[t].x) + _abs(test.y - samples[t].y);
            if (dist < 32)
            {
                valid = FALSE;
                break;
            }
        }
        if (valid)
            samples.push_back(test);
    }
    for (u32 it = 0; it < elem_count; it++, dest++)
        *dest = color_rgba(samples[2 * it].x, samples[2 * it].y, samples[2 * it + 1].y, samples[2 * it + 1].x);
}

void CRenderTarget::build_textures()
{
    // Texture for async sreenshots
    {
        gvk::Texture2DDesc desc;
        desc.Width = Device.dwWidth;
        desc.Height = Device.dwHeight;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        desc.Format = gvk::FORMAT_R8G8B8A8_SNORM;
        desc.Usage = gvk::USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = gvk::CPU_ACCESS_READ;
        desc.MiscFlags = 0;

        R_CHK(HW.pDevice->CreateTexture2D(&desc, nullptr, &t_ss_async));
    }
    // Build material(s)
    {
        // Surface
        // Create immutable texture.
        // So we need to init data _before_ the creation.
        // Use gvk::FORMAT_R8G8_UNORM

        u16 tempData[TEX_material_LdotN * TEX_material_LdotH * TEX_material_Count];

        gvk::Texture3DDesc desc;
        desc.Width = TEX_material_LdotN;
        desc.Height = TEX_material_LdotH;
        desc.Depth = TEX_material_Count;
        desc.MipLevels = 1;
        desc.Format = gvk::FORMAT_R8G8_UNORM;
        desc.Usage = gvk::USAGE_IMMUTABLE;
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
        desc.CPUAccessFlags = 0;
        desc.MiscFlags = 0;

        gvk::SubresourceData subData;

        subData.pSysMem = tempData;
        subData.SysMemPitch = desc.Width * 2;
        subData.SysMemSlicePitch = desc.Height * subData.SysMemPitch;

        // Fill it (addr: x=dot(L,N),y=dot(L,H))
        for (u32 slice = 0; slice < TEX_material_Count; slice++)
        {
            for (u32 y = 0; y < TEX_material_LdotH; y++)
            {
                for (u32 x = 0; x < TEX_material_LdotN; x++)
                {
                    u16* p = (u16*)((u8*)(subData.pSysMem) + slice * subData.SysMemSlicePitch +
                        y * subData.SysMemPitch + x * 2);
                    float ld = float(x) / float(TEX_material_LdotN - 1);
                    float ls = float(y) / float(TEX_material_LdotH - 1) + EPS_S;
                    ls *= powf(ld, 1 / 32.f);
                    float fd, fs;

                    switch (slice)
                    {
                    case 0:
                    { // looks like OrenNayar
                        fd = powf(ld, 0.75f); // 0.75
                        fs = powf(ls, 16.f) * .5f;
                    }
                    break;
                    case 1:
                    { // looks like Blinn
                        fd = powf(ld, 0.90f); // 0.90
                        fs = powf(ls, 24.f);
                    }
                    break;
                    case 2:
                    { // looks like Phong
                        fd = ld; // 1.0
                        fs = powf(ls * 1.01f, 128.f);
                    }
                    break;
                    case 3:
                    { // looks like Metal
                        float s0 = _abs(1 - _abs(0.05f * _sin(33.f * ld) + ld - ls));
                        float s1 = _abs(1 - _abs(0.05f * _cos(33.f * ld * ls) + ld - ls));
                        float s2 = _abs(1 - _abs(ld - ls));
                        fd = ld; // 1.0
                        fs = powf(_max(_max(s0, s1), s2), 24.f);
                        fs *= powf(ld, 1 / 7.f);
                    }
                    break;
                    default: fd = fs = 0;
                    }
                    s32 _d = clampr(iFloor(fd * 255.5f), 0, 255);
                    s32 _s = clampr(iFloor(fs * 255.5f), 0, 255);
                    if ((y == (TEX_material_LdotH - 1)) && (x == (TEX_material_LdotN - 1)))
                    {
                        _d = 255;
                        _s = 255;
                    }
                    *p = u16(_s * 256 + _d);
                }
            }
        }

        gvk::Texture3D* t_material_surf;
        R_CHK(HW.pDevice->CreateTexture3D(&desc, &subData, &t_material_surf));
        t_material = RImplementation.Resources->_CreateTexture(r2_material);
        t_material->surface_set(t_material_surf);
        _RELEASE(t_material_surf);
    }

    // Build noise table
    {
        // Surfaces
        // Use gvk::FORMAT_R8G8B8A8_SNORM

        static const int sampleSize = 4;
        u32 tempData[TEX_jitter_count][TEX_jitter * TEX_jitter];

        gvk::Texture2DDesc desc;
        desc.Width = TEX_jitter;
        desc.Height = TEX_jitter;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        desc.Format = gvk::FORMAT_R8G8B8A8_SNORM;
        // desc.Usage = gvk::USAGE_IMMUTABLE;
        desc.Usage = gvk::USAGE_DEFAULT;
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
        desc.CPUAccessFlags = 0;
        desc.MiscFlags = 0;

        gvk::SubresourceData subData[TEX_jitter_count];

        for (int it = 0; it < TEX_jitter_count - 1; it++)
        {
            subData[it].pSysMem = tempData[it];
            subData[it].SysMemPitch = desc.Width * sampleSize;
        }

        // Fill it,
        for (u32 y = 0; y < TEX_jitter; y++)
        {
            for (u32 x = 0; x < TEX_jitter; x++)
            {
                u32 data[TEX_jitter_count - 1];
                generate_jitter(data, TEX_jitter_count - 1);
                for (u32 it = 0; it < TEX_jitter_count - 1; it++)
                {
                    u32* p = (u32*)((u8*)(subData[it].pSysMem) + y * subData[it].SysMemPitch + x * 4);

                    *p = data[it];
                }
            }
        }

        gvk::Texture2D* t_noise_surf[TEX_jitter_count]{};

        for (int it = 0; it < TEX_jitter_count - 1; it++)
        {
            string_path name;
            xr_sprintf(name, "%s%d", r2_jitter, it);
            R_CHK(HW.pDevice->CreateTexture2D(&desc, &subData[it], &t_noise_surf[it]));
            t_noise[it] = RImplementation.Resources->_CreateTexture(name);
            t_noise[it]->surface_set(t_noise_surf[it]);
        }

        float tempDataHBAO[TEX_jitter * TEX_jitter * 4];

        // generate HBAO jitter texture (last)
        gvk::Texture2DDesc descHBAO;
        descHBAO.Width = TEX_jitter;
        descHBAO.Height = TEX_jitter;
        descHBAO.MipLevels = 1;
        descHBAO.ArraySize = 1;
        descHBAO.SampleDesc.Count = 1;
        descHBAO.SampleDesc.Quality = 0;
        descHBAO.Format = gvk::FORMAT_R32G32B32A32_FLOAT;
        // desc.Usage = gvk::USAGE_IMMUTABLE;
        descHBAO.Usage = gvk::USAGE_DEFAULT;
        descHBAO.BindFlags = gvk::BIND_SHADER_RESOURCE;
        descHBAO.CPUAccessFlags = 0;
        descHBAO.MiscFlags = 0;

        int it = TEX_jitter_count - 1;
        subData[it].pSysMem = tempDataHBAO;
        subData[it].SysMemPitch = descHBAO.Width * sampleSize * sizeof(float);

        // Fill it,
        for (u32 y = 0; y < TEX_jitter; y++)
        {
            for (u32 x = 0; x < TEX_jitter; x++)
            {
                float numDir = 1.0f;
                switch (ps_r_ssao)
                {
                case 1: numDir = 4.0f; break;
                case 2: numDir = 6.0f; break;
                case 3: numDir = 8.0f; break;
                case 4: numDir = 8.0f; break;
                }
                float angle = 2 * PI * ::Random.randF(0.0f, 1.0f) / numDir;
                float dist = ::Random.randF(0.0f, 1.0f);

                float* p =
                    (float*)((u8*)(subData[it].pSysMem) + y * subData[it].SysMemPitch + x * 4 * sizeof(float));
                *p = (float)(_cos(angle));
                *(p + 1) = (float)(_sin(angle));
                *(p + 2) = (float)(dist);
                *(p + 3) = 0;
            }
        }

        string_path name;
        xr_sprintf(name, "%s%d", r2_jitter, it);
        R_CHK(HW.pDevice->CreateTexture2D(&descHBAO, &subData[it], &t_noise_surf[it]));
        t_noise[it] = RImplementation.Resources->_CreateTexture(name);
        t_noise[it]->surface_set(t_noise_surf[it]);

        //	Create noise mipped
        {
            //	Autogen mipmaps
            gvk::Texture2D* t_noise_surf_mipped{};
            const gvk::image::ImageView img{ to_image_format(desc.Format), TEX_jitter, TEX_jitter,
                desc.Width * sampleSize, reinterpret_cast<const u8*>(tempData[0]) };

            //	Update texture. Generate mips.
            // The point filter of the image library gives the texture the old D3DX filter gave, bit for bit.
            std::vector<gvk::image::Image> mips;
            R_ASSERT(gvk::image::generate_mips_point(img, 0, mips));

            xr_vector<gvk::SubresourceData> levels;
            levels.push_back({ img.pixels, static_cast<UINT>(img.row_pitch), 0 });
            for (const gvk::image::Image& mip : mips)
                levels.push_back({ mip.pixels.data(), static_cast<UINT>(mip.row_pitch), 0 });

            gvk::Texture2DDesc descMipped = desc;
            descMipped.MipLevels = static_cast<UINT>(levels.size());
            R_CHK(HW.pDevice->CreateTexture2D(&descMipped, levels.data(), &t_noise_surf_mipped));

            t_noise_mipped = RImplementation.Resources->_CreateTexture(r2_jitter_mipped);
            t_noise_mipped->surface_set(t_noise_surf_mipped);
            _RELEASE(t_noise_surf_mipped);
        }
        // GTAO blue-noise tile: slice 0 of IX-Ray's blue_noise_3x3 volume, baked into
        // gtao_noise.h. R8G8: x = slice-angle jitter, y = step jitter. Built
        // unconditionally like the jitter set - one 32 KB texture.
        {
            gvk::Texture2DDesc descBlue{};
            descBlue.Width = GTAO_NOISE_SIZE;
            descBlue.Height = GTAO_NOISE_SIZE;
            descBlue.MipLevels = 1;
            descBlue.ArraySize = 1;
            descBlue.SampleDesc.Count = 1;
            descBlue.Format = gvk::FORMAT_R8G8_UNORM;
            descBlue.Usage = gvk::USAGE_DEFAULT;
            descBlue.BindFlags = gvk::BIND_SHADER_RESOURCE;

            gvk::SubresourceData blueData{};
            blueData.pSysMem = GTAO_NOISE_RG;
            blueData.SysMemPitch = GTAO_NOISE_SIZE * 2;

            gvk::Texture2D* t_blue_surf{};
            R_CHK(HW.pDevice->CreateTexture2D(&descBlue, &blueData, &t_blue_surf));
            t_blue_noise = RImplementation.Resources->_CreateTexture(r2_blue_noise);
            t_blue_noise->surface_set(t_blue_surf);
            _RELEASE(t_blue_surf);
        }

        for (size_t it2 = 0; it2 < TEX_jitter_count; ++it2)
        {
            _RELEASE(t_noise_surf[it2]);
        }
 }

    // SMAA lookup tables, baked into the binary (smaa_luts.h) - no gamedata dependency
    {
        gvk::Texture2DDesc desc;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        desc.Usage = gvk::USAGE_IMMUTABLE;
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
        desc.CPUAccessFlags = 0;
        desc.MiscFlags = 0;

        gvk::SubresourceData subData;
        subData.SysMemSlicePitch = 0;

        // Area LUT: 160x560, two bytes per texel (the shader reads .rg)
        desc.Width = SMAA_AREATEX_WIDTH;
        desc.Height = SMAA_AREATEX_HEIGHT;
        desc.Format = gvk::FORMAT_R8G8_UNORM;
        subData.pSysMem = smaa_area_tex;
        subData.SysMemPitch = desc.Width * 2;

        gvk::Texture2D* t_area_surf{};
        R_CHK(HW.pDevice->CreateTexture2D(&desc, &subData, &t_area_surf));
        t_smaa_area = RImplementation.Resources->_CreateTexture(r2_smaa_area);
        t_smaa_area->surface_set(t_area_surf);
        _RELEASE(t_area_surf);

        // Search LUT: 64x16, one byte per texel (the shader reads .r)
        desc.Width = SMAA_SEARCHTEX_WIDTH;
        desc.Height = SMAA_SEARCHTEX_HEIGHT;
        desc.Format = gvk::FORMAT_R8_UNORM;
        subData.pSysMem = smaa_search_tex;
        subData.SysMemPitch = desc.Width;

        gvk::Texture2D* t_search_surf{};
        R_CHK(HW.pDevice->CreateTexture2D(&desc, &subData, &t_search_surf));
        t_smaa_search = RImplementation.Resources->_CreateTexture(r2_smaa_search);
        t_smaa_search->surface_set(t_search_surf);
        _RELEASE(t_search_surf);
    }
}
} // namespace xray::render::RENDER_NAMESPACE
