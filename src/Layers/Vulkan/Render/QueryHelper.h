#pragma once

namespace xray::render::RENDER_NAMESPACE
{
constexpr u32 QueryGetDataDoNotFlush = 1 << 0;

//	Interface
IC HRESULT CreateQuery(gvk::Query** ppQuery);
IC HRESULT GetData(gvk::Query* pQuery, void* pData, u32 DataSize, u32 flags = 0);
IC HRESULT BeginQuery(gvk::Query* pQuery);
IC HRESULT EndQuery(gvk::Query* pQuery);
IC HRESULT ReleaseQuery(gvk::Query *pQuery);

//	Implementation


IC HRESULT CreateQuery(gvk::Query** ppQuery, gvk::QueryType type)
{
    gvk::QueryDesc desc;
    desc.MiscFlags = 0;
    desc.Query = type;
    return HW.pDevice->CreateQuery(&desc, ppQuery);
}

IC HRESULT GetData(gvk::Query* pQuery, void* pData, u32 DataSize, u32 flags)
{
    const u32 nativeFlags = flags & QueryGetDataDoNotFlush ? gvk::ASYNC_GETDATA_DONOTFLUSH : 0;
    return HW.get_context(CHW::IMM_CTX_ID)->GetData(
        pQuery, pData, DataSize, nativeFlags); // we can fetch data on imm only
}

IC HRESULT BeginQuery(gvk::Query* pQuery)
{
    HW.get_context(CHW::IMM_CTX_ID)->Begin(pQuery);
    return S_OK;
}

IC HRESULT EndQuery(gvk::Query* pQuery)
{
    HW.get_context(CHW::IMM_CTX_ID)->End(pQuery);
    return S_OK;
}

IC HRESULT ReleaseQuery(gvk::Query* pQuery)
{
    _RELEASE(pQuery);
    return S_OK;
}

} // namespace xray::render::RENDER_NAMESPACE
