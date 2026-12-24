#pragma once

namespace gvk::shader
{
struct ConstantBuffer;
}

namespace xray::render
{
struct R_constant;
struct R_constant_load;

class CConstantBuffer : public xr_resource_named
{
public:
    // kind is the buffer's resource kind (gvk::shader::ResourceKind): a cbuffer or a tbuffer.
    CConstantBuffer(u32 contextId, const gvk::shader::ConstantBuffer& table, u32 kind);
    ~CConstantBuffer();

    bool Similar(CConstantBuffer& _in);
    gvk::Buffer* GetBuffer() { return m_pBuffer; }
    void Flush(u32 context_id);
    bool QueueForFlush();
    void CancelFlush() { m_queuedForFlush = false; }
    bool NeedsFlush() const { return m_bChanged; }

    //	Set copy data into constant buffer
    //	Plain buffer member
    void set(R_constant* C, R_constant_load& L, const Fmatrix& A);
    void set(R_constant* C, R_constant_load& L, const Fvector4& A);
    void set(R_constant* C, R_constant_load& L, const Ivector4& A);
    void set(R_constant* C, R_constant_load& L, float A);
    void set(R_constant* C, R_constant_load& L, int A);
    //	Array buffer member
    void seta(R_constant* C, R_constant_load& L, u32 e, const Fmatrix& A);
    void seta(R_constant* C, R_constant_load& L, u32 e, const Fvector4& A);

    void* AccessDirect(R_constant_load& L, size_t DataSize);

private:
    void Update(u16 offset, const void* data, size_t size);
    void MarkDirty(u16 offset, size_t size);
    void ResetDirtyRange();

private:
    u32 m_contextId;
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

    gvk::Buffer* m_pBuffer;
    u32 m_uiBufferSize; //	Cache buffer size for debug validation
    void* m_pBufferData;
    void* m_pCommittedData;
    bool m_bChanged;
    bool m_hasCommittedData;
    bool m_queuedForFlush;
    bool m_knownDifferent;
    u32 m_dirtyBegin;
    u32 m_dirtyEnd;

    static const u32 lineSize = sizeof(Fvector4);

    //	Never try to copy objects of this class due to the pointer and autoptr members
    CConstantBuffer(const CConstantBuffer&);
    CConstantBuffer& operator=(CConstantBuffer&);
};

using ref_cbuffer = resptr_core<CConstantBuffer, resptr_base<CConstantBuffer>>;
} // namespace xray::render
