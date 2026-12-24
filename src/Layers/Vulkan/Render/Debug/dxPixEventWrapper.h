#pragma once

namespace xray::render
{
#   define PIX_EVENT(Name) dxPixEventWrapper pixEvent##Name(RCache, #Name)
#   define PIX_EVENT_CTX(C,Name) dxPixEventWrapper pixEvent##Name(C, #Name)

class dxPixEventWrapper
{
    CBackend& cmd_list;
public:
    dxPixEventWrapper(CBackend& cmd_list_in, pcstr name)
    : cmd_list(cmd_list_in)
    {
        cmd_list.gpu_mark_begin(name);
    }
    ~dxPixEventWrapper() { cmd_list.gpu_mark_end(); }
};
} // namespace xray::render
