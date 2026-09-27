// net245 (P2.3b): оболочка предмета на Jolt. См. PHJoltShell.h и doc/physics_plan.md §2.6.
#include "StdAfx.h"
#include "PHJoltShell.h"
#include "PHJoltWorld.h"
#include "PHWorld.h"
#include "Physics.h" // phBoundaries
#include "IPhysicsShellHolder.h"
#include "DisablingParams.h"

#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Bone.hpp"
#include "xrMaterialSystem/GameMtlLib.h"

namespace
{
// Вызов, которого у Jolt-оболочки нет, - в лог один раз (перепись для следующих шагов)
void census(pcstr name)
{
    static xr_set<pcstr> seen;
    if (seen.insert(name).second)
        Msg("~ [ph] jolt shell: %s - not on jolt yet", name);
}

// Кватернион X-Ray сопряжён кватерниону физики (замер net242)
Fquaternion conj(const Fquaternion& q) { return Fquaternion{-q.x, -q.y, -q.z, q.w}; }

bool physic_shape(const SBoneShape& shape)
{
    return shape.type != SBoneShape::stNone && !shape.flags.is(SBoneShape::sfNoPhysics);
}

// Правая ортонормированная система с осью j = dir (ось цилиндра Jolt - Y)
Fmatrix cylinder_basis(const Fcylinder& c)
{
    Fmatrix m;
    m.identity();
    m.j.set(c.m_direction);
    if (m.j.square_magnitude() < EPS_S)
        m.j.set(0.f, 1.f, 0.f);
    m.j.normalize();
    Fvector::generate_orthonormal_basis(m.j, m.k, m.i);
    Fvector n;
    n.crossproduct(m.i, m.j);
    if (n.dotproduct(m.k) < 0.f) // левая - в правую
        m.i.invert();
    m.c.set(c.m_center);
    return m;
}
} // namespace

// ============================================================================
// CJoltElement
// ============================================================================

CJoltElement::CJoltElement(CJoltShell* shell) : m_shell(shell)
{
    // как dGeomCreateUserData у ODE
    m_data.pushing_neg = m_data.pushing_b_neg = false;
    m_data.b_static_colide = true;
    m_data.neg_tri = m_data.b_neg_tri = nullptr;
    m_data.last_pos[0] = m_data.last_pos[1] = m_data.last_pos[2] = -std::numeric_limits<float>::infinity();
    m_data.last_pos[3] = 0.f;
    m_data.ph_object = nullptr;
    m_data.ph_ref_object = nullptr;
    m_data.tri_material = 0;
    m_data.callback = ph_world ? ph_world->default_contact_shotmark() : nullptr; // ContactShotMark
    m_data.callback_data = nullptr;
    m_data.object_callbacks = nullptr;
    m_data.element_position = 0;
    m_data.bone_id = u16(-1);
    m_data.last_aabb_size.set(0.f, 0.f, 0.f);
    m_data.last_aabb_pos.set(0.f, 0.f, 0.f);
    mXFORM.identity();
    m_SelfID = BI_NONE;
    for (int i = 0; i < 2; ++i)
    {
        m_interp_pos[i].set(0.f, 0.f, 0.f);
        m_interp_rot[i].identity();
    }
    SetMaterial(GMLib.GetMaterialIdx("objects\\small_box")); // как у CPHGeometryOwner
}

CJoltElement::~CJoltElement()
{
    DestroyBody();
    xr_delete(m_data.object_callbacks);
}

ph::IWorld* CJoltElement::World() const
{
    CPHJoltWorld* w = ph_jolt_world();
    return w ? &w->World() : nullptr;
}

CPhysicsShell* CJoltElement::PhysicsShell() { return m_shell; }

// --- формы и масса ---

void CJoltElement::add_Box(const Fobb& V)
{
    Geom g{};
    g.type = SBoneShape::stBox;
    g.box = V;
    g.box.m_halfsize.x = std::max(g.box.m_halfsize.x, 0.005f);
    g.box.m_halfsize.y = std::max(g.box.m_halfsize.y, 0.005f);
    g.box.m_halfsize.z = std::max(g.box.m_halfsize.z, 0.005f);
    m_geoms.push_back(g);
}

void CJoltElement::add_Sphere(const Fsphere& V)
{
    Geom g{};
    g.type = SBoneShape::stSphere;
    g.sphere = V;
    m_geoms.push_back(g);
}

void CJoltElement::add_Cylinder(const Fcylinder& V)
{
    Geom g{};
    g.type = SBoneShape::stCylinder;
    g.cylinder = V;
    m_geoms.push_back(g);
}

void CJoltElement::add_Shape(const SBoneShape& shape) { add_Shape(shape, Fidentity); }

void CJoltElement::add_Shape(const SBoneShape& shape, const Fmatrix& offset)
{
    switch (shape.type)
    {
    case SBoneShape::stBox:
    {
        Fobb box = shape.box;
        box.transform(box, offset);
        add_Box(box);
        break;
    }
    case SBoneShape::stSphere:
    {
        Fsphere sphere = shape.sphere;
        offset.transform_tiny(sphere.P);
        add_Sphere(sphere);
        break;
    }
    case SBoneShape::stCylinder:
    {
        Fcylinder c = shape.cylinder;
        offset.transform_tiny(c.m_center);
        offset.transform_dir(c.m_direction);
        add_Cylinder(c);
        break;
    }
    default: break;
    }
}

void CJoltElement::add_geom(CODEGeom* g) { census("add_geom"); }
void CJoltElement::remove_geom(CODEGeom* g) { census("remove_geom"); }

float CJoltElement::GeomVolume(const Geom& g) const
{
    switch (g.type)
    {
    case SBoneShape::stBox: return 8.f * g.box.m_halfsize.x * g.box.m_halfsize.y * g.box.m_halfsize.z;
    case SBoneShape::stSphere: return 4.f / 3.f * PI * g.sphere.R * g.sphere.R * g.sphere.R;
    case SBoneShape::stCylinder: return PI * g.cylinder.m_radius * g.cylinder.m_radius * g.cylinder.m_height;
    }
    return 0.f;
}

float CJoltElement::getVolume()
{
    float v = 0.f;
    for (const Geom& g : m_geoms)
        v += GeomVolume(g);
    return v;
}

float CJoltElement::getDensity()
{
    const float v = getVolume();
    return v > 0.f ? m_mass / v : 0.f;
}

