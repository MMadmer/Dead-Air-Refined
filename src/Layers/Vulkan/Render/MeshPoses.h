// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// A model many particles are shown by, and the poses they stand in. A pose is worked out once and kept, and all who stand
// in it in a frame share its vertices: a crowd costs as many skeletons as there are poses, however many it is.
#pragma once

#include "FBasicVisual.h"
#include "Skinning.h"

#include "Include/xrRender/animation_motion.h"

namespace xray::render
{
class CKinematics;
class CKinematicsAnimated;
struct DaAutoLod;

class MeshPoses : private Noncopyable
{
public:
    struct Part
    {
        CRenderVisual* visual;
        DaAutoLod* chain; // its levels, null for one that has none or is no part of a skeleton

        // The coarsest of them that will do for a model this great on the screen (da_autolod_size).
        VisualDraw window(float size) const;
        // Its vertices in a pose (skinning_pose): one place for all of its levels. None for a part that rides one bone.
        SkinPlace stand(u32 pose) const;
    };

private:
    static constexpr float a_second = 60; // of the poses of a motion

    struct Motion
    {
        MotionID id;
        u32 first, count; // of the poses
        float speed;      // of its own time
        bool ends;        // it stays as it ends, and does not begin again
    };

    CRenderVisual* m_whole;
    std::vector<Part> m_parts;
    CKinematics* m_skeleton = nullptr;
    CKinematicsAnimated* m_animated = nullptr;
    std::vector<Motion> m_motions;
    std::vector<xr_vector<Fmatrix>> m_poses; // empty until somebody stands in them

    void stand(xr_vector<Fmatrix>& bones); // as it does by itself
    void work_out(const Motion& motion, u32 pose);

public:
    // The model is this one's from now on. `motions` are the names of its motions with commas between them.
    MeshPoses(CRenderVisual* whole, std::string_view name, std::string_view motions);
    ~MeshPoses();

    CRenderVisual* whole() const { return m_whole; }
    std::span<const Part> parts() const { return m_parts; }
    float reach() const { return m_whole->vis.sphere.P.magnitude() + m_whole->vis.sphere.R; }
    // How many poses there are, 1 for a model that does not move.
    u32 count() const { return std::max(u32(m_poses.size()), 1u); }
    // Which one a motion is in after so many seconds, of those that are `apart` from one another.
    u32 at(float motion, float seconds, u32 apart) const;
    // The bones of a pose. While `may` is above zero one that is not known yet is worked out, else the nearest of the
    // motion that is known stands for it. None for a model without bones.
    const xr_vector<Fmatrix>* bones(u32 pose, u32& may);
};
} // namespace xray::render
