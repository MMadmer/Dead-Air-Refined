#include "stdafx.h"
#pragma hdrstop

#include "Layers/Vulkan/Deferred/da_texload.h"
#include "Layers/Vulkan/Image/gvk_image.h"

namespace xray::render::RENDER_NAMESPACE
{
void fix_texture_name(pstr fn)
{
    pstr _ext = strext(fn);
    if (_ext && (!xr_stricmp(_ext, ".tga") || !xr_stricmp(_ext, ".dds") || !xr_stricmp(_ext, ".ktx2") ||
        !xr_stricmp(_ext, ".bmp") || !xr_stricmp(_ext, ".ogm")))
    {
        *_ext = 0;
    }
}

int get_texture_load_lod(LPCSTR fn)
{
    CInifile::Sect& sect = pSettings->r_section("reduce_lod_texture_list");
    auto it_ = sect.Data.cbegin();
    auto it_e_ = sect.Data.cend();

    ENGINE_API bool is_enough_address_space_available();
    static bool enough_address_space_available = is_enough_address_space_available();

    auto it = it_;
    auto it_e = it_e_;

    for (; it != it_e; ++it)
    {
        if (strstr(fn, it->first.c_str()))
        {
            if (psTextureLOD < 1)
            {
                if (enough_address_space_available)
                    return 0;
                else
                    return 1;
            }
            else if (psTextureLOD < 3)
                return 1;
            else
                return 2;
        }
    }

    if (psTextureLOD < 2)
    {
        //if (enough_address_space_available)
        return 0;
        //else
        //    return 1;
    }
    else if (psTextureLOD < 4)
        return 1;
    else
        return 2;
}

u32 calc_texture_size(int lod, u32 mip_cnt, size_t orig_size)
{
    if (1 == mip_cnt)
        return u32(orig_size);

    int _lod = lod;
    float res = float(orig_size);

    while (_lod > 0)
    {
        --_lod;
        res -= res / 1.333f;
    }
    return iFloor(res);
}

namespace
{
namespace img = gvk::image;

constexpr u32 ddsHeaderSize = 124;
constexpr u32 ddsPixelFormatSize = 32;

// The image library's formats are the numbers of gvk::Format.
inline gvk::Format to_gvk_format(img::Format format) { return static_cast<gvk::Format>(static_cast<u32>(format)); }

// The header of the direct path: the standard sizes. A header that needs the permissive reading goes the general way.
bool has_standard_header(const u8* data, size_t size)
{
    if (size < 128)
        return false;
    u32 headerSize = 0;
    u32 pixelFormatSize = 0;
    memcpy(&headerSize, data + 4, sizeof(headerSize));
    memcpy(&pixelFormatSize, data + 76, sizeof(pixelFormatSize));
    return headerSize == ddsHeaderSize && pixelFormatSize == ddsPixelFormatSize;
}

// Creates the resource of a described file; `pixels` is the mapped file when the description is in place, the
// decoded buffer otherwise. The subresources are listed by array layer, then by mip: the order of the device.
HRESULT create_texture_from_dds(const u8* pixels, const img::DdsImage& dds, UINT miscFlags, gvk::Resource** result)
{
    const img::DdsInfo& info = dds.info;
    xr_vector<gvk::SubresourceData> subresources;
    subresources.reserve(dds.subresources.size());
    for (const img::Subresource& subresource : dds.subresources)
    {
        if (subresource.slice_pitch > std::numeric_limits<UINT>::max())
            return E_FAIL;
        gvk::SubresourceData& data = subresources.emplace_back();
        data.pSysMem = pixels + subresource.offset;
        data.SysMemPitch = subresource.row_pitch;
        data.SysMemSlicePitch = static_cast<UINT>(subresource.slice_pitch);
    }

    UINT outputWidth = dds.kept_width;
    UINT outputHeight = dds.kept_height;
    // A block-compressed top level has to be whole blocks: Direct3D 12 refuses a 1x1 or a 930x400 one outright (an
    // error line per texture), Direct3D 11 on some drivers. The file stores whole blocks already, so it grows to them.
    if (img::is_compressed(info.format))
    {
        outputWidth = (outputWidth + 3u) & ~3u;
        outputHeight = (outputHeight + 3u) & ~3u;
    }
    const gvk::Format format = to_gvk_format(info.format);
    HRESULT createResult = E_FAIL;

    switch (info.dimension)
    {
    case img::Dimension::Tex1D:
    {
        gvk::Texture1DDesc description{};
        description.Width = outputWidth;
        description.MipLevels = dds.kept_mips;
        description.ArraySize = info.array_size;
        description.Format = format;
        description.Usage = gvk::USAGE_IMMUTABLE;
        description.BindFlags = gvk::BIND_SHADER_RESOURCE;
        description.MiscFlags = miscFlags;
        gvk::Texture1D* texture = nullptr;
        createResult = HW.pDevice->CreateTexture1D(&description, subresources.data(), &texture);
        *result = texture;
        break;
    }
    case img::Dimension::Tex2D:
    {
        gvk::Texture2DDesc description{};
        description.Width = outputWidth;
        description.Height = outputHeight;
        description.MipLevels = dds.kept_mips;
        description.ArraySize = info.array_size;
        description.Format = format;
        description.SampleDesc.Count = 1;
        description.Usage = gvk::USAGE_IMMUTABLE;
        description.BindFlags = gvk::BIND_SHADER_RESOURCE;
        description.MiscFlags = miscFlags | (info.cube ? gvk::RESOURCE_MISC_TEXTURECUBE : 0);
        gvk::Texture2D* texture = nullptr;
        createResult = HW.pDevice->CreateTexture2D(&description, subresources.data(), &texture);
        *result = texture;
        break;
    }
    case img::Dimension::Tex3D:
    {
        gvk::Texture3DDesc description{};
        description.Width = outputWidth;
        description.Height = outputHeight;
        description.Depth = dds.kept_depth;
        description.MipLevels = dds.kept_mips;
        description.Format = format;
        description.Usage = gvk::USAGE_IMMUTABLE;
        description.BindFlags = gvk::BIND_SHADER_RESOURCE;
        description.MiscFlags = miscFlags;
        gvk::Texture3D* texture = nullptr;
        createResult = HW.pDevice->CreateTexture3D(&description, subresources.data(), &texture);
        *result = texture;
        break;
    }
    default:
        return E_FAIL;
    }
    return createResult;
}

// Notes one texture_load in the [texload] numbers when it returns, whatever the path took.
class TexloadProbe
{
public:
    explicit TexloadProbe(gvk::Resource* const& result) : m_result(result), m_start(da_texload_ticks()) {}
    TexloadProbe(const TexloadProbe&) = delete;
    TexloadProbe& operator=(const TexloadProbe&) = delete;