void CJoltElement::setMassMC(float M, const Fvector& mass_center)
{
    m_mass = M;
    m_mass_center.set(mass_center);
}

void CJoltElement::setDensityMC(float M, const Fvector& mass_center) { setMassMC(M * getVolume(), mass_center); }

void CJoltElement::setMass(float M) { m_mass = M; } // центр масс прежний; тело - при следующей активации

void CJoltElement::setDensity(float M)
{
    // центр масс - центр объёма форм (get_mc_data у ODE)
    float volume = 0.f;
    Fvector mc{0.f, 0.f, 0.f};
    for (const Geom& g : m_geoms)
    {
        const float v = GeomVolume(g);
        const Fvector& c = g.type == SBoneShape::stBox ? g.box.m_translate :
            g.type == SBoneShape::stSphere             ? g.sphere.P :
                                                         g.cylinder.m_center;
        mc.mad(c, v);
        volume += v;
    }
    if (volume > 0.f)
        mc.div(volume);
    setMassMC(M * volume, mc);
}

void CJoltElement::add_Mass(const SBoneShape& shape, const Fmatrix& offset, const Fvector& mass_center, float mass,
    CPHFracture* fracture)
{
    if (fracture)
        census("add_Mass(fracture)");
    Fvector child_com;
    offset.transform_tiny(child_com, mass_center);
    const float total = m_mass + mass;
    if (total <= 0.f)
        return;
    Fvector mc;
    mc.mul(m_mass_center, m_mass);
    mc.mad(child_com, mass);
    mc.div(total);
    m_mass_center.set(mc);
    m_mass = total;
}

void CJoltElement::set_BoxMass(const Fobb& box, float mass) { setMassMC(mass, box.m_translate); }

u16 CJoltElement::setGeomFracturable(CPHFracture& fracture)
{
    census("setGeomFracturable");
    return u16(-1);
}

CPHFracture& CJoltElement::Fracture(u16 num)
{
    R_ASSERT2(false, "jolt shell: no fractures");
    NODEFAULT;
#ifdef DEBUG
    return *(CPHFracture*)nullptr;
#endif
}

float CJoltElement::getRadius()
{
    if (m_geoms.empty())
        return 0.f;
    const Geom& g = m_geoms.back();
    switch (g.type)
    {
    case SBoneShape::stBox: return g.box.m_halfsize.x;
    case SBoneShape::stSphere: return g.sphere.R;
    case SBoneShape::stCylinder: return g.cylinder.m_radius;
    }
    return 0.f;
}

// --- тело Jolt ---

void CJoltElement::CreateBody(const Fmatrix& frame, const Fvector& lin_vel, const Fvector& ang_vel, bool disable)
{
    ph::IWorld* world = World();
    R_ASSERT2(world, "jolt shell without jolt world");
    DestroyBody();

    ph::RigidDesc d;
    for (const Geom& g : m_geoms)
    {
        ph::SubShape s;
        switch (g.type)
        {
        case SBoneShape::stBox:
        {
            Fmatrix m;
            g.box.xform_get(m);
            s.shape = ph::ShapeType::box;
            s.half_extents = g.box.m_halfsize;
            s.position = m.c;
            s.rotation = ph::rotation_from_xform(m);
            break;
        }
        case SBoneShape::stSphere:
            s.shape = ph::ShapeType::sphere;
            s.radius = g.sphere.R;
            s.position = g.sphere.P;
            break;
        case SBoneShape::stCylinder:
        {
            const Fmatrix m = cylinder_basis(g.cylinder);
            s.shape = ph::ShapeType::cylinder;
            s.radius = g.cylinder.m_radius;
            s.half_height = g.cylinder.m_height * 0.5f;
            s.position = m.c;
            s.rotation = ph::rotation_from_xform(m);
            break;
        }
        default: continue;
        }
        d.shapes.push_back(s);
    }
    const bool no_geoms = d.shapes.empty();
    m_awake = false; // проснётся через CJoltShell::OnWake (счётчик обработки объекта)
    if (no_geoms) // у ODE элемент без форм закреплён (Fix) - тут тоже, и ни с чем не сталкивается
    {
        ph::SubShape s;
        s.shape = ph::ShapeType::sphere;
        s.radius = 0.05f;
        d.shapes.push_back(s);
        m_fixed = true;
    }
    d.position = frame.c;
    d.rotation = ph::rotation_from_xform(frame);
    d.mass = m_mass > 0.f ? m_mass : 1.f;
    d.has_center_of_mass = !no_geoms;
    d.center_of_mass = m_mass_center;
    d.material = m_material;
    const SGameMtl* mtl = GMLib.GetMaterialByIdx(m_material);
    d.friction = mtl ? mtl->fPHFriction : 0.5f;
    d.user = u64(reinterpret_cast<uintptr_t>(&m_data)); // контакт: ph::GeomData тела (CPHJoltWorld)
    d.linear_damping = (1.f - 1.f / m_l_scale) / fixed_step;
    d.angular_damping = (1.f - 1.f / m_w_scale) / fixed_step;
    d.max_linear_velocity = m_l_limit;
    d.max_angular_velocity = m_w_limit;
    d.gravity_factor = m_gravity ? 1.f : 0.f;
    d.active = !disable;
    m_body = world->create_rigid(d);
    R_ASSERT2(m_body.valid(), "jolt shell: body not created");
    mXFORM.set(frame);
    ApplyCollision();
    // net245b: не усыплять тело после задания скорости - Jolt при DeactivateBody обнуляет
    // скорости (брошенные гранаты и болты падали под ноги); спящее - сразу d.active = false
    if (m_fixed)
        world->set_fixed(m_body, true);
    else if (!disable)
    {
        world->set_linear_velocity(m_body, lin_vel);
        world->set_angular_velocity(m_body, ang_vel);
    }
    FillInterpolation();
    m_updated = true;
    if (CPHJoltWorld* w = ph_jolt_world())
        w->AddShell(m_shell);
}

void CJoltElement::DestroyBody()
{
    if (!m_body.valid())
        return;
    if (CPHJoltWorld* w = ph_jolt_world())
    {
        w->RemoveShell(m_shell);
        w->World().destroy_body(m_body);
    }
    m_body = {};
    m_awake = false;
}

