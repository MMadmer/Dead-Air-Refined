#pragma once
#include "creature/action_planner.h"

class CUIMapWnd;
class CUICustomMap;
class CUILevelMap;

class CMapActionPlanner : public CActionPlanner<CUIMapWnd, true>
{
private:
    using inherited = CActionPlanner<CUIMapWnd, true>;

public:
    CMapActionPlanner();
    ~CMapActionPlanner() override;
    void setup(CUIMapWnd* object) override;
    LPCSTR object_name() const override;
};
