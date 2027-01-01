#include "stdafx.h"
#include "xrEngine/EngineAPI.h"
#pragma hdrstop

#include "Layers/Vulkan/Core/gvk_memory.h"
#include "da_texload.h"
#include "Layers/Vulkan/Image/gvk_image.h"
#include "xrAssets/Lane.h"

namespace xray::render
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

namespace
{
// configs\engine\surface_textures.ltx.
struct MissingTextures
{
    shared_str any, bump, bump_height;

    void Read(const Tuning::Section& in)
    {
        in(any, "any");
        in(bump, "bump");
        in(bump_height, "bump_height");
    }
};
const Tuning::Table<MissingTextures> g_missing_textures{"engine_surface_textures_missing"};

struct TextureDetail
{
    u32 kept_side; // the larger side texture_lod leaves: under it the world's surfaces lose what tells them apart

    void Read(const Tuning::Section& in) { in(kept_side, "kept_side", 1); }
};
const Tuning::Table<TextureDetail> g_texture_detail{"engine_surface_textures_detail"};
} // namespace

int get_texture_load_lod(LPCSTR fn)
{
    const int lod = psTextureLOD < 2 ? 0 : psTextureLOD < 4 ? 1 : 2;
    // The textures of the list lose each mip one step of the setting before the others.
    if (psTextureLOD == 1 || psTextureLOD == 3)
    {
        for (const auto& line : pSettings->r_section("reduce_lod_texture_list").Data)
        {
            if (strstr(fn, line.first.c_str()))
                return lod + 1;
        }
    }
    return lod;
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

// What the numbers of a packed colour's channel stand for, 0..255.
template <u32 Bits>
constexpr auto channel_levels = [] {
    constexpr u32 most = (1u << Bits) - 1;
    std::array<u8, most + 1> levels{};
    for (u32 i = 0; i <= most; ++i)
        levels[i] = u8(i * 255u / most);
    return levels;
}();

// A file without mips that a pass has not bound yet (DaTextureTail::placeholder): one texel - one block of a block
// format - of its colour averaged over a sample of its top, with no alpha, so a sprite or a cut-out draws nothing
// until its file comes. Null for a format whose channels this does not average: the file then loads whole.
gvk::Resource* mipless_placeholder(const u8* file, const img::DdsImage& dds)
{
    if (!dds.in_place || dds.subresources.empty())
        return nullptr;
    const img::Subresource& top = dds.subresources.front();
    const u8* const pixels = file + top.offset;
    const bool compressed = img::is_compressed(dds.info.format);
    // A grid of at most 128 x 128 samples (blocks of a block format, texels otherwise).
    const u32 cols = compressed ? (top.width + 3) / 4 : top.width;
    const u32 rows = compressed ? (top.height + 3) / 4 : top.height;
    const u32 sx = std::max(1u, cols / 128), sy = std::max(1u, rows / 128);
    const auto each = [&](u32 size, const auto& visit) {
        for (u32 y = 0; y < rows; y += sy)
            for (u32 x = 0; x < cols; x += sx)
                visit(pixels + size_t(y) * top.row_pitch + size_t(x) * size);
    };
    u8 data[16]{};
    u32 bytes = 0;
    // The colour block of BC1-BC3: the endpoints' mean; `punch`, a BC1 block that cuts texels out.
    const auto colour = [&](u32 size, u32 at, bool bc1, u8* out) {
        u64 sum[3]{};
        u64 n = 0;
        bool punch = false;
        each(size, [&](const u8* b) {
            const u16 c[2] = {u16(b[at] | b[at + 1] << 8), u16(b[at + 2] | b[at + 3] << 8)};
            for (const u16 v : c)
            {
                sum[0] += channel_levels<5>[v >> 11];
                sum[1] += channel_levels<6>[(v >> 5) & 63u];
                sum[2] += channel_levels<5>[v & 31u];
            }
            n += 2;
            if (bc1 && c[0] <= c[1])
            {
                // An index of 3 has both of its bits.
                u32 indices;
                memcpy(&indices, b + at + 4, sizeof(indices));
                punch |= (indices & (indices >> 1) & 0x55555555u) != 0;
            }
        });
        if (bc1 && punch)
        {
            // Both endpoints black and every index 3: transparent.
            out[at + 4] = out[at + 5] = out[at + 6] = out[at + 7] = 0xFF;
            return;
        }
        const u32 r = u32((sum[0] / n * 31 + 127) / 255), g = u32((sum[1] / n * 63 + 127) / 255), b = u32((sum[2] / n * 31 + 127) / 255);
        const u16 v = u16(r << 11 | g << 5 | b);
        out[at] = out[at + 2] = u8(v);
        out[at + 1] = out[at + 3] = u8(v >> 8);
    };
    // A BC4 block's two endpoints' mean (an unsigned channel).
    const auto channel = [&](u32 size, u32 at, u8* out) {
        u64 sum = 0, n = 0;
        each(size, [&](const u8* b) {
            sum += b[at] + b[at + 1];
            n += 2;
        });
        out[at] = out[at + 1] = u8(sum / n);
    };
    // Each byte of an 8-bit texel of `size` bytes on its own; `alpha`, the byte that is alpha.
    const auto lanes = [&](u32 size, int alpha) {
        u64 sum[4]{};
        u64 n = 0;
        each(size, [&](const u8* t) {
            for (u32 i = 0; i < size; ++i)
                sum[i] += t[i];
            ++n;
        });
        for (u32 i = 0; i < size; ++i)
            data[i] = int(i) == alpha ? 0 : u8(sum[i] / n);
        bytes = size;
    };
    using F = img::Format;
    switch (dds.info.format)
    {
    case F::BC1_Typeless:
    case F::BC1_Unorm:
    case F::BC1_Unorm_Srgb: colour(8, 0, true, data); bytes = 8; break;
    // BC2's explicit alpha and BC3's alpha endpoints stay 0.
    case F::BC2_Typeless:
    case F::BC2_Unorm:
    case F::BC2_Unorm_Srgb:
    case F::BC3_Typeless:
    case F::BC3_Unorm:
    case F::BC3_Unorm_Srgb: colour(16, 8, false, data); bytes = 16; break;
    case F::BC4_Typeless:
    case F::BC4_Unorm: channel(8, 0, data); bytes = 8; break;
    case F::BC5_Typeless:
    case F::BC5_Unorm: channel(16, 0, data); channel(16, 8, data); bytes = 16; break;
    case F::R8G8B8A8_Typeless:
    case F::R8G8B8A8_Unorm:
    case F::R8G8B8A8_Unorm_Srgb:
    case F::B8G8R8A8_Typeless:
    case F::B8G8R8A8_Unorm:
    case F::B8G8R8A8_Unorm_Srgb: lanes(4, 3); break;
    case F::B8G8R8X8_Typeless:
    case F::B8G8R8X8_Unorm:
    case F::B8G8R8X8_Unorm_Srgb: lanes(4, -1); break;
    case F::R8G8_Typeless:
    case F::R8G8_Unorm: lanes(2, -1); break;
    case F::R8_Typeless:
    case F::R8_Unorm: lanes(1, -1); break;
    case F::A8_Unorm: lanes(1, 0); break;
    default: return nullptr;
    }
    gvk::Texture2DDesc desc{};
    desc.Width = desc.Height = compressed ? 4 : 1;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = to_gvk_format(dds.info.format);
    desc.SampleDesc.Count = 1;
    desc.Usage = gvk::USAGE_IMMUTABLE;
    desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
    const gvk::SubresourceData init{data, bytes, bytes};
    gvk::Texture2D* texture = nullptr;
    return gvk::Succeeded(HW.pDevice->CreateTexture2D(&desc, &init, &texture)) ? texture : nullptr;
}

// Creates the resource of a described file; `pixels` is the mapped file when the description is in place, the
// decoded buffer otherwise. The subresources are listed by array layer, then by mip: the order of the device.
gvk::Result create_texture_from_dds(const u8* pixels, const img::DdsImage& dds, u32 miscFlags, gvk::Resource** result)
{
    const img::DdsInfo& info = dds.info;
    xr_vector<gvk::SubresourceData> subresources;
    subresources.reserve(dds.subresources.size());
    for (const img::Subresource& subresource : dds.subresources)
    {
        if (subresource.slice_pitch > std::numeric_limits<u32>::max())
            return gvk::Result::Failed;
        gvk::SubresourceData& data = subresources.emplace_back();
        data.pSysMem = pixels + subresource.offset;
        data.SysMemPitch = subresource.row_pitch;
        data.SysMemSlicePitch = static_cast<u32>(subresource.slice_pitch);
    }

    u32 outputWidth = dds.kept_width;
    u32 outputHeight = dds.kept_height;
    // A block-compressed top level has to be whole blocks: a 1x1 or a 930x400 one is refused. The file stores whole
    // blocks already, so it grows to them.
    if (img::is_compressed(info.format))
    {
        outputWidth = (outputWidth + 3u) & ~3u;
        outputHeight = (outputHeight + 3u) & ~3u;
    }
    const gvk::Format format = to_gvk_format(info.format);
    gvk::Result createResult = gvk::Result::Failed;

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
        return gvk::Result::Failed;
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
                R_ASSERT1_CURE(FS.exist(fn, "$game_textures$", g_missing_textures->bump_height.c_str(), ".dds"), return false);
            else
                R_ASSERT1_CURE(FS.exist(fn, "$game_textures$", g_missing_textures->bump.c_str(), ".dds"), return false);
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
    return FS.exist(fn, "$game_textures$", g_missing_textures->any.c_str(), ".dds");
}

// A streamed texture's tail (da_texture_stream.cpp): the chain from the first mip whose larger side fits tail.top, when
// that leaves mips out, the top is whole blocks and the texture is one plain 2D image. `dds` describes the whole
// chain on entry and the kept one on return.
// The first mip of a chain whose larger side is at most the tail's top; 0 when the chain has no such level (a cube, a
// volume, an array, a single level) or when a block-compressed one would start off whole blocks.
static u32 tail_mip(const img::DdsImage& dds, u32 top)
{
    const img::DdsInfo& info = dds.info;
    if (info.dimension != img::Dimension::Tex2D || info.cube || info.array_size != 1 || dds.kept_mips < 2)
        return 0;
    u32 mip = dds.first_mip;
    const auto side = [&](u32 m, u32 v) { return std::max(v >> m, 1u); };
    while (mip + 1 < info.mip_count && std::max(side(mip, info.width), side(mip, info.height)) > top)
        ++mip;
    const bool blocks = !img::is_compressed(info.format) ||
        !((side(mip, info.width) | side(mip, info.height)) & 3u) || mip + 1 == info.mip_count;
    return mip != dds.first_mip && blocks ? mip : 0;
}

// What of the file such a load copies, by its header alone.
static Platform::Bytes chain_bytes(Platform::Bytes file, u32 skipped, u32 top)
{
    img::DdsReadOptions options;
    options.skip_mips = skipped;
    options.kept_side = g_texture_detail->kept_side;
    img::DdsImage dds;
    if (!img::describe_texture(file.data(), file.size(), options, dds))
        return {};
    const u32 first = top ? tail_mip(dds, top) : 0;
    u64 begin = file.size(), end = 0;
    for (const img::Subresource& level : dds.subresources)
    {
        if (level.mip < first)
            continue;
        begin = std::min<u64>(begin, level.file_offset);
        end = std::max<u64>(end, level.file_offset + level.file_slice_pitch * level.depth);
    }
    end = std::min<u64>(end, file.size());
    return begin < end ? file.subspan(size_t(begin), size_t(end - begin)) : Platform::Bytes{};
}

void texture_read_ahead(Assets::Ticket work, const shared_str& name, u32 top)
{
    Assets::lane().read_ahead(work, [name, top](ReadAhead::Batch& batch) {
        // The header of either container, with the list of a KTX2 file's levels.
        constexpr size_t HEADER = 4096;
        string_path fn;
        if (!texture_resolve_name(name.c_str(), fn, true))
            return;
        xr_strlwr(fn);
        const u32 skipped = u32(std::max(get_texture_load_lod(fn), 0));
        batch.file(fn, HEADER, [skipped, top](ReadAhead::Batch& more, Platform::Bytes file) {
            more.part(chain_bytes(file, skipped, top));
        });
    });
}

static void describe_tail(const u8* data, size_t size, const img::DdsReadOptions& options, img::DdsImage& dds, DaTextureTail& tail)
{
    const u32 mip = tail_mip(dds, tail.top);
    if (!mip)
        return;
    img::DdsReadOptions kept = options;
    kept.skip_mips = mip;
    kept.kept_side = 0;
    img::DdsImage tailImage;
    if (!img::describe_texture(data, size, kept, tailImage) || tailImage.first_mip != mip)
        return;
    tail.width = dds.kept_width;
    tail.height = dds.kept_height;
    tail.tail = true;
    dds = std::move(tailImage);
}

gvk::Resource* CRender::texture_load(LPCSTR fRName, u32& ret_msize, DaTextureTail* tail)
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

    xr_strlwr(fn);
    const int img_loaded_lod = get_texture_load_lod(fn);
    const u8* const ddsData = static_cast<const u8*>(S->pointer());
    img::DdsReadOptions options;
    options.skip_mips = static_cast<u32>(std::max(img_loaded_lod, 0));
    options.kept_side = g_texture_detail->kept_side;
    options.srgb_as_linear = true;
    img::DdsImage dds;

    // A file without mips a pass has not bound yet: its placeholder.
    if (tail && tail->top && tail->placeholder)
    {
        img::DdsImage whole;
        if (img::describe_texture(ddsData, img_size, options, whole) && whole.info.dimension == img::Dimension::Tex2D &&
            !whole.info.cube && whole.info.array_size == 1 && whole.kept_mips < 2 &&
            std::max(whole.kept_width, whole.kept_height) > tail->top)
        {
            if (gvk::Resource* placeholder = mipless_placeholder(ddsData, whole))
            {
                tail->tail = true;
                tail->whole_only = true;
                tail->width = whole.kept_width;
                tail->height = whole.kept_height;
                ret_msize = 16;
                FS.r_close(S);
                pTexture2D = placeholder;
                return pTexture2D;
            }
        }
    }

    // The direct path: a block-compressed file of a standard header (or a KTX2 file) is uploaded from the mapped
    // file; a volume skips mips here too, and the header's misc flags are not passed on. A chain whose top is not
    // whole blocks goes the general way.
    const u64 fastStart = da_texload_ticks();
    options.skip_volumes = true;
    const bool described = (img::is_ktx2(ddsData, img_size) || has_standard_header(ddsData, img_size)) &&
        img::describe_texture(ddsData, img_size, options, dds) && img::is_compressed(dds.info.format);
    if (described && tail && tail->top)
        describe_tail(ddsData, img_size, options, dds, *tail);
    const bool fastLoaded = described && (!((dds.kept_width | dds.kept_height) & 3u) || dds.kept_mips == 1) &&
        gvk::Succeeded(create_texture_from_dds(ddsData, dds, 0, &pTexture2D));
    probe.sample.create_ms = da_texload_ms_since(fastStart);
    if (fastLoaded)
    {
        ret_msize = calc_texture_size(int(dds.first_mip), dds.kept_mips, img_size);
        FS.r_close(S);
        return pTexture2D;
    }

    // The general path: any format the reader takes; a legacy format that needs a conversion is decoded once, into
    // the buffer the upload reads. A cube map and a volume keep every mip; a plane streams as the direct path's do.
    if (tail)
        tail->tail = false;
    options.skip_volumes = false;
    if (tail && tail->top)
    {
        img::DdsImage whole;
        if (img::describe_texture(ddsData, img_size, options, whole))
            if (const u32 mip = tail_mip(whole, tail->top))
            {
                options.skip_mips = mip;
                options.kept_side = 0;
                tail->width = whole.kept_width;
                tail->height = whole.kept_height;
                tail->tail = true;
            }
    }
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
        const gvk::Result created =
            create_texture_from_dds(dds.in_place ? ddsData : decoded.data(), dds, dds.info.misc_flags, &pTexture2D);
        probe.sample.create_ms += da_texload_ms_since(createStart);

        if (gvk::Succeeded(created))
        {
            // OK
            ret_msize = calc_texture_size(int(dds.first_mip), dds.kept_mips, img_size);
            break;
        }
        // A chain the texture stream moves out of a block it empties takes only the room the other blocks have left:
        // a refusal is no fault of the file.
        if (gvk::StreamedAllocationsMode() == 2)
            break;

        if (i == 1)
            options.no_16bpp = true; // System isn't WDDM 1.2 compliant
        else if (i == 2)
            options.force_rgb = true; // Not even WDDM 1.1 compliant
        else
            Msg("! Could not load texture [%s] after %d attempts", fn, i);
    }

    FS.r_close(S);
    return pTexture2D;
}
} // namespace xray::render
