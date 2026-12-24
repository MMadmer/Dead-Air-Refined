#pragma once
#include "Common/Noncopyable.hpp"

#include "Include/xrRender/KinematicsAnimated.h"
#include "poses_blending.h"

class poses_blending;
class CBlend;

class animation_movement_controller : public IBlendDestroyCallback, private Noncopyable
{
    Fmatrix& m_pObjXForm;
    Fmatrix m_startObjXForm;
    poses_blending m_poses_blending;
    IKinematics* m_pKinematicsC;
    IKinematicsAnimated* m_pKinematicsA;
    CBlend* m_control_blend;
    poses::LayerId m_still_root{}; // the object moves in place of the root
    bool stopped{};
    void deinitialize();
    void BlendDestroy(CBlend& blend) override;

public:
    animation_movement_controller(
        Fmatrix* _pObjXForm, const Fmatrix& inital_pose, IKinematics* _pKinematicsC, CBlend* b);
    virtual ~animation_movement_controller();
    void ObjStartXform(Fmatrix& m) const { m.set(m_startObjXForm); }
    CBlend* ControlBlend() const { return m_control_blend; }
    void NewBlend(CBlend* B, const Fmatrix& new_matrix, bool local_animation);
    bool IsActive() const;
    void OnFrame();

private:
    // Where the motion that leads the object has the root of the model at a moment of its own time.
    Fmatrix root_at(float seconds) const;
    void SetPosesBlending();

public:
    bool IsBlending() const;
    inline Fmatrix const& start_transform() const { return (m_startObjXForm); }
    void stop();
};
