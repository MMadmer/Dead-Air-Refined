#pragma once

#include "UIGameMP.h"

class CUIDMPlayerList;
class CUIDMStatisticWnd;
class CUISkinSelectorWnd;
class game_cl_Deathmatch;
class CUIMoneyIndicator;
class CUIRankIndicator;
class UIVoteStatusWnd;
class UITeamPanels;

class CUIGameDM : public UIGameMP
{
private:
    game_cl_Deathmatch* m_game;
    using inherited = UIGameMP;

protected:
    enum : u32
    {
        flShowFragList = (1 << 1),
    };

    UITeamPanels* m_pTeamPanels;

    CUIStatic* m_time_caption;
    CUIStatic* m_spectrmode_caption;
    CUIStatic* m_spectator_caption;
    CUIStatic* m_pressjump_caption;
    CUIStatic* m_pressbuy_caption;
    CUIStatic* m_round_result_caption;
    CUIStatic* m_force_respawn_time_caption;
    CUIStatic* m_demo_play_caption;
    CUIStatic* m_warm_up_caption;

    CUIMoneyIndicator* m_pMoneyIndicator;
    CUIRankIndicator* m_pRankIndicator;
    CUIStatic* m_pFragLimitIndicator;
    UIVoteStatusWnd* m_voteStatusWnd;

public:
    CUIGameDM();
    ~CUIGameDM() override;

    void SetClGame(game_cl_GameState* g) override;
    void Init(int stage) override;
    void UnLoad() override;
    void Render() override;
    void OnFrame() override;

    void SetRank(s16 team, u8 rank);

    void ChangeTotalMoneyIndicator(LPCSTR newMoneyString) override;
    void DisplayMoneyChange(LPCSTR deltaMoney) override;
    void DisplayMoneyBonus(KillMessageStruct* bonus) override;
    virtual void SetFraglimit(int local_frags, int fraglimit);

    void SetTimeMsgCaption(LPCSTR str);
    void SetSpectrModeMsgCaption(LPCSTR str);
    void SetSpectatorMsgCaption(LPCSTR str);
    void SetPressJumpMsgCaption(LPCSTR str);
    void SetPressBuyMsgCaption(LPCSTR str);
    void SetRoundResultCaption(LPCSTR str);
    void SetForceRespawnTimeCaption(LPCSTR str);
    void SetDemoPlayCaption(LPCSTR str);
    void SetWarmUpCaption(LPCSTR str);

    void SetVoteMessage(LPCSTR str);
    void SetVoteTimeResultMsg(LPCSTR str);

    void UpdateTeamPanels();

    void ShowFragList(bool bShow);
    void ShowPlayersList(bool bShow);
};
