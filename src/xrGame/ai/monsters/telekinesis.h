#pragma once
#include "telekinetic_object.h"
#include "xrPhysics/PHUpdateObject.h"
#include "xrEngine/Feel_Touch.h"

class CPhysicsShellHolder;

class CTelekinesis : public CPHUpdateObject
{
protected:
    using TELE_OBJECTS = xr_vector<CTelekineticObject*>;
    using TELE_OBJECTS_IT = TELE_OBJECTS::iterator;
    TELE_OBJECTS objects;
    xr_vector<IGameObject*> m_nearest;
    bool active;

public:
    CTelekinesis();
    ~CTelekinesis() override;

    // allocates relevant TelekineticObject

    // активировать объект
    virtual CTelekineticObject* activate(
        CPhysicsShellHolder* obj, float strength, float height, u32 max_time_keep, bool rot = true);

    // деактивировать все объекты
    void deactivate();

    // clear objects (does not call release, but call switch to TS_None)
    void clear_deactivate();
    // clear
    virtual void clear();
    void clear_notrelevant();
    // деактивировать объект
    void deactivate(CPhysicsShellHolder* obj);
    void remove_object(TELE_OBJECTS_IT it);
    void remove_object(CPhysicsShellHolder* obj);
    // бросить все объекты в позицию 'target'
    void fire_all(const Fvector& target);

    // бросить объект 'obj' в позицию 'target' с учетом коэф силы
    void fire(CPhysicsShellHolder* obj, const Fvector& target, float power);

    // бросить объект 'obj' в позицию 'target' с учетом коэф силы
    void fire_t(CPhysicsShellHolder* obj, const Fvector& target, float time);

    // вернуть активность телекинеза
    bool is_active() const { return active; }
    // вернуть активность объекта
    bool is_active_object(CPhysicsShellHolder* obj);

    // вернуть количество контролируемых объектов (в состоянии TS_Raise & TS_Keep)
    u32 get_objects_count();

    // вернуть количество контролируемых объектов (всех)
    u32 get_objects_total_count() { return u32(objects.size()); }
    // вернуть объект по индексу в массиве
    CTelekineticObject* get_object_by_index(u32 index)
    {
        VERIFY(objects.size() > index);
        return objects[index];
    }

    // обновить состоняие на shedule_Update
    void schedule_update();

    // Forgets the object as it is: nothing is applied to it any more.
    void remove_links(IGameObject* O);

protected:
    virtual CTelekineticObject* alloc_tele_object() { return xr_new<CTelekineticObject>(); }
    // Whether an object that is held can be held still.
    virtual bool is_relevant(CPhysicsShellHolder& obj) const;
private:
    // обновление на шагах физики
    void PhDataUpdate(float step) override;
    void PhTune(float step) override;
};
