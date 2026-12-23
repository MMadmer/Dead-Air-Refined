#include "stdafx.h"
#pragma hdrstop

#include "ResourceManager.h"
#include "Blender.h"

namespace xray::render
{
void CResourceManager::OnDeviceDestroy(BOOL)
{
    if (Device.b_is_Ready)
        return;
    m_textures_description.UnLoad();

    // Release blenders
    for (auto b = m_blenders.begin(); b != m_blenders.end(); ++b)
    {
        xr_free((char*&)b->first);
        IBlender::Destroy(b->second);
    }
    m_blenders.clear();

    // destroy TD
    for (auto _t = m_td.begin(); _t != m_td.end(); ++_t)
    {
        xr_free((char*&)_t->first);
        xr_free((char*&)_t->second.T);
        xr_delete(_t->second.cs);
    }
    m_td.clear();
    LS_Unload();
}

void CResourceManager::OnDeviceCreate(IReader* F)
{
    if (!Device.b_is_Ready)
        return;

    string256 name;

    // scripting
    LS_Load();
    IReader* fs = nullptr;
    // Load blenders (the chunks before them hold matrices and constants of the fixed-function pipeline)
    fs = F->open_chunk(2);
    if (fs)
    {
        IReader* chunk = nullptr;
        int chunk_id = 0;

        while ((chunk = fs->open_chunk(chunk_id)) != nullptr)
        {
            CBlender_DESC desc;
            chunk->r(&desc, sizeof(desc));
            if (IBlender* B = IBlender::Create(desc.CLS))
            {
                if (B->getDescription().version != desc.version)
                {
                    Msg("* Loading compatible legacy shader '%s' (stored version %u, current version %u)",
                        desc.cName, desc.version, B->getDescription().version);
                }
                chunk->seek(0);
                B->Load(*chunk, desc.version);

                // XXX: SDK must prevent the duplication,
                // the engine should just work
                auto I = m_blenders.emplace(xr_strdup(desc.cName), B);
                R_ASSERT2(I.second, "shader.xr - found duplicate name!!!");
            }
            else
            {
                Msg("* Skipping renderer-specific blender '%s'", desc.cName);
            }
            chunk->close();
            chunk_id += 1;
        }
        fs->close();
    }

    m_textures_description.Load();
}

void CResourceManager::OnDeviceCreate(LPCSTR shName)
{

    // Check if file is compressed already
    string32 ID = "shENGINE";
    string32 id;
    IReader* F = FS.r_open(shName);
    R_ASSERT2(F, shName);
    F->r(&id, 8);
    if (0 == strncmp(id, ID, 8))
    {
        FATAL("Unsupported blender library. Compressed?");
    }
    OnDeviceCreate(F);
    FS.r_close(F);
}

void CResourceManager::StoreNecessaryTextures()
{
    if (!m_necessary.empty())
        return;

    m_necessary.reserve(m_textures.size());
    for (auto& mtex : m_textures)
    {
        LPCSTR texture_name = mtex.first;
        if (strstr(texture_name, DELIMITER "levels" DELIMITER))
            continue;
        if (!strchr(texture_name, _DELIMITER))
            continue;

        ref_texture T;
        T.create(texture_name);
        m_necessary.push_back(T);
    }
}

void CResourceManager::DestroyNecessaryTextures() { m_necessary.clear(); }
} // namespace xray::render
