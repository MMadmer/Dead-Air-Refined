#include "StdAfx.h"

#include "PHWorld.h"

#include "CollideClasses.h"
#include "PHCharacter.h"
#include "PHCommander.h"
#include "PHElement.h"
#include "PHShell.h"
#include "PHSimpleCalls.h"
#include "Solver/SolverWorld.h"
#include "console_vars.h"
#include "params.h"
#include "phvalide.h"
#ifdef DEBUG
#include "debug_output.h"
#endif

#include "xrCDB/xr_area.h"
#include "xrCore/Prof.h"
#include "xrEngine/GameFont.h"
#include "xrEngine/PerformanceAlert.hpp"
#include "xrEngine/device.h"

CPHWorld* ph_world = nullptr;

IPHWorld* physics_world() { return ph_world; }

void create_physics_world(CObjectSpace* os, IPhysicsObjects* objects)
{
    ph_world = xr_new<CPHWorld>();
    VERIFY(os);
    ph_world->Create(os, objects);
}

void destroy_physics_world()
{
    ph_world->Destroy();
    xr_delete(ph_world);
}

void destroy_object_space(CObjectSpace*& os) { xr_delete(os); }

CPHWorld::CPHWorld() = default;
CPHWorld::~CPHWorld() = default;

void CPHWorld::Create(CObjectSpace* os, IPhysicsObjects* objects)
{
    constexpr float fall_depth = 30.f; // under the level, before a thing is taken to be lost

    LoadParams();
    m_object_space = os;
    m_objects = objects;
    m_commander = std::make_unique<CPHCommander>();
    m_bodies = std::make_unique<Solver::World>(*os->GetStaticModel());
    m_bodies->set_gravity(Gravity());
    phBoundaries.set(os->GetBoundingVolume());
    phBoundaries.vMin.y -= fall_depth;
    forget_groups();
    SetStep(ph_console::ph_step_time);
}

void CPHWorld::Destroy()
{
    VERIFY(m_characters.empty() && m_ladders.empty());
    m_contact_events.clear();
    m_commander.reset();
#ifdef DEBUG
    debug_output().PH_DBG_Clear();
#endif
    m_bodies.reset();
}

void CPHWorld::SetStep(float s)
{
    fixed_step = s;
    m_frame_time = Device.fTimeDelta - iFloor(Device.fTimeDelta / fixed_step) * fixed_step;
}

float CPHWorld::FrameSeconds() const { return Device.fTimeDelta; }

void CPHWorld::SetGravity(float g)
{
    m_gravity = g;
    if (m_bodies)
        m_bodies->set_gravity(m_gravity);
}

void CPHWorld::level_changed(const Fbox& where) { m_bodies->level_changed(where); }

void CPHWorld::AddUpdateObject(CPHUpdateObject* object) { m_update_objects.push_back(object); }

void CPHWorld::RemoveUpdateObject(PH_UPDATE_OBJECT_I i)
{
    if (*i == *m_next_update)
        ++m_next_update;
    m_update_objects.erase(i);
}

CPHUpdateObject::CPHUpdateObject() { b_activated = false; }

void CPHUpdateObject::Activate()
{
    if (b_activated)
        return;
    ph_world->AddUpdateObject(this);
    b_activated = true;
}

void CPHUpdateObject::Deactivate()
{
    if (!b_activated)
        return;
    ph_world->RemoveUpdateObject(this);
    b_activated = false;
}

void CPHWorld::OnFrame()
{
    stats.FrameStart();
    stats.Whole.Begin();
    FrameStep(Device.fTimeDelta);
    stats.Whole.End();
    stats.FrameEnd();
}

void CPHWorld::FrameStep(float seconds)
{
    VERIFY(_valid(seconds));
    seconds *= phTimefactor;
#ifdef DEBUG
    if (debug_output().ph_dbg_draw_mask().test(phDbgDrawObjectStatistics))
    {
        static float dbg_iterations = 0.f;
        dbg_iterations = dbg_iterations * 0.9f + seconds / fixed_step * 0.1f;
        b_processing = true;
        debug_output().DBG_OutText("phys steps per frame %2.1f", dbg_iterations);
        b_processing = false;
    }
#endif
    m_frame_time += seconds;
    if (m_frame_time < fixed_step)
        return;
    const u32 steps = iFloor(m_frame_time / fixed_step);
    m_frame_time -= steps * fixed_step;
#ifdef DEBUG
    debug_output().DBG_DrawFrameStart();
    debug_output().DBG_DrawStatBeforeFrameStep();
#endif
    if (ph_console::g_bDebugDumpPhysicsStep && steps > 20)
        Msg("!!! TOO MANY PHYSICS STEPS PER FRAME = %d !!!", steps);

    b_processing = true;
    for (u32 i = 0; i < steps; ++i)
        Step();
    b_processing = false;
#ifdef DEBUG
    debug_output().DBG_DrawStatAfterFrameStep();
#endif
}

