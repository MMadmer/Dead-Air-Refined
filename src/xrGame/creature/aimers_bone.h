////////////////////////////////////////////////////////////////////////////
//	Module 		: aimers_bone.h
//	Created 	: 04.04.2008
//  Modified 	: 08.04.2008
//	Author		: Dmitriy Iassenev
//	Description : bone aimer class
////////////////////////////////////////////////////////////////////////////

#include "creature/aimers_base.h"

class CGameObject;

#ifndef AIMERS_BONE_H_INCLUDED
#define AIMERS_BONE_H_INCLUDED

#include "creature/aimers_base.h"
#include "Include/xrRender/Kinematics.h"
#include "object/animation_movement_controller.h"
#include "xrEngine/game_object_space.h"

namespace aimers
{
template <u32 bone_count>
class bone : public base
{
public:
    bone(CGameObject* object, LPCSTR animation_id, bool animation_start, Fvector const& target,
        shared_str const (&bones)[bone_count]);
    inline Fmatrix const& get_bone(u32 const& bone_id) const;

private:
    using inherited = base;

private:
    void compute_bone(u32 const bone_id);
    void compute_bones(u32 const bone_id);

private:
    Fmatrix m_result[bone_count];
    Fmatrix m_bones[bone_count];
    u16 m_bones_ids[bone_count];
}; // class bone

} // namespace aimers

#include "creature/aimers_bone_inline.h"

#endif // #ifndef AIMERS_BONE_H_INCLUDED
