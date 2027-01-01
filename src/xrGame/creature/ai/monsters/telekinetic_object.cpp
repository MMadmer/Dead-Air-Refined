#include "StdAfx.h"
#include "object/PhysicsShellHolder.h"
#include "creature/ai/monsters/telekinetic_object.h"
#include "object/carried_sounds.h"
#include "xrPhysics/PhysicsShell.h"
#include "xrPhysics/MathUtils.h"
#include "object/GameObject.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\flying_things.ltx
struct Lifting
{
    u32 lifted_for, thrown_for; // ms
    float spin, hover, hover_pull, thrown, dropped;

    void Read(const Tuning::Section& in)
    {
        in(lifted_for, "lifted_for");
        in(thrown_for, "thrown_for");
        in(spin, "spin");
        in(hover, "hover");
        in(hover_pull, "hover_pull");
        in(thrown, "throw");
        in(dropped, "dropped");
    }
};
const Tuning::Table<Lifting> g_lifting{"engine_telekinesis"};
} // namespace

CTelekineticObject::CTelekineticObject()
{
    state = TS_None;
    object = nullptr;
    telekinesis = nullptr;
    m_rotate = false;
}

CTelekineticObject::~CTelekineticObject() {}
bool CTelekineticObject::init(CTelekinesis* tele, CPhysicsShellHolder* obj, float s, float h, u32 ttk, bool rot)
{
    if (!can_activate(obj))
        return false;

    switch_state(TS_Raise);
    object = obj;
    telekinesis = tele;

    target_height = obj->Position().y + h;

    time_keep_started = 0;
    time_keep_updated = 0;
    time_to_keep = ttk;

    strength = s;

    time_fire_started = 0;

    m_rotate = rot;

    set_weight(false);

    return true;
}

void CTelekineticObject::set_weight(const bool weighs)
{
    if (object && object->m_pPhysicsShell)
        object->m_pPhysicsShell->set_ApplyByGravity(weighs, telekinesis);
}

void CTelekineticObject::set_sound(const ref_sound& snd_hold, const ref_sound& snd_throw)
{
    sound_hold.clone(snd_hold, st_Effect, sg_SourceType);
    sound_throw.clone(snd_throw, st_Effect, sg_SourceType);
}

void CTelekineticObject::raise_update()
{
    if (check_height() || check_raise_time_out())
        prepare_keep(); // начать удержание предмета
    else
    {
        if (m_rotate)
            rotate();
    }
}
void CTelekineticObject::keep_update()
{
    if (time_keep_elapsed())
        release();
}
void CTelekineticObject::fire_update()
{
    if (time_fire_elapsed())
        release();
}
void CTelekineticObject::update_state()
{
    switch (get_state())
    {
    case TS_Raise: raise_update(); break;
    case TS_Keep: keep_update(); break;
    case TS_Fire: fire_update(); break;
    case TS_None: break;
    }
}

void CTelekineticObject::switch_state(ETelekineticState new_state)
{
    u32 time = Device.dwTimeGlobal;

    switch (new_state)
    {
    case TS_Raise: time_raise_started = time; break;
    case TS_Keep: time_keep_started = time; break;
    case TS_Fire: time_fire_started = time; break;
    case TS_None: break;
    }
    state = new_state;
}
void CTelekineticObject::raise(float step)
{
    if (!object || !object->m_pPhysicsShell || !object->m_pPhysicsShell->isActive())
        return;

    step *= strength;

    Fvector dir;
    dir.set(0.f, 1.0f, 0.f);

    float elem_size = float(object->m_pPhysicsShell->get_ElementsNumber());
    dir.mul(elem_size * elem_size * strength);

    (object->m_pPhysicsShell->get_ElementByStoreOrder(0))->applyGravityAccel(dir);

    update_hold_sound();
}

void CTelekineticObject::prepare_keep()
{
    switch_state(TS_Keep);
    time_keep_updated = 0;
}

bool CTelekineticObject::time_keep_elapsed()
{
    if (time_keep_started + time_to_keep < Device.dwTimeGlobal)
        return true;
    return false;
}

bool CTelekineticObject::time_fire_elapsed()
{
    if (time_fire_started + g_lifting->thrown_for < Device.dwTimeGlobal)
        return true;
    return false;
}

