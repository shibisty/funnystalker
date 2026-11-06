/////////////////////////////////////////////////////////////////////////////////////////////////
#include "StdAfx.h"

#include "PHCapture.h"
#include "PHCharacter.h"
#include "Physics.h"
#include "PhysicsGeomData.h" // net743: было ExtendedGeom.h (ODE)

#include "Engine/xrEngine/api/render/Kinematics.h"
#include "IPhysicsShellHolder.h"
#include "Core/xrCore/Animation/Bone.hpp"
#include "Engine/xrEngine/device.h"
#include "PHWorld.h"
#include "PHJoltShell.h" // net282
#include "PHJoltWorld.h"

///////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////
IPHCapture* phcapture_create(IPHCharacter* ich, IPhysicsShellHolder* object, NearestToPointCallback* cb /*=0*/)
{
    // m_capture=new CPHCapture(m_character,
    //							 object,
    //							 cb
    //							 );
    CPHCharacter* ch = static_cast<CPHCharacter*>(ich); // net240
    VERIFY(ch);
    // VERIFY( object );
    // VERIFY( cb );
    return xr_new<CPHCapture>(ch, object, cb);
}
IPHCapture* phcapture_create(IPHCharacter* ich, IPhysicsShellHolder* object, u16 element)
{
    CPHCharacter* ch = static_cast<CPHCharacter*>(ich); // net240
    VERIFY(ch);
    return xr_new<CPHCapture>(ch, object, element);
}
void phcapture_destroy(IPHCapture*& c)
{
    CPHCapture* capture = smart_cast<CPHCapture*>(c);
    xr_delete(capture);
    c = 0;
}


CPHCapture::~CPHCapture() { Deactivate(); }
bool CPHCapture::Invalid()
{
    return !m_taget_object->ObjectPPhysicsShell() || !m_taget_object->ObjectPPhysicsShell()->isActive() ||
        !m_character->b_exist;
}

void CPHCapture::PhDataUpdate(dReal /**step**/)
{
    switch (e_state)
    {
    case cstFree: break;
    case cstPulling: PullingUpdate(); break;
    case cstCaptured: CapturedUpdate(); break;
    case cstReleased: ReleasedUpdate(); break;
    default: NODEFAULT;
    }
}

void CPHCapture::PhTune(dReal /**step**/)
{
    if (e_state == cstFree)
        return;

    // if(!m_taget_object->PPhysicsShell())	{
    //	b_failed=true;
    //	return;			//. hack
    //}
    VERIFY(m_character && m_character->b_exist);
    VERIFY(m_taget_object);
    VERIFY(m_taget_object->ObjectPPhysicsShell());
    VERIFY(m_taget_object->ObjectPPhysicsShell()->isFullActive());
    VERIFY(m_taget_element);
    VERIFY(m_taget_element->isFullActive());

    bool act_capturer = m_character->CPHObject::is_active();
    bool act_taget = m_taget_object->ObjectPPhysicsShell()->isEnabled();

    b_disabled = !act_capturer && !act_taget;
    if (act_capturer)
    {
        m_taget_element->Enable();
    }
    if (act_taget)
    {
        m_character->Enable();
    }
    // net282: островов ODE у захвата Jolt нет; net742: ветка ODE удалена
}

