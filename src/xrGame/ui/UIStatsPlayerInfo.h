#pragma once

#include "xrUICore/Windows/UIWindow.h"

struct game_PlayerState;
class CUIStatic;

struct PI_FIELD_INFO
{
    shared_str name;
    float width;
};

class CUIStatsPlayerInfo final : public CUIWindow
{
public:
    CUIStatsPlayerInfo(xr_vector<PI_FIELD_INFO>* info, CGameFont* pF, u32 text_col);
    ~CUIStatsPlayerInfo() override;

    pcstr GetDebugType() override { return "CUIStatsPlayerInfo"; }

    void SetInfo(game_PlayerState* pInfo);
    void InitPlayerInfo(Fvector2 pos, Fvector2 size);
    void Update() override;

protected:
    void AddField(float len, CGameFont* pF, u32 text_col, bool icon);
    const char* GetInfoByID(const char* id);
    game_PlayerState* m_pPlayerInfo;

    xr_vector<CUIStatic*> m_fields;
    xr_vector<PI_FIELD_INFO>* m_field_info;
    CGameFont* m_pF;
    u32 m_text_col;
    CUIStatic* m_pBackground;
};
