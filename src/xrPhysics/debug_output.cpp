#include "StdAfx.h"
#include "debug_output.h"
#ifdef DEBUG

static class DebugOutputEmptyImpl : public IDebugOutput
{
    Flags32 m1;
    Flags32 m2;

    const Flags32& ph_dbg_draw_mask() const override { return m1; };
    const Flags32& ph_dbg_draw_mask1() const override { return m2; }
    void DBG_DrawStatBeforeFrameStep() override {}
    void DBG_DrawStatAfterFrameStep() override {}
    void DBG_OpenCashedDraw() override {}
    void DBG_ClosedCashedDraw(u32 remove_time) override {}
    void DBG_DrawContact(const Fvector& point, const Fvector& normal, float depth) override {}
    void DBG_DrawLine(const Fvector& p0, const Fvector& p1, u32 c) override {}
    void DBG_DrawAABB(const Fvector& center, const Fvector& AABB, u32 c) override {}
    void DBG_DrawOBB(const Fmatrix& m, const Fvector h, u32 c) override {}
    void DBG_DrawPoint(const Fvector& p, float size, u32 c) override {}
    void DBG_DrawMatrix(const Fmatrix& m, float size, u8 a = 255) override {}
    void _cdecl DBG_OutText(LPCSTR s, ...) override {}
    void DBG_DrawFrameStart() override {}
    void PH_DBG_Render() override {}
    void PH_DBG_Clear() override {}
    LPCSTR PH_DBG_ObjectTrackName() override { return "none"; }
    u32 bodies_num;
    u32& dbg_bodies_num() override { return bodies_num; }
    u32 contacts_num;
    u32& dbg_contacts_num() override { return contacts_num; }
} dbg_output_empty;

IDebugOutput* ph_debug_output = &dbg_output_empty;
#endif