void CPHCapture::PullingUpdate()
{
    if (!m_taget_element->isActive() || Device.dwTimeGlobal - m_time_start > m_capture_time)
    {
        Release();
        return;
    }

    Fvector dir;
    Fvector capture_bone_position;
    // IGameObject* object=smart_cast<IGameObject*>(m_character->PhysicsRefObject());
    capture_bone_position.set(m_capture_bone->mTransform.c);
    m_character->PhysicsRefObject()->ObjectXFORM().transform_tiny(capture_bone_position);
    m_taget_element->GetGlobalPositionDynamic(&dir);
    dir.sub(capture_bone_position, dir);
    float dist = dir.magnitude();
    if (dist > m_pull_distance)
    {
        Release();
        return;
    }
    dir.mul(1.f / dist);
    if (dist < m_capture_distance && m_jolt) // net282
    {
        m_back_force = 0.f;
        JoltCapture(capture_bone_position);
        if (e_state != cstPulling)
            return; // не вышло - Release
        m_taget_element->set_LinearVel(Fvector().set(0, 0, 0));
        m_taget_element->set_AngularVel(Fvector().set(0, 0, 0));
        m_taget_element->set_DynamicLimits();
        e_state = cstCaptured;
        return;
    }
    if (dist < m_capture_distance) // net741: цель не на Jolt (суставы ODE удалены) - захвата нет
    {
        Release();
        return;
    }
    m_taget_element->applyForce(dir, m_pull_force);
}

void CPHCapture::CapturedUpdate()
{
    if (m_jolt) // net282
    {
        JoltCapturedUpdate();
        return;
    }
    Release(); // net742: захвата ODE (тело и суставы в своём острове) больше нет
}

void CPHCapture::ReleasedUpdate()
{
    if (b_disabled)
        return;
    if (!b_collide)
    {
        e_state = cstFree;
        m_taget_element->Enable();
    }
    b_collide = false;
}

void CPHCapture::ReleaseInCallBack()
{
    //	if(!b_failed) return;
    b_collide = true;
}

void CPHCapture::object_contactCallbackFun(
    bool& do_colide, bool bo1, ph::Contact& contact, SGameMtl* /*material_1*/, SGameMtl* /*material_2*/)
{
    // net742: данные тел - из ph::Contact (контакт Jolt; было - геометрии контакта ODE)
    dxGeomUserData* l_pUD1 = contact.data(true);
    dxGeomUserData* l_pUD2 = contact.data(false);

    if (!l_pUD1)
        return;
    if (!l_pUD2)
        return;

    // CEntityAlive* capturer=smart_cast<CEntityAlive*>(l_pUD1->ph_ref_object);
    IPhysicsShellHolder* capturer = (l_pUD1->ph_ref_object);
    if (capturer)
    {
        IPHCapture* icapture = capturer->PHCapture();
        CPHCapture* capture = static_cast<CPHCapture*>(icapture);
        if (capture)
        {
            if (capture->m_taget_element->PhysicsRefObject() == l_pUD2->ph_ref_object)
            {
                do_colide = false;
                capture->m_taget_element->Enable();
                if (capture->e_state == CPHCapture::cstReleased)
                    capture->ReleaseInCallBack();
            }
        }
    }

    capturer = l_pUD2->ph_ref_object;
    if (capturer)
    {
        CPHCapture* capture = static_cast<CPHCapture*>(capturer->PHCapture());
        if (capture)
        {
            if (capture->m_taget_element->PhysicsRefObject() == l_pUD1->ph_ref_object)
            {
                do_colide = false;
                capture->m_taget_element->Enable();
                if (capture->e_state == CPHCapture::cstReleased)
                    capture->ReleaseInCallBack();
            }
        }
    }
}
// ============================================================================
// net282 (P5, doc/physics_plan.md §2.7): захват тела Jolt. Тянет - как у ODE (сила к кости
// захвата); ближе capture_distance - кинематический шар (без столкновений) у кости захвата и
// сустав ball к телу цели с трением поворота capture_force * 0.2 (AMotor ODE); шар каждый шаг
// идёт к кости (move_kinematic). Сила сустава (IWorld::joint_load) больше capture_force -
// отпускает, больше половины - тянет персонажа к цели (как feedback ODE).
// ============================================================================

