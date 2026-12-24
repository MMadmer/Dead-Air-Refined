#pragma once

#include "Common/Noncopyable.hpp"

#include "xrEngine/pure.h"

#include "ContactEvents.h"
#include "Physics.h"
#include "PHUpdateObject.h"
#include "IPHWorld.h"

#include "xrScriptEngine/ScriptExporter.hpp"

// refs
struct SGameMtlPair;
class CPHCommander;
class CPHCondition;
class CPHAction;
struct SPHNetState;
class CPHSynchronize;
using V_PH_WORLD_STATE = xr_vector<std::pair<CPHSynchronize*, SPHNetState>>;

// Where the bodies are.
SpatialIndex& physics_bodies();

class CPHMesh
{
    dGeomID Geom;

public:
    dGeomID GetGeom() { return Geom; }
    void Create(dSpaceID space, dWorldID world);
    void Destroy();
};

#define PHWORLD_SOUND_CACHE_SIZE 8

////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////
class CObjectSpace;
class CObjectList;
namespace Solver
{
class World;
}
class CPHWorld final : public IPHWorld,
                       private Noncopyable
{
private:
    PHWorldStatistics stats;
    u32 m_delay;
    u32 m_previous_delay;
    u32 m_reduce_delay;
    u32 m_update_delay_count;
    bool b_world_freezed;
    bool b_processing;
    bool b_exist;
    static const u32 update_delay = 1;
    ///	dSpaceID					Space														;

    CPHMesh Mesh;
    PH_OBJECT_STORAGE m_objects;
    PH_OBJECT_STORAGE m_freezed_objects;
    PH_UPDATE_OBJECT_STORAGE m_update_objects;
    PH_UPDATE_OBJECT_STORAGE m_freezed_update_objects;
    PH_UPDATE_OBJECT_I m_next_update; // of the pass over m_update_objects that goes on
    std::unique_ptr<Solver::World> m_bodies;
    CPHCommander* m_commander;
    CObjectSpace* m_object_space;
    CObjectList* m_level_objects;

public:
    xr_vector<ISpatial*> r_spatial;

public:
    u64 m_steps_num;

private:
    u16 m_steps_short_num;

public:
    double m_frame_sum;
    dReal m_previous_frame_time;
    bool b_frame_mark;
    dReal m_frame_time;
    float m_update_time;
    u16 disable_count;
    float m_gravity;

private:
    ContactCallbackFun* m_default_contact_shotmark;
    ContactCallbackFun* m_default_character_contact_shotmark;
    CPHContactEvents m_contact_events;

public:
    CPHWorld();
    ~CPHWorld() override;

    // The bodies of shells; characters live in the world of ODE.
    Solver::World& Bodies() { return *m_bodies; }
    void level_changed(const Fbox& where) override;
    IC bool Exist() { return b_exist; }
    void Create(CObjectSpace* os, CObjectList* lo);
    void SetGravity(float g) override;
    IC float Gravity() override { return m_gravity; }
    void AddObject(CPHObject* object);
    void AddUpdateObject(CPHUpdateObject* object);
    void RemoveObject(PH_OBJECT_I i);
    void RemoveUpdateObject(PH_UPDATE_OBJECT_I i);
    dGeomID GetMeshGeom() { return Mesh.GetGeom(); }
    void SetStep(float s) override;
    void Destroy();
    IC float FrameTime(bool frame_mark) { return b_frame_mark == frame_mark ? m_frame_time : m_previous_frame_time; }
    void FrameStep(float seconds) override;
    void Step();
    void StepTouch();
    void CutVelocity(float l_limit, float a_limit);
    void GetState(V_PH_WORLD_STATE& state);
    void Freeze();
    void UnFreeze();
    void AddFreezedObject(CPHObject* obj);
    void RemoveFreezedObject(PH_OBJECT_I i);
    bool IsFreezed();
    IC bool Processing() override { return b_processing; }
    u32 CalcNumSteps(u32 dTime) override;
    u16 ObjectsNumber();
    u16 UpdateObjectsNumber();
    IC u16 StepsShortCnt() { return m_steps_short_num; }
    u64& StepsNum() override { return m_steps_num; }
    float FrameTime() override { return m_frame_time; }
    // How far the frame is between the two last steps.
    float FramePart() const { return m_frame_time / fixed_step; }
    ContactCallbackFun* default_contact_shotmark() { return m_default_contact_shotmark; }
    ContactCallbackFun* default_character_contact_shotmark() { return m_default_character_contact_shotmark; }
    void set_default_contact_shotmark(ContactCallbackFun* f) override { m_default_contact_shotmark = f; }
    void set_default_character_contact_shotmark(ContactCallbackFun* f) override { m_default_character_contact_shotmark = f; }
    CPHContactEvents& contact_events() { return m_contact_events; }
    void tell_contacts();
    void NetRelcase(CPhysicsShell* s);
    CObjectSpace& ObjectSpace()
    {
        VERIFY(m_object_space);
        return *m_object_space;
    }
    CObjectList& LevelObjects()
    {
        VERIFY(m_level_objects);
        return *m_level_objects;
    }

	void AddCall(CPHCondition* c, CPHAction* a) override;

#ifdef DEBUG
    void OnRender() override;
#endif
    void OnFrame() override;
    const PHWorldStatistics& GetStats() override { return stats; }
    void DumpStatistics(class IGameFont& font, class IPerformanceAlert* alert) override;

private:
    void StepNumIterations(int num_it) override;
    void StepBodies();
    // An object may take itself or others out of the world while it is updated.
    template <typename Update>
    void UpdateObjects(Update update);

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION();
};

extern CPHWorld* ph_world;
IC CPHWorld& inl_ph_world() { return *ph_world; }