    ~TexloadProbe()
    {
        sample.total_ms = da_texload_ms_since(m_start);
        sample.error = !m_result;
        da_texload_note(sample);
    }

    DaTexloadSample sample;

private:
    gvk::Resource* const& m_result;
    const u64 m_start;
};
}

FileStatus texture_file(string_path& fn, pcstr folder, pcstr name)
{
    return FS.exist_newest(fn, folder, name, { ".dds", ".ktx2" });
}

bool texture_resolve_name(pcstr fRName, string_path& fn, bool quiet)
{
    string_path fname;
    xr_strcpy(fname, fRName);
    fix_texture_name(fname);

    // A level piece's own texture is a file of the piece's folder, under a name nothing else has (r2_loader.cpp).
    if (RImplementation.PieceTexturePath(fname, fn))
        return true;

    // The season's own copy goes first, from the folder latched for the texture's category, bump maps
    // included (r__season, da_season.h).
    if (texture_season_overlay(fname, texture_season(), fn))
        return true;

    const bool isBump = strstr(fname, "_bump");
    if (isBump)
    {
        string_path gameTexturePath;
        if (!texture_file(gameTexturePath, "$game_textures$", fname))
        {
            if (quiet)
                return false;
            Msg("* Fallback to default bump map: %s", fname);
            if (strstr(fname, "_bump#"))
                R_ASSERT1_CURE(FS.exist(fn, "$game_textures$", "ed\\ed_dummy_bump#", ".dds"), return false);
            else
                R_ASSERT1_CURE(FS.exist(fn, "$game_textures$", "ed\\ed_dummy_bump", ".dds"), return false);
        }
        else
        {
            if (!texture_file(fn, "$level$", fname) && !texture_file(fn, "$game_saves$", fname))
            {
                xr_strcpy(fn, gameTexturePath);
            }
        }
        return true;
    }

    for (cpcstr folder : { "$level$", "$game_saves$", "$game_textures$" })
    {
        if (texture_file(fn, folder, fname))
            return true;
    }
    if (quiet)
        return false;
    Msg("! Can't find texture '%s'", fname);
    return FS.exist(fn, "$game_textures$", "ed\\ed_not_existing_texture", ".dds");
}

gvk::Resource* CRender::texture_load(LPCSTR fRName, u32& ret_msize)
{
    ret_msize = 0;
    R_ASSERT1_CURE(fRName && fRName[0], { return nullptr; });

    gvk::Resource* pTexture2D{};
    TexloadProbe probe(pTexture2D);
    string_path fn;
    if (!texture_resolve_name(fRName, fn))
        return nullptr;

    // Load and get header. Reading covers the archive open and an LZO inflate; a raw entry is paged in
    // while the resource is created.
    const u64 readStart = da_texload_ticks();
    IReader* S = RImplementation.PieceTextureRead(fn);
    if (!S)
        S = FS.r_open(fn);
    probe.sample.read_ms = da_texload_ms_since(readStart);
    R_ASSERT3_CURE(S, "Can't open texture", fn, { return nullptr; });

    size_t img_size = S->length();
    probe.sample.bytes = img_size;
#ifdef DEBUG
    Msg("* Loaded: %s[%zu]", fn, img_size);
#endif // DEBUG

    xr_strlwr(fn);
    const int img_loaded_lod = get_texture_load_lod(fn);
    const u8* const ddsData = static_cast<const u8*>(S->pointer());
    img::DdsReadOptions options;
    options.skip_mips = static_cast<u32>(std::max(img_loaded_lod, 0));
    options.srgb_as_linear = true;
    img::DdsImage dds;

    // The direct path: a block-compressed file of a standard header (or a KTX2 file) is uploaded from the mapped
    // file; a volume skips mips here too, and the header's misc flags are not passed on. A chain whose top is not
    // whole blocks goes the general way.
    const u64 fastStart = da_texload_ticks();
    options.skip_volumes = true;
    const bool fastLoaded = (img::is_ktx2(ddsData, img_size) || has_standard_header(ddsData, img_size)) &&
        img::describe_texture(ddsData, img_size, options, dds) && img::is_compressed(dds.info.format) &&
        (!((dds.kept_width | dds.kept_height) & 3u) || dds.kept_mips == 1) &&
        SUCCEEDED(create_texture_from_dds(ddsData, dds, 0, &pTexture2D));
    probe.sample.create_ms = da_texload_ms_since(fastStart);
    if (fastLoaded)
    {
        ret_msize = calc_texture_size(img_loaded_lod, dds.kept_mips, img_size);
        FS.r_close(S);
        return pTexture2D;
    }

    // The general path: any format the reader takes; a legacy format that needs a conversion is decoded once, into
    // the buffer the upload reads. A cube map and a volume keep every mip.
    options.skip_volumes = false;
    xr_vector<u8> decoded;
    for (int i = 1; i <= 3; ++i) // 3 attempts
    {
        img::Result loaded = img::describe_texture(ddsData, img_size, options, dds);
        if (loaded && !dds.in_place)
        {
            decoded.resize(dds.decoded_size);
            loaded = img::decode_dds(ddsData, img_size, dds, decoded.data(), decoded.size());
        }

        if (!loaded)
        {
            Msg("! Texture load failed: %s, size=%zu, file=%s", loaded.reason, img_size, fn);
            if (IWriter* dump = FS.w_open("$logs$", img::is_ktx2(ddsData, img_size) ? "failed_texture.ktx2" : "failed_texture.dds"))
            {
                dump->w(S->begin(), S->length());
                FS.w_close(dump);
            }
        }

        R_ASSERT3_CURE(loaded.ok(), "Failed to load texture from memory", fn,
        {
            FS.r_close(S);
            return nullptr;
        });

        const u64 createStart = da_texload_ticks();
        const HRESULT hresult =
            create_texture_from_dds(dds.in_place ? ddsData : decoded.data(), dds, dds.info.misc_flags, &pTexture2D);
        probe.sample.create_ms += da_texload_ms_since(createStart);

        if (SUCCEEDED(hresult))
        {
            // OK
            ret_msize = calc_texture_size(img_loaded_lod, dds.kept_mips, img_size);
            break;
        }

        if (i == 1)
            options.no_16bpp = true; // System isn't WDDM 1.2 compliant
        else if (i == 2)
            options.force_rgb = true; // Not even WDDM 1.1 compliant
        else if (i == 3)
            Msg("! Could not load texture [%s] after %d attempts", fn, i);
        else
        {
            NODEFAULT;
        }
    }

    FS.r_close(S);
    return pTexture2D;
}
} // namespace xray::render::RENDER_NAMESPACE
