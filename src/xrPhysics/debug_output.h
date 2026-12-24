#pragma once
#ifdef DEBUG
#include "xrCore/_flags.h"
#include "xrCore/xrDebug_macros.h"

// fwd. decl.
template <class T> struct _vector3;
using Fvector = _vector3<float>;
struct Fmatrix;

enum
{
    phDbgDrawContacts = 1 << 0,
    phDbgDrawEnabledAABBS = 1 << 1,
    phDbgDrawExplosionPos = 1 << 10,
    phDbgDrawObjectStatistics = 1 << 11,
    phDbgDrawMassCenters = 1 << 12,
    phDbgDrawDeathActivationBox = 1 << 14,
    phHitApplicationPoints = 1 << 15,
    phDbgDrawCarDynamics = 1 << 17,
    phDbgDrawCarPlots = 1 << 18,
    phDbgLadder = 1 << 19,
    phDbgDrawExplosions = 1 << 20,
    phDbgDrawCarAllTrnsm = 1 << 21,
    phDbgDrawZDisable = 1 << 22,
    phDbgAlwaysUseAiPhMove = 1 << 23,
    phDbgNeverUseAiPhMove = 1 << 24,
    phDbgDrawIKGoal = 1 << 27,
    phDbgCharacterControl = 1 << 29
};
/// ph_dbg_draw_mask1 ne pereputat by blin!
enum
{
    ph_m1_DbgTrackObject = 1 << 0,
    phDbgIKOff = 1 << 2,
    phDbgHitAnims = 1 << 3,
    phDbgDrawIKCollision = 1 << 7,
};

enum
{
    dbg_track_obj_blends_bp_0 = 1 << 0,
    dbg_track_obj_blends_bp_1 = 1 << 1,
    dbg_track_obj_blends_bp_2 = 1 << 2,
    dbg_track_obj_blends_bp_3 = 1 << 3,
    dbg_track_obj_blends_motion_name = 1 << 4,
    dbg_track_obj_blends_time = 1 << 5,
    dbg_track_obj_blends_ammount = 1 << 6,
    dbg_track_obj_blends_mix_params = 1 << 7,
    dbg_track_obj_blends_flags = 1 << 8,
    dbg_track_obj_blends_state = 1 << 9,
    dbg_track_obj_blends_dump = 1 << 10
};
class IDebugOutput
{
public:
    virtual const Flags32& ph_dbg_draw_mask() const = 0;
    virtual const Flags32& ph_dbg_draw_mask1() const = 0;

    virtual void DBG_DrawStatBeforeFrameStep() = 0;
    virtual void DBG_DrawStatAfterFrameStep() = 0;
    virtual void DBG_OpenCashedDraw() = 0;
    virtual void DBG_ClosedCashedDraw(u32 remove_time) = 0;
    virtual void DBG_DrawContact(const Fvector& point, const Fvector& normal, float depth) = 0;
    virtual void DBG_DrawLine(const Fvector& p0, const Fvector& p1, u32 c) = 0;
    virtual void DBG_DrawAABB(const Fvector& center, const Fvector& AABB, u32 c) = 0;
    virtual void DBG_DrawOBB(const Fmatrix& m, const Fvector h, u32 c) = 0;
    virtual void DBG_DrawPoint(const Fvector& p, float size, u32 c) = 0;
    virtual void DBG_DrawMatrix(const Fmatrix& m, float size, u8 a = 255) = 0;
    virtual void _cdecl DBG_OutText(LPCSTR s, ...) = 0;
    virtual void DBG_DrawFrameStart() = 0;
    virtual void PH_DBG_Render() = 0;
    virtual void PH_DBG_Clear() = 0;
    virtual LPCSTR PH_DBG_ObjectTrackName() = 0;

    virtual u32& dbg_bodies_num() = 0;
    virtual u32& dbg_contacts_num() = 0;
};

extern IDebugOutput* ph_debug_output;

IC IDebugOutput& debug_output()
{
    VERIFY(ph_debug_output);
    return *ph_debug_output;
}

#endif // DEBUG
