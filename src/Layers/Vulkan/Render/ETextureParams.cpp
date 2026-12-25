#include "stdafx.h"
#pragma hdrstop

#include "ETextureParams.h"

namespace xray::render
{
namespace
{
size_t find_texture_chunk(IReader& reader, u32 id)
{
    constexpr size_t headerSize = sizeof(u32) * 2;
    const auto* bytes = static_cast<const u8*>(reader.begin());

    // Some shipped Dead Air THMs overlap the following chunk with an incorrect preceding size.
    for (size_t offset = 0; offset + headerSize <= reader.length(); ++offset)
    {
        u32 chunkId;
        u32 chunkSize;
        memcpy(&chunkId, bytes + offset, sizeof(chunkId));
        memcpy(&chunkSize, bytes + offset + sizeof(chunkId), sizeof(chunkSize));

        const size_t payloadOffset = offset + headerSize;
        if (chunkId == id && chunkSize <= reader.length() - payloadOffset)
        {
            reader.seek(payloadOffset);
            return chunkSize;
        }
    }
    return 0;
}
}

void STextureParams::Load(IReader& F)
{
    R_ASSERT(find_texture_chunk(F, THM_CHUNK_TEXTUREPARAM));
    F.r(&fmt, sizeof(ETFormat));
    flags.assign(F.r_u32());
    border_color = F.r_u32();
    fade_color = F.r_u32();
    fade_amount = F.r_u32();
    mip_filter = F.r_u32();
    width = F.r_u32();
    height = F.r_u32();

    if (find_texture_chunk(F, THM_CHUNK_TEXTURE_TYPE))
    {
        type = (ETType)F.r_u32();
    }

    if (find_texture_chunk(F, THM_CHUNK_DETAIL_EXT))
    {
        F.r_stringZ(detail_name);
        detail_scale = F.r_float();
    }

    if (find_texture_chunk(F, THM_CHUNK_MATERIAL))
    {
        material = (ETMaterial)F.r_u32();
        material_weight = F.r_float();
    }

    if (find_texture_chunk(F, THM_CHUNK_BUMP))
    {
        bump_virtual_height = F.r_float();
        bump_mode = (ETBumpMode)F.r_u32();
        if (bump_mode < STextureParams::tbmNone)
        {
            bump_mode = STextureParams::tbmNone; //.. временно (до полного убирания Autogen)
        }
        F.r_stringZ(bump_name);
    }

    if (find_texture_chunk(F, THM_CHUNK_EXT_NORMALMAP))
        F.r_stringZ(ext_normal_map_name);

    if (find_texture_chunk(F, THM_CHUNK_FADE_DELAY))
        fade_delay = F.r_u8();
}

} // namespace xray::render
