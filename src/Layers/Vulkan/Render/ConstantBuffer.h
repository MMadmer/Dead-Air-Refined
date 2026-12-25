#pragma once

#include "Layers/Vulkan/Backend/ConstantCache.h"

namespace gvk::shader
{
struct ConstantBuffer;
}

namespace xray::render
{
struct R_constant;
struct R_constant_load;

// A constant buffer of shaders: buffers of one name, kind and layout are one, whatever tables name it, and every context
// has values of its own for it.
class CConstantBuffer : public xr_resource_named
{
public:
    // kind is the buffer's resource kind (gvk::shader::ResourceKind): a cbuffer or a tbuffer.
    CConstantBuffer(const gvk::shader::ConstantBuffer& table, u32 kind);
    ~CConstantBuffer();
    CConstantBuffer(const CConstantBuffer&) = delete;
    CConstantBuffer& operator=(const CConstantBuffer&) = delete;

    bool Similar(const CConstantBuffer& other) const;

    // The top-level members: what R_constant_load::member counts.
    u32 Members() const { return u32(m_MembersList.size()); }

    // Only the thread that records the context asks for its values.
    ConstantValues& Values(u32 contextId)
    {
        VERIFY(contextId < R__NUM_CONTEXTS);
        ConstantValues* values = m_values[contextId];
        return values ? *values : CreateValues(contextId);
    }

    //	Plain buffer member
    static void set(ConstantValues& values, R_constant* C, R_constant_load& L, const Fmatrix& A);
    static void set(ConstantValues& values, R_constant* C, R_constant_load& L, const Fvector4& A);
    static void set(ConstantValues& values, R_constant* C, R_constant_load& L, const Ivector4& A);
    static void set(ConstantValues& values, R_constant* C, R_constant_load& L, float A);
    static void set(ConstantValues& values, R_constant* C, R_constant_load& L, int A);
    //	Array buffer member
    static void seta(ConstantValues& values, R_constant* C, R_constant_load& L, u32 e, const Fmatrix& A);
    static void seta(ConstantValues& values, R_constant* C, R_constant_load& L, u32 e, const Fvector4& A);

private:
    ConstantValues& CreateValues(u32 contextId);
    // A shader is free to declare a name of the engine's matrix as something else: it keeps what it holds, and the name
    // is said once.
    static void RefuseMatrix(const R_constant& constant);

    shared_str m_strBufferName;
    u32 m_eBufferType;

    //	Buffer data description
    u32 m_uiMembersCRC;
    // The layout of a top-level member: what makes two buffers of one name interchangeable.
    struct Member
    {
        u32 cls, type, rows, columns, elements, members, offset;
    };
    xr_vector<Member> m_MembersList;
    xr_vector<shared_str> m_MembersNames;

    u32 m_uiBufferSize;
    ConstantValues* m_values[R__NUM_CONTEXTS]{};

    static const u32 lineSize = sizeof(Fvector4);
};

using ref_cbuffer = resptr_core<CConstantBuffer, resptr_base<CConstantBuffer>>;
} // namespace xray::render
