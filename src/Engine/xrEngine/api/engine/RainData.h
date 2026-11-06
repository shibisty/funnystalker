#pragma once

#include "Core/xrCore/common/xr_vector.h"
#include "Core/xrCore/cdb/xr_collide_defs.h" // collide::rq_target

// Rain effect as the renderer sees it (architecture step 2b.3e). The renderer
// both draws the drops and drives their per-frame update, so besides the data
// it needs the simulation hooks; the engine's CEffect_Rain implements them.
struct RainData
{
    struct Item
    {
        Fvector P;
        Fvector Phit;
        Fvector D;
        float fSpeed;
        u32 dwTime_Life;
        u32 dwTime_Hit;
        u32 uv_set;
        void invalidate() { dwTime_Life = 0; }
    };
    struct Particle
    {
        Particle *next, *prev;
        Fmatrix mXForm;
        Fsphere bounds;
        float time;
    };

    xr_vector<Item> items;
    xr_vector<Particle> particle_pool;
    Particle* particle_active;
};

class XR_NOVTABLE IRainSim : public RainData
{
public:
    virtual ~IRainSim() = default;
    virtual void p_free(Particle* P) = 0;
    virtual void Born(Item& dest, float radius) = 0;
    virtual void Hit(Fvector& pos) = 0;
    virtual bool RayPick(const Fvector& s, const Fvector& d, float& range, collide::rq_target tgt) = 0;
    virtual void RenewItem(Item& dest, float height, bool bHit) = 0;
};