void CJoltElement::SetFrame(const Fmatrix& frame)
{
    mXFORM.set(frame);
    if (ph::IWorld* world = m_body.valid() ? World() : nullptr)
        world->set_transform(m_body, frame.c, ph::rotation_from_xform(frame));
}

void CJoltElement::GetBodyState(Fvector& com, Fquaternion& q) const
{
    ph::IWorld* world = World();
    Fquaternion qp;
    world->get_rotation(m_body, qp);
    q = conj(qp);
    world->get_center_of_mass(m_body, com);
}

void CJoltElement::FillInterpolation()
{
    if (!m_body.valid())
        return;
    GetBodyState(m_interp_pos[1], m_interp_rot[1]);
    m_interp_pos[0] = m_interp_pos[1];
    m_interp_rot[0] = m_interp_rot[1];
}

void CJoltElement::ApplyCollision()
{
    if (!m_body.valid())
        return;
    u32 flags = m_shell->m_collision;
    if (m_shell->m_collision_disabled || m_geoms.empty())
        flags |= ph::CollisionFlags::no_collision;
    World()->set_collision(m_body, flags);
}

// --- активация (у элемента - только тело: логика оболочки в CJoltShell) ---

void CJoltElement::Activate(const Fmatrix& m0, float dt01, const Fmatrix& m2, bool disable)
{
    Fvector v;
    v.sub(m2.c, m0.c);
    CreateBody(m0, v, Fvector{0.f, 0.f, 0.f}, disable);
    if (!disable)
        m_shell->OnWake();
}

void CJoltElement::Activate(const Fmatrix& transform, const Fvector& lin_vel, const Fvector& ang_vel, bool disable)
{
    CreateBody(transform, lin_vel, ang_vel, disable);
    if (!disable)
        m_shell->OnWake();
}

void CJoltElement::Activate(bool disable, bool not_set_bone_callbacks)
{
    Fmatrix globe;
    globe.mul_43(m_shell->mXFORM, mXFORM);
    CreateBody(globe, Fvector{0.f, 0.f, 0.f}, Fvector{0.f, 0.f, 0.f}, disable);
    if (!disable)
        m_shell->OnWake();
}

void CJoltElement::Activate(const Fmatrix& form, bool disable)
{
    Fmatrix globe;
    globe.mul_43(form, mXFORM);
    CreateBody(globe, Fvector{0.f, 0.f, 0.f}, Fvector{0.f, 0.f, 0.f}, disable);
    if (!disable)
        m_shell->OnWake();
}

void CJoltElement::Deactivate() { DestroyBody(); }

bool CJoltElement::isEnabled() const { return m_body.valid() && m_awake; }

void CJoltElement::Enable()
{
    if (!m_body.valid() || m_fixed)
        return;
    World()->activate(m_body);
    if (!m_awake)
        m_shell->OnWake();
}

// --- позы ---

void CJoltElement::GetGlobalTransformDynamic(Fmatrix* m) const
{
    if (!m_body.valid())
    {
        m->set(mXFORM);
        return;
    }
    ph::IWorld* world = World();
    Fvector pos;
    Fquaternion q;
    world->get_position(m_body, pos);
    world->get_rotation(m_body, q);
    *m = ph::xform_from_rotation(q, pos);
}

void CJoltElement::InterpolateGlobalTransform(Fmatrix* m)
{
    if (!m_updated || !ph_world)
    {
        GetGlobalTransformDynamic(m);
        return;
    }
    const float t = clampr(ph_world->m_frame_time / fixed_step, 0.f, 1.f);
    Fquaternion q;
    q.slerp(m_interp_rot[0], m_interp_rot[1], t);
    Fvector pos;
    pos.lerp(m_interp_pos[0], m_interp_pos[1], t);
    cv2bone_Xfrom(q, pos, *m);
    m_updated = false;
}

void CJoltElement::InterpolateGlobalPosition(Fvector* v)
{
    Fmatrix m;
    InterpolateGlobalTransform(&m);
    v->set(m.c);
}

void CJoltElement::GetGlobalPositionDynamic(Fvector* v)
{
    if (m_body.valid())
        World()->get_center_of_mass(m_body, *v);
    else
        mXFORM.transform_tiny(*v, m_mass_center);
}

const Fvector& CJoltElement::mass_Center() const
{
    if (m_body.valid())
        World()->get_center_of_mass(m_body, m_world_mass_center);
    else
        mXFORM.transform_tiny(m_world_mass_center, m_mass_center);
    return m_world_mass_center;
}

void CJoltElement::SetTransform(const Fmatrix& m0, motion_history_state history_state)
{
    SetFrame(m0);
    FillInterpolation();
    m_updated = true;
}

void CJoltElement::TransformPosition(const Fmatrix& form, motion_history_state history_state)
{
    Fmatrix frame;
    GetGlobalTransformDynamic(&frame);
    frame.mulA_43(form);
    SetFrame(frame);
    FillInterpolation();
    m_updated = true;
}

void CJoltElement::setQuaternion(const Fquaternion& quaternion)
{
    // центр масс на месте, поворот - новый (у ODE начало тела - центр масс)
    Fvector com;
    GetGlobalPositionDynamic(&com);
    Fmatrix frame;
    cv2bone_Xfrom(quaternion, com, frame);
    SetFrame(frame);
    m_updated = true;
}

void CJoltElement::get_Extensions(const Fvector& axis, float center_prg, float& lo_ext, float& hi_ext) const
{
    Fmatrix frame;
    GetGlobalTransformDynamic(&frame);
    lo_ext = flt_max;
    hi_ext = -flt_max;
    for (const Geom& g : m_geoms)
    {
        float lo, hi;
        GeomExtensions(g, frame, axis, center_prg, lo, hi);
        lo_ext = std::min(lo_ext, lo);
        hi_ext = std::max(hi_ext, hi);
    }
    if (m_geoms.empty())
    {
        lo_ext = hi_ext = frame.c.dotproduct(axis) - center_prg;
    }
}