void CTelekineticObject::keep()
{
    if (!object || !object->m_pPhysicsShell || !object->m_pPhysicsShell->isActive())
        return;

    // проверить высоту
    float cur_h = object->Position().y;

    // установить dir в соответствие с текущей высотой
    Fvector dir;
    if (cur_h > target_height + g_lifting->hover)
        dir.set(0.f, -1.0f, 0.f);
    else if (cur_h < target_height + g_lifting->hover)
        dir.set(0.f, 1.0f, 0.f);
    else
    {
        dir.set(Random.randF(-1.0f, 1.0f), Random.randF(-1.0f, 1.0f), Random.randF(-1.0f, 1.0f));
        dir.normalize_safe();
    }

    dir.mul(g_lifting->hover_pull);

    (object->m_pPhysicsShell->get_ElementByStoreOrder(0))->applyGravityAccel(dir);

    // установить время последнего обновления
    time_keep_updated = Device.dwTimeGlobal;

    update_hold_sound();
}

void CTelekineticObject::release()
{
    if (!object || !object->m_pPhysicsShell || !object->m_pPhysicsShell->isActive())
        return;

    Fvector dir_inv;
    dir_inv.set(0.f, -1.0f, 0.f);

    // включить гравитацию
    set_weight(true);
    // приложить небольшую силу для того, чтобы объект начал падать
    object->m_pPhysicsShell->applyImpulse(dir_inv, g_lifting->dropped * object->m_pPhysicsShell->getMass());
    switch_state(TS_None);
}

void CTelekineticObject::fire_t(const Fvector& target, float time)
{
    switch_state(TS_Fire);

    if (!object || !object->m_pPhysicsShell || !object->m_pPhysicsShell->isActive())
        return;

    // включить гравитацию
    set_weight(true);

    Fvector transference;
    transference.sub(target, object->Position());
    TransferenceToThrowVel(transference, time, object->EffectiveGravity());
    object->m_pPhysicsShell->set_LinearVel(transference);

    if (sound_throw._handle())
        sound_throw.play_at_pos(object, object->Position());

    if (sound_hold._handle() && sound_hold._feedback())
        sound_hold.stop();
}
void CTelekineticObject::fire(const Fvector& target, float power)
{
    switch_state(TS_Fire);

    if (!object || !object->m_pPhysicsShell || !object->m_pPhysicsShell->isActive())
        return;

    // вычислить направление
    Fvector dir;
    dir.sub(target, object->Position());
    dir.normalize();

    // включить гравитацию
    set_weight(true);

    // выполнить бросок
    for (u32 i = 0; i < object->m_pPhysicsShell->get_ElementsNumber(); i++)
        object->m_pPhysicsShell->get_ElementByStoreOrder(u16(i))->applyImpulse(
            dir, power * g_lifting->thrown * object->m_pPhysicsShell->getMass() /
                object->m_pPhysicsShell->get_ElementsNumber());
};

bool CTelekineticObject::check_height()
{
    if (!object)
        return true;

    return (object->Position().y > target_height);
}
bool CTelekineticObject::check_raise_time_out()
{
    if (time_raise_started + g_lifting->lifted_for < Device.dwTimeGlobal)
        return true;

    return false;
}

void CTelekineticObject::enable()
{
    if (object->m_pPhysicsShell)
        object->m_pPhysicsShell->Enable();
}

void CTelekineticObject::rotate()
{
    if (!object || !object->m_pPhysicsShell || !object->m_pPhysicsShell->isActive())
        return;

    // вычислить направление
    Fvector dir;
    dir.random_dir();
    dir.normalize();

    object->m_pPhysicsShell->applyImpulse(dir, g_lifting->spin * object->m_pPhysicsShell->getMass());
}

bool CTelekineticObject::can_activate(CPhysicsShellHolder* obj) { return (obj && obj->m_pPhysicsShell); }
void CTelekineticObject::update_hold_sound()
{
    if (!sound_hold._handle() || sound_hold._feedback())
        return;
    sound_hold.play_at_pos(object, object->Position());
    carry_sound(sound_hold, *object);
}
