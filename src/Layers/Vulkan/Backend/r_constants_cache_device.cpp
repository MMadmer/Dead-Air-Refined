#include "stdafx.h"
#pragma hdrstop

#include "Layers/Vulkan/Render/r_constants_cache.h"

namespace xray::render
{
template<>
CConstantBuffer& R_constants::GetCBuffer<R_constants::BT_PixelBuffer>(R_constant* C) const
{
    //	Decode index
    int iBufferIndex = (C->destination & RC_dest_pixel_cb_index_mask) >> RC_dest_pixel_cb_index_shift;

    VERIFY(iBufferIndex < CBackend::MaxCBuffers);
    VERIFY(cmd_list.m_aPixelConstants[iBufferIndex]);
    return *cmd_list.m_aPixelConstants[iBufferIndex];
}

template<>
CConstantBuffer& R_constants::GetCBuffer<R_constants::BT_VertexBuffer>(R_constant* C) const
{
    //	Decode index
    int iBufferIndex = (C->destination & RC_dest_vertex_cb_index_mask) >> RC_dest_vertex_cb_index_shift;

    VERIFY(iBufferIndex < CBackend::MaxCBuffers);
    VERIFY(cmd_list.m_aVertexConstants[iBufferIndex]);
    return *cmd_list.m_aVertexConstants[iBufferIndex];
}

template<>
CConstantBuffer& R_constants::GetCBuffer<R_constants::BT_GeometryBuffer>(R_constant* C) const
{
    //	Decode index
    int iBufferIndex = (C->destination & RC_dest_geometry_cb_index_mask) >> RC_dest_geometry_cb_index_shift;

    VERIFY(iBufferIndex < CBackend::MaxCBuffers);
    VERIFY(cmd_list.m_aGeometryConstants[iBufferIndex]);
    return *cmd_list.m_aGeometryConstants[iBufferIndex];
}

template<>
CConstantBuffer& R_constants::GetCBuffer<R_constants::BT_ComputeBuffer>(R_constant* C) const
{
    //	Decode index
    int iBufferIndex = (C->destination & RC_dest_compute_cb_index_mask) >> RC_dest_compute_cb_index_shift;

    VERIFY(iBufferIndex < CBackend::MaxCBuffers);
    VERIFY(cmd_list.m_aComputeConstants[iBufferIndex]);
    return *cmd_list.m_aComputeConstants[iBufferIndex];
}

template<>
CConstantBuffer& R_constants::GetCBuffer<R_constants::BT_HullBuffer>(R_constant* C) const
{
    //	Decode index
    int iBufferIndex = (C->destination & RC_dest_hull_cb_index_mask) >> RC_dest_hull_cb_index_shift;

    VERIFY(iBufferIndex < CBackend::MaxCBuffers);
    VERIFY(cmd_list.m_aHullConstants[iBufferIndex]);
    return *cmd_list.m_aHullConstants[iBufferIndex];
}

template<>
CConstantBuffer& R_constants::GetCBuffer<R_constants::BT_DomainBuffer>(R_constant* C) const
{
    //	Decode index
    int iBufferIndex = (C->destination & RC_dest_domain_cb_index_mask) >> RC_dest_domain_cb_index_shift;

    VERIFY(iBufferIndex < CBackend::MaxCBuffers);
    VERIFY(cmd_list.m_aDomainConstants[iBufferIndex]);
    return *cmd_list.m_aDomainConstants[iBufferIndex];
}

void R_constants::flush_cache()
{
    const auto context_id = cmd_list.context_id; // TODO: constant buffer should be encapsulated, so no ctx ID needed

    for (CConstantBuffer* buffer : dirty_buffers)
        buffer->Flush(context_id);

    dirty_buffers.clear();
}

void R_constants::discard_pending()
{
    for (CConstantBuffer* buffer : dirty_buffers)
        buffer->CancelFlush();

    dirty_buffers.clear();
}
} // namespace xray::render