void CJoltElement::GeomExtensions(
    const Geom& g, const Fmatrix& frame, const Fvector& axis, float center_prg, float& lo, float& hi) const
{
    Fmatrix local;
    float ext = 0.f;
    switch (g.type)
    {
    case SBoneShape::stBox:
    {
        g.box.xform_get(local);
        Fmatrix world;
        world.mul_43(frame, local);
        ext = _abs(axis.dotproduct(world.i)) * g.box.m_halfsize.x + _abs(axis.dotproduct(world.j)) * g.box.m_halfsize.y +
            _abs(axis.dotproduct(world.k)) * g.box.m_halfsize.z;
        local = world;
        break;
    }
    case SBoneShape::stSphere:
        local.translate(g.sphere.P);
        local.mulA_43(frame);
        ext = g.sphere.R;
        break;
    case SBoneShape::stCylinder:
    {
        Fmatrix world;
        world.mul_43(frame, cylinder_basis(g.cylinder));
        const float c = _abs(axis.dotproduct(world.j));
        const float s = _sqrt(std::max(0.f, 1.f - c * c));
        ext = c * g.cylinder.m_height * 0.5f + s * g.cylinder.m_radius;
        local = world;
        break;
    }
    default: local = frame; break;
    }
    const float dif = local.c.dotproduct(axis) - center_prg;
    lo = dif - ext;
    hi = dif + ext;
}

void CJoltElement::get_MaxAreaDir(Fvector& dir)
{
    dir.set(0.f, 1.f, 0.f);
    if (m_geoms.empty() || m_geoms.front().type != SBoneShape::stBox)
        return;
    // нормаль самой большой грани коробки - ось с наименьшей полушириной
    const Fobb& b = m_geoms.front().box;
    Fmatrix local, frame;
    b.xform_get(local);
    GetGlobalTransformDynamic(&frame);
    local.mulA_43(frame);
    const Fvector& h = b.m_halfsize;
    dir.set(h.x <= h.y && h.x <= h.z ? local.i : (h.y <= h.z ? local.j : local.k));
}

// --- скорости, силы, импульсы ---

void CJoltElement::get_LinearVel(Fvector& velocity) const
{
    if (!m_body.valid() || !m_awake)
    {
        velocity.set(0.f, 0.f, 0.f);
        return;
    }
    World()->get_linear_velocity(m_body, velocity);
}

void CJoltElement::get_AngularVel(Fvector& velocity) const
{
    if (!m_body.valid() || !m_awake)
    {
        velocity.set(0.f, 0.f, 0.f);
        return;
    }
    World()->get_angular_velocity(m_body, velocity);
}

void CJoltElement::GetPointVel(Fvector& res_vel, const Fvector& point) const
{
    if (!m_body.valid() || !m_awake)
    {
        res_vel.set(0.f, 0.f, 0.f);
        return;
    }
    World()->get_point_velocity(m_body, point, res_vel);
}

void CJoltElement::set_LinearVel(const Fvector& velocity)
{
    if (!m_body.valid() || m_fixed)
        return;
    Fvector v = velocity;
    const float mag = v.magnitude();
    if (mag > m_l_limit)
        v.mul(m_l_limit / mag);
    World()->set_linear_velocity(m_body, v);
}

void CJoltElement::set_AngularVel(const Fvector& velocity)
{
    if (!m_body.valid() || m_fixed)
        return;
    Fvector v = velocity;
    const float mag = v.magnitude();
    if (mag > m_w_limit)
        v.mul(m_w_limit / mag);
    World()->set_angular_velocity(m_body, v);
}

void CJoltElement::applyForce(const Fvector& dir, float val)
{
    applyForce(dir.x * val, dir.y * val, dir.z * val);
}

void CJoltElement::applyForce(float x, float y, float z)
{
    if (!m_body.valid() || m_fixed)
        return;
    Enable();
    World()->add_force(m_body, Fvector{x, y, z});
}

void CJoltElement::setForce(const Fvector& force) { applyForce(force.x, force.y, force.z); }

void CJoltElement::setTorque(const Fvector& torque)
{
    if (!m_body.valid() || m_fixed)
        return;
    Enable();
    World()->add_torque(m_body, torque);
}

void CJoltElement::applyGravityAccel(const Fvector& accel)
{
    Fvector f;
    f.mul(accel, m_mass);
    applyForce(f.x, f.y, f.z);
}

void CJoltElement::applyImpulse(const Fvector& dir, float val)
{
    if (!m_body.valid() || m_fixed)
        return;
    Enable();
    Fvector impulse;
    impulse.mul(dir, std::min(val, m_l_limit * m_mass)); // BodyCutForce: скорость не больше l_limit
    World()->add_impulse(m_body, impulse);
}

void CJoltElement::applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val, const u16 id)
{
    if (!m_body.valid() || m_fixed)
        return;
    Fmatrix frame;
    GetGlobalTransformDynamic(&frame);
    Fvector point;
    if (id == BI_NONE)
        GetGlobalPositionDynamic(&point);
    else
    {
        // pos - в системе кости id; в систему элемента (корневой кости) и в мир
        Fvector local = pos;
        IKinematics* K = m_shell->PKinematics();
        if (K && id != m_SelfID)
        {
            Fmatrix m;
            m.invert(K->LL_GetTransform(m_SelfID));
            m.mulB_43(K->LL_GetTransform(id));
            m.transform_tiny(local, pos);
        }
        frame.transform_tiny(point, local);
    }
    Enable();
    Fvector impulse;
    impulse.mul(dir, std::min(val, m_l_limit * m_mass));
    Fvector v0, v1;
    World()->get_linear_velocity(m_body, v0);
    World()->add_impulse_at(m_body, impulse, point);
    World()->get_linear_velocity(m_body, v1);
    static u32 s_logged = 0; // net245b: замер ударов по предметам (первые 32)
    if (s_logged < 32)
    {
        ++s_logged;
        Fvector com;
        GetGlobalPositionDynamic(&com);
        Msg("~ [ph] jolt hit: [%s] bone %u, impulse %.2f, mass %.2f, dv %.2f m/s (expected %.2f), arm %.2f m",
            m_data.ph_ref_object ? m_data.ph_ref_object->ObjectName() : "?", id, val, m_mass, v1.distance_to(v0),
            m_mass > 0.f ? val / m_mass : 0.f, point.distance_to(com));
    }
}

void CJoltElement::applyImpulseVsMC(const Fvector& pos, const Fvector& dir, float val)
{
    // pos - от центра масс в системе элемента
    if (!m_body.valid() || m_fixed)
        return;
    Fmatrix frame;
    GetGlobalTransformDynamic(&frame);
    Fvector local, point;
    local.add(m_mass_center, pos);
    frame.transform_tiny(point, local);
    Enable();
    Fvector impulse;
    impulse.mul(dir, val);
    World()->add_impulse_at(m_body, impulse, point);
}

