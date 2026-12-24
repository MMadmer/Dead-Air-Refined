#pragma once

class ICollisionForm;

class XR_NOVTABLE ICollidable
{
public:
    virtual ~ICollidable() = 0;
    virtual void SetCForm(ICollisionForm* cform) = 0;
    virtual ICollisionForm* GetCForm() const = 0;
};

inline ICollidable::~ICollidable() = default;

void destroy_collision_form(ICollisionForm*& form);

// What an object is hit by, over the interface it shows (SpatialOf).
template <std::derived_from<ICollidable> Interface>
class XR_NOVTABLE CollidableOf : public Interface
{
public:
    using Interface::Interface;
    ~CollidableOf() override { destroy_collision_form(CForm); }

    void SetCForm(ICollisionForm* cform) override { CForm = cform; }
    ICollisionForm* GetCForm() const override { return CForm; }

protected:
    ICollisionForm* CForm{};
};
