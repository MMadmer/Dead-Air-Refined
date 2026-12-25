#pragma once
#include <array>

#include "creature/ai/monsters/control_com_defs.h"

#include "creature/ai/monsters/control_animation.h"
#include "creature/ai/monsters/control_direction.h"
#include "creature/ai/monsters/control_path_builder.h"
#include "creature/ai/monsters/control_movement.h"

// Lain: added
#ifdef DEBUG
namespace debug
{
class text_tree;
}
#endif

class CBaseMonster;
class CControl_Com;

class CControl_Manager
{
    CBaseMonster* m_object;

    // By event. One that leaves while an event is told leaves an empty place, closed when the telling ends.
    std::array<xr_vector<CControl_Com*>, ControlCom::eEventsCount> m_listeners;
    u32 m_notifying = 0;
    bool m_listener_left = false;

    // contains all available controllers, by type
    using CONTROLLERS = std::array<CControl_Com*, ControlCom::eControllersCount>;
    CONTROLLERS m_control_elems{};
    CONTROLLERS m_base_elems{};

    // The controllers that are updated, in the order they became active.
    struct Activation
    {
        ControlCom::EControlType type;
        u32 serial;
    };
    std::array<Activation, ControlCom::eControllersCount> m_active;
    u32 m_active_count = 0;
    std::array<u32, ControlCom::eControllersCount> m_active_serials{}; // by type, 0 when it is not updated
    u32 m_last_serial = 0;

    CControlAnimation* m_animation;
    CControlDirection* m_direction;
    CControlMovement* m_movement;
    CControlPathBuilder* m_path;

public:
    CControl_Manager(CBaseMonster*);
    ~CControl_Manager();

    // common routines
    void init_external();
    void load(LPCSTR section);
    void reinit();
    void reload(LPCSTR section);
    void update_schedule();
    void update_frame();

    // event handling routines
    void notify(ControlCom::EEventType, ControlCom::IEventData*);
    void subscribe(CControl_Com*, ControlCom::EEventType);
    void unsubscribe(CControl_Com*, ControlCom::EEventType);

    // add new control block
    void add(CControl_Com*, ControlCom::EControlType);
    void set_base_controller(CControl_Com*, ControlCom::EControlType);

    // capturing/releasing
    void capture(CControl_Com*, ControlCom::EControlType); // who, type
    void release(CControl_Com*, ControlCom::EControlType); // who, type
    bool check_capturer(CControl_Com* com, ControlCom::EControlType type);

    // Lain: added
    CControl_Com* get_capturer(ControlCom::EControlType type);
    ControlCom::EControlType com_type(CControl_Com*);

    void capture_pure(CControl_Com*);
    void release_pure(CControl_Com*);

    void activate(ControlCom::EControlType type);
    void deactivate(ControlCom::EControlType type);
    void deactivate(CControl_Com*);

    void lock(CControl_Com*, ControlCom::EControlType);
    void unlock(CControl_Com*, ControlCom::EControlType);

    ControlCom::IComData* data(CControl_Com*, ControlCom::EControlType);

    CControlAnimation& animation() const { return (*m_animation); }
    CControlDirection& direction() const { return (*m_direction); }
    CControlPathBuilder& path_builder() const { return (*m_path); }
    CControlMovement& movement() const { return (*m_movement); }
    void install_path_manager(CControlPathBuilder*);

    bool is_captured(ControlCom::EControlType);
    bool is_captured_pure();

    // utilities

    void path_stop(CControl_Com*);
    void move_stop(CControl_Com*);
    void dir_stop(CControl_Com*);

    bool check_start_conditions(ControlCom::EControlType);

    // path buidler specials
    bool build_path_line(CControl_Com*, const Fvector& target, u32 node, u32 vel_mask);

// Lain: added
#ifdef DEBUG
    void add_debug_info(debug::text_tree& root_s);
#endif

private:
    bool is_pure(CControl_Com*);
    bool is_base(CControl_Com*);
    bool is_locked(CControl_Com*);
    void add_active(ControlCom::EControlType type);
    void remove_active(ControlCom::EControlType type);
    template <void (CControl_Com::*update)()>
    void update_active();
    void close_listeners();
};
