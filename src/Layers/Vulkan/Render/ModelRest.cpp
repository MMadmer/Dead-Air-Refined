// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// What the loading of a model leaves to the game thread (ModelRest.h).
#include "stdafx.h"
#include "ModelRest.h"

#include "Layers/Vulkan/Backend/BufferUtils.h"
#include "da_autolod.h"

namespace xray::render
{
thread_local ModelRest* ModelRest::s_open{};

ModelRest::Open::Open(ModelRest& rest) : m_outer(std::exchange(s_open, &rest)) {}
ModelRest::Open::~Open() { s_open = m_outer; }

void ModelRest::surface(ref_shader& into, pcstr shader, pcstr textures)
{
    if (!s_open)
    {
        into.create(shader, textures);
        return;
    }
    s_open->m_steps.emplace_back(
        [&into, shader = xr_string(shader), textures = xr_string(textures), skinned = s_open->m_skinned] {
            RImplementation.shader_option_skinning(skinned);
            into.create(shader.c_str(), textures.c_str());
            RImplementation.shader_option_skinning(false);
        });
}

void ModelRest::level_surface(ref_shader& into, int id)
{
    if (s_open)
        s_open->m_steps.emplace_back([&into, id] { into = RImplementation.getShader(id); });
    else
        into = RImplementation.getShader(id);
}

void ModelRest::geometry(ref_geom& into, const VertexElement* decl, VertexBufferHandle vb, IndexBufferHandle ib)
{
    if (!s_open)
    {
        into.create(decl, vb, ib);
        return;
    }
    s_open->m_steps.emplace_back(
        [&into, elements = xr_vector<VertexElement>(decl, decl + GetDeclLength(decl) + 1), vb, ib] {
            into.create(elements.data(), vb, ib);
        });
}

void ModelRest::geometry(ref_geom& into, u32 fvf, VertexBufferHandle vb, IndexBufferHandle ib)
{
    if (s_open)
        s_open->m_steps.emplace_back([&into, fvf, vb, ib] { into.create(fvf, vb, ib); });
    else
        into.create(fvf, vb, ib);
}

void ModelRest::chain(DaAutoLod* lod, const ref_geom& geometry)
{
    if (!lod)
        return;
    if (s_open)
        s_open->m_steps.emplace_back([lod, &geometry] { da_autolod_start(lod, *geometry); });
    else
        da_autolod_start(lod, *geometry);
}

void ModelRest::skinned(bool on)
{
    if (s_open)
        s_open->m_skinned = on;
    else
        RImplementation.shader_option_skinning(on);
}

void ModelRest::fail(pcstr format, ...)
{
    string1024 text;
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (!s_open)
        xrDebug::Fatal(DEBUG_INFO, "%s", text);
    else if (s_open->m_failure.empty())
        s_open->m_failure = text;
}

bool ModelRest::step()
{
    if (m_next < m_steps.size())
    {
        // The model is drawn when its textures have come, so they are asked for and not waited for.
        const TexturesAhead ahead;
        m_steps[m_next++]();
    }
    if (m_next < m_steps.size())
        return false;
    m_steps = {};
    m_next = 0;
    return true;
}
} // namespace xray::render
