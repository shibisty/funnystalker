#include "pch_script.h"
#include "ai/ai_space.h"
#include "Engine/xrEngine/script/script_engine.hpp"
#include "ActorEffector.h"
#include "Engine/xrEngine/ObjectAnimator.h"

void CAnimatorCamEffectorScriptCB::ProcessIfInvalid(SCamEffectorInfo& info)
{
    if (m_bAbsolutePositioning)
    {
        const Fmatrix& m = m_objectAnimator->XFORM();
        info.d = m.k;
        info.n = m.j;
        info.p = m.c;
        if (m_fov > 0.0f)
            info.fFov = m_fov;
    }
}

bool CAnimatorCamEffectorScriptCB::Valid()
{
    BOOL res = inherited::Valid();
    if (!res && cb_name.size())
    {
        luabind::functor<void> fl;
        R_ASSERT(GEnv.ScriptEngine->functor<void>(cb_name.c_str(), fl));
        fl();
        cb_name = "";
    }
    return res;
}
