#pragma once
#include "Common/Noncopyable.hpp"

#include "Include/xrRender/KinematicsAnimated.h"
#include "object/poses_blending.h"
#include "xrCore/Animation/WayBend.h"

class animation_movement_controller : public IBlendDestroyCallback, private Noncopyable
{
    // How the object comes to the way of the motion from where it stands.
    enum class Nearing : u8
    {
        Done,
        Bent, // it goes by the motion and closes the difference by the steps of it
        Pulled, // it is drawn onto the way over the first part of the motion
    };

    Fmatrix& m_pObjXForm;
    Fmatrix m_startObjXForm;
    Fmatrix m_own_start; // where the motion would have to begin to pass through where the object stood
    poses_blending m_poses_blending;
    WayBend m_way_bend;
    Nearing m_nearing{};
    float m_seen{}; // the moment of the motion the object was last set to
    IKinematics* m_pKinematicsC;
    IKinematicsAnimated* m_pKinematicsA;
    BlendRef m_control_blend;
    poses::LayerId m_still_root{}; // the object moves in place of the root
    bool stopped{};
    void deinitialize();
    void BlendDestroy(const BlendRef& motion) override;

public:
    animation_movement_controller(
        Fmatrix* _pObjXForm, const Fmatrix& inital_pose, IKinematics* _pKinematicsC, const BlendRef& b);
    virtual ~animation_movement_controller();
    // Where the motion begins for the object to be where it is now: until it has come onto the way, not the start of that.
    void ObjStartXform(Fmatrix& m) const;
    void NewBlend(const BlendRef& B, const Fmatrix& new_matrix, bool local_animation);
    bool IsActive() const;
    void OnFrame();

private:
    // Where the motion that leads the object has the root of the model at a moment of its own time.
    Fmatrix root_at(float seconds) const;
    // Where the object is at that moment.
    Fmatrix place_at(float seconds) const;
    bool nearing_at(float seconds) const;
    void begin_nearing();
    bool bend_way();

public:
    bool IsBlending() const;
    inline Fmatrix const& start_transform() const { return (m_startObjXForm); }
    void stop();
};
