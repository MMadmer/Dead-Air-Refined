#include "StdAfx.h"
#include "creature/ai/monsters/control_manager.h"
#include "creature/ai/monsters/control_combase.h"
#include "creature/ai/monsters/basemonster/base_monster.h"
#include "alife/ai_trace.h"
#include "creature/ai/monsters/control_animation.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_movement.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "object/Entity.h"
#include "object/GameObject.h"

// Lain: added
#ifdef DEBUG
#include "base/debug_text_tree.h"
#endif

constexpr pcstr make_xrstr(ControlCom::EControlType e)
{
    switch (e)
    {
    case ControlCom::eControlMovement: return "eControlMovement";
    case ControlCom::eControlPath: return "eControlPath";
    case ControlCom::eControlDir: return "eControlDir";
    case ControlCom::eControlAnimation: return "eControlAnimation";
    case ControlCom::eControlSequencer: return "eControlSequencer";
    case ControlCom::eControlTripleAnimation: return "eControlTripleAnimation";
    case ControlCom::eControlJump: return "eControlJump";
    case ControlCom::eControlRotationJump: return "eControlRotationJump";
    case ControlCom::eControlRunAttack: return "eControlRunAttack";
    case ControlCom::eControlThreaten: return "eControlThreaten";
    case ControlCom::eControlAnimationBase: return "eControlAnimationBase";
    case ControlCom::eControlMovementBase: return "eControlMovementBase";
    case ControlCom::eControlPathBase: return "eControlPathBase";
    case ControlCom::eControlDirBase: return "eControlDirBase";
    case ControlCom::eControlCustom: return "eControlCustom";
    case ControlCom::eComCustom1: return "eComCustom1";
    case ControlCom::eComCriticalWound: return "eComCriticalWound";
    case ControlCom::eControllersCount: return "eControllersCount";
    default: return "eControlInvalid";
    }
}

CControl_Manager::CControl_Manager(CBaseMonster* obj)
{
    m_object = obj;

    m_animation = xr_new<CControlAnimation>();
    m_movement = xr_new<CControlMovement>();
    m_direction = xr_new<CControlDirection>();

    add(m_animation, ControlCom::eControlAnimation);
    add(m_direction, ControlCom::eControlDir);
    add(m_movement, ControlCom::eControlMovement);
}

CControl_Manager::~CControl_Manager()
{
    xr_delete(m_animation);
    xr_delete(m_direction);
    xr_delete(m_movement);
}

void CControl_Manager::init_external()
{
    // for (auto it = m_control_elems.begin(); it != m_control_elems.end(); ++it)
    //	it->second->init_external(this, m_object);
}

void CControl_Manager::load(LPCSTR section)
{
    init_external();

    for (CControl_Com* com : m_control_elems)
        if (com)
            com->load(section);
}
void CControl_Manager::reload(LPCSTR section)
{
    for (CControl_Com* com : m_control_elems)
        if (com)
            com->reload(section);
}

void CControl_Manager::reinit()
{
    // todo: make it simpler
    // reinit pure first, base second, custom third

    for (CControl_Com* com : m_control_elems)
        if (com && is_pure(com))
            com->reinit();

    for (CControl_Com* com : m_control_elems)
        if (com && is_base(com))
            com->reinit();

    for (CControl_Com* com : m_control_elems)
        if (com && !is_pure(com) && !is_base(com))
            com->reinit();

    // fill active elements
    m_active_count = 0;
    m_active_serials.fill(0);
    for (u32 type = 0; type < ControlCom::eControllersCount; ++type)
        if (m_control_elems[type])
            add_active(ControlCom::EControlType(type));
}

// A controller starts and stops others and itself: called are the ones that were active at the start and still are.
template <void (CControl_Com::*update)()>
void CControl_Manager::update_active()
{
    if (!m_object->g_Alive())
        return;

    const auto active = m_active;
    const u32 count = m_active_count;
    for (u32 i = 0; i < count; ++i)
        if (m_active_serials[active[i].type] == active[i].serial)
            (m_control_elems[active[i].type]->*update)();
}

void CControl_Manager::update_frame() { update_active<&CControl_Com::update_frame>(); }
void CControl_Manager::update_schedule() { update_active<&CControl_Com::update_schedule>(); }

ControlCom::EControlType CControl_Manager::com_type(CControl_Com* com)
{
    for (u32 type = 0; type < ControlCom::eControllersCount; ++type)
        if (com && m_control_elems[type] == com)
            return ControlCom::EControlType(type);

    return ControlCom::eControlInvalid;
}

void CControl_Manager::notify(ControlCom::EEventType event, ControlCom::IEventData* data)
{
    const xr_vector<CControl_Com*>& listeners = m_listeners[event];

    ++m_notifying;
    // The ones that begin to listen meanwhile are told as well.
    for (size_t i = 0; i < listeners.size(); ++i)
    {
        if (!listeners[i])
            continue;
        VERIFY(listeners[i]->cing());
        listeners[i]->cing()->on_event(event, data);
    }
    if (--m_notifying == 0 && m_listener_left)
        close_listeners();
}

