#include "stdafx.h"
#include "ConstantBuffer.h"
#include "Layers/Vulkan/Shader/gvk_shader.h"

#include <mutex>

namespace xray::render
{
CConstantBuffer::~CConstantBuffer()
{
    RImplementation.Resources->_DeleteConstantBuffer(this);
    for (ConstantValues*& values : m_values)
        xr_delete(values);
}

CConstantBuffer::CConstantBuffer(const gvk::shader::ConstantBuffer& table, u32 kind)
{
    m_strBufferName._set(table.name.c_str());
    m_eBufferType = kind;
    m_uiBufferSize = table.size;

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
}

ConstantValues& CConstantBuffer::CreateValues(u32 contextId)
{
    // -cb_nocache tells wrong values from a change that was taken for none: every value set is written again.
    static const bool compare = !strstr(Core.Params, "-cb_nocache");
    m_values[contextId] = xr_new<ConstantValues>(m_uiBufferSize, Members(), compare);
    return *m_values[contextId];
}

void CConstantBuffer::RefuseMatrix(const R_constant& constant)
{
    static std::mutex guard;
    static xr_set<shared_str> said;
    {
        const std::lock_guard lock(guard);
        if (!said.insert(constant.name).second)
            return;
    }
    Msg("! The constant [%s] is a matrix, a shader declares it as something else", constant.name.c_str());
}

bool CConstantBuffer::Similar(const CConstantBuffer& _in) const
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
} // namespace xray::render
