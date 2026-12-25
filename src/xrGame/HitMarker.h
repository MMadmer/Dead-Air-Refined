#pragma once

#include "xrEngine/ObjectRef.h"
#include "xrUICore/ui_defs.h"
#include "xrEngine/Feel_Touch.h"

#ifndef __XR_HITMARKER_H__
#define __XR_HITMARKER_H__

#include "Include/xrRender/FactoryPtr.h"
#include "xrUICore/ui_defs.h"
#include "Common/Noncopyable.hpp"
#include "xrCommon/xr_deque.h"
#include "xrEngine/ObjectRef.h"

class IUIShader;
class CUIStaticItem;
class CLAItem;
class CGrenade;

struct SHitMark
{
    CUIStaticItem* m_UIStaticItem;
    float m_StartTime;
    float m_HitDirection;
    const CLAItem* m_lanim;

    SHitMark(const ui_shader& sh, const Fvector& dir);
    ~SHitMark();
    bool IsActive();
    void UpdateAnim();
    void Draw(float dir);
};

struct SGrenadeMark
{
    ObjectRef<CGrenade> m_grenade; // empty once it has exploded or is gone: the mark fades
    CUIStaticItem* m_UIStaticItem;
    float m_LastTime;
    float m_Angle;
    const CLAItem* m_LightAnim;

    SGrenadeMark(const ui_shader& sh, CGrenade* grn);
    ~SGrenadeMark();

    bool IsActive() const;
    void Draw(float cam_dir);
    void Update(float angle);
};

class CHitMarker : private Noncopyable
{
public:
    FactoryPtr<IUIShader> hShader2;
    FactoryPtr<IUIShader> hShader_Grenade;

    using HITMARKS = xr_deque<SHitMark*>;
    using GRENADEMARKS = xr_deque<SGrenadeMark*>;

    HITMARKS m_HitMarks;
    GRENADEMARKS m_GrenadeMarks;

public:
    CHitMarker();
    ~CHitMarker();

    void Render();
    void Hit(const Fvector& dir);
    bool AddGrenade_ForMark(CGrenade* grn);
    void Update_GrenadeView(Fvector& pos_actor);

    void InitShader(LPCSTR tex_name);
    void InitShader_Grenade(LPCSTR tex_name);
};

#endif // __XR_HITMARKER_H__