void CControl_Manager::close_listeners()
{
    m_listener_left = false;
    for (xr_vector<CControl_Com*>& listeners : m_listeners)
    {
        for (size_t i = 0; i < listeners.size();)
        {
            if (listeners[i])
            {
                ++i;
                continue;
            }
            listeners[i] = listeners.back();
            listeners.pop_back();
        }
    }
}

//////////////////////////////////////////////////////////////////////////
// Messaging
//////////////////////////////////////////////////////////////////////////
void CControl_Manager::subscribe(CControl_Com* com, ControlCom::EEventType type) { m_listeners[type].push_back(com); }
void CControl_Manager::unsubscribe(CControl_Com* com, ControlCom::EEventType type)
{
    xr_vector<CControl_Com*>& listeners = m_listeners[type];
    const auto it = std::find(listeners.begin(), listeners.end(), com);
    if (it == listeners.end())
        return;

    if (m_notifying)
    {
        *it = nullptr;
        m_listener_left = true;
        return;
    }
    *it = listeners.back();
    listeners.pop_back();
}

ControlCom::IComData* CControl_Manager::data(CControl_Com* who, ControlCom::EControlType type)
{
    CControl_Com* target = m_control_elems[type];

    // get_capturer
    CControl_Com* capturer = target->ced()->capturer();
    if (capturer == who)
    {
        return target->ced()->data();
    }

    return nullptr;
}

// TODO: check construction of SControl_Element and check init in add-function
void CControl_Manager::add(CControl_Com* com, ControlCom::EControlType type)
{
    m_control_elems[type] = com;
    com->init_external(this, m_object);
}
void CControl_Manager::set_base_controller(CControl_Com* com, ControlCom::EControlType type)
{
    m_base_elems[type] = com;
}

void CControl_Manager::install_path_manager(CControlPathBuilder* pman) { m_path = pman; }
bool CControl_Manager::is_pure(CControl_Com* com) { return (com->cing() == nullptr); }
bool CControl_Manager::is_base(CControl_Com* com) { return (com->ced() == nullptr); }
bool CControl_Manager::is_locked(CControl_Com* com) { return (com->ced() && com->ced()->is_locked()); }
// capture
void CControl_Manager::capture(CControl_Com* com, ControlCom::EControlType type) // who, type
{
    CControl_Com* target = m_control_elems[type];

    // 1. Check if can capture
    CControl_Com* capturer = target->ced()->capturer();

#ifdef DEBUG
    if (capturer && !is_base(capturer))
    {
        if (CBaseMonster* p_monster = m_object)
        {
            debug::text_tree root_s;
            p_monster->add_debug_info(root_s);
            debug::log_text_tree(root_s);

            debug::text_tree& args_s = root_s.add_line("func_args");
            args_s.add_line("com", make_xrstr(com_type(com)));
            args_s.add_line("type", make_xrstr(type));
            args_s.add_line("target", make_xrstr(com_type(target)));
            args_s.add_line("capturer", make_xrstr(com_type(capturer)));
        }
    }

    VERIFY(!capturer || is_base(capturer));
#endif

    if (AiTrace::tracing())
        AiTrace::put(AiTrace::Event::Capture, m_object->ID(), type, com_type(com));
    if (target->is_active())
    {
        target->ced()->on_release();
        // if there is base capturer - stop control com
        if (capturer)
            capturer->cing()->on_stop_control(type);
    }

    // 3.
    target->ced()->set_capturer(com);

    // 4.
    target->ced()->on_capture();

    // 5.
    com->cing()->on_start_control(type);
}

bool CControl_Manager::check_capturer(CControl_Com* com, ControlCom::EControlType type)
{
    CControl_Com* target = m_control_elems[type];
    CControl_Com* capturer = target->ced()->capturer();
    return (capturer == com);
}

CControl_Com* CControl_Manager::get_capturer(ControlCom::EControlType type)
{
    CControl_Com* target = m_control_elems[type];
    if (!target || !target->ced())
    {
        return nullptr;
    }

    return target->ced()->capturer();
}

void CControl_Manager::release(CControl_Com* com, ControlCom::EControlType type) // who, type
{
    CControl_Com* target = m_control_elems[type];
#ifdef DEBUG
    CControl_Com* capturer = target->ced()->capturer();
    VERIFY(capturer == com);
#endif

    if (AiTrace::tracing())
        AiTrace::put(AiTrace::Event::Release, m_object->ID(), type, com_type(com));
    // select new capture if there is a base controller
    if (CControl_Com* base = m_base_elems[type])
    {
        com->cing()->on_stop_control(type);
        target->ced()->set_capturer(nullptr);

        capture(base, type);
    }
    else
    {
        // if active - finalize
        if (target->is_active())
        {
            target->ced()->on_release();
            deactivate(type);
        }

        com->cing()->on_stop_control(type);
        target->ced()->set_capturer(nullptr);
    }
}

