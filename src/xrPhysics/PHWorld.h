#pragma once

#include "Common/Noncopyable.hpp"

#include "ContactEvents.h"
#include "IPHWorld.h"
#include "PHUpdateObject.h"
#include "PhysicsCommon.h"

#include "xrCore/FrameClock.h"
#include "xrCore/FTimer.h"
#include "xrScriptEngine/ScriptExporter.hpp"

#include <memory>

class CObjectSpace;
class CPHAction;
class CPHCharacter;
class CPHCommander;
class CPHCondition;
class CPHLadder;
namespace Solver
{
class World;
}

// The physics of a level: the bodies in the solver, those who lead bodies of their own among them, and what the game
// does with all of it from step to step.
class CPHWorld final : public IPHWorld,
                       private Noncopyable
{
    struct Statistics
    {
        CStatTimer Characters;
        CStatTimer Core; // the solver
        CStatTimer Whole;

        Statistics() { FrameStart(); }
        void FrameStart()
        {
            Characters.FrameStart();
            Core.FrameStart();
            Whole.FrameStart();
        }
        void FrameEnd()
        {
            Characters.FrameEnd();
            Core.FrameEnd();
            Whole.FrameEnd();
        }
    };

    Statistics stats;
    std::unique_ptr<Solver::World> m_bodies;
    std::unique_ptr<CPHCommander> m_commander;
    CPHContactEvents m_contact_events;
    // In the order they came in: a step takes them one after the other.
    xr_vector<CPHCharacter*> m_characters;
    xr_vector<CPHLadder*> m_ladders;
    PH_UPDATE_OBJECT_STORAGE m_update_objects;
    PH_UPDATE_OBJECT_I m_next_update; // of the pass over m_update_objects that goes on

    CObjectSpace* m_object_space{};
    IPhysicsObjects* m_objects{};
    const FrameTimes* m_times{};
    ContactCallbackFun* m_default_contact_shotmark{};
    ContactCallbackFun* m_default_character_contact_shotmark{};

    u64 m_steps_num{};
    float m_frame_time{}; // since the last step
    float m_gravity{default_world_gravity};
    bool b_processing{};

public:
    CPHWorld();
    ~CPHWorld() override;

    void Create(CObjectSpace* os, IPhysicsObjects* objects, const FrameTimes& times);
    void Destroy();

    Solver::World& Bodies() { return *m_bodies; }
    void level_changed(const Fbox& where) override;
    void SetGravity(float g) override;
    float Gravity() override { return m_gravity; }

    void AddCharacter(CPHCharacter& character) { m_characters.push_back(&character); }
    void RemoveCharacter(CPHCharacter& character) { std::erase(m_characters, &character); }
    const xr_vector<CPHCharacter*>& Characters() const { return m_characters; }
    void AddLadder(CPHLadder& ladder) { m_ladders.push_back(&ladder); }
    void RemoveLadder(CPHLadder& ladder) { std::erase(m_ladders, &ladder); }
    const xr_vector<CPHLadder*>& Ladders() const { return m_ladders; }
    void AddUpdateObject(CPHUpdateObject* object);
    void RemoveUpdateObject(PH_UPDATE_OBJECT_I i);

    void SetStep(float s) override;
    void FrameStep(float seconds) override;
    void OnFrame() override;
    bool Processing() override { return b_processing; }
    u64 StepsNum() const override { return m_steps_num; }
    // How far the frame is between the two last steps.
    float FramePart() const { return m_frame_time / fixed_step; }
    const FrameTimes& Times() const { return *m_times; } // of the game's frame
    float FrameSeconds() const { return Times().fTimeDelta; }

    ContactCallbackFun* default_contact_shotmark() { return m_default_contact_shotmark; }
    ContactCallbackFun* default_character_contact_shotmark() { return m_default_character_contact_shotmark; }
    void set_default_contact_shotmark(ContactCallbackFun* f) override { m_default_contact_shotmark = f; }
    void set_default_character_contact_shotmark(ContactCallbackFun* f) override { m_default_character_contact_shotmark = f; }
    CPHContactEvents& contact_events() { return m_contact_events; }

    void NetRelcase(CPhysicsShell* s);
    void AddCall(CPHCondition* c, CPHAction* a) override;
    CObjectSpace& ObjectSpace()
    {
        VERIFY(m_object_space);
        return *m_object_space;
    }
    IPhysicsObjects& Objects()
    {
        VERIFY(m_objects);
        return *m_objects;
    }

    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert, float frame_ms) override;
#ifdef DEBUG
    u16 ObjectsNumber() override;
    u16 UpdateObjectsNumber() override { return m_update_objects.count(); }
    void OnRender() override;
#endif

private:
    void Step();
    void StepBodies();
    void tell_contacts();
    // The characters that move.
    template <typename Take>
    void EachCharacter(Take take);
    // An object may take itself or others out of the world while it is updated.
    template <typename Update>
    void UpdateObjects(Update update);

    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

extern CPHWorld* ph_world;