void CJoltElement::applyImpulseVsGF(const Fvector& pos, const Fvector& dir, float val)
{
    // pos - в мире
    if (!m_body.valid() || m_fixed)
        return;
    Enable();
    Fvector impulse;
    impulse.mul(dir, val);
    World()->add_impulse_at(m_body, impulse, pos);
}

void CJoltElement::SetAirResistance(float linear, float angular)
{
    m_k_l = linear;
    m_k_w = angular;
}

void CJoltElement::GetAirResistance(float& linear, float& angular)
{
    linear = m_k_l;
    angular = m_k_w;
}

void CJoltElement::set_DynamicLimits(float l_limit, float w_limit)
{
    m_l_limit = l_limit;
    m_w_limit = w_limit;
    if (m_body.valid())
        World()->set_max_velocity(m_body, l_limit, w_limit);
}

void CJoltElement::set_DynamicScales(float l_scale, float w_scale)
{
    // у ODE скорость делится на scale каждый шаг - у Jolt то же как затухание
    m_l_scale = l_scale;
    m_w_scale = w_scale;
    if (m_body.valid())
        World()->set_damping(m_body, (1.f - 1.f / l_scale) / fixed_step, (1.f - 1.f / w_scale) / fixed_step);
}

void CJoltElement::set_ApplyByGravity(bool flag)
{
    m_gravity = flag;
    if (m_body.valid() && !m_fixed)
        World()->set_gravity_factor(m_body, flag ? 1.f : 0.f);
}

void CJoltElement::Fix()
{
    m_fixed = true;
    if (m_body.valid())
        World()->set_fixed(m_body, true);
}

void CJoltElement::ReleaseFixed()
{
    if (m_geoms.empty())
        return; // без форм - всегда закреплён
    m_fixed = false;
    if (m_body.valid())
    {
        World()->set_fixed(m_body, false);
        World()->set_gravity_factor(m_body, m_gravity ? 1.f : 0.f);
    }
}

void CJoltElement::SetMaterial(LPCSTR m) { SetMaterial(GMLib.GetMaterialIdx(m)); }

void CJoltElement::set_DisableParams(const SAllDDOParams& params)
{
    census("set_DisableParams"); // у Jolt свои пороги сна
}

void CJoltElement::SetAnimated(bool v)
{
    if (v)
        census("SetAnimated");
}

// --- колбэки (зов - net246) ---

void CJoltElement::set_ObjectContactCallback(ObjectContactCallbackFun* callback)
{
    xr_delete(m_data.object_callbacks);
    m_first_object_callback = callback;
    if (callback)
        m_data.object_callbacks = xr_new<CObjectContactCallback>(callback);
}

void CJoltElement::add_ObjectContactCallback(ObjectContactCallbackFun* callback)
{
    if (!callback)
        return;
    if (!m_data.object_callbacks)
    {
        m_data.object_callbacks = xr_new<CObjectContactCallback>(callback);
        m_first_object_callback = callback;
    }
    else if (!m_data.object_callbacks->HasCallback(callback))
        m_data.object_callbacks->Add(callback);
}

void CJoltElement::remove_ObjectContactCallback(ObjectContactCallbackFun* callback)
{
    CObjectContactCallback::RemoveCallback(m_data.object_callbacks, callback);
    if (callback == m_first_object_callback)
        m_first_object_callback = nullptr;
}

ObjectContactCallbackFun* CJoltElement::get_ObjectContactCallback() { return m_first_object_callback; }

// --- сетевое состояние ---

void CJoltElement::cv2bone_Xfrom(const Fquaternion& q, const Fvector& pos, Fmatrix& xform)
{
    xform.rotation(q);
    xform.c.set(pos);
    Fvector ic; // MulB43InverceLocalForm: от центра масс к началу элемента
    ic.set(m_mass_center);
    ic.invert();
    xform.transform_dir(ic);
    xform.c.add(ic);
}

void CJoltElement::cv2obj_Xfrom(const Fquaternion& q, const Fvector& pos, Fmatrix& xform)
{
    cv2bone_Xfrom(q, pos, xform);
    xform.mulB_43(m_shell->m_object_in_root);
}

void CJoltElement::get_State(SPHNetState& state)
{
    GetGlobalPositionDynamic(&state.position);
    if (m_body.valid())
    {
        Fvector com;
        GetBodyState(com, state.quaternion);
    }
    else
        state.quaternion.set(mXFORM);
    state.previous_position = m_interp_pos[0];
    state.previous_quaternion = m_interp_rot[0];
    get_LinearVel(state.linear_vel);
    get_AngularVel(state.angular_vel);
    state.force.set(0.f, 0.f, 0.f);
    state.torque.set(0.f, 0.f, 0.f);
    state.enabled = m_body.valid() && m_awake;
}

void CJoltElement::set_State(const SPHNetState& state)
{
    Fmatrix frame;
    cv2bone_Xfrom(state.quaternion, state.position, frame);
    SetFrame(frame);
    m_interp_pos[0] = state.previous_position;
    m_interp_rot[0] = state.previous_quaternion;
    m_interp_pos[1] = state.position;
    m_interp_rot[1] = state.quaternion;
    set_LinearVel(state.linear_vel);
    set_AngularVel(state.angular_vel);
    m_updated = true;
    if (!m_body.valid())
        return;
    if (state.enabled && !m_awake)
        Enable();
    if (!state.enabled && m_awake)
        m_shell->Disable();
}

void CJoltElement::net_Export(NET_Packet& P)
{
    SPHNetState state;
    get_State(state);
    state.net_Export(P);
}

void CJoltElement::net_Import(NET_Packet& P)
{
    SPHNetState state;
    state.net_Import(P);
    set_State(state);
}

// --- кости ---

void CJoltElement::ActivatingPos(const Fmatrix& bone)
{
    // ToBonePos: элемент - на позу корневой кости в мире; объект = элемент ∘ inv(кость)
    Fmatrix frame;
    frame.mul_43(m_shell->mXFORM, bone);
    SetFrame(frame);
    FillInterpolation();
    m_updated = true;
    m_activating = false;
    m_shell->m_object_in_root.invert(bone);
    m_shell->m_activating = false;
}

void CJoltElement::BonesCallBack(CBoneInstance* B)
{
    if (!m_body.valid())
        return;
    if (m_activating)
    {
        ActivatingPos(B->mTransform);
        B->set_callback_overwrite(TRUE);
    }
    Fmatrix parent;
    parent.invert(m_shell->mXFORM);
    B->mTransform.mul_43(parent, mXFORM);
}

