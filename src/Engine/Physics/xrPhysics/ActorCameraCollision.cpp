#include "StdAfx.h"

#include "ActorCameraCollision.h"

#include "Engine/xrEngine/CameraBase.h"

#include "matrix_utils.h"
#include "MathUtils.h" // dump
#include "IPhysicsShellHolder.h"
#include "Engine/xrEngine/xr_object.h" //--#SM+#--
#include "PHJoltWorld.h" // net299

// net741 (P9.4): камера только на Jolt (net307) - оболочка камеры ODE (create_camera_shell, шаги
// do_collide_and_move/do_collide_not_move, колбэки контактов ODE) удалена. actor_camera_shell остаётся
// пустым - его проверяет xrGame (Actor_Network)
CPhysicsShell* actor_camera_shell = NULL;
#ifdef DEBUG
BOOL dbg_draw_camera_collision = FALSE;
#endif
static const float camera_collision_sckin_depth = 0.04f;
float camera_collision_character_skin_depth = 0.4f;
float camera_collision_character_shift_z = 0.3f;

static void get_viewport_geom(Fvector& box, Fmatrix& form, const CCameraBase& camera, float _viewport_near)
{
    box.z = _viewport_near / 2.f;
    viewport_size(_viewport_near, camera, box.x, box.y);
    form.identity();
    form.i.set(camera.Right());
    form.j.set(camera.Up());
    form.k.set(camera.Direction());
    form.c.mad(camera.Position(), camera.Direction(), _viewport_near / 2.f);
#ifdef DEBUG
    if (!_valid(form))
    {
        dump("form", form);
        dump("camera.Right()", camera.Right());
        dump("camera.Up()", camera.Up());
        dump("camera.Direction()", camera.Direction());
        dump("camera.Position()", camera.Position());
        dump("box", box);
        VERIFY(false);
    }
#endif
}

void get_camera_box(Fvector& box_size, Fmatrix& xform, const CCameraBase& camera, float _viewport_near)
{
    get_viewport_geom(box_size, xform, camera, _viewport_near);
    box_size.add(
        Fvector().set(camera_collision_sckin_depth, camera_collision_sckin_depth, camera_collision_sckin_depth));
}

// net299 (P5): бокс камеры в мире - длиннее назад и ниже (как ставила его оболочка камеры ODE)
static void camera_box_in_world(const Fvector& box_size, const Fmatrix& xform, Fmatrix& box, Fvector& half)
{
    half.set(box_size.x, box_size.y * 1.5f, box_size.z * 2.f);
    box = xform;
    box.c.mad(xform.k, -box_size.z);
    box.c.mad(xform.j, -box_size.y * 0.5f);
}

bool test_camera_box(const Fvector& box_size, const Fmatrix& xform, IPhysicsShellHolder* l_actor)
{
    VERIFY(l_actor);
    CPHJoltWorld* jolt = ph_jolt_world();
    if (!jolt)
        return false;
    Fmatrix jbox;
    Fvector half;
    camera_box_in_world(box_size, xform, jbox, half);
    return jolt->CameraTest(jbox, half, box_size.x + camera_collision_character_skin_depth, l_actor);
}

// Test only, generate box from camera --#SM+#--
bool test_camera_collide(
    CCameraBase& camera, float _viewport_near, IPhysicsShellHolder* l_actor, Fvector& vPosOffset, float fBoxSizeMod)
{
    Fvector box_size;
    Fmatrix xform;
    get_camera_box(box_size, xform, camera, _viewport_near);
    box_size.mul(fBoxSizeMod);
    xform.c.mad(camera.Direction(), vPosOffset);

    return test_camera_box(box_size, xform, l_actor);
}

// net307 (§2.12, шаг 3): камера на Jolt - статика, тела, персонажи (у сталкеров - цилиндр радиуса бокса +
// camera_collision_character_skin_depth)
void collide_camera(CCameraBase& camera, float _viewport_near, IPhysicsShellHolder* l_actor)
{
    VERIFY(l_actor);
    CPHJoltWorld* jolt = ph_jolt_world();
    if (!jolt)
        return;
    Fvector box_size;
    Fmatrix xform;
    get_camera_box(box_size, xform, camera, _viewport_near);
    Fmatrix box;
    Fvector half, shift;
    camera_box_in_world(box_size, xform, box, half);
    if (jolt->CameraCollide(box, half, box_size.x + camera_collision_character_skin_depth, l_actor, shift))
        camera.vPosition.add(shift);
}
