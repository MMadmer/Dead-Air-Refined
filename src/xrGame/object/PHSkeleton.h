#include "object/PHDestroyableNotificate.h"

#ifndef PH_SKELETON_H
#define PH_SKELETON_H

#include "xrPhysics/PHDefs.h"
#include "object/struck_things.h"
#include "object/PHDestroyableNotificate.h"
class CPhysicsShellHolder;
class CSE_ALifePHSkeletonObject;
class CSE_Abstract;
class CSE_PHSkeleton;
class NET_Packet;
namespace gore
{
class Body;
class Stabs;
}
class CPHSkeleton : public CPHDestroyableNotificate
{
    bool b_removing;
    u32 m_existence_time{g_struck_things->piece_stays};
    u32 m_remove_time;
    PHSHELL_PAIR_VECTOR m_unsplited_shels;

    shared_str m_startup_anim;
    flags8 m_flags;

private:
    // Creating

    void Init();

    void ClearUnsplited();
    // Splitting

    void SpawnCopy();
    // Autoremove
    bool ReadyForRemove();
    void RecursiveBonesCheck(u16 id);

protected:
    void PHSplit();
    void UnsplitSingle(CPHSkeleton* SO);

    // What may come apart as flesh does has it from its spawn on (gore.h).
    xr_unique_ptr<gore::Body> m_gore;

protected:
    virtual CPhysicsShellHolder* PPhysicsShellHolder() = 0;
    virtual CPHSkeleton* PHSkeleton() { return this; }
    virtual void SpawnInitPhysics(CSE_Abstract* D) = 0;
    virtual void SaveNetState(NET_Packet& P);
    virtual void RestoreNetState(CSE_PHSkeleton* po);

    virtual void InitServerObject(CSE_Abstract* D); //
    virtual void CopySpawnInit();
    void RespawnInit(); // net_Destroy
    bool Spawn(CSE_Abstract* D); // net_spawn
    void Update(u32 dt); // shedule update
    void Load(LPCSTR section); // client load
public:
    void SetAutoRemove(u32 time);
    void SetNotNeedSave();
    IC bool IsRemoving() { return b_removing; }
    u32 DefaultExitenceTime() { return m_existence_time; }
    CPHSkeleton();
    virtual ~CPHSkeleton();
};

#endif
