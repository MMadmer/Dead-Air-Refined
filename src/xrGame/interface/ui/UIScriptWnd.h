#pragma once

#include "interface/ui/UIDialogWnd.h"
#include "xrScriptEngine/script_space_forward.hpp"
#include "object/GameObject.h"

class CUIWindow;

struct SCallbackInfo;

class CUIDialogWndEx : public CUIDialogWnd, public FactoryObjectBase
{
    using inherited = CUIDialogWnd;
    using CALLBACKS = xr_vector<SCallbackInfo*>;
    using CALLBACK_IT = CALLBACKS::iterator;

private:
    CALLBACKS m_callbacks;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;
    SCallbackInfo* NewCallback();

public:
    bool Load(pcstr xml_name);
    void Register(CUIWindow* pChild);
    void Register(CUIWindow* pChild, pcstr name);

    CUIDialogWndEx();
    ~CUIDialogWndEx() override;

    void AddCallback(pcstr control_id, s16 event, const luabind::functor<void>& lua_function);
    void AddCallback(pcstr control_id, s16 event, const luabind::functor<void>& functor, const luabind::object& object);
    void Draw() override;
    bool NeedCenterCursor() const override { return false; }

    template <typename T>
    T* GetControl(pcstr name);

    pcstr GetDebugType() override { return "CUIDialogWndEx"; }

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION(CUIDialogWnd, CGameObject);
};
