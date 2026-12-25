////////////////////////////////////////////////////////////////////////////
//	Module 		: ai_obstacle.h
//	Created 	: 02.04.2007
//  Modified 	: 06.04.2007
//	Author		: Dmitriy Iassenev
//	Description : ai obstacle class inline functions
////////////////////////////////////////////////////////////////////////////

#include "magic_box3.h"
#include "moving_objects.h"
#include "xrEngine/Feel_Touch.h"

#ifndef AI_OBSTACLE_H
#define AI_OBSTACLE_H

#include "moving_objects.h"
#include "magic_box3.h"

#include <atomic>

class CGameObject;

class ai_obstacle
{
public:
    using AREA = moving_objects::AREA;

private:
    enum
    {
        PLANE_COUNT = 6,
    };

private:
    using CPlanesArray = Fplane[PLANE_COUNT];

private:
    struct CPlanes
    {
        CPlanesArray m_planes;
    };

private:
    CGameObject* m_object;
    // Raised only after m_area and m_crc are built: lock-free readers trust them once it is up.
    std::atomic<bool> m_actual;
    AREA m_area;
    AREA m_danger_area;
    u32 m_crc;
    CPlanes m_box;
    MagicBox3 m_min_box;

private:
    IC bool inside(const Fvector& position, const float& radius) const;
    IC bool inside(const Fvector& position, const float& radius, const float& increment, const u32 step_count) const;
    void prepare_inside(const Fmatrix& matrix, Fvector& start, Fvector& dest);
    void correct_position(Fvector& position);
    void compute_impl();
    void add_area(const Fmatrix& box);
    void compute_locked();
    void compute();
    void compute_matrix(Fmatrix& result, const Fvector& additional);

public:
    IC ai_obstacle(CGameObject* object);
    IC const AREA& area();
    IC const AREA& danger_area();
    void on_move();
    IC bool inside(const u32& vertex_id) const;
    IC const u32& crc();
    float distance_to(const Fvector& position) const;
    IC const MagicBox3 min_box();
};

#include "ai_obstacle_inline.h"

#endif // AI_OBSTACLE_H
