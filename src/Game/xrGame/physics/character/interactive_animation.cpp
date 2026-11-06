#include "StdAfx.h"

#include "interactive_animation.h"

#include "Engine/Physics/xrPhysics/PhysicsShell.h"
#include "Engine/Physics/xrPhysics/PhysicsGeomData.h" // net238: было ExtendedGeom.h (ODE)
#include "Engine/Physics/xrPhysics/MathUtils.h"

#include "Engine/xrEngine/api/render/KinematicsAnimated.h"

namespace detail::interactive_animation
{
static float depth = 0;
}

interactive_animation::interactive_animation(CPhysicsShellHolder* O, CBlend* b)
    : physics_shell_animated(O, false), blend(b)
{
}

interactive_animation::~interactive_animation() {}
bool interactive_animation::collide()
{
    using namespace ::detail::interactive_animation;

    depth = 0;
    physics_shell->CollideAll();
    if (depth > 0.05f)
        return true;
    return false;
}
bool interactive_animation::update(const Fmatrix& xrorm)
{
    if (!blend)
        return false;
    if (!inherited::update(xrorm))
        return false;

    if (blend->playing && collide())
    {
        if (blend->Callback)
            blend->Callback(blend);
        blend->blendPower *= 0.5f;
        blend->playing = false;
    }
    if (!blend->playing)
    {
        blend = 0;
        return false;
    }
    return true;
}

void interactive_animation::contact_callback(
    bool& do_colide, bool bo1, ph::Contact& c, SGameMtl* /*material_1*/, SGameMtl* /*material_2*/)
{
    using namespace ::detail::interactive_animation;

    ph::GeomData* gd1 = NULL, * gd2 = NULL;
    gd1 = c.data(bo1); // net237: было get_user_data(gd1, gd2, bo1, c.geom)
    gd2 = c.data(!bo1);
    VERIFY(gd1);
    if (gd2 && gd2->ph_ref_object == gd1->ph_ref_object)
        return;
    save_max(depth, c.depth());
    // if(gd1&&gd2&&(CPhysicsShellHolder*)gd1->callback_data==gd2->ph_ref_object)
    //																			do_colide=false;
}

void interactive_animation::create_shell(CPhysicsShellHolder* O)
{
    inherited::create_shell(O);
    ph_contact_callback_after_step(contact_callback); // net402 (T2): статическая depth - не с потоков решателя
    physics_shell->add_ObjectContactCallback(contact_callback);
}