template <typename Take>
void CPHWorld::EachCharacter(Take take)
{
    for (CPHCharacter* const character : m_characters)
        if (character->IsEnabled())
            take(*character);
}

template <typename Update>
void CPHWorld::UpdateObjects(Update update)
{
    for (m_next_update = m_update_objects.begin(); m_update_objects.end() != m_next_update;)
    {
        CPHUpdateObject* object = *m_next_update;
        ++m_next_update;
        update(*object);
    }
}

// Those with a will of their own say first where they want to go; then all that moves does, each by what it meets.
void CPHWorld::Step()
{
    const Prof::Zone zone("physics: a step");
    VERIFY(b_processing);
    ++m_steps_num;

    stats.Characters.Begin();
    // Somebody may come up to one that rests.
    for (CPHCharacter* const character : m_characters)
        character->KeepApart();
    EachCharacter([](CPHCharacter& character) { character.Tune(); });
    EachCharacter([](CPHCharacter& character) { character.Go(); });
    stats.Characters.End();
    UpdateObjects([](CPHUpdateObject& object) { object.PhTune(fixed_step); });
    m_commander->update_threadsafety();

    stats.Core.Begin();
    StepBodies();
    stats.Core.End();

    stats.Characters.Begin();
    EachCharacter([](CPHCharacter& character) { character.Arrive(); });
    stats.Characters.End();
    UpdateObjects([](CPHUpdateObject& object) { object.PhDataUpdate(fixed_step); });
#ifdef DEBUG
    debug_output().dbg_bodies_num() = m_bodies->awake_count();
    debug_output().dbg_contacts_num() = u32(m_bodies->touches().size());
    if (debug_output().ph_dbg_draw_mask().test(phDbgDrawEnabledAABBS))
        EachCharacter([](CPHCharacter& character) {
            Fvector middle, half;
            character.Bounds().get_CD(middle, half);
            debug_output().DBG_DrawAABB(middle, half, color_xrgb(255, 0, 0));
        });
#endif
    tell_contacts();
}

void CPHWorld::StepBodies()
{
    m_bodies->step();
    m_contact_events.add(*m_bodies);
    const auto owner_of = [this](Solver::BodyId id) {
        return id == Solver::BodyId::none ? nullptr : static_cast<const SPHContactOwner*>(m_bodies->owner(id));
    };
    for (const Solver::Touch& touch : m_bodies->touches())
    {
#ifdef DEBUG
        if (debug_output().ph_dbg_draw_mask().test(phDbgDrawContacts))
            debug_output().DBG_DrawContact(touch.point, touch.normal, touch.depth);
#endif
        for (const Solver::BodyId id : {touch.first.body, touch.second.body})
            if (const SPHContactOwner* const owner = owner_of(id); owner && owner->character)
                owner->character->Meet(touch);
    }
    for (const Solver::BodyId id : m_bodies->changed_rest())
    {
        const SPHContactOwner* const owner = owner_of(id);
        if (!owner || !m_bodies->awake(id))
            continue;
        if (owner->element)
            owner->element->PHShell()->EnableObject();
        else if (owner->character)
            owner->character->Enable();
    }
}

// The step is over for those who listen: they may take bodies out of the world and bring new ones into it.
void CPHWorld::tell_contacts()
{
    const bool processing = std::exchange(b_processing, false);
    m_contact_events.tell();
    b_processing = processing;
}

void CPHWorld::NetRelcase(CPhysicsShell* s)
{
    CPHReqComparerHasShell c(s);
    m_commander->remove_calls_threadsafety(&c);

    UpdateObjects([s](CPHUpdateObject& object) { object.NetRelcase(s); });
}

void CPHWorld::AddCall(CPHCondition* c, CPHAction* a) { m_commander->add_call_threadsafety(c, a); }

void CPHWorld::DumpStatistics(IGameFont& font, IPerformanceAlert* alert)
{
    stats.FrameEnd();
    const float engine = Device.GetStats().EngineTotal.result;
    const float whole = stats.Whole.result;
    font.OutNext("Physics:      %2.2fms, %2.1f%%", whole, 100.0f * whole / engine);
    font.OutNext("- characters: %2.2fms, %u", stats.Characters.result, u32(m_characters.size()));
    font.OutNext("- solver:     %2.2fms, %u bodies", stats.Core.result, m_bodies->awake_count());
    if (alert && whole > 5.0f)
        alert->Print(font, "Physics   > 5ms:  %3.1f", whole);
}

#ifdef DEBUG
u16 CPHWorld::ObjectsNumber() { return u16(std::ranges::count_if(m_characters, &CPHCharacter::IsEnabled)); }

void CPHWorld::OnRender() { debug_output().PH_DBG_Render(); }
#endif
