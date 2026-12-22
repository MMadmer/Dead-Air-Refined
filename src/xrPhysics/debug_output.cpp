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
    // virtual	void DBG_RenderUpdate( )												=0;
    void DBG_OpenCashedDraw() override {}
    void DBG_ClosedCashedDraw(u32 remove_time) override {}
    // virtual	void DBG_DrawPHAbstruct( SPHDBGDrawAbsract*	a )							=0;
    void DBG_DrawPHObject(const CPHObject* obj) override {}
    void DBG_DrawContact(const dContact& c) override {}
    void DBG_DrawTri(CDB::RESULT* T, u32 c) override {}
    void DBG_DrawTri(CDB::TRI* T, const Fvector* V_verts, u32 c) override {}
    void DBG_DrawLine(const Fvector& p0, const Fvector& p1, u32 c) override {}
    void DBG_DrawAABB(const Fvector& center, const Fvector& AABB, u32 c) override {}
    void DBG_DrawOBB(const Fmatrix& m, const Fvector h, u32 c) override {}
    void DBG_DrawPoint(const Fvector& p, float size, u32 c) override {}
    void DBG_DrawMatrix(const Fmatrix& m, float size, u8 a = 255) override {}
    // virtual	void DBG_DrawRotationX( const Fmatrix &m, float ang0, float ang1, float size, u32 ac, bool solid =
    // false,
    // u32 tessel = 7 ) = 0;
    // virtual	void DBG_DrawRotationY( const Fmatrix &m, float ang0, float ang1, float size, u32 ac, bool solid =
    // false,
    // u32 tessel = 7 ) = 0;
    // virtual	void DBG_DrawRotationZ( const Fmatrix &m, float ang0, float ang1, float size, u32 ac, bool solid =
    // false,
    // u32 tessel = 7 ) = 0;
    void _cdecl DBG_OutText(LPCSTR s, ...) override {}
    // virtual	void DBG_TextOutSet( float x, float y )									=0;
    // virtual	void DBG_TextSetColor( u32 color )										=0;
    // virtual	void DBG_DrawBind( IGameObject &O )											=0;
    // virtual	void DBG_PhysBones( IGameObject &O )										=0;
    // virtual	void DBG_DrawBones( IGameObject &O )										=0;
    void DBG_DrawFrameStart() override {}
    void PH_DBG_Render() override {}
    void PH_DBG_Clear() override {}
    LPCSTR PH_DBG_ObjectTrackName() override { return "none"; }
    // virtual	bool			draw_frame								()=0;
    u32 tries_num;
    u32& dbg_tries_num() override { return tries_num; }
    u32 saved_tries_for_active_objects;
    u32& dbg_saved_tries_for_active_objects() override { return saved_tries_for_active_objects; }
    u32 total_saved_tries;
    u32& dbg_total_saved_tries() override { return total_saved_tries; }
    u32 reused_queries_per_step;
    u32& dbg_reused_queries_per_step() override { return reused_queries_per_step; }
    u32 new_queries_per_step;
    u32& dbg_new_queries_per_step() override { return new_queries_per_step; }
    u32 bodies_num;
    u32& dbg_bodies_num() override { return bodies_num; }
    u32 joints_num;
    u32& dbg_joints_num() override { return joints_num; }
    u32 islands_num;
    u32& dbg_islands_num() override { return islands_num; }
    u32 contacts_num;
    u32& dbg_contacts_num() override { return contacts_num; }
    float vel_collid_damage_to_display;
    float dbg_vel_collid_damage_to_display() override { return vel_collid_damage_to_display; }
    void DBG_ObjAfterPhDataUpdate(CPHObject* obj) override {}
    void DBG_ObjBeforePhDataUpdate(CPHObject* obj) override {}
    void DBG_ObjAfterStep(CPHObject* obj) override {}
    void DBG_ObjBeforeStep(CPHObject* obj) override {}
    void DBG_ObjeAfterPhTune(CPHObject* obj) override {}
    void DBG_ObjBeforePhTune(CPHObject* obj) override {}
    void DBG_ObjAfterCollision(CPHObject* obj) override {}
    void DBG_ObjBeforeCollision(CPHObject* obj) override {}
} dbg_output_empty;

IDebugOutput* ph_debug_output = &dbg_output_empty;
#endif
