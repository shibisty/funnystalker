////////////////////////////////////////////////////////////////////////////
//	Module 		: object_property_evaluators.h
//	Created 	: 12.03.2004
//  Modified 	: 26.03.2004
//	Author		: Dmitriy Iassenev
//	Description : Object property evaluators
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "ai/decision/property_evaluator_const.h"
#include "ai/decision/property_evaluator_member.h"

class CGameObject;
class CAI_Stalker;
struct IWeapon; // net1190
struct IThrowable;
class CFoodItem;
struct IWeaponMagazine;

typedef CPropertyEvaluatorMember<CAI_Stalker> CObjectPropertyEvaluatorMember;

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorBase
//////////////////////////////////////////////////////////////////////////

template <typename _item_type>
class CObjectPropertyEvaluatorBase : public CPropertyEvaluator<CAI_Stalker>
{
protected:
    typedef CPropertyEvaluator<CAI_Stalker> inherited;
    _item_type* m_item;

public:
    IC CObjectPropertyEvaluatorBase(_item_type* item, CAI_Stalker* owner);
    IC CAI_Stalker& object() const;
};

typedef CObjectPropertyEvaluatorBase<CGameObject> CSObjectPropertyEvaluatorBase;
typedef CPropertyEvaluatorConst<CAI_Stalker> CObjectPropertyEvaluatorConst;

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorState
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorState : public CObjectPropertyEvaluatorBase<IWeapon>
{
protected:
    typedef CObjectPropertyEvaluatorBase<IWeapon> inherited;
    u32 m_state;
    bool m_equality;

public:
    CObjectPropertyEvaluatorState(IWeapon* item, CAI_Stalker* owner, u32 state, bool equality = true);
    virtual _value_type evaluate();
};

class CObjectPropertyEvaluatorWeaponHidden : public CObjectPropertyEvaluatorBase<IWeapon>
{
protected:
    typedef CObjectPropertyEvaluatorBase<IWeapon> inherited;

public:
    CObjectPropertyEvaluatorWeaponHidden(IWeapon* item, CAI_Stalker* owner);
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorAmmo
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorAmmo : public CObjectPropertyEvaluatorBase<IWeapon>
{
protected:
    typedef CObjectPropertyEvaluatorBase<IWeapon> inherited;
    u32 m_ammo_type;

public:
    CObjectPropertyEvaluatorAmmo(IWeapon* item, CAI_Stalker* owner, u32 ammo_type);
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorEmpty
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorEmpty : public CObjectPropertyEvaluatorBase<IWeapon>
{
protected:
    typedef CObjectPropertyEvaluatorBase<IWeapon> inherited;
    u32 m_ammo_type;

public:
    CObjectPropertyEvaluatorEmpty(IWeapon* item, CAI_Stalker* owner, u32 ammo_type);
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorFull
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorFull : public CObjectPropertyEvaluatorBase<IWeapon>
{
protected:
    typedef CObjectPropertyEvaluatorBase<IWeapon> inherited;
    u32 m_ammo_type;

public:
    CObjectPropertyEvaluatorFull(IWeapon* item, CAI_Stalker* owner, u32 ammo_type);
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorReady
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorReady : public CObjectPropertyEvaluatorBase<IWeapon>
{
protected:
    typedef CObjectPropertyEvaluatorBase<IWeapon> inherited;
    u32 m_ammo_type;

public:
    CObjectPropertyEvaluatorReady(IWeapon* item, CAI_Stalker* owner, u32 ammo_type);
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorQueue
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorQueue : public CObjectPropertyEvaluatorBase<IWeapon>
{
protected:
    typedef CObjectPropertyEvaluatorBase<IWeapon> inherited;

protected:
    u32 m_type;
    IWeaponMagazine* m_magazined;

public:
    CObjectPropertyEvaluatorQueue(IWeapon* item, CAI_Stalker* owner, u32 type);
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorNoItems
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorNoItems : public CPropertyEvaluator<CAI_Stalker>
{
protected:
    typedef CPropertyEvaluator<CAI_Stalker> inherited;

public:
    CObjectPropertyEvaluatorNoItems(CAI_Stalker* owner);
    virtual _value_type evaluate();
    IC CAI_Stalker& object() const;
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorMissile
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorMissile : public CObjectPropertyEvaluatorBase<IThrowable>
{
protected:
    typedef CObjectPropertyEvaluatorBase<IThrowable> inherited;
    u32 m_state;
    bool m_equality;

public:
    CObjectPropertyEvaluatorMissile(IThrowable* item, CAI_Stalker* owner, u32 state, bool equality = true);
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorMissileStarted
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorMissileStarted : public CObjectPropertyEvaluatorBase<IThrowable>
{
protected:
    typedef CObjectPropertyEvaluatorBase<IThrowable> inherited;
    u32 m_state;
    bool m_equality;

public:
    CObjectPropertyEvaluatorMissileStarted(IThrowable* item, CAI_Stalker* owner);
    virtual _value_type evaluate();
};

//////////////////////////////////////////////////////////////////////////
// CObjectPropertyEvaluatorMissileHidden
//////////////////////////////////////////////////////////////////////////

class CObjectPropertyEvaluatorMissileHidden : public CObjectPropertyEvaluatorBase<IThrowable>
{
protected:
    typedef CObjectPropertyEvaluatorBase<IThrowable> inherited;
    u32 m_state;
    bool m_equality;

public:
    CObjectPropertyEvaluatorMissileHidden(IThrowable* item, CAI_Stalker* owner);
    virtual _value_type evaluate();
};

#include "object_property_evaluators_inline.h"