// --- шаг мира ---

void CJoltElement::BeforeStep(float dt)
{
    if (!m_body.valid())
        return;
    if (!m_awake || m_fixed)
        return;
    // сопротивление воздуха как у ODE: квадратичное, но не больше, чем гасит скорость за шаг
    ph::IWorld* world = World();
    Fvector v, w;
    world->get_linear_velocity(m_body, v);
    world->get_angular_velocity(m_body, w);
    const float k = std::min(m_k_l * v.magnitude(), m_mass / dt);
    if (k > 0.f)
        world->add_force(m_body, Fvector().mul(v, -k));
    if (m_k_w > 0.f)
        world->add_torque(m_body, Fvector().mul(w, -m_k_w));
}

void CJoltElement::AfterStep()
{
    if (!m_body.valid())
        return;
    const bool awake = World()->is_active(m_body);
    if (awake && !m_awake)
        m_shell->OnWake();
    else if (!awake && m_awake)
        m_shell->OnSleep();
    if (!awake)
        return;
    m_interp_pos[0] = m_interp_pos[1];
    m_interp_rot[0] = m_interp_rot[1];
    GetBodyState(m_interp_pos[1], m_interp_rot[1]);
    m_updated = true;
    if (PhOutOfBoundaries(m_interp_pos[1]))
        m_shell->Disable();
}

// ============================================================================
// CJoltShell
// ============================================================================

CJoltShell::CJoltShell()
{
    m_pKinematics = nullptr;
#ifdef DEBUG
    dbg_obj = nullptr;
#endif
    mXFORM.identity();
    m_object_in_root.identity();
    m_element = xr_new<CJoltElement>(this);
    m_elements_stub.resize(1, nullptr);
}

CJoltShell::~CJoltShell()
{
    VERIFY(!isActive());
    m_element->DestroyBody();
    xr_delete(m_element);
}

bool CJoltShell::Supports(IKinematics& K)
{
    // AddElementRecursive у CPHShell: новый элемент - у первой видимой кости и у каждой
    // видимой кости с физической формой не на жёстком суставе; ломкие - разлом
    const u64 visible = K.LL_GetBonesVisible();
    struct walker
    {
        IKinematics& K;
        u64 visible;
        bool root_found{false};
        bool ok{true};
        void operator()(u16 id)
        {
            const IBoneData& bd = K.GetBoneData(id);
            const bool vis = (visible & (u64(1) << u64(id))) != 0;
            if (vis)
            {
                if (!root_found)
                    root_found = true;
                else if (physic_shape(bd.get_shape()))
                {
                    const SJointIKData& ik = bd.get_IK_data();
                    if (ik.type != jtRigid || ik.ik_flags.test(SJointIKData::flBreakable))
                        ok = false;
                }
            }
            for (u16 i = 0; ok && i < bd.GetNumChildren(); ++i)
                (*this)(bd.GetChild(i).GetSelfID());
        }
    } w{K, visible};
    w(K.LL_GetBoneRoot());
    return w.ok && w.root_found;
}

void CJoltShell::BonesCallback(CBoneInstance* B)
{
    auto* E = static_cast<CJoltElement*>(static_cast<CPhysicsElement*>(B->callback_param()));
    E->BonesCallBack(B);
}

// --- построение ---

void CJoltShell::build_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map)
{
    VERIFY(K);
    m_pKinematics = K;
    m_bones.clear();
    m_element->m_SelfID = BI_NONE;
    AddBoneRecursive(K->LL_GetBoneRoot(), Fidentity, p_geting_map);
}

void CJoltShell::preBuild_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map)
{
    census("preBuild_FromKinematics");
    build_FromKinematics(K, p_geting_map);
}

void CJoltShell::AddBoneRecursive(u16 id, const Fmatrix& parent, BONE_P_MAP* map)
{
    const IBoneData& bone = m_pKinematics->GetBoneData(id);
    Fmatrix position;
    position.mul_43(parent, bone.get_bind_transform());
    const bool visible = (m_pKinematics->LL_GetBonesVisible() & (u64(1) << u64(id))) != 0;
    if (visible)
    {
        CJoltElement& E = *m_element;
        if (E.m_SelfID == BI_NONE) // корень элемента
        {
            E.m_SelfID = id;
            E.mXFORM.set(position);
            u16 mtl = bone.get_game_mtl_idx();
            if (mtl == u16(-1))
                mtl = GMLib.GetMaterialIdx(bone.GetMaterialName().c_str());
            E.SetMaterial(mtl);
            if (physic_shape(bone.get_shape()))
            {
                E.add_Shape(bone.get_shape());
                E.m_geoms.back().bone = id;
                E.setMassMC(bone.get_mass(), bone.get_center_of_mass());
            }
        }
        else if (physic_shape(bone.get_shape()))
        {
            Fmatrix vs_root;
            vs_root.invert(E.mXFORM);
            vs_root.mulB_43(position);
            E.add_Shape(bone.get_shape(), vs_root);
            E.m_geoms.back().bone = id;
            E.add_Mass(bone.get_shape(), vs_root, bone.get_center_of_mass(), bone.get_mass());
        }
        m_bones.push_back(id);
        if (map)
        {
            auto it = map->find(id);
            if (it != map->end())
                it->second.element = m_element;
        }
    }
    for (u16 i = 0; i < bone.GetNumChildren(); ++i)
        AddBoneRecursive(bone.GetChild(i).GetSelfID(), position, map);
}

void CJoltShell::add_Element(CPhysicsElement* E)
{
    census("add_Element");
    R_ASSERT2(false, "jolt shell: add_Element");
}

void CJoltShell::add_Joint(CPhysicsJoint* E)
{
    census("add_Joint");
    R_ASSERT2(false, "jolt shell: add_Joint");
}

void CJoltShell::MassAddBox(float mass, const Fvector& full_size)
{
    census("MassAddBox");
    m_element->m_mass += mass;
}

// --- активация ---

void CJoltShell::VisUpdateActivate()
{
    ++m_active_count;
    IPhysicsShellHolder* ref = m_element->PhysicsRefObject();
    if (ref && m_active_count > 0)
    {
        m_active_count = 0;
        ref->ObjectProcessingActivate();
    }
}

