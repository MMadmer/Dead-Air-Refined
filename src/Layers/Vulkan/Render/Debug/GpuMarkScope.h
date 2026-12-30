#pragma once

namespace xray::render
{
#   define GPU_MARK(Name) GpuMarkScope gpuMark##Name(RCache, #Name)
#   define GPU_MARK_CTX(C,Name) GpuMarkScope gpuMark##Name(C, #Name)

class GpuMarkScope
{
    CBackend& cmd_list;
public:
    GpuMarkScope(CBackend& cmd_list_in, pcstr name)
    : cmd_list(cmd_list_in)
    {
        cmd_list.gpu_mark_begin(name);
    }
    ~GpuMarkScope() { cmd_list.gpu_mark_end(); }
};
} // namespace xray::render
