#pragma once

namespace xray::render::RENDER_NAMESPACE
{
#   define PIX_EVENT(Name) dxPixEventWrapper pixEvent##Name(RCache,L ## #Name)
#   define PIX_EVENT_CTX(C,Name) dxPixEventWrapper pixEvent##Name(C,L ## #Name)

class dxPixEventWrapper
{
    CBackend& cmd_list;
public:
    dxPixEventWrapper(CBackend& cmd_list_in, const wchar_t* wszName)
    : cmd_list(cmd_list_in)
    {
        cmd_list.gpu_mark_begin(wszName);
    }
    ~dxPixEventWrapper() { cmd_list.gpu_mark_end(); }
};
} // namespace xray::render::RENDER_NAMESPACE