void CPHCapture::JoltCapture(const Fvector& capture_bone_position)
{
    CPHJoltWorld* w = ph_jolt_world();
    auto* e = static_cast<CJoltElement*>(m_taget_element);
    if (!w || !e->JoltBody().valid())
    {
        Release();
        return;
    }
    ph::IWorld& world = w->World();
    ph::BodyDesc d;
    d.shape = ph::ShapeType::sphere;
    d.radius = 0.05f;
    d.position = capture_bone_position;
    d.kinematic = true;
    d.mass = 1.f;
    m_jolt_anchor = world.create_body(d);
    if (!m_jolt_anchor.valid())
    {
        Release();
        return;
    }
    world.set_collision(m_jolt_anchor, ph::CollisionFlags::no_collision);
    ph::JointDesc jd;
    jd.body1 = m_jolt_anchor;
    jd.body2 = e->JoltBody();
    jd.type = ph::JointType::ball;
    jd.anchor = capture_bone_position;
    jd.friction = m_capture_force * 0.2f;
    m_jolt_joint = world.create_joint(jd);
    if (!m_jolt_joint.valid())
    {
        Release();
        return;
    }
    world.activate(e->JoltBody());
    static u32 s_logged = 0;
    if (s_logged < 16)
    {
        ++s_logged;
        DiagMsg("~ [ph] jolt capture: [%s] took [%s], force %.0f, mass %.1f kg",
            m_character->PhysicsRefObject() ? m_character->PhysicsRefObject()->ObjectName() : "?",
            m_taget_object ? m_taget_object->ObjectName() : "?", m_capture_force,
            m_taget_element->PhysicsShell()->getMass());
    }
}

void CPHCapture::JoltCapturedUpdate()
{
    CPHJoltWorld* w = ph_jolt_world();
    if (!w || !m_taget_element->isActive() || !m_jolt_joint.valid())
    {
        Release();
        return;
    }
    if (m_character->CPHObject::is_active())
        m_taget_element->Enable();
    Fvector capture_bone_position;
    capture_bone_position.set(m_capture_bone->mTransform.c);
    m_character->PhysicsRefObject()->ObjectXFORM().transform_tiny(capture_bone_position);
    Fvector f, t;
    if (w->World().joint_load(m_jolt_joint, f, t))
    {
        const float mag = f.magnitude();
        if (mag > m_capture_force)
        {
            static u32 s_logged = 0;
            if (s_logged < 16)
            {
                ++s_logged;
                DiagMsg("~ [ph] jolt capture: [%s] released - force %.0f > %.0f", m_taget_object->ObjectName(), mag,
                    m_capture_force);
            }
            Release();
            return;
        }
        if (b_character_feedback && mag > m_capture_force / 2.2f)
        {
            Fvector to;
            m_taget_element->GetGlobalPositionDynamic(&to);
            to.sub(capture_bone_position);
            to.normalize_safe();
            to.mul(m_capture_force / 15.f);
            m_character->ApplyForce(to.x, to.y, to.z);
        }
    }
    w->World().move_kinematic(m_jolt_anchor, capture_bone_position, Fquaternion{0.f, 0.f, 0.f, 1.f}, fixed_step);
}

void CPHCapture::JoltRelease()
{
    CPHJoltWorld* w = ph_jolt_world();
    if (w && m_jolt_joint.valid())
        w->World().destroy_joint(m_jolt_joint);
    if (w && m_jolt_anchor.valid())
        w->World().destroy_body(m_jolt_anchor);
    m_jolt_joint = {};
    m_jolt_anchor = {};
}

bool ph_captured_by(IPhysicsShellHolder* capturer, IPhysicsShellHolder* obj)
{
    if (!capturer || !obj)
        return false;
    IPHCapture* c = capturer->PHCapture();
    return c && c->CapturedObject() == obj;
}

void CPHCapture::RemoveConnection(IPhysicsShellHolder* O)
{
    if (m_taget_object == O)
    {
        Deactivate();
    }
}

void CPHCapture::NetRelcase(CPhysicsShell* s)
{
    VERIFY(s);
    VERIFY(s->get_ElementByStoreOrder(0));
    VERIFY(s->get_ElementByStoreOrder(0)->PhysicsRefObject());
    RemoveConnection(s->get_ElementByStoreOrder(0)->PhysicsRefObject());
}
