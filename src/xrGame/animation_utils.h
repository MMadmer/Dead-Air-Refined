#pragma once

class IKinematics;

bool find_in_parents(const u16 bone_to_find, const u16 from_bone, IKinematics& ca);
