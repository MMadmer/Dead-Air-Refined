#pragma once

#define AXIS_X (1 << 0)
#define AXIS_Y (1 << 1)
#define AXIS_Z (1 << 2)

// параметры движения характерные для конкретной оси в боне
struct bonesAxis
{
    float cur_yaw;
    float target_yaw;
    float r_speed;
    float dist_yaw; // необходимо лишь для определения текущей скорости по оси
};

// бона с параметрами движения по осям
struct bonesBone
{
    u16 bone{BI_NONE};
    bonesAxis params;
    u8 axis;

    void Set(u16 b, u8 a, float ty, float cy, float r_s);
    bool NeedTurn(); // необходим поворот по оси p_axis?
    void Turn(u32 dt); // выполнить поворот по оси p_axis
    [[nodiscard]] Fmatrix Rotation() const;
};

// управление движениями костей
class bonesManipulation
{
    xr_vector<bonesBone> m_Bones;
    u32 freeze_time;

    bool in_return_state; // если идёт возврат к исходному положению
    u32 time_started;
    u32 time_last_update;
    u32 time_last_delta;

    bool bActive;

public:
    void Reset();

    void AddBone(u16 bone, u8 axis_used);
    void SetMotion(u16 bone, u8 axis_used, float target_yaw, float r_speed, u32 t);

    // Turns every bone, once a frame.
    void Update(u32 cur_time);
    // What all the axes of the bone turn it by.
    [[nodiscard]] Fmatrix Rotation(u16 bone) const;
    bool IsActive() { return bActive; }
    bool IsReturn() { return in_return_state; }
    bonesAxis& GetBoneParams(u16 bone, u8 axis_used);
};
