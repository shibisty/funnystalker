#pragma once

// "Has a collision form": what the object space needs from a spatial object.
// Reached from ISpatial::dcast_Collidable(). (architecture step 2c)

class ICollisionForm;

class XR_NOVTABLE ICollidable
{
public:
    virtual ~ICollidable() = 0;
    virtual void SetCForm(ICollisionForm* cform) = 0;
    virtual ICollisionForm* GetCForm() const = 0;
};

inline ICollidable::~ICollidable() = default;
