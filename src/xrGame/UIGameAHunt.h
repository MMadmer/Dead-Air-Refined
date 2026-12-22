#pragma once

#include "UIGameCustom.h"
#include "UIGameTDM.h"

#include "ui/UIDialogWnd.h"
#include "ui/UISpawnWnd.h"

// refs
class CUIAHuntFragList;
class CUIAHuntPlayerList;
class game_cl_ArtefactHunt;
class CUIMessageBoxEx;

class CUIGameAHunt : public CUIGameTDM
{
private:
    game_cl_ArtefactHunt* m_game;
    using inherited = CUIGameTDM;

    CUIStatic* m_pReinforcementInidcator;

public:
    CUIMessageBoxEx* m_pBuySpawnMsgBox;

public:
    void SetClGame(game_cl_GameState* g) override;
    CUIGameAHunt();
    ~CUIGameAHunt() override;

    void Init(int stage) override;
    void UnLoad() override;
    void SetBuyMsgCaption(LPCSTR str);

    void SetReinforcementTimes(int curTime, int maxTime);

protected:
    CUIStatic* m_buy_msg_caption;
};
