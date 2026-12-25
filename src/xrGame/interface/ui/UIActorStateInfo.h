////////////////////////////////////////////////////////////////////////////
//	Module 		: UIActorStateInfo.h
//	Created 	: 15.02.2008
//	Author		: Evgeniy Sokolov
//	Description : UI actor state window class
////////////////////////////////////////////////////////////////////////////

#include "xrUICore/Hint/UIHint.h"
#include "xrUICore/Windows/UIWindow.h"

#ifndef UI_ACTOR_STATE_INFO_H_INCLUDED
#define UI_ACTOR_STATE_INFO_H_INCLUDED

#include "base/alife_space.h"
#include "xrUICore/Hint/UIHint.h"

class CUIProgressBar;
class CUIProgressShape;
class CUIStatic;
class CUIFrameWindow;
class CUIXml;
class UI_Arrow;
class CInventoryOwner;
class CActor;

class ui_actor_state_item;

// The last dose a dosimeter measured, the actor's radiation (0..1) then, and when; below zero when
// none was. Dead Air tells the player his dose only when he measures it: the actor menu's radiation
// sign shows this, never the live value (dead_air_x64_dosimeter.script keeps it in the save).
namespace measured_dose
{
void set(float radiation, pcstr when);
float value();
}

class ui_actor_state_wnd final : public CUIWindow
{
private:
    using inherited = CUIWindow;

    enum EStateType
    {
        stt_stamina = 0,
        stt_health,
        stt_bleeding,
        stt_radiation,
        stt_armor,
        stt_main,
        stt_fire,
        stt_radia,
        stt_acid,
        stt_psi,
        stt_wound,
        stt_fire_wound,
        stt_shock,
        stt_power,
        stt_count
    };
    ui_actor_state_item* m_state[stt_count]{};
    UIHint* m_hint_wnd{};
    // the sticks the health and satiety bars show (see steady_sticks)
    float m_health_sticks{ -1.0f };
    float m_satiety_sticks{ -1.0f };
    // the dose the radiation sign's hint was made for
    float m_hint_dose{ -2.0f };

public:
    ui_actor_state_wnd() : CUIWindow(ui_actor_state_wnd::GetDebugType()) {}
    ~ui_actor_state_wnd() override;

    void init_from_xml(CUIXml& xml);
    void init_from_xml(CUIXml& xml, LPCSTR path);
    void UpdateActorInfo(CInventoryOwner* owner);

    void Draw() override;
    void Show(bool status) override;

    pcstr GetDebugType() override { return "ui_actor_state_wnd"; }

private:
    void update_round_states(EStateType stt_type, float initial, float max_power);
};

class ui_actor_state_item final : public UIHintWindow
{
    using inherited = UIHintWindow;

protected:
    CUIStatic* m_static{};
    CUIStatic* m_static2{};
    CUIStatic* m_static3{};
    CUIProgressBar* m_progress{};
    CUIProgressShape* m_sensor{};
    UI_Arrow* m_arrow{};
    UI_Arrow* m_arrow_shadow{};
    float m_magnitude;

public:
    ui_actor_state_item();

    void init_from_xml(CUIXml& xml, LPCSTR path, bool critical = true);
    void init_from_xml_plain(CUIXml& xml, LPCSTR path);

    bool set_text(float value); // 0..1
    bool set_progress(float value); // 0..1
    bool set_progress_shape(float value); // 0..1
    int set_arrow(float value); // 0..1
    bool show_static(bool status, u8 number = 1);

    pcstr GetDebugType() override { return "ui_actor_state_item"; }
}; // class ui_actor_state_item

#endif // UI_ACTOR_STATE_INFO_H_INCLUDED