void CControl_Manager::capture_pure(CControl_Com* com)
{
    capture(com, ControlCom::eControlPath);
    capture(com, ControlCom::eControlAnimation);
    capture(com, ControlCom::eControlMovement);
    capture(com, ControlCom::eControlDir);
}

void CControl_Manager::release_pure(CControl_Com* com)
{
    release(com, ControlCom::eControlPath);
    release(com, ControlCom::eControlAnimation);
    release(com, ControlCom::eControlMovement);
    release(com, ControlCom::eControlDir);
}

void CControl_Manager::activate(ControlCom::EControlType type)
{
    m_control_elems[type]->set_active();
    add_active(type);
    m_object->on_activate_control(type);
}
void CControl_Manager::deactivate(ControlCom::EControlType type)
{
    m_control_elems[type]->set_active(false);
    remove_active(type);
}
void CControl_Manager::deactivate(CControl_Com* com) { deactivate(com_type(com)); }
bool CControl_Manager::is_captured(ControlCom::EControlType type)
{
    CControl_Com* capturer = m_control_elems[type]->ced()->capturer();
    if (!capturer || is_base(capturer))
        return false;

    return true;
}

bool CControl_Manager::is_captured_pure()
{
    return (is_captured(ControlCom::eControlPath) || is_captured(ControlCom::eControlAnimation) ||
        is_captured(ControlCom::eControlMovement) || is_captured(ControlCom::eControlDir));
}

void CControl_Manager::lock(CControl_Com* com, ControlCom::EControlType type)
{
    VERIFY(is_pure(m_control_elems[type]));
    VERIFY(m_control_elems[type]->ced()->capturer() == com);

    m_control_elems[type]->ced()->set_locked();

    // it's now locked so remove from active list
    remove_active(type);
}

void CControl_Manager::unlock(CControl_Com* com, ControlCom::EControlType type)
{
    VERIFY(is_pure(m_control_elems[type]));
    VERIFY(m_control_elems[type]->ced()->capturer() == com);

    m_control_elems[type]->ced()->set_locked(false);

    // it's unlocked so add to active list
    add_active(type);
}

void CControl_Manager::path_stop(CControl_Com* com)
{
    SControlPathBuilderData* ctrl_path = (SControlPathBuilderData*)data(com, ControlCom::eControlPath);
    VERIFY(ctrl_path);
    ctrl_path->enable = false;
}

void CControl_Manager::move_stop(CControl_Com* com)
{
    SControlMovementData* ctrl_move = (SControlMovementData*)data(com, ControlCom::eControlMovement);
    // data() legitimately returns null when com is not the current capturer.
    if (!ctrl_move)
        return;
    ctrl_move->velocity_target = 0;
    ctrl_move->acc = flt_max;
}
void CControl_Manager::dir_stop(CControl_Com* com)
{
    SControlDirectionData* ctrl_dir = (SControlDirectionData*)data(com, ControlCom::eControlDir);
    if (!ctrl_dir)
        return;
    ctrl_dir->heading.target_speed = 0;
}

bool CControl_Manager::check_start_conditions(ControlCom::EControlType type)
{
    return m_control_elems[type]->check_start_conditions();
}

bool CControl_Manager::build_path_line(CControl_Com* com, const Fvector& target, u32 node, u32 vel_mask)
{
#ifdef DEBUG
    CControl_Com* path = m_control_elems[ControlCom::eControlPath];
    VERIFY(com == path->ced()->capturer());
#endif
    return path_builder().build_special(target, node, vel_mask);
}

void CControl_Manager::add_active(ControlCom::EControlType type)
{
    CControl_Com* com = m_control_elems[type];
    if (!com->is_active() || is_locked(com) || m_active_serials[type])
        return;
    if (++m_last_serial == 0)
        ++m_last_serial;
    m_active_serials[type] = m_last_serial;
    m_active[m_active_count++] = {type, m_last_serial};
}

void CControl_Manager::remove_active(ControlCom::EControlType type)
{
    if (!m_active_serials[type])
        return;
    m_active_serials[type] = 0;
    const auto end = m_active.begin() + m_active_count;
    m_active_count = u32(std::remove_if(m_active.begin(), end,
        [type](const Activation& activation) { return activation.type == type; }) - m_active.begin());
}

// Lain: made secure
#ifdef DEBUG

void CControl_Manager::add_debug_info(debug::text_tree& root_s)
{
    for (u32 type = 0; type < ControlCom::eControllersCount; ++type)
    {
        CControl_Com* com = m_control_elems[type];
        if (!com || !com->is_inited())
            continue;

        debug::text_tree& con_s = root_s.add_line(make_xrstr(ControlCom::EControlType(type)), com->is_active());

        if (CControl_ComControlled* controlled = com->ced())
        {
            con_s.add_line("Capturer", controlled->capturer() ? make_xrstr(com_type(controlled->capturer())) : "-");
            con_s.add_line("Locked", controlled->is_locked());
        }
        else
        {
            con_s.add_line("IsBase", "-");
        }
    }
}
#endif // DEBUG