void CJoltShell::VisUpdateDeactivate() { --m_active_count; }

void CJoltShell::OnWake()
{
    if (m_element->m_awake)
        return;
    m_element->m_awake = true;
    VisUpdateActivate();
}

void CJoltShell::OnSleep()
{
    DisableObject();
    m_element->FillInterpolation();
}

void CJoltShell::DisableObject()
{
    if (IPhysicsShellHolder* ref = m_element->PhysicsRefObject())
        ref->on_physics_disable();
    if (m_element->m_awake)
    {
        m_element->m_awake = false;
        VisUpdateDeactivate();
    }
    if (m_remove_character_collision_after_disable)
        DisableCharacterCollision();
}

void CJoltShell::Activate(const Fmatrix& m0, float dt01, const Fmatrix& m2, bool disable)
{
    if (!m_active)
        VisUpdateDeactivate();
    mXFORM.set(m0);
    Fmatrix globe;
    globe.mul_43(m0, m_element->mXFORM);
    m_element->CreateBody(globe, Fvector{0.f, 0.f, 0.f}, Fvector{0.f, 0.f, 0.f}, disable);
    m_active = true;
    if (!disable)
        OnWake();
    // как у CPHShell: объект встаёт ровно в m0 (с m_object_in_root, если он уже был)
    Fmatrix dyn;
    GetGlobalTransformDynamic(&dyn);
    Fmatrix T;
    T.mul_43(m0, Fmatrix().invert(dyn));
    m_element->TransformPosition(T, mh_clear);
    SetCallbacks();
    m_activating = true;
    m_element->m_activating = true;
    Fvector v;
    v.sub(m2.c, m0.c);
    m_element->set_LinearVel(v);
}

void CJoltShell::Activate(const Fmatrix& transform, const Fvector& lin_vel, const Fvector& ang_vel, bool disable)
{
    if (!m_active)
        VisUpdateDeactivate();
    mXFORM.set(transform);
    m_element->CreateBody(transform, lin_vel, ang_vel, disable);
    m_active = true;
    if (!disable)
        OnWake();
    SetCallbacks();
    m_activating = true;
    m_element->m_activating = true;
}

void CJoltShell::Activate(bool disable, bool not_set_bone_callbacks)
{
    if (!m_active)
        VisUpdateDeactivate();
    Fmatrix globe;
    globe.mul_43(mXFORM, m_element->mXFORM);
    m_element->CreateBody(globe, Fvector{0.f, 0.f, 0.f}, Fvector{0.f, 0.f, 0.f}, disable);
    m_active = true;
    if (!disable)
        OnWake();
    if (!not_set_bone_callbacks)
        SetCallbacks();
    m_activating = true;
    m_element->m_activating = true;
}

void CJoltShell::Deactivate()
{
    if (ph_world)
        ph_world->NetRelcase(this);
    if (!m_active)
        return;
    ZeroCallbacks();
    // соседи, лежавшие на предмете, просыпаются (StepTouch у ODE)
    if (m_element->m_body.valid())
    {
        Fvector lo, hi;
        ph::IWorld& world = ph_jolt_world()->World();
        world.get_bounds(m_element->m_body, lo, hi);
        lo.sub(Fvector{0.1f, 0.1f, 0.1f});
        hi.add(Fvector{0.1f, 0.1f, 0.1f});
        world.activate_in_box(lo, hi);
    }
    VisUpdateActivate();
    DisableObject();
    m_element->DestroyBody();
    m_element->m_activating = false;
    m_active = false;
    m_activating = false;
}

void CJoltShell::Enable()
{
    if (!m_active)
        return;
    m_element->Enable();
}

void CJoltShell::Disable()
{
    DisableObject();
    if (m_element->m_body.valid())
    {
        ph_jolt_world()->World().deactivate(m_element->m_body);
        m_element->FillInterpolation();
    }
}

void CJoltShell::Freeze() { census("Freeze"); }
void CJoltShell::UnFreeze() { census("UnFreeze"); }

// --- позы ---

void CJoltShell::InterpolateGlobalTransform(Fmatrix* m)
{
    m_element->InterpolateGlobalTransform(&m_element->mXFORM);
    m->mul_43(m_element->mXFORM, m_object_in_root);
    mXFORM.set(*m);
    IPhysicsShellHolder* ref = m_element->PhysicsRefObject();
    if (ref && m_active_count < 0)
    {
        ref->ObjectProcessingDeactivate();
        ref->ObjectSpatialMove();
        m_active_count = 0;
    }
}

void CJoltShell::GetGlobalTransformDynamic(Fmatrix* m)
{
    m_element->GetGlobalTransformDynamic(&m_element->mXFORM);
    m->mul_43(m_element->mXFORM, m_object_in_root);
    mXFORM.set(*m);
}

void CJoltShell::InterpolateGlobalPosition(Fvector* v)
{
    m_element->InterpolateGlobalPosition(v);
    v->add(m_object_in_root.c); // как у CPHShell (только перенос)
}

void CJoltShell::SetTransform(const Fmatrix& m0, motion_history_state history_state)
{
    mXFORM.set(m0);
    m_element->SetTransform(m0, history_state);
}

void CJoltShell::SetGlTransformDynamic(const Fmatrix& form)
{
    Fmatrix current;
    GetGlobalTransformDynamic(&current);
    Fmatrix T;
    T.mul_43(form, Fmatrix().invert(current));
    m_element->TransformPosition(T, mh_clear);
}

void CJoltShell::Update()
{
    if (!m_active)
        return;
    m_activating = false;
    m_element->m_activating = false;
    if (m_element->m_awake || m_element->m_updated)
        m_element->InterpolateGlobalTransform(&m_element->mXFORM);
    mXFORM.set(m_element->mXFORM);
}

void CJoltShell::UpdateRoot()
{
    if (!isFullActive())
        return;
    m_element->InterpolateGlobalTransform(&mXFORM);
}

void CJoltShell::ObjectToRootForm(const Fmatrix& form)
{
    Fmatrix ilf; // InverceLocalForm
    ilf.translate(m_element->m_mass_center);
    ilf.invert();
    Fmatrix M;
    M.mul_43(m_object_in_root, ilf);
    M.invert();
    mXFORM.mul_43(form, M);
}

void CJoltShell::net_Import(NET_Packet& P) { m_element->net_Import(P); }
void CJoltShell::net_Export(NET_Packet& P) { m_element->net_Export(P); }

