#include "stdafx.h"
#include "dx11ConstantBuffer.h"
#include "gvk_shader.h"

#include "Layers/Vulkan/Render/BufferUtils.h"

namespace xray::render::RENDER_NAMESPACE
{
dx11ConstantBuffer::~dx11ConstantBuffer()
{
    RImplementation.Resources->_DeleteConstantBuffer(m_contextId, this);
    //	Flush();
    _RELEASE(m_pBuffer);
    xr_free(m_pBufferData);
    xr_free(m_pCommittedData);
}

dx11ConstantBuffer::dx11ConstantBuffer(u32 contextId, const gvk::shader::ConstantBuffer& table, u32 kind)
    : m_contextId(contextId), m_pBuffer(nullptr), m_uiBufferSize(0), m_pBufferData(nullptr), m_pCommittedData(nullptr),
      m_bChanged(true), m_hasCommittedData(false), m_queuedForFlush(false), m_knownDifferent(false),
      m_dirtyBegin(0), m_dirtyEnd(0)
{
    m_strBufferName._set(table.name.c_str());
    m_eBufferType = kind;
    m_uiBufferSize = table.size;
    const u32 size = table.size;

    //	Fill member list with variable descriptions
    // Layout fields of the top-level members only (a structure's own members follow it in the list): buffers with
    // the same layout can contain totally different members, so the names are compared too.
    for (const gvk::shader::Member& member : table.members)
    {
        if (member.parent >= 0)
            continue;
        m_MembersList.push_back({u32(member.cls), u32(member.type), member.rows, member.columns, member.elements,
            member.members, member.offset});
        m_MembersNames.emplace_back(member.name.c_str());
    }

    m_uiMembersCRC = crc32(m_MembersList.data(), u32(m_MembersList.size() * sizeof(Member)));
    R_CHK(BufferUtils::CreateConstantBuffer(&m_pBuffer, size));
    VERIFY(m_pBuffer);
    m_pBufferData = xr_malloc(size);
    VERIFY(m_pBufferData);
    m_pCommittedData = xr_malloc(size);
    VERIFY(m_pCommittedData);
    ZeroMemory(m_pBufferData, size);
    ZeroMemory(m_pCommittedData, size);
    m_dirtyEnd = size;

#ifdef DEBUG
    if (m_pBuffer)
    {
        m_pBuffer->SetPrivateData(WKPDID_D3DDebugObjectName, u32(table.name.size()), table.name.c_str());
    }
#endif
}

bool dx11ConstantBuffer::Similar(dx11ConstantBuffer& _in)
{
    if (m_strBufferName._get() != _in.m_strBufferName._get())
        return false;

    if (m_eBufferType != _in.m_eBufferType)
        return false;

    if (m_uiBufferSize != _in.m_uiBufferSize)
        return false;

    if (m_uiMembersCRC != _in.m_uiMembersCRC)
        return false;

    if (m_MembersList.size() != _in.m_MembersList.size())
        return false;

    if (memcmp(m_MembersList.data(), _in.m_MembersList.data(), m_MembersList.size() * sizeof(Member)))
        return false;

    VERIFY(m_MembersNames.size() == _in.m_MembersNames.size());

    for (size_t i = 0; i < m_MembersNames.size(); ++i)
    {
        if (m_MembersNames[i].c_str() != _in.m_MembersNames[i].c_str())
            return false;
    }

    return true;
}

bool dx11ConstantBuffer::QueueForFlush()
{
    if (m_queuedForFlush)
        return false;

    m_queuedForFlush = true;
    return true;
}

void dx11ConstantBuffer::MarkDirty(u16 offset, size_t size)
{
    const u32 end = offset + static_cast<u32>(size);
    if (!m_bChanged)
    {
        m_dirtyBegin = offset;
        m_dirtyEnd = end;
        m_bChanged = true;
        return;
    }

    m_dirtyBegin = std::min(m_dirtyBegin, static_cast<u32>(offset));
    m_dirtyEnd = std::max(m_dirtyEnd, end);
}

void dx11ConstantBuffer::ResetDirtyRange()
{
    m_dirtyBegin = m_uiBufferSize;
    m_dirtyEnd = 0;
}

void dx11ConstantBuffer::Update(u16 offset, const void* data, size_t size)
{
    VERIFY(static_cast<size_t>(offset) + size <= m_uiBufferSize);
    // QA fork for the stale-constants bug class (blacked-out lamps, stale WVP): with -cb_nocache
    // every Update dirties unconditionally, splitting "the code is wrong" from "the cache skipped
    // an upload" in one relaunch. Zero cost on the normal path after the first frame.
    static const bool cb_nocache = !!strstr(Core.Params, "-cb_nocache");
    auto* destination = static_cast<u8*>(m_pBufferData) + offset;
    if (!m_bChanged && !cb_nocache)
    {
        if (!memcmp(destination, data, size))
            return;
        m_knownDifferent = true;
    }

    CopyMemory(destination, data, size);
    MarkDirty(offset, size);
}

void dx11ConstantBuffer::Flush(u32 context_id)
{
    if (!m_bChanged)
    {
        m_queuedForFlush = false;
        return;
    }

    const size_t dirtySize = m_dirtyEnd - m_dirtyBegin;
    const auto* currentDirtyData = static_cast<const u8*>(m_pBufferData) + m_dirtyBegin;
    const auto* committedDirtyData = static_cast<const u8*>(m_pCommittedData) + m_dirtyBegin;
    if (m_hasCommittedData && !m_knownDifferent && !memcmp(currentDirtyData, committedDirtyData, dirtySize))
    {
        m_bChanged = false;
        m_queuedForFlush = false;
        m_knownDifferent = false;
        ResetDirtyRange();
        return;
    }

    void* pData;
    gvk::MappedSubresource pSubRes;
    const auto context = HW.get_context(context_id);
    CHK_DX(context->Map(m_pBuffer, 0, gvk::MAP_WRITE_DISCARD, 0, &pSubRes));
    pData = pSubRes.pData;
    VERIFY(pData);
    VERIFY(m_pBufferData);
    CopyMemory(pData, m_pBufferData, m_uiBufferSize);
    context->Unmap(m_pBuffer, 0);
    if (m_hasCommittedData)
        CopyMemory(static_cast<u8*>(m_pCommittedData) + m_dirtyBegin, currentDirtyData, dirtySize);
    else
        CopyMemory(m_pCommittedData, m_pBufferData, m_uiBufferSize);
    m_hasCommittedData = true;
    m_bChanged = false;
    m_queuedForFlush = false;
    m_knownDifferent = false;
    ResetDirtyRange();
}
} // namespace xray::render::RENDER_NAMESPACE
