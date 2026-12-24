#include "stdafx.h"
#include "Layers/Vulkan/Render/BufferUtils.h"

namespace xray::render
{
u32 GetFVFVertexSize(u32 FVF)
{
    return static_cast<u32>(gvk::FvfVertexSize(FVF));
}

u32 GetDeclVertexSize(const VertexElement* decl, u32 Stream)
{
    return static_cast<u32>(gvk::DeclVertexSize(decl, Stream));
}

u32 GetDeclLength(const VertexElement* decl)
{
    return static_cast<u32>(gvk::DeclLength(decl));
}

static HRESULT CreateBuffer(gvk::Buffer** ppBuffer, const void* pData, u32 dataSize,
    bool bDynamic, gvk::BindFlag bufferType)
{
    gvk::BufferDesc desc;
    desc.ByteWidth      = dataSize;
    desc.Usage          = bDynamic ? gvk::USAGE_DYNAMIC : gvk::USAGE_DEFAULT;
    desc.BindFlags      = bufferType;
    desc.CPUAccessFlags = bDynamic ? gvk::CPU_ACCESS_WRITE : 0;
    desc.MiscFlags      = 0;

    gvk::SubresourceData subData;
    subData.pSysMem = pData;

    HRESULT res = HW.pDevice->CreateBuffer(
        &desc,
        pData ? &subData : nullptr,
        ppBuffer);

    return res;
}

static inline HRESULT CreateVertexBuffer(VertexBufferHandle* ppBuffer, const void* pData, u32 dataSize, bool bDynamic)
{
    return CreateBuffer(ppBuffer, pData, dataSize, bDynamic, gvk::BIND_VERTEX_BUFFER);
}

static inline HRESULT CreateIndexBuffer(IndexBufferHandle* ppBuffer, const void* pData, u32 dataSize, bool bDynamic)
{
    return CreateBuffer(ppBuffer, pData, dataSize, bDynamic, gvk::BIND_INDEX_BUFFER);
}

static inline HRESULT CreateConstantBuffer(ConstantBufferHandle* ppBuffer, u32 dataSize)
{
    return CreateBuffer(ppBuffer, nullptr, dataSize, true, gvk::BIND_CONSTANT_BUFFER);
}

namespace BufferUtils
{
// TODO: replace by streaming buffer instance in `CConstantBuffer`
HRESULT CreateConstantBuffer(ConstantBufferHandle* ppBuffer, u32 DataSize)
{
    return xray::render::CreateConstantBuffer(ppBuffer, DataSize);
}
};

struct VertexFormatPairs
{
    gvk::DeclType m_dx9FMT;
    gvk::Format m_dx11FMT;
};

VertexFormatPairs VertexFormatList[] = {{gvk::DECLTYPE_FLOAT1, gvk::FORMAT_R32_FLOAT},
    {gvk::DECLTYPE_FLOAT2, gvk::FORMAT_R32G32_FLOAT}, {gvk::DECLTYPE_FLOAT3, gvk::FORMAT_R32G32B32_FLOAT},
    {gvk::DECLTYPE_FLOAT4, gvk::FORMAT_R32G32B32A32_FLOAT},
    {gvk::DECLTYPE_COLOR,
        gvk::FORMAT_R8G8B8A8_UNORM}, // Warning. Explicit RGB component swizzling is nesessary	//	Not available
    {gvk::DECLTYPE_UBYTE4, gvk::FORMAT_R8G8B8A8_UINT}, // Note: Shader gets UINT values, but if integral
    // floats are needed (0.0f, 1.0f... 255.f), UINT can just be converted
    // to float32 in shader.
    {gvk::DECLTYPE_SHORT2,
        gvk::FORMAT_R16G16_SINT}, // Note: Shader gets SINT values, but if integral floats
    // are needed, SINT can just be converted to float32 in shader.
    {gvk::DECLTYPE_SHORT4,
        gvk::FORMAT_R16G16B16A16_SINT}, // Note: Shader gets SINT values, but if integral
    // floats are needed, SINT can just be converted to float32 in
    // shader.
    {gvk::DECLTYPE_UBYTE4N, gvk::FORMAT_R8G8B8A8_UNORM},
    {gvk::DECLTYPE_SHORT2N, gvk::FORMAT_R16G16_SNORM}, {gvk::DECLTYPE_SHORT4N, gvk::FORMAT_R16G16B16A16_SNORM},
    {gvk::DECLTYPE_USHORT2N, gvk::FORMAT_R16G16_UNORM}, {gvk::DECLTYPE_USHORT4N, gvk::FORMAT_R16G16B16A16_UNORM},
    {gvk::DECLTYPE_UDEC3, gvk::FORMAT_R10G10B10A2_UNORM},
    // gvk::DECLTYPE_DEC3N Not available
    {gvk::DECLTYPE_FLOAT16_2, gvk::FORMAT_R16G16_FLOAT}, {gvk::DECLTYPE_FLOAT16_4, gvk::FORMAT_R16G16B16A16_FLOAT}};

gvk::Format ConvertVertexFormat(gvk::DeclType dx9FMT)
{
    size_t arrayLength = sizeof(VertexFormatList) / sizeof(VertexFormatList[0]);
    for (size_t i = 0; i < arrayLength; ++i)
    {
        if (VertexFormatList[i].m_dx9FMT == dx9FMT)
            return VertexFormatList[i].m_dx11FMT;
    }

    VERIFY(!"ConvertVertexFormat didn't find appropriate vertex format!");
    return gvk::FORMAT_UNKNOWN;
}

struct VertexSemanticPairs
{
    gvk::DeclUsage m_dx9Semantic;
    LPCSTR m_dx11Semantic;
};

VertexSemanticPairs VertexSemanticList[] = {
    {gvk::DECLUSAGE_POSITION, "POSITION"}, //	0
    {gvk::DECLUSAGE_BLENDWEIGHT, "BLENDWEIGHT"}, // 1
    {gvk::DECLUSAGE_BLENDINDICES, "BLENDINDICES"}, // 2
    {gvk::DECLUSAGE_NORMAL, "NORMAL"}, // 3
    {gvk::DECLUSAGE_PSIZE, "PSIZE"}, // 4
    {gvk::DECLUSAGE_TEXCOORD, "TEXCOORD"}, // 5
    {gvk::DECLUSAGE_TANGENT, "TANGENT"}, // 6
    {gvk::DECLUSAGE_BINORMAL, "BINORMAL"}, // 7
    // gvk::DECLUSAGE_TESSFACTOR,    // 8
    {gvk::DECLUSAGE_POSITIONT, "POSITIONT"}, // 9
    {gvk::DECLUSAGE_COLOR, "COLOR"}, // 10
    // gvk::DECLUSAGE_FOG,           // 11
    // gvk::DECLUSAGE_DEPTH,         // 12
    // gvk::DECLUSAGE_SAMPLE,        // 13
};

LPCSTR ConvertSemantic(gvk::DeclUsage Semantic)
{
    size_t arrayLength = sizeof(VertexSemanticList) / sizeof(VertexSemanticList[0]);
    for (size_t i = 0; i < arrayLength; ++i)
    {
        if (VertexSemanticList[i].m_dx9Semantic == Semantic)
            return VertexSemanticList[i].m_dx11Semantic;
    }

    VERIFY(!"ConvertSemantic didn't find appropriate input semantic!");
    return nullptr;
}

void ConvertVertexDeclaration(const xr_vector<gvk::VertexElement>& declIn, xr_vector<gvk::InputElementDesc>& declOut)
{
    s32 iDeclSize = declIn.size() - 1;
    declOut.resize(iDeclSize + 1);

    for (s32 i = 0; i < iDeclSize; ++i)
    {
        const gvk::VertexElement& descIn = declIn[i];
        gvk::InputElementDesc& descOut = declOut[i];

        descOut.SemanticName = ConvertSemantic((gvk::DeclUsage)descIn.Usage);
        descOut.SemanticIndex = descIn.UsageIndex;
        descOut.Format = ConvertVertexFormat((gvk::DeclType)descIn.Type);
        descOut.InputSlot = descIn.Stream;
        descOut.AlignedByteOffset = descIn.Offset;
        descOut.InputSlotClass = gvk::INPUT_PER_VERTEX_DATA;
        descOut.InstanceDataStepRate = 0;
    }

    if (iDeclSize >= 0)
        ZeroMemory(&declOut[iDeclSize], sizeof(declOut[iDeclSize]));
}

//-----------------------------------------------------------------------------
VertexStagingBuffer::~VertexStagingBuffer()
{
    Destroy();
}

void VertexStagingBuffer::Create(size_t size, bool allowReadBack /*= false*/)
{
    m_Size = size;
    m_AllowReadBack = allowReadBack;

    m_HostBuffer = xr_alloc<u8>(size);
    AddRef();
}

void VertexStagingBuffer::CreateInPool(GeometryPool& pool, const void* vertices, u32 count, u32 stride)
{
    VERIFY(!m_DeviceBuffer);
    m_Size = size_t(count) * stride;
    m_AllowReadBack = false;
    m_Place = pool.take_vertices(vertices, count, stride);
    m_DeviceBuffer = GeometryPool::buffer(m_Place);
    AddRef();
}

bool VertexStagingBuffer::IsValid() const
{
    return !!m_DeviceBuffer;
}

void* VertexStagingBuffer::Map(
    size_t offset /*= 0*/,
    size_t size /*= 0*/,
    bool read /*= false*/)
{
    VERIFY2(m_HostBuffer, "Buffer wasn't created or already discarded");
    VERIFY2(!read || m_AllowReadBack, "Can't read from write only buffer");
    VERIFY2((size + offset) <= m_Size, "Map region is too large");

    return static_cast<u8*>(m_HostBuffer) + offset;
}

void VertexStagingBuffer::Unmap(bool doFlush /*= false*/)
{
    if (!doFlush)
    {
        /* Do nothing*/
        return;
    }

    VERIFY2(!m_DeviceBuffer, "Attempting to upload buffer twice");
    VERIFY(m_HostBuffer && m_Size);

    // Upload data to device
    R_CHK(CreateVertexBuffer(&m_DeviceBuffer, m_HostBuffer, m_Size, false));
    VERIFY(m_DeviceBuffer);
    HW.stats_manager.increment_stats_vb(m_DeviceBuffer);

    if (!m_AllowReadBack)
    {
        // Cache buffer isn't required anymore. Free host memory
        DiscardHostBuffer();
    }
}

VertexBufferHandle VertexStagingBuffer::GetBufferHandle() const
{
    return m_DeviceBuffer;
}

void VertexStagingBuffer::Destroy()
{
    DiscardHostBuffer();
    m_Size = 0;

    if (m_Place.page)
    {
        m_DeviceBuffer = nullptr;
        GeometryPool::give(m_Place);
        return;
    }
    HW.stats_manager.decrement_stats_vb(m_DeviceBuffer);
    _RELEASE(m_DeviceBuffer);
}

void VertexStagingBuffer::DiscardHostBuffer()
{
    if (m_HostBuffer)
        xr_free(m_HostBuffer);
}

size_t VertexStagingBuffer::GetSystemMemoryUsage() const
{
    return m_HostBuffer ? m_Size : 0;
}

size_t VertexStagingBuffer::GetVideoMemoryUsage() const
{
    if (m_Place.page)
        return m_Size;
    if (m_DeviceBuffer)
    {
        gvk::BufferDesc desc;
        m_DeviceBuffer->GetDesc(&desc);
        return desc.ByteWidth;
    }

    return 0;
}

//-----------------------------------------------------------------------------
IndexStagingBuffer::~IndexStagingBuffer()
{
    Destroy();
}

void IndexStagingBuffer::Create(size_t size, bool allowReadBack /*= false*/, bool /*managed = true*/)
{
    m_Size = size;
    m_AllowReadBack = allowReadBack;

    m_HostBuffer = xr_alloc<u8>(size);
    AddRef();
}

void IndexStagingBuffer::CreateInPool(GeometryPool& pool, const u16* indices, u32 count, bool allowReadBack /*= false*/)
{
    VERIFY(!m_DeviceBuffer);
    m_Size = size_t(count) * sizeof(u16);
    m_AllowReadBack = allowReadBack;
    if (allowReadBack)
    {
        m_HostBuffer = xr_alloc<u8>(m_Size);
        CopyMemory(m_HostBuffer, indices, m_Size);
    }
    m_Place = pool.take_indices(indices, count);
    m_DeviceBuffer = GeometryPool::buffer(m_Place);
    AddRef();
}

bool IndexStagingBuffer::IsValid() const
{
    return !!m_DeviceBuffer;
}

void* IndexStagingBuffer::Map(
    size_t offset /*= 0*/,
    size_t size /*= 0*/,
    bool read /*= false*/)
{
    VERIFY2(m_HostBuffer, "Buffer wasn't created or already discarded");
    VERIFY2(!read || m_AllowReadBack, "Can't read from write only buffer");
    VERIFY2((size + offset) <= m_Size, "Map region is too large");

    return static_cast<u8*>(m_HostBuffer) + offset;
}

void IndexStagingBuffer::Unmap(bool doFlush /*= false*/)
{
    if (!doFlush)
    {
        /* Do nothing*/
        return;
    }

    VERIFY2(!m_DeviceBuffer, "Attempting to upload buffer twice");
    VERIFY(m_HostBuffer && m_Size);

    // Upload data to device
    R_CHK(CreateIndexBuffer(&m_DeviceBuffer, m_HostBuffer, m_Size, false));
    VERIFY(m_DeviceBuffer);
    HW.stats_manager.increment_stats_ib(m_DeviceBuffer);

    if (!m_AllowReadBack)
    {
        // Cache buffer isn't required anymore. Free host memory
        DiscardHostBuffer();
    }
}

IndexBufferHandle IndexStagingBuffer::GetBufferHandle() const
{
    return m_DeviceBuffer;
}

void IndexStagingBuffer::Destroy()
{
    DiscardHostBuffer();
    m_Size = 0;

    if (m_Place.page)
    {
        m_DeviceBuffer = nullptr;
        GeometryPool::give(m_Place);
        return;
    }
    HW.stats_manager.decrement_stats_ib(m_DeviceBuffer);
    _RELEASE(m_DeviceBuffer);
}

void IndexStagingBuffer::DiscardHostBuffer()
{
    if (m_HostBuffer)
        xr_free(m_HostBuffer);
}

size_t IndexStagingBuffer::GetSystemMemoryUsage() const
{
    return m_HostBuffer ? m_Size : 0;
}

size_t IndexStagingBuffer::GetVideoMemoryUsage() const
{
    if (m_Place.page)
        return m_Size;
    if (m_DeviceBuffer)
    {
        gvk::BufferDesc desc;
        m_DeviceBuffer->GetDesc(&desc);
        return desc.ByteWidth;
    }

    return 0;
}

//-----------------------------------------------------------------------------
VertexStreamBuffer::~VertexStreamBuffer()
{
    Destroy();
}

void VertexStreamBuffer::Create(size_t size)
{
    R_CHK(CreateVertexBuffer(&m_DeviceBuffer, nullptr, size, true));
    VERIFY(m_DeviceBuffer);
    AddRef();
    HW.stats_manager.increment_stats_vb(m_DeviceBuffer);
}

void VertexStreamBuffer::Destroy()
{
    if (!m_DeviceBuffer)
        return;

    HW.stats_manager.decrement_stats_vb(m_DeviceBuffer);
    _RELEASE(m_DeviceBuffer);
}

void* VertexStreamBuffer::Map(size_t offset, size_t /*size*/, bool flush /*= false*/) // TODO: this should be moved into backend
{
    VERIFY(m_DeviceBuffer);

    const auto flag = flush ? gvk::MAP_WRITE_DISCARD : gvk::MAP_WRITE_NO_OVERWRITE;

    gvk::MappedSubresource MappedSubRes;
    HW.get_context(CHW::IMM_CTX_ID)->Map(m_DeviceBuffer, 0, flag, 0, &MappedSubRes); // TODO: proper context id + check for flush & imm

    u8* pData = static_cast<u8*>(MappedSubRes.pData);
    pData += offset;

    return static_cast<void*>(pData);
}

void VertexStreamBuffer::Unmap() // TODO: this should be moved into backend
{
    VERIFY(m_DeviceBuffer);
    HW.get_context(CHW::IMM_CTX_ID)->Unmap(m_DeviceBuffer, 0); // TODO: proper context id
}

bool VertexStreamBuffer::IsValid() const
{
    return !!m_DeviceBuffer;
}

//-----------------------------------------------------------------------------
IndexStreamBuffer::~IndexStreamBuffer()
{
    Destroy();
}

void IndexStreamBuffer::Create(size_t size)
{
    R_CHK(CreateIndexBuffer(&m_DeviceBuffer, nullptr, size, true));
    VERIFY(m_DeviceBuffer);
    AddRef();
    HW.stats_manager.increment_stats_ib(m_DeviceBuffer);
}

void IndexStreamBuffer::Destroy()
{
    if (!m_DeviceBuffer)
        return;

    HW.stats_manager.decrement_stats_ib(m_DeviceBuffer);
    _RELEASE(m_DeviceBuffer);
}

void* IndexStreamBuffer::Map(size_t offset, size_t /*size*/, bool flush /*= false*/)
{
    VERIFY(m_DeviceBuffer);

    const auto flag = flush ? gvk::MAP_WRITE_DISCARD : gvk::MAP_WRITE_NO_OVERWRITE;

    gvk::MappedSubresource MappedSubRes;
    HW.get_context(CHW::IMM_CTX_ID)->Map(m_DeviceBuffer, 0, flag, 0, &MappedSubRes); // TODO: see above comms for vertex

    u8* pData = static_cast<u8*>(MappedSubRes.pData);
    pData += offset;

    return static_cast<void*>(pData);
}

void IndexStreamBuffer::Unmap()
{
    VERIFY(m_DeviceBuffer);
    HW.get_context(CHW::IMM_CTX_ID)->Unmap(m_DeviceBuffer, 0); // TODO: see above comms for vertex
}

bool IndexStreamBuffer::IsValid() const
{
    return !!m_DeviceBuffer;
}
} // namespace xray::render
