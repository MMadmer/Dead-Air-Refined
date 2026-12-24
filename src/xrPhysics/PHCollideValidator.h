#pragma once

#include "CollideClasses.h"
class CPHObject;
class CPHCollideValidator
{
public:
    static CGID RegisterGroup();
    static CGID LastGroupRegistred();
    static IC const CGID& GetGroup(const CPHObject& obj) { return obj.collide_bits(); }
    ////////////////////////////////////////////////////////////////////////////////
    static void InitObject(CPHObject& obj);
    static void RegisterObjToGroup(CGID group, CPHObject& obj);
    static void RegisterObjToLastGroup(CPHObject& obj);
    static void RestoreGroupObject(const CPHObject& obj);
    static bool IsGroupObject(const CPHObject& obj);
    static bool IsAnimatedObject(const CPHObject& obj);
    static void SetStaticNotCollide(CPHObject& obj);
    static void SetNonDynamicObject(CPHObject& obj);
    static void SetDynamicNotCollide(CPHObject& obj);
    static void SetCharacterClass(CPHObject& obj);
    static void SetCharacterClassNotCollide(CPHObject& obj);
    static void SetRagDollClass(CPHObject& obj);
    static void SetRagDollClassNotCollide(CPHObject& obj);
    static void SetAnimatedClass(CPHObject& obj);
    static void SetAnimatedClassNotCollide(CPHObject& obj);

    static void SetClassSmall(CPHObject& obj);
    static void SetClassSmallNotCollide(CPHObject& obj);
    static void Init();

    static bool DoCollide(const CPHObject& obj1, const CPHObject& obj2)
    {
        return classes_collide(
            obj1.collide_class_bits().flags, obj1.collide_bits(), obj2.collide_class_bits().flags, obj2.collide_bits());
    }
    static bool DoCollideStatic(const CPHObject& obj) { return classes_collide_level(obj.collide_class_bits().flags); }

private:
    static CGID freeGroupID;
};
