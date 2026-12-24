#pragma once
#ifndef __XR_COLLIDE_FORM_H__
#define __XR_COLLIDE_FORM_H__

#include "xrCDB/xr_collide_defs.h"
#include "xrCore/_obb.h"
#include "xrCore/_cylinder.h"
#include "xrCore/_sphere.h"
#include "xrCore/_plane.h"
#include "Common/math/Volume.h"

class IKinematics;
class Lock;

// t-defs
const u32 clGET_TRIS = (1 << 0);
const u32 clGET_BOXES = (1 << 1);
const u32 clGET_SPHERES = (1 << 2);
const u32 clQUERY_ONLYFIRST = (1 << 3); // stop if was any collision
const u32 clQUERY_TOPLEVEL = (1 << 4); // get only top level of model box/sphere
const u32 clQUERY_STATIC = (1 << 5); // static
const u32 clQUERY_DYNAMIC = (1 << 6); // dynamic
const u32 clCOARSE = (1 << 7); // coarse test (triangles vs obb)

struct clQueryTri
{
    Fvector p[3];
    const CDB::TRI* T;
};

struct clQueryCollision
{
    xr_vector<IGameObject*> objects; // affected objects
    xr_vector<clQueryTri> tris; // triangles (if queried)
    xr_vector<Fobb> boxes; // boxes/ellipsoids (if queried)
    xr_vector<Fvector4> spheres; // spheres (if queried)

    IC void Clear()
    {
        objects.clear();
        tris.clear();
        boxes.clear();
        spheres.clear();
    }
    IC void AddTri(const Fmatrix& m, const CDB::TRI* one, const Fvector* verts)
    {
        clQueryTri T;
        m.transform_tiny(T.p[0], verts[one->verts[0]]);
        m.transform_tiny(T.p[1], verts[one->verts[1]]);
        m.transform_tiny(T.p[2], verts[one->verts[2]]);
        T.T = one;
        tris.push_back(T);
    }
    IC void AddTri(const CDB::TRI* one, const Fvector* verts)
    {
        clQueryTri T;
        T.p[0] = verts[one->verts[0]];
        T.p[1] = verts[one->verts[1]];
        T.p[2] = verts[one->verts[2]];
        T.T = one;
        tris.push_back(T);
    }
    IC void AddBox(const Fmatrix& M, const Fbox& B)
    {
        Fobb box;
        Fvector c;
        B.getcenter(c);
        B.getradius(box.m_halfsize);

        Fmatrix T, R;
        T.translate(c);
        R.mul_43(M, T);

        box.xform_set(R);
        boxes.push_back(box);
    }
    IC void AddBox(const Fobb& B) { boxes.push_back(B); }
};

enum ECollisionFormType
{
    cftObject,
    cftShape
};

//----------------------------------------------------------------------
// Class : CXR_CFObject
// Purpose : stores collision form
//----------------------------------------------------------------------
class ICollisionForm
{
    friend class CObjectSpace;

protected:
    IGameObject* owner; // владелец
    u32 dwQueryID;

    Fbox bv_box; // (Local) BBox объекта
    Fsphere bv_sphere; // (Local) Sphere
private:
    ECollisionFormType m_type;

public:
    ICollisionForm(IGameObject* _owner, ECollisionFormType tp)
      : owner(_owner), m_type(tp)
    {
        bv_sphere.identity();
    }

    virtual ~ICollisionForm() = default;

    virtual bool _RayQuery(const collide::ray_defs& Q, collide::rq_results& R) = 0;

    IC IGameObject* Owner() const { return owner; }
    const Fbox& getBBox() const { return bv_box; }
    float getRadius() const { return bv_sphere.R; }
    const Fsphere& getSphere() const { return bv_sphere; }
    ECollisionFormType Type() const { return m_type; }
};

class CCF_Skeleton : public ICollisionForm
{
public:
    struct SElement
    {
        union
        {
            struct
            {
                Fmatrix b_IM; // world 2 bone xform
                Fvector b_hsize;
            };
            struct
            {
                Fsphere s_sphere;
            };
            struct
            {
                Fcylinder c_cylinder;
            };
        };
        u16 type{};
        u16 elem_id{ u16(-1) };
        // The bone has no volume in this pose (an animation scaled it away): it takes no hits until it has one again.
        bool collapsed{};

        SElement() = default;
        SElement(u16 id, u16 t) : type(t), elem_id(id) {}
        bool valid() const { return !collapsed && elem_id != u16(-1) && type; }
        void center(Fvector& center) const;
        void normal(const Fvector& point, Fvector& normal) const;
    };
    using ElementVec = xr_vector<SElement>;

private:
    u32 vis_stamp{};
    ElementVec elements;

    u32 m_built{}; // when the elements were taken from the pose
    u32 m_bounds_built{}; // when the bounds were

    void BuildState();
    void BuildTopLevel();
    // Under the form's lock, which it leaves while the pose of the moment is made: its maker may cast rays of its own.
    void TakePose(IKinematics& K, Lock& lock);
    const SElement* FindElement(u16 elem_id) const;

public:
    CCF_Skeleton(IGameObject* _owner);

    bool _RayQuery(const collide::ray_defs& Q, collide::rq_results& R) override;
    // The outward normal of the bone's shape at a point of its surface.
    bool _ElementNormal(u16 elem_id, const Fvector& point, Fvector& normal);
    const ElementVec& _GetElements() { return elements; }
    // The sphere around the body as it stands now, in the space of the object. Any thread may ask.
    [[nodiscard]] Fsphere take_sphere();
    // The shapes of the bones as they stand now. Leaves nothing in `to` when there are none.
    void take_shapes(ElementVec& to);
#ifdef DEBUG
    void _dbg_refresh();
#endif
};

// The outward normal of the object's shape a ray has met at a point: the way back along the ray where the form has no
// shapes of bones.
Fvector shape_normal(const IGameObject& object, u16 element, const Fvector& point, const Fvector& way);

class CCF_EventBox : public ICollisionForm
{
    Fplane Planes[6];

public:
    CCF_EventBox(IGameObject* _owner);

    bool _RayQuery(const collide::ray_defs& Q, collide::rq_results& R) override;

    bool Contact(IGameObject* O);
};

class CCF_Shape : public ICollisionForm
{
    Volume m_volume;

public:
    CCF_Shape(IGameObject* _owner, Volume volume);

    bool _RayQuery(const collide::ray_defs& Q, collide::rq_results& R) override;

    const Volume& volume() const { return m_volume; }
    // A point of the world in the space of the volume: objects turn and move, and never stretch.
    Fvector to_volume(const Fvector& point) const
    {
        const Fmatrix& place = owner->XFORM();
        Fvector way;
        way.sub(point, place.c);
        return { way.dotproduct(place.i), way.dotproduct(place.j), way.dotproduct(place.k) };
    }
    // The sphere is of the world.
    bool touches(const Fsphere& sphere) const { return m_volume.touches({ to_volume(sphere.P), sphere.R }); }
    // Whether the sphere round the object touches the volume.
    bool Contact(IGameObject* O) const;
};

#endif //__XR_COLLIDE_FORM_H__
