#pragma once
#ifndef pure_relcaseH
#define pure_relcaseH
#include "xrCore/xrDebug_macros.h"
#include "IGame_Level.h"

class IGameObject;

class pure_relcase
{
private:
    int m_ID;

public:
    // The method to call is a type's, so that it is known when the call is compiled.
    template <auto Method>
    struct Calls
    {
    };

    template <typename class_type, void (class_type::*Method)(IGameObject*)>
    explicit pure_relcase(Calls<Method>)
    {
        R_ASSERT(g_pGameLevel);
        class_type* self = static_cast<class_type*>(this);
        g_pGameLevel->Objects.relcase_register(MakeDelegate<Method>(self), &m_ID);
    }
    virtual ~pure_relcase();
};

#endif // pure_relcaseH
