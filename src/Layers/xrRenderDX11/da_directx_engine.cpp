// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "da_directx_engine.h"

#include "xrCore/Debug/CrashReport.h"
#include "xrEngine/da_loading_presenter.h"

#include <dxgi1_4.h>

// da_loading_d3d11.cpp
DaLoadingBackend* da_loading_d3d11_make();

namespace
{
// The adapter's video memory through DXGI: the adapter of the reported ids, the first one without them.
bool dxgi_gpu_memory(u32 vendorId, u32 deviceId, CrashGpuMemory& figures)
{
    HMODULE dxgi = LoadLibraryExW(L"dxgi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dxgi)
        return false;

    using CreateFactoryFunction = HRESULT(WINAPI*)(REFIID, void**);
    const auto createFactory = reinterpret_cast<CreateFactoryFunction>(GetProcAddress(dxgi, "CreateDXGIFactory1"));
    IDXGIFactory1* factory = nullptr;
    if (!createFactory || FAILED(createFactory(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory))))
    {
        FreeLibrary(dxgi);
        return false;
    }

    bool found = false;
    for (UINT index = 0;; ++index)
    {
        IDXGIAdapter1* adapter = nullptr;
        if (factory->EnumAdapters1(index, &adapter) == DXGI_ERROR_NOT_FOUND)
            break;
        if (!adapter)
            continue;

        DXGI_ADAPTER_DESC1 description{};
        const bool matched = SUCCEEDED(adapter->GetDesc1(&description)) &&
            (!vendorId || (description.VendorId == vendorId && description.DeviceId == deviceId));
        if (matched)
        {
            IDXGIAdapter3* adapter3 = nullptr;
            if (SUCCEEDED(adapter->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void**>(&adapter3))))
            {
                DXGI_QUERY_VIDEO_MEMORY_INFO local{};
                DXGI_QUERY_VIDEO_MEMORY_INFO nonLocal{};
                if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local)))
                {
                    figures.localBudget = local.Budget;
                    figures.localUsage = local.CurrentUsage;
                    found = true;
                }
                if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonLocal)))
                {
                    figures.nonLocalBudget = nonLocal.Budget;
                    figures.nonLocalUsage = nonLocal.CurrentUsage;
                    found = true;
                }
                adapter3->Release();
            }
            adapter->Release();
            break;
        }
        adapter->Release();
    }

    factory->Release();
    FreeLibrary(dxgi);
    return found;
}
} // namespace

void da_directx_engine_register()
{
    CrashReporter::SetGpuMemoryProvider(&dxgi_gpu_memory);
    da_loading_presenter_register(&da_loading_d3d11_make);
}
