#pragma once
#include "xrCore/fastdelegate.h"
#include "xrCommon/xr_vector.h"

struct SCallbackInfo;
class CUIWindow;
class shared_str;

class XRUICORE_API CUIWndCallback
{
public:
    using void_function = fastdelegate::FastDelegate2<CUIWindow*, void*, void>;

private:
    using CALLBACKS = xr_vector<SCallbackInfo*>;
    using CALLBACK_IT = CALLBACKS::iterator;

private:
    CALLBACKS m_callbacks;
    SCallbackInfo* NewCallback();

public:
    virtual ~CUIWndCallback();
    virtual void OnEvent(CUIWindow* pWnd, s16 msg, void* pData = nullptr);
    void Register(CUIWindow* pChild);
    void AddCallback(CUIWindow* pWnd, s16 evt, const void_function& f);
    void AddCallbackStr(const shared_str& control_id, s16 evt, const void_function& f);
};
