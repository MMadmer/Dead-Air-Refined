#include "stdafx.h"
#pragma hdrstop

#include "SH_Atomic.h"
#include "ResourceManager.h"

namespace xray::render::RENDER_NAMESPACE
{
// Atomic
//SVS::~SVS()
//{
//    _RELEASE(vs);
//    dxRenderDeviceRender::Instance().Resources->_DeleteVS(this);
//}
//SPS::~SPS()
//{
//     _RELEASE(ps);
//     dxRenderDeviceRender::Instance().Resources->_DeletePS(this);
//}
//SState::~SState()
//{
//    _RELEASE(state);
//    dxRenderDeviceRender::Instance().Resources->_DeleteState(this);
//}
//SDeclaration::~SDeclaration()
//{
//    _RELEASE(dcl);
//    dxRenderDeviceRender::Instance().Resources->_DeleteDecl(this);
//}

///////////////////////////////////////////////////////////////////////
//  SVS
SVS::SVS() : sh(nullptr)
//  ,signature(0)
{}

SVS::~SVS()
{
    RImplementation.Resources->_DeleteVS(this);

    // XXX: check just in case
    //_RELEASE(signature);
    //	Now it is release automatically

    _RELEASE(sh);
}

///////////////////////////////////////////////////////////////////////
// SPS
SPS::~SPS()
{
    _RELEASE(sh);

    RImplementation.Resources->_DeletePS(this);
}

///////////////////////////////////////////////////////////////////////
// SGS
SGS::~SGS()
{
    _RELEASE(sh);

    RImplementation.Resources->_DeleteGS(this);
}

SHS::~SHS()
{
    _RELEASE(sh);

    RImplementation.Resources->_DeleteHS(this);
}

SDS::~SDS()
{
    _RELEASE(sh);

    RImplementation.Resources->_DeleteDS(this);
}

SCS::~SCS()
{
    _RELEASE(sh);

    RImplementation.Resources->_DeleteCS(this);
}



///////////////////////////////////////////////////////////////////////
//	SInputSignature
SInputSignature::SInputSignature(const void* container, size_t size, xr_vector<u8>&& inputs)
    : signature(static_cast<const u8*>(container), static_cast<const u8*>(container) + size), key(std::move(inputs))
{
}

SInputSignature::~SInputSignature()
{
    RImplementation.Resources->_DeleteInputSignature(this);
}

///////////////////////////////////////////////////////////////////////
//	SState
SState::~SState()
{
    _RELEASE(state);
    RImplementation.Resources->_DeleteState(this);
}

///////////////////////////////////////////////////////////////////////
//	SDeclaration
SDeclaration::~SDeclaration()
{
    RImplementation.Resources->_DeleteDecl(this);
    //	Release vertex layout
    for (u32 ctx = 0; ctx < R__NUM_CONTEXTS; ++ctx)
    {
        for (auto& [signature, layout] : vs_to_layout[ctx])
        {
            //	Release vertex layout
            _RELEASE(layout);
        }
    }
}
} // namespace xray::render::RENDER_NAMESPACE
