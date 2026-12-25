#pragma once
#include "xrUICore/Static/UIStatic.h"
#include "object/HudSound.h"
#include "xrEngine/ObjectRef.h"

enum
{
    flVisObjNotValid = (1 << 0),
    flTargetLocked = (1 << 1),
};

struct SBinocVisibleObj
{
    SBinocVisibleObj() = default;

    ObjectRef<IGameObject> m_object;
    CUIStatic m_lt{ "left top" };
    CUIStatic m_lb{ "left bottom" };
    CUIStatic m_rt{ "right top" };
    CUIStatic m_rb{ "right bottom" };

    Frect cur_rect;

    float m_upd_speed;
    Flags8 m_flags;
    void create_default(u32 color);
    void Draw();
    void Update();
};

class CBinocularsVision
{
    using VIS_OBJECTS = xr_vector<SBinocVisibleObj*>;
    using VIS_OBJECTS_IT = VIS_OBJECTS::iterator;
    VIS_OBJECTS m_active_objects;

public:
    CBinocularsVision(const shared_str& sect);
    ~CBinocularsVision();
    void Update();
    void Draw();

protected:
    Fcolor m_frame_color;
    float m_rotating_speed;
    void Load(const shared_str& section);
    HUD_SOUND_COLLECTION m_sounds;
};
