// FHierrarhyVisual.cpp: implementation of the FHierrarhyVisual class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#pragma hdrstop

#include "FHierrarhyVisual.h"
#include "xrCore/FMesh.hpp"

namespace xray::render
{
//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

FHierrarhyVisual::FHierrarhyVisual() : dxRender_Visual() { bDontDelete = FALSE; }
FHierrarhyVisual::~FHierrarhyVisual()
{
    if (!bDontDelete)
    {
        for (auto& child : children)
            RImplementation.model_Delete((IRenderVisual*&)child, false);
    }
    children.clear();
}

void FHierrarhyVisual::Release()
{
    if (!bDontDelete)
    {
        for (u32 i = 0; i < children.size(); i++)
            children[i]->Release();
    }
}

void FHierrarhyVisual::Load(const char* N, IReader* data, u32 dwFlags)
{
    dxRender_Visual::Load(N, data, dwFlags);
    if (data->find_chunk(OGF_CHILDREN_L))
    {
        // From Link
        const u32 cnt = u32(data->fits(data->r_u32(), sizeof(u32)));
        children.resize(cnt);
        for (u32 i = 0; i < cnt; i++)
        {
            u32 ID = data->r_u32();
            children[i] = (dxRender_Visual*)RImplementation.getVisual(ID);
        }
        bDontDelete = TRUE;
    }
    else
    {
        if (data->find_chunk(OGF_CHILDREN))
        {
            // From stream
            IReader* OBJ = data->open_chunk(OGF_CHILDREN);
            if (OBJ)
            {
                IReader* O = OBJ->open_chunk(0);
                for (int count = 1; O; count++)
                {
                    string_path name_load, short_name, num;
                    xr_strcpy(short_name, N);
                    if (strext(short_name))
                        *strext(short_name) = 0;
                    strconcat(sizeof(name_load), name_load, short_name, ":", xr_itoa(count, num, 10));
                    children.push_back(CModelPool::LoadPart(name_load, O));
                    O->close();
                    O = OBJ->open_chunk(count);
                }
                OBJ->close();
            }
            bDontDelete = FALSE;
        }
        else
        {
            FATAL("Invalid visual");
        }
    }
}

void FHierrarhyVisual::Copy(dxRender_Visual* pSrc)
{
    dxRender_Visual::Copy(pSrc);

    FHierrarhyVisual* pFrom = (FHierrarhyVisual*)pSrc;

    children.clear();
    children.reserve(pFrom->children.size());
    for (dxRender_Visual* child : pFrom->children)
        children.push_back(CModelPool::Instance_Duplicate(child));
    bDontDelete = FALSE;
}
} // namespace xray::render
