////////////////////////////////////////////////////////////////////////////
//	Module 		: stalker_danger_grenade_planner.h
//	Created 	: 31.05.2005
//  Modified 	: 31.05.2005
//	Author		: Dmitriy Iassenev
//	Description : Stalker danger grenade planner class
////////////////////////////////////////////////////////////////////////////

#pragma once

#include "ai/decision/action_planner_action_script.h"

class CAI_Stalker;

class CStalkerDangerGrenadePlanner : public CActionPlannerActionScript<CAI_Stalker>
{
private:
    typedef CActionPlannerActionScript<CAI_Stalker> inherited;

protected:
    void add_evaluators();
    void add_actions();

private:
    // Owned by the solver; kept here only to reach prepare() from update().
    class CStalkerPropertyEvaluatorDangerUnknownCoverActual* m_cover_actual{};

public:
    CStalkerDangerGrenadePlanner(CAI_Stalker* object = 0, LPCSTR action_name = "");
    virtual void setup(CAI_Stalker* object, CPropertyStorage* storage);
    virtual void initialize();
    virtual void update();
    virtual void finalize();
};