void CJoltShell::PureStep(float step) { census("PureStep"); }

// --- столкновения ---

void CJoltShell::ApplyCollision() { m_element->ApplyCollision(); }

void CJoltShell::SetIgnoreStatic()
{
    m_collision |= ph::CollisionFlags::ignore_static;
    ApplyCollision();
}

void CJoltShell::SetIgnoreDynamic()
{
    m_collision |= ph::CollisionFlags::ignore_dynamic;
    ApplyCollision();
}

void CJoltShell::DisableCharacterCollision()
{
    m_collision |= ph::CollisionFlags::ignore_characters;
    ApplyCollision();
}

void CJoltShell::DisableCollision()
{
    m_collision_disabled = true;
    ApplyCollision();
}

void CJoltShell::EnableCollision()
{
    m_collision_disabled = false;
    ApplyCollision();
}

void CJoltShell::CreateShellAnimator(CInifile const* ini, LPCSTR section) { census("CreateShellAnimator"); }

// --- удары ---

void CJoltShell::applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val)
{
    if (!m_active)
        return;
    m_element->applyImpulseTrace(pos, dir, val, 0);
}

void CJoltShell::applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val, const u16 id)
{
    if (!m_active)
        return;
    if (id != BI_NONE && std::find(m_bones.begin(), m_bones.end(), id) == m_bones.end())
    {
        static u32 s_logged = 0; // net245b: удар в кость вне элемента - у ODE тоже без толчка
        if (s_logged < 16)
        {
            ++s_logged;
            IPhysicsShellHolder* ref = m_element->PhysicsRefObject();
            Msg("~ [ph] jolt hit: [%s] bone %u is not physical - ignored", ref ? ref->ObjectName() : "?", id);
        }
        return;
    }
    m_element->applyImpulseTrace(pos, dir, val, id);
}

void CJoltShell::applyHit(const Fvector& pos, const Fvector& dir, float val, const u16 id, ALife::EHitType hit_type)
{
    if (id == u16(-1))
        return;
    if (!m_pKinematics)
    {
        applyImpulseTrace(pos, dir, val);
        return;
    }
    if (hit_type != ALife::eHitTypeExplosion)
    {
        applyImpulseTrace(pos, dir, val, id);
        return;
    }
    // ExplosionHit: по форме - случайная точка в кубе радиуса и случайное направление
    if (!m_active)
        return;
    Enable();
    const u16 gn = u16(m_element->m_geoms.size());
    if (!gn)
        return;
    const float g_impulse = val / gn;
    for (u16 j = 0; j < gn; ++j)
    {
        Fvector r_dir, r_pos, r_box;
        const float rad = m_element->getRadius();
        r_box.set(rad, rad, rad);
        r_pos.random_point(r_box);
        r_dir.random_dir();
        if (!fis_zero(pos.magnitude(), EPS_L))
        {
            r_dir.mul(0.5f);
            r_dir.add(dir);
        }
        r_dir.normalize_safe();
        m_element->applyImpulseTrace(r_pos, r_dir, g_impulse, m_element->m_geoms[j].bone);
    }
}

// --- элементы и кости ---

CPhysicsElement* CJoltShell::get_Element(u16 bone_id)
{
    return std::find(m_bones.begin(), m_bones.end(), bone_id) != m_bones.end() ? m_element : nullptr;
}

CPhysicsElement* CJoltShell::get_Element(const shared_str& bone_name)
{
    return m_pKinematics ? get_Element(m_pKinematics->LL_BoneID(bone_name)) : nullptr;
}

CPhysicsElement* CJoltShell::get_Element(LPCSTR bone_name)
{
    return m_pKinematics ? get_Element(m_pKinematics->LL_BoneID(bone_name)) : nullptr;
}

CPhysicsElement* CJoltShell::NearestToPoint(const Fvector& point, NearestToPointCallback* cb)
{
    if (cb && !(*cb)(m_element))
        return nullptr;
    return m_element;
}

void CJoltShell::SetCallbacks()
{
    if (!m_pKinematics || m_element->m_SelfID == BI_NONE)
        return;
    CPhysicsElement* param = m_element;
    m_pKinematics->LL_GetBoneInstance(m_element->m_SelfID)
        .set_callback(bctPhysics, &CJoltShell::BonesCallback, param, FALSE);
    for (const u16 id : m_bones) // остальные - только чтобы кость знала свой элемент
    {
        if (id == m_element->m_SelfID)
            continue;
        CBoneInstance& bi = m_pKinematics->LL_GetBoneInstance(id);
        if (!bi.callback() || bi.callback_type() != bctPhysics)
            bi.set_callback(bctPhysics, nullptr, param);
    }
}

void CJoltShell::ZeroCallbacks()
{
    if (!m_pKinematics)
        return;
    const u16 count = m_pKinematics->LL_BoneCount();
    for (u16 id = 0; id < count; ++id)
    {
        CBoneInstance& bi = m_pKinematics->LL_GetBoneInstance(id);
        if (bi.callback_type() == bctPhysics)
            bi.reset_callback();
    }
}

void CJoltShell::ResetCallbacks(u16 id, Flags64& mask)
{
    census("ResetCallbacks");
    SetCallbacks();
}

void CJoltShell::EnabledCallbacks(BOOL val)
{
    if (val)
    {
        SetCallbacks();
        SetBonesCallbacksOverwrite(true);
    }
    else
        ZeroCallbacks();
}

void CJoltShell::SetBonesCallbacksOverwrite(bool v)
{
    if (m_pKinematics && m_element->m_SelfID != BI_NONE)
        m_pKinematics->LL_GetBoneInstance(m_element->m_SelfID).set_callback_overwrite(v);
}

void CJoltShell::ActivatingBonePoses(IKinematics& K) { census("ActivatingBonePoses"); }

void CJoltShell::ToAnimBonesPositions(motion_history_state history_state) { census("ToAnimBonesPositions"); }

bool CJoltShell::AnimToVelocityState(float dt, float l_limit, float a_limit)
{
    census("AnimToVelocityState");
    return false;
}

// ============================================================================

CPhysicsShell* P_create_ItemShell(IKinematics* K)
{
    if (K && ph_backend_jolt() && ph_jolt_world() && CJoltShell::Supports(*K)) // net248: мир есть и для актёра
        return xr_new<CJoltShell>();
    return P_create_Shell();
}
