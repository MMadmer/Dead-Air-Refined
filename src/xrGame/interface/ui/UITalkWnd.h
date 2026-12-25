#pragma once
#include "interface/ui/UIDialogWnd.h"
#include "xrUICore/Static/UIStatic.h"
#include "xrUICore/Buttons/UIButton.h"
#include "xrUICore/EditBox/UIEditBox.h"
#include "xrUICore/Windows/UIFrameWindow.h"
#include "xrEngine/ObjectRef.h"
#include "player/PhraseDialog.h"
#include "xrUICore/UIMessages.h"

class CUIWindow;

class CActor;
class CInventoryOwner;
class CPhraseDialogManager;
class CUITalkDialogWnd;
///////////////////////////////////////
//
///////////////////////////////////////

class CUITalkWnd final : public CUIDialogWnd
{
private:
    using inherited = CUIDialogWnd;
    ref_sound m_sound;
    void PlaySnd(LPCSTR text);
    void StopSnd();

public:
    CUITalkWnd();

    IC bool playing_sound() { return !!m_sound._feedback(); }
    IC CInventoryOwner* OthersInvOwner() const { return m_pOthersInvOwner; };
    void InitTalkWnd();

    bool StopAnyMove() override { return true; }
    void PadHints(xr_vector<SPadHint>& hints) const override;
    void SendMessage(CUIWindow* pWnd, s16 msg, void* pData = nullptr) override;

    void Draw() override;
    void Update() override;

    void Show(bool status) override;

    void Stop(); // deffered
    void StopTalk();

    void UpdateQuestions();
    void NeedUpdateQuestions();
    //инициализации начального диалога собеседника
    void InitOthersStartDialog();
    bool OnKeyboardAction(int dik, EUIMessages keyboard_action) override;
    bool OnControllerAction(int axis, const ControllerAxisState& state, EUIMessages controller_action) override;
    void SwitchToTrade();
    void SwitchToUpgrade();
    void AddIconedMessage(LPCSTR caption, LPCSTR text, LPCSTR texture_name, LPCSTR templ_name);
    void AddIconedMessage(pcstr text, pcstr texture_name, Frect texture_rect, pcstr templ_name);

    pcstr GetDebugType() override { return "CUITalkWnd"; }

protected:
    //диалог
    void InitTalkDialog();
    void AskQuestion();

    void SayPhrase(const shared_str& phrase_id);

    // Функции добавления строк в листы вопросов и ответов
public:
    void AddQuestion(const shared_str& text, const shared_str& id, int number, bool b_finalizer);
    void AddAnswer(const shared_str& text, LPCSTR SpeakerName);
    bool b_disable_break;

protected:
    CUITalkDialogWnd* UITalkDialogWnd;

    ObjectRef<CActor> m_pActor;
    ObjectRef<CInventoryOwner> m_pOurInvOwner;
    CInventoryOwner* m_pOthersInvOwner;

    ObjectRef<CPhraseDialogManager> m_pOurDialogManager;
    CPhraseDialogManager* m_pOthersDialogManager;

    // The partner may be released in the middle of the talk (a script, an offline switch).
    ObjectWatch m_partner;
    void PartnerGone(IGameObject*);

    bool m_bNeedToUpdateQuestions;

    //текущий диалог, если NULL, то переходим в режим выбора темы
    DIALOG_SHARED_PTR m_pCurrentDialog;
    bool TopicMode();
    void ToTopicMode();
};
