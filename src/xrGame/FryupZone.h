#pragma once

#include "script_object.h"

class CFryupZone : public CScriptObject
{
    using inherited = CScriptObject;

public:
    CFryupZone();
    ~CFryupZone() override;

#ifdef DEBUG
    void OnRender() override;
#endif
};
