#include "stdafx.h"
#pragma hdrstop
#include "DetailManager.h"
#include "xrCDB/Intersect.hpp"
#include "xrMaterialSystem/GameMtlLib.h"
#include "da_grass_data.h"
#include "xrEngine/VoxelTerrain.h"

#ifdef DEBUG
#include "dxDebugRender.h"
#endif

#ifdef _EDITOR
#include "scene.h"
#include "sceneobject.h"
#include "utils/ETools/ETools.h"
#endif

namespace xray::render::RENDER_NAMESPACE
{
//--------------------------------------------------- Decompression
IC float Interpolate(float* base, u32 x, u32 y, u32 size)
{
    float f = float(size);
    float fx = float(x) / f;
    float ifx = 1.f - fx;
    float fy = float(y) / f;
    float ify = 1.f - fy;

    float c01 = base[0] * ifx + base[1] * fx;
    float c23 = base[2] * ifx + base[3] * fx;

    float c02 = base[0] * ify + base[2] * fy;
    float c13 = base[1] * ify + base[3] * fy;

    float cx = ify * c01 + fy * c23;
    float cy = ifx * c02 + fx * c13;
    return (cx + cy) / 2;
}

IC bool InterpolateAndDither(float* alpha255, u32 x, u32 y, u32 sx, u32 sy, u32 size, int dither[16][16])
{
    clamp(x, (u32)0, size - 1);
    clamp(y, (u32)0, size - 1);
    int c = iFloor(Interpolate(alpha255, x, y, size) + .5f);
    clamp(c, 0, 255);

    u32 row = (y + sy) % 16;
    u32 col = (x + sx) % 16;
    return c > dither[col][row];
}

#ifdef DEBUG
static void draw_obb(const Fmatrix& matrix, const u32& color)
{
    Fvector aabb[8];
    matrix.transform_tiny(aabb[0], Fvector().set(-1, -1, -1)); // 0
    matrix.transform_tiny(aabb[1], Fvector().set(-1, +1, -1)); // 1
    matrix.transform_tiny(aabb[2], Fvector().set(+1, +1, -1)); // 2
    matrix.transform_tiny(aabb[3], Fvector().set(+1, -1, -1)); // 3
    matrix.transform_tiny(aabb[4], Fvector().set(-1, -1, +1)); // 4
    matrix.transform_tiny(aabb[5], Fvector().set(-1, +1, +1)); // 5
    matrix.transform_tiny(aabb[6], Fvector().set(+1, +1, +1)); // 6
    matrix.transform_tiny(aabb[7], Fvector().set(+1, -1, +1)); // 7

    u16 aabb_id[12 * 2] = {0, 1, 1, 2, 2, 3, 3, 0, 4, 5, 5, 6, 6, 7, 7, 4, 1, 5, 2, 6, 3, 7, 0, 4};

    rdebug_render->add_lines(
        aabb, sizeof(aabb) / sizeof(Fvector), &aabb_id[0], sizeof(aabb_id) / (2 * sizeof(u16)), color);
}

bool det_render_debug = false;
#endif

//#define		DBG_SWITCHOFF_RANDOMIZE
void CDetailManager::cache_Decompress(Slot* S)
{
    VERIFY(S);
    Slot& D = *S;
    D.type = stReady;
    // New contents: rebuild the render lists at the next visibility pass, not up to 30 frames
    // later on the schedule a refresh of the still empty, pending slot had set.
    D.frame = 0;
    if (D.empty)
        return;

    DetailSlot& DS = QueryDB(D.sx, D.sz);

    // Select polygons
    Fvector bC, bD;
    D.vis.box.get_CD(bC, bD);

    xrc.box_query(CDB::OPT_FULL_TEST, g_pGameLevel->ObjectSpace.GetStaticModel(), bC, bD);
    const auto triCount = xrc.r_count();
    CDB::TRI* tris = g_pGameLevel->ObjectSpace.GetStaticTris();
    Fvector* verts = g_pGameLevel->ObjectSpace.GetStaticVerts();

    if (0 == triCount)
        return;

    // Where the voxel terrain is the ground, its material says whether anything grows there.
    const size_t own_tris = g_pGameLevel->ObjectSpace.GetStaticModel()->get_tris_count();
    const CVoxelTerrain& terrain = g_pGameLevel->Terrain;
    struct Ground
    {
        const vox_field* field;
        ~Ground() { vox_release(field); }
    } ground{terrain.Exists() ? terrain.Acquire() : nullptr};
    const auto barren = [&](const Fvector& p) {
        const float at[3] = {p.x, p.y - 0.02f, p.z};
        const u32 m = vox_material_at(ground.field, at);
        return m < terrain.Materials().size() && !(terrain.Materials()[m].flags & VOX_MATERIAL_GRASS);
    };

    // Build shading table
    float alpha255[dm_obj_in_slot][4];
    for (int i = 0; i < dm_obj_in_slot; i++)
    {
        alpha255[i][0] = 255.f * float(DS.palette[i].a0) / 15.f;
        alpha255[i][1] = 255.f * float(DS.palette[i].a1) / 15.f;
        alpha255[i][2] = 255.f * float(DS.palette[i].a2) / 15.f;
        alpha255[i][3] = 255.f * float(DS.palette[i].a3) / 15.f;
    }

    // Prepare to selection
    float density = ps_r__Detail_density;
    float jitter = density / 1.7f;
    u32 d_size = iCeil(dm_slot_size / density);
    svector<int, dm_obj_in_slot> selected;

    u32 p_rnd = D.sx * D.sz; // нужно для того чтобы убрать полосы(ряды)
    CRandom r_selection(0x12071980 ^ p_rnd);
    CRandom r_jitter(0x12071980 ^ p_rnd);
    CRandom r_yaw(0x12071980 ^ p_rnd);
    CRandom r_scale(0x12071980 ^ p_rnd);
    // The wave group of each blade, per slot like the rest, so a slot looks the same in every
    // session and after every re-decompression.
    CRandom r_wave(0x7A3C95E1 ^ p_rnd);

    // Prepare to actual-bounds-calculations
    Fbox Bounds;
    Bounds.invalidate();

    // Decompressing itself
    for (u32 z = 0; z <= d_size; z++)
    {
        for (u32 x = 0; x <= d_size; x++)
        {
// shift
#ifndef DBG_SWITCHOFF_RANDOMIZE
            u32 shift_x = r_jitter.randI(16);
            u32 shift_z = r_jitter.randI(16);
#else
            u32 shift_x = 8;
            u32 shift_z = 8;
#endif
            // Iterpolate and dither palette
            selected.clear();

#ifndef DBG_SWITCHOFF_RANDOMIZE
            if ((DS.id0 != DetailSlot::ID_Empty) &&
                InterpolateAndDither(alpha255[0], x, z, shift_x, shift_z, d_size, dither))
                selected.push_back(0);
            if ((DS.id1 != DetailSlot::ID_Empty) &&
                InterpolateAndDither(alpha255[1], x, z, shift_x, shift_z, d_size, dither))
                selected.push_back(1);
            if ((DS.id2 != DetailSlot::ID_Empty) &&
                InterpolateAndDither(alpha255[2], x, z, shift_x, shift_z, d_size, dither))
                selected.push_back(2);
            if ((DS.id3 != DetailSlot::ID_Empty) &&
                InterpolateAndDither(alpha255[3], x, z, shift_x, shift_z, d_size, dither))
                selected.push_back(3);
#else
            if ((DS.id0 != DetailSlot::ID_Empty))
                selected.push_back(0);
            if ((DS.id1 != DetailSlot::ID_Empty))
                selected.push_back(1);
            if ((DS.id2 != DetailSlot::ID_Empty))
                selected.push_back(2);
            if ((DS.id3 != DetailSlot::ID_Empty))
                selected.push_back(3);
#endif

            // Select
            if (selected.empty())
                continue;
#ifndef DBG_SWITCHOFF_RANDOMIZE
            u32 index;
            if (selected.size() == 1)
                index = selected[0];
            else
                index = selected[r_selection.randI(selected.size())];
#else
            u32 index = selected[0];
#endif

            const u32 object_id = DS.r_id(index);
            CDetail* Dobj = objects[object_id];
            // The blade classes are the blades' (da_grass_blades.cpp): the stock path keeps only the rest.
            // The season does not thin anything here: keep, height and burial are the shaders' (every
            // item exists, its draw decides), so a slot never has to decompress again for a new day.
            if (m_blades && da_grass_object_profile(*Dobj) >= 0)
                continue;
            SlotItem* ItemP = poolSI.create();
            SlotItem& Item = *ItemP;

            // Position (XZ)
            float rx = (float(x) / float(d_size)) * dm_slot_size + D.vis.box.vMin.x;
            float rz = (float(z) / float(d_size)) * dm_slot_size + D.vis.box.vMin.z;
            Fvector Item_P;

#ifndef DBG_SWITCHOFF_RANDOMIZE
            Item_P.set(rx + r_jitter.randFs(jitter), D.vis.box.vMax.y, rz + r_jitter.randFs(jitter));
#else
            Item_P.set(rx, D.vis.box.vMax.y, rz);
#endif

            // Position (Y)
            float y = D.vis.box.vMin.y - 5;
            Fvector dir;
            dir.set(0, -1, 0);

            // Terrain normal for the ground tilt - captured strictly from the triangle that WINS
            // the height test, not the last one tested, or the tuft aligns to a random surface.
            Fvector ground_n = {0.f, 1.f, 0.f};
            bool on_terrain = false;
            float r_u, r_v, r_range;
            for (size_t tid = 0; tid < triCount; tid++)
            {
                CDB::TRI& T = tris[xrc.r_begin()[tid].id];
                SGameMtl* mtl = GMLib.GetMaterialByIdx(T.material);
                if (mtl && mtl->Flags.test(SGameMtl::flPassable))
                    continue;

                Fvector Tv[3] = {verts[T.verts[0]], verts[T.verts[1]], verts[T.verts[2]]};
                if (CDB::TestRayTri(Item_P, dir, Tv, r_u, r_v, r_range, TRUE))
                {
                    if (r_range >= 0)
                    {
                        float y_test = Item_P.y - r_range;
                        if (y_test > y)
                        {
                            y = y_test;
                            on_terrain = size_t(xrc.r_begin()[tid].id) >= own_tris;
                            Fvector e1, e2;
                            e1.sub(Tv[1], Tv[0]);
                            e2.sub(Tv[2], Tv[0]);
                            ground_n.crossproduct(e1, e2);
                            const float m = ground_n.magnitude();
                            if (m > EPS)
                                ground_n.div(m);
                            else
                                ground_n.set(0.f, 1.f, 0.f);
                            if (ground_n.y < 0.f)
                                ground_n.invert();
                        }
                    }
                }
            }
            if (y < D.vis.box.vMin.y)
                continue;
            Item_P.y = y;
            if (on_terrain && barren(Item_P))
                continue;

// Angles and scale
#ifndef DBG_SWITCHOFF_RANDOMIZE
            Item.scale = r_scale.randF(Dobj->m_fMinScale * 0.5f, Dobj->m_fMaxScale * 0.9f) * ps_current_detail_height;
#else
            Item.scale = (Dobj->m_fMinScale * 0.5f + Dobj->m_fMaxScale * 0.9f) / 2;
// Item.scale	= 0.1f;
#endif
            // X-Form BBox
            Fmatrix mScale, mXform;
            Fbox ItemBB;

#ifndef DBG_SWITCHOFF_RANDOMIZE
            Item.mRotY.rotateY(r_yaw.randF(0, PI_MUL_2));
#else
            Item.mRotY.rotateY(0);
#endif

            // Ground correction: tilt the tuft to the terrain normal so slope grass stops standing
            // in a vertical comb. Capped at ~60 degrees to survive geometry spikes. Applied BEFORE
            // the translate and the BB transform, so shadow culling sees the real bounds.
            if (ground_n.y < 0.9995f)
            {
                if (ground_n.y < 0.5f)
                {
                    ground_n.y = 0.5f;
                    ground_n.normalize();
                }
                Fvector axis;
                axis.crossproduct(Fvector{0.f, 1.f, 0.f}, ground_n);
                const float axis_m = axis.magnitude();
                if (axis_m > EPS)
                {
                    axis.div(axis_m);
                    Fmatrix mTilt;
                    mTilt.rotation(axis, acosf(clampr(ground_n.y, -1.f, 1.f)));
                    Fmatrix mYaw = Item.mRotY;
                    Item.mRotY.mul_43(mTilt, mYaw);
                }
            }

            Item.mRotY.translate_over(Item_P);
            mScale.scale(Item.scale, Item.scale, Item.scale);
            mXform.mul_43(Item.mRotY, mScale);
            ItemBB.xform(Dobj->bv_bb, mXform);
            Bounds.merge(ItemBB);

#ifndef _EDITOR
#ifdef DEBUG
            if (det_render_debug)
                draw_obb(mXform, color_rgba(255, 0, 0, 255)); // Fmatrix().mul_43( mXform, Fmatrix().scale(5,5,5) )
#endif
#endif

// Color
/*
DetailPalette*	c_pal			= (DetailPalette*)&DS.color;
float gray255	[4];
gray255[0]						=	255.f*float(c_pal->a0)/15.f;
gray255[1]						=	255.f*float(c_pal->a1)/15.f;
gray255[2]						=	255.f*float(c_pal->a2)/15.f;
gray255[3]						=	255.f*float(c_pal->a3)/15.f;
*/
// float c_f						=	1.f;	//Interpolate		(gray255,x,z,d_size)+.5f;
// int c_dw						=	255;	//iFloor			(c_f);
// clamp							(c_dw,0,255);
// Item.C_dw						=	color_rgba		(c_dw,c_dw,c_dw,255);
            Item.c_hemi = DS.r_qclr(DS.c_hemi, 15);
            Item.c_sun = DS.r_qclr(DS.c_dir, 15);

//? hack: RGB = hemi
//? Item.c_rgb.add					(ps_r__Detail_rainbow_hemi*Item.c_hemi);

// Vis-sorting
#ifndef DBG_SWITCHOFF_RANDOMIZE
            if (!UseVS())
            {
                // Always still on CPU pipe
                Item.vis_ID = 0;
            }
            else
            {
                if (Dobj->m_Flags.is(DO_NO_WAVING))
                    Item.vis_ID = 0;
                else
                {
                    // 50/50 between the two wave groups (was 1/3 vs 2/3): with authored amplitudes
                    // live, the quieter second wave carrying half the field calms it visibly.
                    Item.vis_ID = r_wave.randI(1, 3);
                }
            }
#else
            Item.vis_ID = 0;
#endif
            // Save it
            D.G[index].items.emplace_back(ItemP);
        }
    }

    // Update bounds to more tight and real ones
    D.vis.clear();
    D.vis.box.set(Bounds);
    D.vis.box.getsphere(D.vis.sphere.P, D.vis.sphere.R);
}
} // namespace xray::render::RENDER_NAMESPACE
