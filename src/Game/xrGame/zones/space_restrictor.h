////////////////////////////////////////////////////////////////////////////
//	Module 		: space_restrictor.h
//	Created 	: 17.08.2004
//  Modified 	: 17.08.2004
//	Author		: Dmitriy Iassenev
//	Description : Space restrictor
////////////////////////////////////////////////////////////////////////////

#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "objects/base/GameObject.h"
#include "restriction_space.h"

class CSpaceRestrictor : public CGameObject
{
private:
    typedef CGameObject inherited;

private:
    enum
    {
        PLANE_COUNT = 6,
    };

private:
    typedef Fplane CPlanesArray[PLANE_COUNT];

private:
    struct CPlanes
    {
        CPlanesArray m_planes;
    };

private:
    typedef xr_vector<Fsphere> SPHERES;
    typedef xr_vector<CPlanes> BOXES;

private:
    mutable SPHERES m_spheres;
    mutable BOXES m_boxes;
    mutable Fsphere m_selfbounds;
    mutable bool m_actuality;

public:
    u8 m_space_restrictor_type;

private:
    IC void actual(bool value) const;
    void prepare() const;
    bool prepared_inside(const Fsphere& sphere) const;

public:
    IC CSpaceRestrictor();
    virtual ~CSpaceRestrictor();
    virtual bool net_Spawn(CSE_Abstract* data);
    virtual void net_Destroy();
    XRGAMEPLAY_API bool inside(const Fsphere& sphere) const;
    // net1249 (G1b.17): тела - домен, механизм зовёт через space_restrictor_hooks (указатели на члены)
public:
    bool inside_domain(const Fsphere& sphere) const;

    virtual void Center(Fvector& C) const;
    virtual float Radius() const;
    virtual bool UsedAI_Locations();
    virtual void spatial_move();
    IC bool actual() const;
    virtual CSpaceRestrictor* cast_restrictor() { return this; }
    virtual bool register_schedule() const { return false; }
    IC RestrictionSpace::ERestrictorTypes restrictor_type() const;

public:
#ifdef DEBUG
    virtual void OnRender();
#endif

private:
    DECLARE_SCRIPT_REGISTER_FUNCTION_EXTERN(CGameObject); // net1257: узел - в .cpp с script_register (домен)
};

#include "space_restrictor_inline.h"

// net1249 (G1b.17): таблица тел CSpaceRestrictor в домене (экземпляр - objects/base/domain_hooks.cpp)
struct space_restrictor_hooks_t
{
    bool (CSpaceRestrictor::*inside)(const Fsphere& sphere) const{};
};
extern XRGAMEPLAY_DATA space_restrictor_hooks_t space_restrictor_hooks;
