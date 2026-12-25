#pragma once

#include "script_game_object.h"
#include "GameObject.h"
#include "xrCDB/xr_collide_defs.h"
#include "xrEngine/Feel_Touch.h"

struct script_rq_result
{
    CScriptGameObject* O;
    float range;
    int element;
    // The material under the hit: a static triangle's, or the bone's of a dynamic object. The
    // names the community scripts read; empty / zero when the hit carries no material.
    pcstr material_name;
    u32 material_flags;
    float material_shoot_factor;

    script_rq_result()
    {
        O = nullptr;
        range = 0;
        element = 0;
        material_name = "";
        material_flags = 0;
        material_shoot_factor = 0.f;
    };

    void set(collide::rq_result& R);
};

// class for performing ray pick
struct CRayPick
{
    Fvector start_position;
    Fvector direction;
    float range;
    collide::rq_target flags;
    script_rq_result result;
    IGameObject* ignore;

    CRayPick();
    CRayPick(const Fvector& P, const Fvector& D, const float R, const collide::rq_target F, CScriptGameObject* I);

    void set_position(Fvector& P) { start_position = P; };
    void set_direction(Fvector& D) { direction = D; };
    void set_range(float R) { range = R; };
    void set_flags(collide::rq_target F) { flags = F; };
    void set_ignore_object(CScriptGameObject* I)
    {
        if (I) ignore = smart_cast<IGameObject*>(&(I->object()));
    }

    bool query();

    script_rq_result get_result() { return result; };
    CScriptGameObject* get_object() { return result.O; };
    float get_distance() { return result.range; };
    int get_element() { return result.element; };
};
