////////////////////////////////////////////////////////////////////////////
//	Module 		: script_effector.cpp
//	Created 	: 06.02.2004
//  Modified 	: 06.02.2004
//	Author		: Dmitriy Iassenev
//	Description : XRay Script effector class
////////////////////////////////////////////////////////////////////////////

#include "StdAfx.h"
#include "objects/base/player.h" // net1182: игрок без CActor

#include "script_effector.h"
#include "effects/ActorEffector.h"

CScriptEffector::~CScriptEffector()
{
#ifdef DEBUG
    Log("CScriptEffector::~CScriptEffector() called");
#endif
}

bool CScriptEffector::Process(SPPInfo& pp) { return (!!process(&pp)); }
bool CScriptEffector::process(SPPInfo* pp) { return (!!inherited::Process(*pp)); }
void CScriptEffector::Add() { PlayerIf()->player_cameras().AddPPEffector(this); }
void CScriptEffector::Remove() { PlayerIf()->player_cameras().RemovePPEffector(m_tEffectorType); }
