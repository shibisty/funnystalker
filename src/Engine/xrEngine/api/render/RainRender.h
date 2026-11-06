#ifndef RainRender_included
#define RainRender_included
#pragma once

class IRainSim;   // Include/xrEngine/RainData.h
// struct Fsphere;

#include "Core/xrCore/_sphere.h"

class IRainRender
{
public:
    virtual ~IRainRender() { ; }
    virtual void Copy(IRainRender& _in) = 0;

    virtual void Render(IRainSim& owner) = 0;

    virtual const Fsphere& GetDropBounds() const = 0;
};

#endif //	RainRender_included
