#pragma once

namespace xray::render::RENDER_NAMESPACE
{
constexpr u32 QueryGetDataDoNotFlush = 1 << 0;

//	Interface
IC HRESULT CreateQuery(ID3DQuery** ppQuery);
IC HRESULT GetData(ID3DQuery* pQuery, void* pData, u32 DataSize, u32 flags = 0);
IC HRESULT BeginQuery(ID3DQuery* pQuery);
IC HRESULT EndQuery(ID3DQuery* pQuery);
IC HRESULT ReleaseQuery(ID3DQuery *pQuery);

//	Implementation


IC HRESULT CreateQuery(ID3DQuery** ppQuery, D3D_QUERY type)
{
    D3D_QUERY_DESC desc;
    desc.MiscFlags = 0;
    desc.Query = type;
    return HW.pDevice->CreateQuery(&desc, ppQuery);
}

IC HRESULT GetData(ID3DQuery* pQuery, void* pData, u32 DataSize, u32 flags)
{
    const u32 nativeFlags = flags & QueryGetDataDoNotFlush ? D3D11_ASYNC_GETDATA_DONOTFLUSH : 0;
    return HW.get_context(CHW::IMM_CTX_ID)->GetData(
        pQuery, pData, DataSize, nativeFlags); // we can fetch data on imm only
}

IC HRESULT BeginQuery(ID3DQuery* pQuery)
{
    HW.get_context(CHW::IMM_CTX_ID)->Begin(pQuery);
    return S_OK;
}

IC HRESULT EndQuery(ID3DQuery* pQuery)
{
    HW.get_context(CHW::IMM_CTX_ID)->End(pQuery);
    return S_OK;
}

IC HRESULT ReleaseQuery(ID3DQuery* pQuery)
{
    _RELEASE(pQuery);
    return S_OK;
}

} // namespace xray::render::RENDER_NAMESPACE
