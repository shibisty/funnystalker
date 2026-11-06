// net245 (P2.3b): оболочка предмета на Jolt. См. PHJoltShell.h и doc/physics_plan.md §2.6.
#include "StdAfx.h"
#include "PHJoltShell.h"
#include "PHJoltWorld.h"
#include "PHWorld.h"
#include "Physics.h" // phBoundaries
#include "IPhysicsShellHolder.h"
#include "DisablingParams.h"
#include "console_vars.h" // net264: ph_ragdoll_jolt
#include "matrix_utils.h" // net265: angular_diff
#include "Engine/xrEngine/device.h" // net270: Device.fTimeDelta (анимированная оболочка)

#include "Engine/xrEngine/api/render/Kinematics.h"
#include "Core/xrCore/Animation/Bone.hpp"
#include "Engine/xrEngine/materials/GameMtlLib.h"

namespace
{
// Вызов, которого у Jolt-оболочки нет, - в лог один раз (перепись для следующих шагов)
void census(pcstr name)
{
    static xr_set<pcstr> seen;
    if (seen.insert(name).second)
        DiagMsg("~ [ph] jolt shell: %s - not on jolt yet", name);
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
    d.group = m_shell->m_group; // net264: элементы одной оболочки друг с другом не сталкиваются
    m_body = world->create_rigid(d);
    R_ASSERT2(m_body.valid(), "jolt shell: body not created");
    mXFORM.set(frame);
    ApplyCollision();
    // net245b: не усыплять тело после задания скорости - Jolt при DeactivateBody обнуляет
    // скорости (брошенные гранаты и болты падали под ноги); спящее - сразу d.active = false
    if (m_fixed || m_animated) // net738: анимированное - кинематическое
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
        m_shell->OnWake(*this);
}

void CJoltElement::Activate(const Fmatrix& transform, const Fvector& lin_vel, const Fvector& ang_vel, bool disable)
{
    CreateBody(transform, lin_vel, ang_vel, disable);
    if (!disable)
        m_shell->OnWake(*this);
}

void CJoltElement::Activate(bool disable, bool not_set_bone_callbacks)
{
    Fmatrix globe;
    globe.mul_43(m_shell->mXFORM, mXFORM);
    CreateBody(globe, Fvector{0.f, 0.f, 0.f}, Fvector{0.f, 0.f, 0.f}, disable);
    if (!disable)
        m_shell->OnWake(*this);
}

void CJoltElement::Activate(const Fmatrix& form, bool disable)
{
    Fmatrix globe;
    globe.mul_43(form, mXFORM);
    CreateBody(globe, Fvector{0.f, 0.f, 0.f}, Fvector{0.f, 0.f, 0.f}, disable);
    if (!disable)
        m_shell->OnWake(*this);
}

void CJoltElement::Deactivate() { DestroyBody(); }

bool CJoltElement::isEnabled() const { return m_body.valid() && m_awake; }

void CJoltElement::Enable()
{
    ++m_shell->m_diag_enables; // net269
    if (!m_body.valid() || m_fixed)
        return;
    World()->activate(m_body);
    if (!m_awake)
        m_shell->OnWake(*this);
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
    m_shell->OnImpact(*this, Fvector().mul(dir, val), point); // net276: разлом
    static u32 s_logged = 0; // net245b: замер ударов по предметам (первые 32)
    if (s_logged < 32)
    {
        ++s_logged;
        Fvector com;
        GetGlobalPositionDynamic(&com);
        DiagMsg("~ [ph] jolt hit: [%s] bone %u, impulse %.2f, mass %.2f, dv %.2f m/s (expected %.2f), arm %.2f m",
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

// net738 (P9.1): анимированный элемент (коллизия по анимации персонажа) - кинематическое тело: позу
// ставит ToAnimBonesPositions, скорость - AnimToVelocityState; тяжести и отклика нет
void CJoltElement::SetAnimated(bool v)
{
    m_animated = v;
    if (m_body.valid() && !m_fixed)
        World()->set_fixed(m_body, v);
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
    ++m_shell->m_diag_states; // net269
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
    if (m_shell->m_element == this) // net264: объект - по корневому элементу
    {
        m_shell->m_object_in_root.invert(bone);
        m_shell->m_activating = false;
    }
    // net286: поза - когда встали все элементы, рэгдолл целиком выводится из статики
    // (правка net277 по одному элементу разрывала тело: половина над столешницей, половина под ней)
    if (m_shell->m_elements.size() > 1)
    {
        for (const CJoltElement* e : m_shell->m_elements)
            if (e->m_activating && e->m_body.valid())
                return;
        m_shell->ResolveStaticPose();
    }
}

// net277: провалы под уровень. У ODE тело за треугольником уровня выталкивается назад
// (neg_tri в dxGeomUserData, коллайдер треугольников); Jolt обратных сторон треугольников не
// видит, и ушедшее за поверхность тело проваливается насквозь, а на суставах повисает под землёй.
// Центр масс перешёл лицевую сторону непроходимого треугольника статики на отрезке from -> to
bool CJoltElement::CrossesStatic(const Fvector& from, const Fvector& to, ph::RayHit& hit) const
{
    if (m_fixed || m_shell->m_collision_disabled ||
        (m_shell->m_collision & (ph::CollisionFlags::ignore_static | ph::CollisionFlags::no_collision)))
        return false;
    Fvector dir;
    dir.sub(to, from);
    const float len = dir.magnitude();
    if (len < 0.005f)
        return false;
    dir.mul(1.f / len);
    if (!World()->ray_static(from, dir, len, hit) || dir.dotproduct(hit.normal) >= 0.f)
        return false; // нет или вышел из-за поверхности - не провал
    const SGameMtl* mtl = GMLib.GetMaterialByIdx(hit.material);
    return !(mtl && mtl->Flags.test(SGameMtl::flPassable));
}

void CJoltElement::LogStaticGuard(pcstr what, const ph::RayHit& hit, float moved) const
{
    static u32 s_logged = 0;
    if (s_logged >= 48)
        return;
    // net398: не больше 4 строк на объект - одна собака под асфальтом съедала весь запас
    static const void* s_objects[16]{};
    static u8 s_counts[16]{};
    const void* key = m_data.ph_ref_object;
    u32 slot = 0;
    while (slot < 16 && s_objects[slot] && s_objects[slot] != key)
        ++slot;
    if (slot < 16)
    {
        s_objects[slot] = key;
        if (s_counts[slot] >= 4)
            return;
        ++s_counts[slot];
    }
    ++s_logged;
    Fvector v{0.f, 0.f, 0.f};
    if (m_body.valid())
        World()->get_linear_velocity(m_body, v);
    const SGameMtl* mtl = GMLib.GetMaterialByIdx(hit.material);
    DiagMsg("~ [ph] jolt under level (%s): [%s] bone %u, %u elements, moved %.2f m, v %.1f m/s, surface %s n(%.2f %.2f %.2f) at (%.1f %.1f %.1f)",
        what, m_data.ph_ref_object ? m_data.ph_ref_object->ObjectName() : "?", u32(m_SelfID),
        u32(m_shell->m_elements.size()), moved, v.magnitude(), mtl ? mtl->m_Name.c_str() : "?", hit.normal.x,
        hit.normal.y, hit.normal.z, hit.point.x, hit.point.y, hit.point.z);
}

// Шаг: центр масс ушёл за поверхность - назад, в позу прошлого шага, без скорости внутрь
void CJoltElement::GuardStatic()
{
    ph::RayHit hit;
    const Fvector from = m_interp_pos[0], to = m_interp_pos[1];
    if (!CrossesStatic(from, to, hit))
        return;
    ph::IWorld* world = World();
    Fvector pos, v;
    Fquaternion rot;
    world->get_position(m_body, pos);
    world->get_rotation(m_body, rot);
    pos.add(Fvector().sub(from, to));
    world->set_transform(m_body, pos, rot);
    world->get_linear_velocity(m_body, v);
    const float vn = v.dotproduct(hit.normal);
    LogStaticGuard("step", hit, from.distance_to(to));
    if (vn < 0.f)
        world->set_linear_velocity(m_body, v.mad(hit.normal, -vn));
    m_interp_pos[1] = from;
    ++m_shell->m_diag_guards;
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
    // net266: без сброса таймера сна - иначе тело Jolt не засыпает (замер net265: активны все)
    if (k > 0.f || m_k_w > 0.f)
        world->add_drag(m_body, Fvector().mul(v, -std::max(k, 0.f)), Fvector().mul(w, -std::max(m_k_w, 0.f)));
}

void CJoltElement::AfterStep()
{
    if (!m_body.valid())
        return;
    const bool awake = World()->is_active(m_body);
    if (awake && !m_awake)
        m_shell->OnWake(*this);
    else if (!awake && m_awake)
        m_shell->OnSleep(*this);
    if (!awake)
        return;
    m_interp_pos[0] = m_interp_pos[1];
    m_interp_rot[0] = m_interp_rot[1];
    GetBodyState(m_interp_pos[1], m_interp_rot[1]);
    m_updated = true;
    GuardStatic(); // net277
    if (PhOutOfBoundaries(m_interp_pos[1]))
        m_shell->Disable();
}

// ============================================================================
// CJoltJoint (net264)
// ============================================================================

CJoltJoint::CJoltJoint(enumType type, CJoltElement* first, CJoltElement* second) : m_first(first), m_second(second)
{
    eType = type;
    bActive = false;
}

CJoltJoint::~CJoltJoint()
{
    Deactivate();
    if (m_back_ref)
        *m_back_ref = nullptr;
}

u16 CJoltJoint::GetAxesNumber()
{
    switch (eType)
    {
    case hinge: return 1;
    case hinge2:
    case slider: return 2;
    case full_control: return 3;
    default: return 0;
    }
}

void CJoltJoint::SetAxis(const Fvector& dir, eVs vs, int axis_num)
{
    const int from = axis_num < 0 ? 0 : axis_num, to = axis_num < 0 ? 2 : axis_num;
    for (int i = from; i <= to && i < 3; ++i)
    {
        m_axes[i].direction = dir;
        m_axes[i].vs = vs;
    }
}

void CJoltJoint::SetAnchorVs(const Fvector& pos, eVs vs)
{
    m_anchor = pos;
    m_anchor_vs = vs;
}

void CJoltJoint::SetLimits(const float low, const float high, const int axis_num)
{
    const int from = axis_num < 0 ? 0 : axis_num, to = axis_num < 0 ? 2 : axis_num;
    for (int i = from; i <= to && i < 3; ++i)
    {
        m_axes[i].lo = low;
        m_axes[i].hi = high;
        m_axes[i].limited = true;
    }
}

void CJoltJoint::SetHiLimitDynamic(int axis_num, float limit) { census("joint SetHiLimitDynamic"); }
void CJoltJoint::SetLoLimitDynamic(int axis_num, float limit) { census("joint SetLoLimitDynamic"); }
// net276 (P3.4): разлом сустава. Пороги - как у ODE: сустав (CPHJointDestroyInfo::Update) -
// |сила|^2 или |момент|^2 больше force^2 / ph_break_common_factor (момент - с порогом силы, как у
// ODE); жёсткая кость (CPHFracture::Update) - |сила| * factor > force или |момент| * factor >
// torque * 1e7. Сила жёсткой кости у ODE - внутренняя между частями тела (F1*m2 - F2*m1)/M; у
// Jolt части - два тела на суставе fixed, и сила сустава - она же (удар по части передаётся
// через сустав той же долей m1/M, импульс удара / шаг - как AddImpact у ODE)
void CJoltJoint::SetBreakable(float force, float torque)
{
    m_break = Break::joint;
    m_break_force = force;
    m_break_torque = torque;
}

void CJoltJoint::SetRigidBreakable(float force, float torque)
{
    m_break = Break::rigid;
    m_break_force = force;
    m_break_torque = torque;
}

bool CJoltJoint::BreakByImpact(float scaled_force)
{
    if (m_break != Break::rigid || m_broken || scaled_force <= m_break_force)
        return m_broken;
    m_broken = true;
    static u32 s_logged = 0;
    if (s_logged < 32)
    {
        ++s_logged;
        IPhysicsShellHolder* ref = m_second->PhysicsRefObject();
        DiagMsg("~ [ph] jolt break [%s] bone %u by hit: force*factor %.1f, limit %.0f", ref ? ref->ObjectName() : "?",
            u32(m_bone), scaled_force, m_break_force);
    }
    return true;
}

bool CJoltJoint::CheckBreak()
{
    if (m_break == Break::none || m_broken || !m_id.valid())
        return m_broken;
    CPHJoltWorld* w = ph_jolt_world();
    Fvector f, t;
    if (!w || !w->World().joint_load(m_id, f, t))
        return false;
    const float k = ph_console::phBreakCommonFactor;
    float ratio; // нагрузка / порог (> 1 - сломан)
    if (m_break == Break::joint)
    {
        const float lim = m_break_force / _sqrt(k);
        ratio = std::max(f.magnitude(), t.magnitude()) / std::max(lim, EPS_S);
    }
    else
    {
        constexpr float torque_factor = 10000000.f; // PHFracture.cpp
        ratio = std::max(f.magnitude() * k / std::max(m_break_force, EPS_S),
            t.magnitude() * k / std::max(m_break_torque * torque_factor, EPS_S));
    }
    m_broken = ratio > 1.f;
    // замер: пиковые нагрузки ломких суставов (удары, падения) - насколько близко к порогу
    static u32 s_peaks = 0;
    if (!m_broken && ratio > 0.25f && ratio > m_peak_ratio * 1.5f && s_peaks < 40)
    {
        ++s_peaks;
        IPhysicsShellHolder* ref = m_second->PhysicsRefObject();
        DiagMsg("~ [ph] jolt break load [%s] bone %u: force %.0f N, torque %.0f N*m - %.0f%% of limit",
            ref ? ref->ObjectName() : "?", u32(m_bone), f.magnitude(), t.magnitude(), ratio * 100.f);
    }
    m_peak_ratio = std::max(m_peak_ratio, ratio);
    if (m_broken)
    {
        static u32 s_logged = 0; // замер: что и с какой силой ломается (первые 32)
        if (s_logged < 32)
        {
            ++s_logged;
            IPhysicsShellHolder* ref = m_second->PhysicsRefObject();
            DiagMsg("~ [ph] jolt break [%s] bone %u (%s): force %.0f N, torque %.0f N*m, limit %.0f/%.0f, factor %g",
                ref ? ref->ObjectName() : "?", u32(m_bone), m_break == Break::rigid ? "rigid" : "joint", f.magnitude(),
                t.magnitude(), m_break_force, m_break_torque, k);
        }
    }
    return m_broken;
}

// Оси, которых касается axis_num (-1 - все оси типа), как CPHJoint::LimitAxisNum
void CJoltJoint::AxesRange(int axis_num, int& from, int& to) const
{
    const int n = eType == ball ? 0 : (eType == hinge ? 1 : (eType == full_control ? 3 : 2));
    if (axis_num < 0 || n == 0)
    {
        from = 0;
        to = n - 1;
        return;
    }
    from = to = std::min(axis_num, n - 1);
}

void CJoltJoint::ApplyMotor(int axis)
{
    if (!m_id.valid())
        return;
    ++m_first->m_shell->m_diag_motors; // net269
    if (CPHJoltWorld* w = ph_jolt_world())
        w->World().joint_motor(m_id, axis, m_axes[axis].force, m_axes[axis].velocity);
}

// net267: мотор оси, как CPHJoint::SetForceAndVelocity: скорость угла ODE, момент не больше
// force; скорость 0 - трение сустава (так его задаёт и сборка оболочки). Двери ph_door
// закрывают и открывают мотором, set_max_force_and_velocity(0, 0) - свободно
void CJoltJoint::SetForceAndVelocity(const float force, const float velocity, const int axis_num)
{
    int from, to;
    AxesRange(axis_num, from, to);
    for (int i = from; i <= to; ++i)
    {
        // net270: трупы зовут это каждый кадр (set_JointResistance - трение суставов растёт
        // после смерти); без изменений - не трогать сустав
        if (m_axes[i].force == force && m_axes[i].velocity == velocity)
            continue;
        m_axes[i].force = force;
        m_axes[i].velocity = velocity;
        ApplyMotor(i);
    }
}

void CJoltJoint::SetVelocity(const float velocity, const int axis_num)
{
    int from, to;
    AxesRange(axis_num, from, to);
    for (int i = from; i <= to; ++i)
    {
        if (m_axes[i].velocity == velocity)
            continue;
        m_axes[i].velocity = velocity;
        ApplyMotor(i);
    }
}

// net274: у ODE сустав с закреплённым первым элементом (рама двери - fixed_bones спавна)
// строится с обратной осью (CPHJoint::Create*: body_for_joint = 0 -> axis.invert, ODE
// dJOINT_REVERSE): физически мотор и пределы те же (замер probe 27.09), но угол читается с
// другим знаком, а пределы - [-hi, -lo] (CPHJoint::GetLimits). ph_door сравнивает одно с
// другим: закрыта - угол у нижнего предела; без этого дверь Jolt «закрывалась» и тут же
// открывалась назад
bool CJoltJoint::ReversedOde() const { return m_first && m_first->m_fixed; }

void CJoltJoint::GetLimits(float& lo_limit, float& hi_limit, int axis_num)
{
    const Axis& a = m_axes[clampr(axis_num, 0, 2)];
    lo_limit = ReversedOde() ? -a.hi : a.lo;
    hi_limit = ReversedOde() ? -a.lo : a.hi;
}

void CJoltJoint::GetAxisDir(int num, Fvector& axis, eVs& vs)
{
    const Axis& a = m_axes[clampr(num, 0, 2)];
    axis = a.direction;
    vs = a.vs;
}

Fvector CJoltJoint::WorldAxis(int num, const Fmatrix& first, const Fmatrix& second) const
{
    const Axis& a = m_axes[num];
    Fvector axis;
    switch (a.vs)
    {
    case vs_first: first.transform_dir(axis, a.direction); break;
    case vs_second: second.transform_dir(axis, a.direction); break;
    default: axis = a.direction; break;
    }
    axis.normalize_safe();
    return axis;
}

void CJoltJoint::GetAxisDirDynamic(int num, Fvector& axis)
{
    Fmatrix first, second;
    m_first->GetGlobalTransformDynamic(&first);
    m_second->GetGlobalTransformDynamic(&second);
    axis = WorldAxis(clampr(num, 0, 2), first, second);
}

void CJoltJoint::GetAnchorDynamic(Fvector& anchor)
{
    Fmatrix m;
    if (m_anchor_vs == vs_first)
        m_first->GetGlobalTransformDynamic(&m);
    else if (m_anchor_vs == vs_second)
        m_second->GetGlobalTransformDynamic(&m);
    else
        m.set(m_first->m_shell->mXFORM);
    m.transform_tiny(anchor, m_anchor);
}

// ============================================================================
// net294 (P3.6, §2.8 п. 4): активный рэгдолл. Мотор оси (как SetForceAndVelocity) тянет угол к
// цели: скорость = kp x ошибка (не больше vmax), момент - не больше силы. Моторы игры (трение
// суставов трупа, set_JointResistance) в m_axes не трогаются и возвращаются по окончании
// ============================================================================

bool CJoltJoint::DriveCapture()
{
    int from, to;
    AxesRange(-1, from, to);
    if (!m_id.valid() || m_broken || m_break == Break::rigid || to < from)
        return false;
    Fvector a;
    ph_jolt_world()->World().joint_angles(m_id, a);
    m_drive_target[0] = a.x;
    m_drive_target[1] = a.y;
    m_drive_target[2] = a.z;
    m_drive = true;
    return true;
}

void CJoltJoint::DriveStep(float force, float kp, float vmax)
{
    if (!m_drive || !m_id.valid())
        return;
    int from, to;
    AxesRange(-1, from, to);
    ph::IWorld& world = ph_jolt_world()->World();
    Fvector a;
    world.joint_angles(m_id, a);
    const float angle[3] = {a.x, a.y, a.z};
    for (int i = from; i <= to; ++i)
    {
        float err = m_drive_target[i] - angle[i];
        if (err > PI)
            err -= PI_MUL_2;
        else if (err < -PI)
            err += PI_MUL_2;
        const float vel = std::clamp(err * kp, -vmax, vmax);
        world.joint_motor(m_id, i, force, vel);
    }
}

void CJoltJoint::DriveRelease()
{
    if (!m_drive)
        return;
    m_drive = false;
    int from, to;
    AxesRange(-1, from, to);
    for (int i = from; i <= to; ++i)
        ApplyMotor(i);
}

float CJoltJoint::GetAxisAngle(int axis_num)
{
    if (!m_id.valid())
        return 0.f;
    Fvector a;
    ph_jolt_world()->World().joint_angles(m_id, a);
    // net320: номер оси - как у ODE (CPHJoint::GetAxisAngle): у шарнира и колеса он не важен,
    // угол один. ph_door спрашивает get_axis_angle(90) - раньше это была ось z, всегда 0: у
    // двери с обратной осью (net274, пределы [0, hi]) «закрыта» сразу, close_action фиксировала
    // створку там, где она стояла, - открытая дверь на «использовать» не закрывалась
    int axis = 0; // шарнир, колесо (Angle1) - одна ось
    if (eType == slider)
        axis = axis_num == 1 ? 1 : 0;
    else if (eType == full_control)
        axis = clampr(axis_num, 0, 2);
    const float angle = axis == 0 ? a.x : (axis == 1 ? a.y : a.z);
    return ReversedOde() ? -angle : angle; // net274
}

void CJoltJoint::Create()
{
    CPHJoltWorld* w = ph_jolt_world();
    if (m_id.valid() || !w || !m_first->m_body.valid() || !m_second->m_body.valid())
        return;
    Fmatrix first, second;
    m_first->GetGlobalTransformDynamic(&first);
    m_second->GetGlobalTransformDynamic(&second);
    ph::JointDesc d;
    d.body1 = m_first->m_body;
    d.body2 = m_second->m_body;
    GetAnchorDynamic(d.anchor);
    // как CPHJoint::CalcAxis: диапазон сдвигается в [-pi, pi] и так, чтобы ноль (поза при
    // создании) был внутри
    const auto limit = [](const Axis& a) {
        ph::JointLimit l;
        l.limited = a.limited;
        float lo = a.lo, hi = a.hi;
        if (lo < -PI)
        {
            hi -= lo + PI;
            lo = -PI;
        }
        if (lo > 0.f)
        {
            hi -= lo;
            lo = 0.f;
        }
        if (hi > PI)
        {
            lo -= hi - PI;
            hi = PI;
        }
        if (hi < 0.f)
        {
            lo -= hi;
            hi = 0.f;
        }
        l.lo = lo;
        l.hi = hi;
        return l;
    };
    switch (eType)
    {
    case ball: d.type = ph::JointType::ball; break;
    case hinge:
        d.type = ph::JointType::hinge;
        d.axis0 = WorldAxis(0, first, second);
        d.limits[0] = limit(m_axes[0]);
        break;
    case hinge2: // net267: колесо - руль (ось 0, предел) и вращение (ось 1); подвески нет
        d.type = ph::JointType::wheel;
        d.axis0 = WorldAxis(0, first, second);
        d.axis2 = WorldAxis(1, first, second);
        d.limits[0] = limit(m_axes[0]);
        break;
    case full_control:
        d.type = ph::JointType::full;
        d.axis0 = WorldAxis(0, first, second);
        d.axis2 = WorldAxis(2, first, second);
        for (int i = 0; i < 3; ++i)
            d.limits[i] = limit(m_axes[i]);
        break;
    case slider:
        d.type = ph::JointType::slider;
        d.axis0 = WorldAxis(0, first, second);
        d.limits[0].limited = m_axes[0].limited; // сдвиг - как задан
        d.limits[0].lo = m_axes[0].lo;
        d.limits[0].hi = m_axes[0].hi;
        d.limits[1] = limit(m_axes[1]);
        break;
    }
    if (m_break == Break::rigid) // net276: жёсткая ломкая кость - часть тела родителя
        d.type = ph::JointType::fixed;
    // трение (мотор со скоростью 0, одинаковый по осям - так его задаёт сборка) - в описание
    // сустава: без пробуждения тел; иначе - моторы по осям (net267)
    int from, to;
    AxesRange(-1, from, to);
    bool uniform_friction = true;
    for (int i = from; i <= to; ++i)
        uniform_friction &= fis_zero(m_axes[i].velocity) && m_axes[i].force == m_axes[from].force;
    if (uniform_friction && to >= from)
        d.friction = std::max(m_axes[from].force, 0.f);
    m_id = w->World().create_joint(d);
    bActive = m_id.valid();
    if (!uniform_friction)
        for (int i = from; i <= to; ++i)
            if (m_axes[i].force > 0.f)
                ApplyMotor(i);
}

void CJoltJoint::Deactivate()
{
    if (m_id.valid())
    {
        if (CPHJoltWorld* w = ph_jolt_world())
            w->World().destroy_joint(m_id);
        m_id = {};
    }
    bActive = false;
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
    m_elements.push_back(m_element);
    m_elements_stub.resize(1, nullptr);
}

CJoltShell::~CJoltShell()
{
    VERIFY(!isActive());
    DestroyAttachments(); // net275
    DetachJoints();
    xr_delete(m_animator);
    for (CJoltJoint* j : m_joints)
        xr_delete(j);
    m_joints.clear();
    for (CJoltElement* e : m_elements)
    {
        e->DestroyBody();
        xr_delete(e);
    }
    m_elements.clear();
    m_element = nullptr;
}

namespace
{
u32 new_group() // группа тел оболочки (net276: и у куска после разлома)
{
    static u32 s_group = 0;
    return ++s_group;
}

// Обход видимых костей как AddElementRecursive: accept(кость, первая видимая)
template <typename Fn>
bool walk_visible(IKinematics& K, Fn&& accept)
{
    const u64 visible = K.LL_GetBonesVisible();
    bool root_found = false, ok = true;
    const auto rec = [&](auto&& self, u16 id) -> void {
        const IBoneData& bd = K.GetBoneData(id);
        if ((visible & (u64(1) << u64(id))) != 0)
        {
            ok = ok && accept(bd, !root_found);
            root_found = true;
        }
        for (u16 i = 0; ok && i < bd.GetNumChildren(); ++i)
            self(self, bd.GetChild(i).GetSelfID());
    };
    rec(rec, K.LL_GetBoneRoot());
    return ok && root_found;
}
} // namespace

bool CJoltShell::Supports(IKinematics& K)
{
    // AddElementRecursive у CPHShell: новый элемент - у первой видимой кости и у каждой
    // видимой кости с физической формой не на жёстком суставе; ломкие - разлом
    return walk_visible(K, [](const IBoneData& bd, bool first) {
        if (first || !physic_shape(bd.get_shape()))
            return true;
        const SJointIKData& ik = bd.get_IK_data();
        return ik.type == jtRigid && !ik.ik_flags.test(SJointIKData::flBreakable);
    });
}

bool CJoltShell::SupportsRagdoll(IKinematics& K)
{
    return walk_visible(K, [](const IBoneData& bd, bool first) {
        if (first || !physic_shape(bd.get_shape()))
            return true;
        const SJointIKData& ik = bd.get_IK_data();
        if (ik.ik_flags.test(SJointIKData::flBreakable))
            return false; // разлом - P3.4
        return ik.type == jtRigid || ik.type == jtJoint || ik.type == jtCloth || ik.type == jtNone;
    });
}

// net267 (P3.3): физобъект - суставы любых типов (jtWheel - колесо, jtSlider - ящик);
// net276 (P3.4): и ломкие кости
bool CJoltShell::SupportsObject(IKinematics& K)
{
    return walk_visible(K, [](const IBoneData& bd, bool first) {
        if (first || !physic_shape(bd.get_shape()))
            return true;
        const SJointIKData& ik = bd.get_IK_data();
        return ik.type == jtRigid || ik.type == jtJoint || ik.type == jtCloth || ik.type == jtWheel ||
            ik.type == jtSlider || ik.type == jtNone;
    });
}

void CJoltShell::BonesCallback(CBoneInstance* B)
{
    auto* E = static_cast<CJoltElement*>(static_cast<CPhysicsElement*>(B->callback_param()));
    E->BonesCallBack(B);
}

// --- построение ---

void CJoltShell::ClearElements()
{
    for (CJoltJoint* j : m_joints)
        xr_delete(j);
    m_joints.clear();
    for (size_t i = 1; i < m_elements.size(); ++i)
        xr_delete(m_elements[i]);
    m_elements.resize(1);
    m_element->m_geoms.clear();
    m_element->m_mass = 0.f;
    m_element->m_mass_center.set(0.f, 0.f, 0.f);
    m_element->m_parent = nullptr;
    m_element->m_SelfID = BI_NONE;
}

void CJoltShell::build_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map)
{
    VERIFY(K);
    VERIFY(!m_active);
    m_pKinematics = K;
    ClearElements();
    m_bone_element.assign(K->LL_BoneCount(), u16(-1));
    AddElementRecursive(nullptr, K->LL_GetBoneRoot(), Fidentity, p_geting_map);
    m_elements_stub.resize(m_elements.size(), nullptr);
    // группа тел: у оболочки из нескольких элементов - своя (элементы не сталкиваются)
    m_group = m_elements.size() > 1 ? new_group() : 0;
    UpdateBreakable(); // net276
}

void CJoltShell::preBuild_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map)
{
    build_FromKinematics(K, p_geting_map);
}

// Порт CPHShell::AddElementRecursive; net276 (P3.4): ломкая жёсткая кость - свой элемент на
// суставе fixed (у ODE - геометрии в элементе родителя и CPHFracture)
void CJoltShell::AddElementRecursive(CJoltElement* root_e, u16 id, const Fmatrix& global_parent, BONE_P_MAP* map)
{
    const IBoneData& bone = m_pKinematics->GetBoneData(id);
    Fmatrix position;
    position.mul_43(global_parent, bone.get_bind_transform());
    // net302: кость колеса машины - без элемента и формы (колесо - VehicleConstraint), кость ведёт игра
    if (root_e && std::find(m_skip_bones.begin(), m_skip_bones.end(), id) != m_skip_bones.end())
    {
        m_bone_element[id] = u16(-1);
        if (map)
        {
            const auto it = map->find(id);
            if (it != map->end())
            {
                it->second.joint = nullptr;
                it->second.element = nullptr;
            }
        }
        for (u16 i = 0; i < bone.GetNumChildren(); ++i)
            AddElementRecursive(root_e, bone.GetChild(i).GetSelfID(), position, map);
        return;
    }
    const bool visible = (m_pKinematics->LL_GetBonesVisible() & (u64(1) << u64(id))) != 0;
    if (!visible)
    {
        for (u16 i = 0; i < bone.GetNumChildren(); ++i)
            AddElementRecursive(root_e, bone.GetChild(i).GetSelfID(), position, map);
        return;
    }
    const bool shape = physic_shape(bone.get_shape());
    const SJointIKData& ik = bone.get_IK_data();
    // как у CPHShell: ломкая - с флагом, не корневая и не жёсткая без формы
    const bool breakable =
        ik.ik_flags.test(SJointIKData::flBreakable) && root_e && !(!shape && ik.type == jtRigid);
    CJoltElement* E = root_e;
    CJoltJoint* J = nullptr;
    if (shape || !root_e)
    {
        if (ik.type == jtRigid && root_e && !breakable)
        {
            Fmatrix vs_root;
            vs_root.invert(root_e->mXFORM);
            vs_root.mulB_43(position);
            root_e->add_Shape(bone.get_shape(), vs_root);
            root_e->m_geoms.back().bone = id;
            root_e->add_Mass(bone.get_shape(), vs_root, bone.get_center_of_mass(), bone.get_mass());
        }
        else
        {
            // новый элемент; корневой уже есть (m_elements[0]) - берётся под первую кость
            if (!root_e)
                E = m_element;
            else
            {
                E = xr_new<CJoltElement>(this);
                m_elements.push_back(E);
            }
            E->m_SelfID = id;
            E->m_data.bone_id = id; // net315: кость элемента - в контакт (урон collision_damage по кости)
            E->mXFORM.set(position);
            u16 mtl = bone.get_game_mtl_idx();
            if (mtl == u16(-1))
                mtl = GMLib.GetMaterialIdx(bone.GetMaterialName().c_str());
            E->SetMaterial(mtl);
            E->set_ParentElement(root_e);
            if (shape)
            {
                E->add_Shape(bone.get_shape());
                E->m_geoms.back().bone = id;
                E->setMassMC(bone.get_mass(), bone.get_center_of_mass());
            }
            if (root_e)
            {
                if (ik.type == jtRigid) // net276: ломкая жёсткая кость
                {
                    J = xr_new<CJoltJoint>(CPhysicsJoint::ball, root_e, E);
                    J->SetAnchorVsSecondElement(0.f, 0.f, 0.f);
                    J->SetRigidBreakable(ik.break_force, ik.break_torque);
                }
                else
                {
                    J = BuildJoint(bone, root_e, E);
                    if (J && breakable)
                        J->SetBreakable(ik.break_force, ik.break_torque);
                }
                if (J)
                {
                    J->SetBoneID(id);
                    m_joints.push_back(J);
                }
            }
        }
    }
    const auto it_e = std::find(m_elements.begin(), m_elements.end(), E);
    m_bone_element[id] = u16(it_e - m_elements.begin());
    if (map)
    {
        const auto it = map->find(id);
        if (it != map->end())
        {
            // net302: ломкая жёсткая кость - у ODE сустава нет (формы в элементе родителя + CPHFracture),
            // игре - тоже нет: двери машины (CCar::SDoor) - только на суставе hinge, «дверь» на
            // ломкой жёсткой кости (Нива мода) у ODE не открывается, а шарнир Jolt ронял R_ASSERT
            it->second.joint = (ik.type == jtRigid) ? nullptr : J;
            it->second.element = E;
        }
    }
    for (u16 i = 0; i < bone.GetNumChildren(); ++i)
        AddElementRecursive(E, bone.GetChild(i).GetSelfID(), position, map);
}

// Порт BuildJoint (PHShellBuildJoint.h) на CJoltJoint
CJoltJoint* CJoltShell::BuildJoint(const IBoneData& bone, CJoltElement* first, CJoltElement* second)
{
    static const Fvector basis[3] = {{1.f, 0.f, 0.f}, {0.f, 1.f, 0.f}, {0.f, 0.f, 1.f}};
    const SJointIKData& ik = bone.get_IK_data();
    const auto set_limit = [&](CJoltJoint& J, u8 limit_num, int axis_num) {
        J.SetLimits(bone.lo_limit(limit_num), bone.hi_limit(limit_num), axis_num);
    };
    const auto hinge = [&](u8 limit_num) {
        auto* J = xr_new<CJoltJoint>(CPhysicsJoint::hinge, first, second);
        J->SetAnchorVsSecondElement(0.f, 0.f, 0.f);
        J->SetAxisDirVsSecondElement(basis[limit_num], 0);
        set_limit(*J, limit_num, 0);
        return J;
    };
    const auto full = [&](u8 l0, u8 l1, u8 l2) {
        auto* J = xr_new<CJoltJoint>(CPhysicsJoint::full_control, first, second);
        J->SetAnchorVsSecondElement(0.f, 0.f, 0.f);
        const u8 limit_num[3] = {l0, l1, l2};
        J->SetAxisDirVsSecondElement(basis[l0], 0);
        J->SetAxisDirVsSecondElement(basis[l2], 2);
        for (int i = 0; i < 3; ++i)
            set_limit(*J, limit_num[i], i);
        return J;
    };
    CJoltJoint* J = nullptr;
    switch (ik.type)
    {
    case jtCloth:
        J = xr_new<CJoltJoint>(CPhysicsJoint::ball, first, second);
        J->SetAnchorVsSecondElement(0.f, 0.f, 0.f);
        break;
    case jtJoint:
    {
        const bool eqx = !!fsimilar(ik.limits[0].limit.x, ik.limits[0].limit.y),
                   eqy = !!fsimilar(ik.limits[1].limit.x, ik.limits[1].limit.y),
                   eqz = !!fsimilar(ik.limits[2].limit.x, ik.limits[2].limit.y);
        if (eqx)
            J = eqy ? hinge(2) : (eqz ? hinge(1) : full(2, 0, 1));
        else if (eqy)
            J = eqz ? hinge(0) : full(2, 1, 0);
        else if (eqz)
            J = full(0, 2, 1);
        else
            J = full(2, 0, 1);
        break;
    }
    case jtSlider:
        J = xr_new<CJoltJoint>(CPhysicsJoint::slider, first, second);
        J->SetAnchorVsSecondElement(0.f, 0.f, 0.f);
        J->SetLimits(ik.limits[0].limit.x, ik.limits[0].limit.y, 0);
        set_limit(*J, 1, 1);
        break;
    case jtWheel:
        J = xr_new<CJoltJoint>(CPhysicsJoint::hinge2, first, second);
        J->SetAnchorVsSecondElement(0.f, 0.f, 0.f);
        J->SetAxisDirVsSecondElement(1.f, 0.f, 0.f, 0);
        J->SetAxisDirVsSecondElement(0.f, 0.f, 1.f, 1);
        set_limit(*J, 0, 0);
        break;
    default: break; // jtNone - без сустава
    }
    if (J)
        J->SetForceAndVelocity(ik.friction);
    return J;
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

void CJoltShell::OnWake(CJoltElement& e)
{
    if (e.m_awake)
        return;
    e.m_awake = true;
    if (m_awake_elements++ == 0)
    {
        VisUpdateActivate();
        ++m_diag_wakes;
    }
}

CJoltShell::AwakeDiag CJoltShell::DiagAwake(bool reset)
{
    AwakeDiag d{m_awake_elements, int(m_elements.size()), 0, m_diag_wakes, m_diag_enables, m_diag_states,
        m_diag_motors, 0.f, 0.f};
    for (CJoltElement* e : m_elements)
    {
        d.fixed += e->m_fixed ? 1 : 0;
        if (!e->m_awake || !e->m_body.valid())
            continue;
        Fvector v, w;
        e->World()->get_linear_velocity(e->m_body, v);
        e->World()->get_angular_velocity(e->m_body, w);
        d.max_v = std::max(d.max_v, v.magnitude());
        d.max_w = std::max(d.max_w, w.magnitude());
    }
    if (reset)
        m_diag_wakes = m_diag_enables = m_diag_states = m_diag_motors = 0;
    return d;
}

void CJoltShell::OnSleep(CJoltElement& e)
{
    if (!e.m_awake)
        return;
    e.m_awake = false;
    e.FillInterpolation();
    if (m_awake_elements > 0 && --m_awake_elements == 0)
    {
        VisUpdateDeactivate();
        DisableObject();
    }
}

void CJoltShell::DisableObject()
{
    if (IPhysicsShellHolder* ref = m_element->PhysicsRefObject())
        ref->on_physics_disable();
    if (m_remove_character_collision_after_disable)
        DisableCharacterCollision();
}

void CJoltShell::BeforeStep(float dt)
{
    for (CJoltElement* e : m_elements)
        e->BeforeStep(dt);
    if (m_drive.active)
        DriveUpdate(dt); // net294
}

void CJoltShell::AfterStep()
{
    for (size_t i = 0; i < m_elements.size(); ++i)
        m_elements[i]->AfterStep();
    // net276 (P3.4): нагрузка ломких суставов (PhDataUpdate CPHShellSplitterHolder у ODE)
    if (m_breakable && m_active && !m_breaking_blocked && !m_split_inactive)
    {
        CheckImpacts();
        for (CJoltJoint* j : m_joints)
            if (j->isBreakable() && !j->Broken() && j->CheckBreak())
                m_fractured = true;
    }
    if (!m_fractured)
    {
        m_impacts.clear();
        m_impacts_checked = 0;
    }
}

// Тела всех элементов в позе привязки относительно mXFORM и суставы в этой позе: нули
// суставов - поза привязки, как у ODE (CPHShell::Build создаёт суставы до того, как первая
// выборка костей поставит элементы на анимацию)
void CJoltShell::CreateBodies(bool disable)
{
    for (CJoltElement* e : m_elements)
    {
        Fmatrix globe;
        globe.mul_43(mXFORM, e->mXFORM);
        e->CreateBody(globe, Fvector{0.f, 0.f, 0.f}, Fvector{0.f, 0.f, 0.f}, disable);
    }
    for (CJoltJoint* j : m_joints)
        j->Create();
    m_active = true;
    static u32 s_logged = 0; // замер: из чего собрана оболочка из костей (первые 24)
    if (m_elements.size() > 1 && s_logged < 24)
    {
        ++s_logged;
        u32 joints = 0;
        for (CJoltJoint* j : m_joints)
            joints += j->bActive ? 1 : 0;
        IPhysicsShellHolder* ref = m_element->PhysicsRefObject();
        DiagMsg("~ [ph] jolt bones shell [%s]: %u elements, %u/%u joints, mass %.1f kg", ref ? ref->ObjectName() : "?",
            u32(m_elements.size()), joints, u32(m_joints.size()), getMass());
    }
    if (!disable)
        for (CJoltElement* e : m_elements)
            OnWake(*e);
}

void CJoltShell::Build(bool disable)
{
    // у ODE Build создаёт тела вне мира, в мир их кладёт RunSimulation; у Jolt тело сразу в
    // мире - поэтому тела и суставы создаёт RunSimulation (скелет трупа строится при появлении НПС)
}

void CJoltShell::RunSimulation(bool place_current_forms)
{
    if (m_active)
        return;
    VisUpdateDeactivate();
    CreateBodies(false);
    SetCallbacks();
    m_activating = true;
    for (CJoltElement* e : m_elements)
        e->m_activating = true;
}

void CJoltShell::Activate(const Fmatrix& m0, float dt01, const Fmatrix& m2, bool disable)
{
    if (!m_active)
        VisUpdateDeactivate();
    mXFORM.set(m0);
    CreateBodies(disable);
    // как у CPHShell: объект встаёт ровно в m0 (с m_object_in_root, если он уже был)
    Fmatrix dyn;
    GetGlobalTransformDynamic(&dyn);
    Fmatrix T;
    T.mul_43(m0, Fmatrix().invert(dyn));
    TransformPosition(T, mh_clear);
    SetCallbacks();
    m_activating = true;
    for (CJoltElement* e : m_elements)
        e->m_activating = true;
    Fvector v;
    v.sub(m2.c, m0.c);
    set_LinearVel(v);
}

void CJoltShell::Activate(const Fmatrix& transform, const Fvector& lin_vel, const Fvector& ang_vel, bool disable)
{
    if (!m_active)
        VisUpdateDeactivate();
    mXFORM.set(transform);
    if (m_elements.size() == 1)
    {
        m_element->CreateBody(transform, lin_vel, ang_vel, disable);
        m_active = true;
        if (!disable)
            OnWake(*m_element);
    }
    else
    {
        CreateBodies(disable);
        set_LinearVel(lin_vel);
        set_AngularVel(ang_vel);
    }
    SetCallbacks();
    m_activating = true;
    for (CJoltElement* e : m_elements)
        e->m_activating = true;
}

void CJoltShell::Activate(bool disable, bool not_set_bone_callbacks)
{
    if (!m_active)
        VisUpdateDeactivate();
    CreateBodies(disable);
    if (!not_set_bone_callbacks)
        SetCallbacks();
    m_activating = true;
    for (CJoltElement* e : m_elements)
        e->m_activating = true;
}

void CJoltShell::Deactivate()
{
    if (ph_world)
        ph_world->NetRelcase(this);
    DestroyAttachments(); // net275: предмет в руке - до тел этой оболочки
    m_drive.active = false; // net294
    DetachJoints();
    m_impacts.clear(); // net276
    m_impacts_checked = 0;
    if (!m_active)
        return;
    ZeroCallbacks();
    // соседи, лежавшие на оболочке, просыпаются (StepTouch у ODE)
    ph::IWorld& world = ph_jolt_world()->World();
    for (CJoltElement* e : m_elements)
    {
        if (!e->m_body.valid())
            continue;
        Fvector lo, hi;
        world.get_bounds(e->m_body, lo, hi);
        lo.sub(Fvector{0.1f, 0.1f, 0.1f});
        hi.add(Fvector{0.1f, 0.1f, 0.1f});
        world.activate_in_box(lo, hi);
    }
    VisUpdateActivate();
    const bool was_awake = m_awake_elements > 0;
    for (CJoltElement* e : m_elements)
        e->m_awake = false;
    m_awake_elements = 0;
    if (was_awake)
        VisUpdateDeactivate();
    DisableObject();
    for (CJoltJoint* j : m_joints)
        j->Deactivate();
    for (CJoltElement* e : m_elements)
    {
        e->DestroyBody();
        e->m_activating = false;
    }
    m_active = false;
    m_activating = false;
}

void CJoltShell::Enable()
{
    if (!m_active)
        return;
    for (CJoltElement* e : m_elements)
        e->Enable();
}

void CJoltShell::Disable()
{
    for (CJoltElement* e : m_elements)
        if (e->m_body.valid())
            ph_jolt_world()->World().deactivate(e->m_body);
    const bool was_awake = m_awake_elements > 0;
    for (CJoltElement* e : m_elements)
    {
        e->m_awake = false;
        e->FillInterpolation();
    }
    m_awake_elements = 0;
    if (was_awake)
        VisUpdateDeactivate();
    DisableObject();
}

void CJoltShell::Freeze() { census("Freeze"); }
void CJoltShell::UnFreeze() { census("UnFreeze"); }

// --- позы ---

void CJoltShell::InterpolateGlobalTransform(Fmatrix* m)
{
    for (CJoltElement* e : m_elements)
        e->InterpolateGlobalTransform(&e->mXFORM);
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
    for (CJoltElement* e : m_elements)
        e->GetGlobalTransformDynamic(&e->mXFORM);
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
    for (CJoltElement* e : m_elements)
        e->SetTransform(m0, history_state);
}

void CJoltShell::TransformPosition(const Fmatrix& form, motion_history_state history_state)
{
    for (CJoltElement* e : m_elements)
        e->TransformPosition(form, history_state);
}

void CJoltShell::SetGlTransformDynamic(const Fmatrix& form)
{
    Fmatrix current;
    GetGlobalTransformDynamic(&current);
    Fmatrix T;
    T.mul_43(form, Fmatrix().invert(current));
    TransformPosition(T, mh_clear);
}

void CJoltShell::Update()
{
    if (!m_active)
        return;
    m_activating = false;
    for (CJoltElement* e : m_elements)
    {
        e->m_activating = false;
        if (e->m_awake || e->m_updated)
            e->InterpolateGlobalTransform(&e->mXFORM);
    }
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

// --- масса, силы, свойства - как у CPHShell: по всем элементам ---

void CJoltShell::setMass(float M)
{
    const float volume = getVolume();
    for (CJoltElement* e : m_elements)
        e->setMass(volume > 0.f ? e->getVolume() / volume * M : M / float(m_elements.size()));
}

void CJoltShell::setMass1(float M)
{
    for (CJoltElement* e : m_elements)
        e->setMass(M / float(m_elements.size()));
}

void CJoltShell::setDensity(float M)
{
    for (CJoltElement* e : m_elements)
        e->setDensity(M);
}

float CJoltShell::getMass()
{
    float m = 0.f;
    for (CJoltElement* e : m_elements)
        m += e->getMass();
    return m;
}

float CJoltShell::getVolume()
{
    float v = 0.f;
    for (CJoltElement* e : m_elements)
        v += e->getVolume();
    return v;
}

float CJoltShell::getDensity()
{
    const float v = getVolume();
    return v > 0.f ? getMass() / v : 0.f;
}

void CJoltShell::get_Extensions(const Fvector& axis, float center_prg, float& lo_ext, float& hi_ext) const
{
    lo_ext = flt_max;
    hi_ext = -flt_max;
    for (CJoltElement* e : m_elements)
    {
        float lo, hi;
        e->get_Extensions(axis, center_prg, lo, hi);
        lo_ext = std::min(lo_ext, lo);
        hi_ext = std::max(hi_ext, hi);
    }
}

void CJoltShell::applyForce(const Fvector& dir, float val)
{
    if (!m_active)
        return;
    const float m = getMass();
    if (m <= 0.f)
        return;
    for (CJoltElement* e : m_elements)
        e->applyForce(dir, val / m * e->getMass());
}

void CJoltShell::applyForce(float x, float y, float z)
{
    Fvector dir{x, y, z};
    const float val = dir.magnitude();
    if (fis_zero(val))
        return;
    dir.div(val);
    applyForce(dir, val);
}

void CJoltShell::setTorque(const Fvector& torque)
{
    for (CJoltElement* e : m_elements)
        e->setTorque(torque);
}

void CJoltShell::setForce(const Fvector& force)
{
    for (CJoltElement* e : m_elements)
        e->setForce(force);
}

void CJoltShell::applyGravityAccel(const Fvector& accel)
{
    if (!m_active)
        return;
    Fvector a;
    a.mul(accel, float(m_elements.size())); // как CPHShell
    for (CJoltElement* e : m_elements)
        e->applyGravityAccel(a);
}

void CJoltShell::SetAirResistance(float linear, float angular)
{
    for (CJoltElement* e : m_elements)
        e->SetAirResistance(linear, angular);
}

void CJoltShell::set_DynamicLimits(float l_limit, float w_limit)
{
    for (CJoltElement* e : m_elements)
        e->set_DynamicLimits(l_limit, w_limit);
}

void CJoltShell::set_DynamicScales(float l_scale, float w_scale)
{
    for (CJoltElement* e : m_elements)
        e->set_DynamicScales(l_scale, w_scale);
}

void CJoltShell::set_ContactCallback(ContactCallbackFun* callback)
{
    for (CJoltElement* e : m_elements)
        e->set_ContactCallback(callback);
}

void CJoltShell::set_ObjectContactCallback(ObjectContactCallbackFun* callback)
{
    for (CJoltElement* e : m_elements)
        e->set_ObjectContactCallback(callback);
}

void CJoltShell::SetAnimated(bool v)
{
    for (CJoltElement* e : m_elements)
        e->SetAnimated(v);
}

void CJoltShell::add_ObjectContactCallback(ObjectContactCallbackFun* callback)
{
    for (CJoltElement* e : m_elements)
        e->add_ObjectContactCallback(callback);
}

void CJoltShell::remove_ObjectContactCallback(ObjectContactCallbackFun* callback)
{
    for (CJoltElement* e : m_elements)
        e->remove_ObjectContactCallback(callback);
}

void CJoltShell::set_CallbackData(void* cd)
{
    for (CJoltElement* e : m_elements)
        e->set_CallbackData(cd);
}

void CJoltShell::set_PhysicsRefObject(IPhysicsShellHolder* ref_object)
{
    for (CJoltElement* e : m_elements)
        e->set_PhysicsRefObject(ref_object);
}

void CJoltShell::set_LinearVel(const Fvector& velocity)
{
    for (CJoltElement* e : m_elements)
        e->set_LinearVel(velocity);
}

void CJoltShell::set_AngularVel(const Fvector& velocity)
{
    for (CJoltElement* e : m_elements)
        e->set_AngularVel(velocity);
}

void CJoltShell::set_ApplyByGravity(bool flag)
{
    for (CJoltElement* e : m_elements)
        e->set_ApplyByGravity(flag);
}

void CJoltShell::SetMaterial(u16 m)
{
    for (CJoltElement* e : m_elements)
        e->SetMaterial(m);
}

void CJoltShell::SetMaterial(LPCSTR m)
{
    for (CJoltElement* e : m_elements)
        e->SetMaterial(m);
}

void CJoltShell::set_DisableParams(const SAllDDOParams& params)
{
    for (CJoltElement* e : m_elements)
        e->set_DisableParams(params);
}

void CJoltShell::SetRagDoll()
{
    for (CJoltElement* e : m_elements)
        e->m_data.ragdoll = true;
}

void CJoltShell::set_JointResistance(float force)
{
    for (CJoltJoint* j : m_joints)
        j->SetForceAndVelocity(force);
}

// --- столкновения ---

void CJoltShell::ApplyCollision()
{
    for (CJoltElement* e : m_elements)
        e->ApplyCollision();
}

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

// net270 (P3.5): как CPhysicsShellAnimator ODE (там - сустав к миру с целью по анимации на
// каждый управляемый элемент): тут управляемые элементы кинематические, их ведёт
// AnimatorOnFrame; суставы оболочки удаляются, если нет leave_joints = all
void CJoltShell::CreateShellAnimator(CInifile const* ini, LPCSTR section)
{
    if (m_animator || !ini || !ini->section_exist(section))
        return;
    m_animator = xr_new<JoltAnimator>();
    IPhysicsShellHolder* obj = m_element->PhysicsRefObject();
    m_animator->start.set(obj ? obj->ObjectXFORM() : mXFORM);
    bool all_bones = true;
    if (ini->line_exist(section, "controled_bones"))
    {
        LPCSTR controled = ini->r_string(section, "controled_bones");
        all_bones = xr_strcmp(controled, "all") == 0;
        if (!all_bones && m_pKinematics)
        {
            const int n = _GetItemCount(controled);
            for (int i = 0; i < n; ++i)
            {
                string64 name;
                _GetItem(controled, i, name);
                if (CJoltElement* e = ElementOfBone(m_pKinematics->LL_BoneID(name)))
                    m_animator->elements.push_back(e);
            }
        }
    }
    if (all_bones)
        m_animator->elements = m_elements;
    for (CJoltElement* e : m_animator->elements)
    {
        e->m_fixed = true; // кинематическое: его не толкают, силы не прикладываются
        if (e->m_body.valid())
            e->World()->set_fixed(e->m_body, true);
    }
    const bool leave_joints =
        ini->line_exist(section, "leave_joints") && xr_strcmp(ini->r_string(section, "leave_joints"), "all") == 0;
    if (!leave_joints)
    {
        for (CJoltJoint* j : m_joints)
            xr_delete(j);
        m_joints.clear();
    }
    static u32 s_logged = 0;
    if (s_logged < 16)
    {
        ++s_logged;
        DiagMsg("~ [ph] jolt animated shell [%s]: %u controlled of %u elements, joints %s", obj ? obj->ObjectName() : "?",
            u32(m_animator->elements.size()), u32(m_elements.size()), leave_joints ? "left" : "removed");
    }
}

// Как CPhysicsShellAnimator::OnFrame: кости управляемых элементов - по анимации (колбэк
// физики снят), тело - туда же кинематически за кадр
void CJoltShell::AnimatorOnFrame()
{
    if (!m_animator || !m_pKinematics)
        return;
    for (CJoltElement* e : m_animator->elements)
    {
        CBoneInstance& B = m_pKinematics->LL_GetBoneInstance(e->m_SelfID);
        B.set_callback(B.callback_type(), nullptr, B.callback_param(), false);
    }
    m_pKinematics->CalculateBones_Invalidate();
    m_pKinematics->CalculateBones(true);
    const float dt = std::max(Device.fTimeDelta, fixed_step);
    for (CJoltElement* e : m_animator->elements)
    {
        if (!e->m_body.valid() || e->m_SelfID == BI_NONE)
            continue;
        Fmatrix target;
        target.mul_43(m_animator->start, m_pKinematics->LL_GetBoneInstance(e->m_SelfID).mTransform);
        e->World()->move_kinematic(e->m_body, target.c, ph::rotation_from_xform(target), dt);
    }
}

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
    CJoltElement* E = id == BI_NONE ? m_element : ElementOfBone(id);
    if (!E)
    {
        static u32 s_logged = 0; // net245b: удар в кость вне элемента - у ODE тоже без толчка
        if (s_logged < 16)
        {
            ++s_logged;
            IPhysicsShellHolder* ref = m_element->PhysicsRefObject();
            DiagMsg("~ [ph] jolt hit: [%s] bone %u is not physical - ignored", ref ? ref->ObjectName() : "?", id);
        }
        return;
    }
    E->applyImpulseTrace(pos, dir, val, id);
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
    // net286: доли импульса - как у ODE (ExplosionHit): элементу val / N^(1/4), его формам поровну.
    // Было val / (все формы) - в сумме в N^(3/4) раз меньше (у сталкера ~15 элементов - в 7-8 раз),
    // и труп от гранаты почти не шевелился
    if (m_elements.empty())
        return;
    const float e_impulse = val / _sqrt(_sqrt(float(m_elements.size())));
    static u32 s_logged = 0;
    if (s_logged < 24)
    {
        ++s_logged;
        IPhysicsShellHolder* ref = m_element->PhysicsRefObject();
        DiagMsg("~ [ph] jolt blast: [%s] impulse %.1f, %u elements, per element %.1f, mass %.1f kg",
            ref ? ref->ObjectName() : "?", val, u32(m_elements.size()), e_impulse, getMass());
    }
    for (CJoltElement* e : m_elements)
    {
        if (e->m_geoms.empty())
            continue;
        const float g_impulse = e_impulse / float(e->m_geoms.size());
        for (const CJoltElement::Geom& g : e->m_geoms)
        {
            Fvector r_dir, r_pos, r_box;
            const float rad = e->getRadius();
            r_box.set(rad, rad, rad);
            r_pos.random_point(r_box);
            r_dir.random_dir();
            if (!fis_zero(pos.magnitude(), EPS_L))
            {
                r_dir.mul(0.5f);
                r_dir.add(dir);
            }
            r_dir.normalize_safe();
            e->applyImpulseTrace(r_pos, r_dir, g_impulse, g.bone);
        }
    }
}

// --- элементы и кости ---

CJoltElement* CJoltShell::ElementOfBone(u16 bone_id) const
{
    if (bone_id >= m_bone_element.size() || m_bone_element[bone_id] >= m_elements.size())
        return nullptr;
    return m_elements[m_bone_element[bone_id]];
}

CPhysicsElement* CJoltShell::get_Element(u16 bone_id) { return ElementOfBone(bone_id); }

CPhysicsElement* CJoltShell::get_Element(const shared_str& bone_name)
{
    return m_pKinematics ? get_Element(m_pKinematics->LL_BoneID(bone_name)) : nullptr;
}

CPhysicsElement* CJoltShell::get_Element(LPCSTR bone_name)
{
    return m_pKinematics ? get_Element(m_pKinematics->LL_BoneID(bone_name)) : nullptr;
}

CPhysicsElement* CJoltShell::get_PhysicsParrentElement(u16 bone_id)
{
    // элемент кости или ближайшего предка с элементом
    u16 id = bone_id;
    while (m_pKinematics && id != BI_NONE && id < m_bone_element.size())
    {
        if (CJoltElement* e = ElementOfBone(id))
            return e;
        id = m_pKinematics->GetBoneData(id).GetParentID();
    }
    return m_element;
}

CPhysicsJoint* CJoltShell::get_Joint(u16 bone_id)
{
    for (CJoltJoint* j : m_joints)
        if (j->BoneID() == bone_id)
            return j;
    return nullptr;
}

CPhysicsJoint* CJoltShell::get_Joint(const shared_str& bone_name)
{
    return m_pKinematics ? get_Joint(m_pKinematics->LL_BoneID(bone_name)) : nullptr;
}

CPhysicsJoint* CJoltShell::get_Joint(LPCSTR bone_name)
{
    return m_pKinematics ? get_Joint(m_pKinematics->LL_BoneID(bone_name)) : nullptr;
}

CPhysicsElement* CJoltShell::NearestToPoint(const Fvector& point, NearestToPointCallback* cb)
{
    CPhysicsElement* best = nullptr;
    float best_d = flt_max;
    for (CJoltElement* e : m_elements)
    {
        if (cb && !(*cb)(e))
            continue;
        Fvector c;
        e->GetGlobalPositionDynamic(&c);
        const float d = c.distance_to_sqr(point);
        if (d < best_d)
        {
            best_d = d;
            best = e;
        }
    }
    return best;
}

void CJoltShell::SetCallbacks()
{
    if (!m_pKinematics)
        return;
    for (CJoltElement* e : m_elements)
        if (e->m_SelfID != BI_NONE)
            m_pKinematics->LL_GetBoneInstance(e->m_SelfID)
                .set_callback(bctPhysics, &CJoltShell::BonesCallback, static_cast<CPhysicsElement*>(e), FALSE);
    // остальные кости - только чтобы кость знала свой элемент
    for (u16 id = 0; id < u16(m_bone_element.size()); ++id)
    {
        CJoltElement* e = ElementOfBone(id);
        if (!e || id == e->m_SelfID)
            continue;
        CBoneInstance& bi = m_pKinematics->LL_GetBoneInstance(id);
        if (!bi.callback() || bi.callback_type() != bctPhysics)
            bi.set_callback(bctPhysics, nullptr, static_cast<CPhysicsElement*>(e));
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

// net276: у куска после разлома (UnsplitSingle) - колбэки костей его модели
void CJoltShell::ResetCallbacks(u16 id, Flags64& mask) { SetCallbacks(); }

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
    if (!m_pKinematics)
        return;
    for (CJoltElement* e : m_elements)
        if (e->m_SelfID != BI_NONE)
            m_pKinematics->LL_GetBoneInstance(e->m_SelfID).set_callback_overwrite(v);
}

void CJoltShell::ActivatingBonePoses(IKinematics& K) { census("ActivatingBonePoses"); }

// net265: как CPHShell - элементы в позу костей (кадр кости × mXFORM оболочки)
void CJoltShell::ToAnimBonesPositions(motion_history_state history_state)
{
    if (!m_pKinematics)
        return;
    for (CJoltElement* e : m_elements)
    {
        if (e->m_SelfID == BI_NONE)
            continue;
        Fmatrix m;
        m.mul_43(mXFORM, m_pKinematics->LL_GetBoneInstance(e->m_SelfID).mTransform);
        e->SetTransform(m, history_state);
    }
}

bool CJoltShell::AnimToVelocityState(float dt, float l_limit, float a_limit)
{
    bool ret = true;
    for (CJoltElement* e : m_elements)
        ret = e->AnimToVel(dt, l_limit, a_limit) && ret;
    return ret;
}

// Порт CPHElement::AnimToVel: поза кости из анимации (без колбэков) в мире, скорость центра
// масс и угловая - по разнице с текущей позой тела; угловая, как у ODE, из матрицы разницы
bool CJoltElement::AnimToVel(float dt, float l_limit, float a_limit)
{
    IKinematics* K = m_shell->PKinematics();
    IPhysicsShellHolder* ref = PhysicsRefObject();
    if (!m_body.valid() || m_fixed || !K || !ref || m_SelfID == BI_NONE)
        return true;
    CBoneInstance& BI = K->LL_GetBoneInstance(m_SelfID);
    Fmatrix bpl;
    if (!BI.callback())
        bpl.set(BI.mTransform);
    else
        K->Bone_GetAnimPos(bpl, m_SelfID, u8(-1), true);
    Fmatrix bp;
    bp.mul_43(ref->ObjectXFORM(), bpl);

    Fmatrix cp;
    GetGlobalTransformDynamic(&cp);
    cp.invert();
    Fmatrix diff;
    diff.mul_43(cp, bp);
    if (dt < EPS_S)
        dt = EPS_S;
    Fvector mc1, mc0;
    bp.transform_tiny(mc1, m_mass_center);
    World()->get_center_of_mass(m_body, mc0);
    Fvector lv, aw;
    linear_diff(lv, mc1, mc0, dt);
    angular_diff(aw, diff, dt);
    const bool ret = aw.square_magnitude() < a_limit * a_limit && lv.square_magnitude() < l_limit * l_limit;
    const auto put_in_range = [](Fvector& v, float range) {
        const float mag = v.magnitude();
        if (mag > range)
            v.mul(range / mag);
    };
    put_in_range(lv, l_limit);
    put_in_range(aw, a_limit);
    if (!_valid(lv) || !_valid(aw))
        return ret;
    World()->set_linear_velocity(m_body, lv);
    World()->set_angular_velocity(m_body, aw);
    return ret;
}

// ============================================================================

// ============================================================================
// net275: предмет (оружие) в руке трупа
// ============================================================================

void CJoltShell::DetachJoints()
{
    if (CPHJoltWorld* w = ph_jolt_world())
        for (const ph::JointId id : m_attach_joints)
            w->World().destroy_joint(id);
    m_attach_joints.clear();
    if (m_attached_to)
    {
        auto& list = m_attached_to->m_attachments;
        list.erase(std::remove(list.begin(), list.end(), this), list.end());
        m_attached_to = nullptr;
    }
}

void CJoltShell::DestroyAttachments()
{
    while (!m_attachments.empty())
    {
        CJoltShell* a = m_attachments.back();
        a->DetachJoints(); // убирает себя из списка
        a->Deactivate();
        xr_delete(a);
    }
}

bool CJoltShell::AttachItem(CJoltElement& hand, IPhysicsShellHolder* item, IPhysicsShellHolder* ref, float mass)
{
    CPHJoltWorld* w = ph_jolt_world();
    IKinematics* K = item ? item->ObjectKinematics() : nullptr;
    if (!w || !K || !hand.m_body.valid()) // net739: без проверки модели (было - ODE-оболочка оружия)
        return false;
    auto* a = xr_new<CJoltShell>();
    a->build_FromKinematics(K, nullptr);
    a->m_group = m_group; // с трупом не сталкивается
    a->set_PhysicsRefObject(ref);
    a->mXFORM.set(item->ObjectXFORM());
    // net288: у ODE оружие в руке трупа - только формы в элементе кисти; здесь - своё тело, и
    // массу оно брало из модели: у АК-74У 30 кг на кисти 7 кг (прогон net287: труп Jolt вставал
    // за 0.2 с, у ODE падал и катился ~1 с). Теперь - реальная масса из конфига (ph_mass: АК 4 кг)
    const float item_mass = a->getMass();
    if (mass > 0.f)
        a->setMass(mass);
    a->Activate(false, true); // без колбэков костей: кости оружия ведёт рука
    static u32 s_logged = 0;
    if (s_logged < 16)
    {
        ++s_logged;
        DiagMsg("~ [ph] jolt item in hand: [%s] mass %.1f -> %.1f kg (hand %.1f kg)", item->ObjectName(), item_mass,
            a->getMass(), hand.m_mass);
    }
    for (CJoltElement* e : a->m_elements)
    {
        if (!e->m_body.valid())
            continue;
        ph::JointDesc d;
        d.body1 = hand.m_body;
        d.body2 = e->m_body;
        d.type = ph::JointType::fixed;
        w->World().get_position(e->m_body, d.anchor);
        const ph::JointId id = w->World().create_joint(d);
        if (id.valid())
            a->m_attach_joints.push_back(id);
    }
    a->m_attached_to = this;
    m_attachments.push_back(a);
    return true;
}

bool CJoltShell::DetachItem(CPhysicsElement* item_root)
{
    if (m_attachments.empty())
        return false;
    CJoltShell* a = m_attachments.back();
    CJoltElement* e = a->m_element;
    if (item_root && e && e->m_body.valid())
    {
        Fmatrix m;
        e->GetGlobalTransformDynamic(&m);
        Fvector lv, av;
        e->get_LinearVel(lv);
        e->get_AngularVel(av);
        item_root->SetTransform(m, mh_unspecified);
        item_root->set_LinearVel(lv);
        item_root->set_AngularVel(av);
    }
    a->DetachJoints();
    a->Deactivate();
    xr_delete(a);
    return true;
}

// ============================================================================
// net276 (P3.4): разлом
// ============================================================================

void CJoltShell::UpdateBreakable()
{
    m_breakable = false;
    m_fractured = false;
    for (CJoltJoint* j : m_joints)
    {
        m_breakable |= j->isBreakable();
        m_fractured |= j->Broken();
    }
}

// Как CPHShellSplitterHolder::SplitProcess: с конца (дети в m_joints - после родителей), каждый
// сломанный сустав отделяет поддерево своего второго элемента в новую оболочку; пара -
// (оболочка, кость сустава), её забирает CPHSkeleton (копия объекта -> UnsplitSingle)
void CJoltShell::SplitProcess(PHSHELL_PAIR_VECTOR& out_shels)
{
    if (!m_fractured)
        return;
    if (!m_active) // выключили до разлома - тел нет, кусок был бы пустым
    {
        m_impacts.clear();
        m_impacts_checked = 0;
        return;
    }
    for (size_t i = m_joints.size(); i-- > 0;)
    {
        if (i >= m_joints.size() || !m_joints[i]->Broken())
            continue;
        const u16 bone = m_joints[i]->BoneID();
        if (CJoltShell* piece = SplitOff(m_joints[i]))
            out_shels.push_back(std::make_pair(static_cast<CPhysicsShell*>(piece), bone));
    }
    UpdateBreakable();
    // удары по кускам - кускам ещё раз: отлетают (ApplyImpactsToElement у ODE)
    if (CPHJoltWorld* w = ph_jolt_world())
        for (const Impact& im : m_impacts)
            if (im.element->m_shell != this && im.element->m_body.valid() && !im.element->m_fixed)
            {
                Fvector impulse = im.impulse;
                const float val = impulse.magnitude();
                const float cut = im.element->m_l_limit * im.element->m_mass;
                if (val > cut && val > 0.f)
                    impulse.mul(cut / val);
                w->World().activate(im.element->m_body);
                w->World().add_impulse_at(im.element->m_body, impulse, im.point);
            }
    m_impacts.clear();
    m_impacts_checked = 0;
}

float CJoltShell::SubtreeMass(const CJoltElement* top) const
{
    float m = 0.f;
    for (const CJoltElement* e : m_elements)
        for (const CJoltElement* p = e; p; p = p->m_parent)
            if (p == top)
            {
                m += e->m_mass;
                break;
            }
    return m;
}

// Как CPHFracture::Update для ударов за шаг: F2 - сумма импульсов / шаг по отделяемой части
// (с ph_rigid_break_weapon_factor), F1 - по остальному телу, сила разлома (F1*m2 - F2*m1) / M
void CJoltShell::OnImpact(CJoltElement& e, const Fvector& impulse, const Fvector& point)
{
    if (!m_breakable || m_breaking_blocked || m_split_inactive || !m_active)
        return;
    if (m_impacts.size() < 64) // без SplitProcess (не CPHSkeleton) удары не копятся без конца
        m_impacts.push_back({&e, impulse, point});
}

void CJoltShell::CheckImpacts()
{
    if (m_impacts_checked >= m_impacts.size())
        return;
    float M = 0.f;
    for (const CJoltElement* el : m_elements)
        M += el->m_mass;
    const float k = ph_console::phBreakCommonFactor;
    for (CJoltJoint* j : m_joints)
    {
        if (M <= 0.f || !j->IsRigidBreakable() || j->Broken())
            continue;
        const CJoltElement* top = j->SecondJolt();
        const float m2 = SubtreeMass(top), m1 = M - m2;
        Fvector F1{0.f, 0.f, 0.f}, F2{0.f, 0.f, 0.f};
        for (size_t i = m_impacts_checked; i < m_impacts.size(); ++i)
        {
            const Impact& im = m_impacts[i];
            bool in_piece = false;
            for (const CJoltElement* p = im.element; p && !in_piece; p = p->m_parent)
                in_piece = p == top;
            if (in_piece)
                F2.mad(im.impulse, ph_console::phRigidBreakWeaponFactor / fixed_step);
            else
                F1.mad(im.impulse, 1.f / fixed_step);
        }
        Fvector F;
        F.mul(F1, m2).mad(F2, -m1).mul(1.f / M);
        if (j->BreakByImpact(F.magnitude() * k))
            m_fractured = true;
    }
    m_impacts_checked = m_impacts.size();
}

CJoltShell* CJoltShell::SplitOff(CJoltJoint* j)
{
    CJoltElement* top = j->SecondJolt();
    if (!top || top == m_element)
        return nullptr;
    const auto in_piece = [top](const CJoltElement* e) {
        for (; e; e = e->m_parent)
            if (e == top)
                return true;
        return false;
    };
    // кость -> элемент до переноса
    xr_vector<CJoltElement*> bone_element(m_bone_element.size(), nullptr);
    for (u16 id = 0; id < u16(m_bone_element.size()); ++id)
        bone_element[id] = ElementOfBone(id);

    auto* S = xr_new<CJoltShell>();
    xr_delete(S->m_element); // заготовка корня из конструктора
    S->m_elements.clear();
    xr_vector<CJoltElement*> keep;
    int moved_awake = 0;
    for (CJoltElement* e : m_elements)
    {
        if (in_piece(e))
        {
            S->m_elements.push_back(e);
            e->m_shell = S;
            moved_awake += e->m_awake ? 1 : 0;
        }
        else
            keep.push_back(e);
    }
    m_elements.swap(keep);
    S->m_element = top;

    // сустав разлома - долой, суставы куска - в кусок
    m_joints.erase(std::find(m_joints.begin(), m_joints.end(), j));
    xr_delete(j);
    xr_vector<CJoltJoint*> keep_joints;
    for (CJoltJoint* jj : m_joints)
    {
        if (in_piece(jj->SecondJolt()))
            S->m_joints.push_back(jj);
        else
            keep_joints.push_back(jj);
    }
    m_joints.swap(keep_joints);
    top->m_parent = nullptr;

    // кости: у источника кости куска без элемента; в модели источника до UnsplitSingle (он
    // спрячет их) кости куска застывают (колбэк без элемента: элементы теперь чужие, и
    // оболочка куска может умереть раньше источника)
    const auto index_of = [](const xr_vector<CJoltElement*>& v, const CJoltElement* e) {
        const auto it = std::find(v.begin(), v.end(), e);
        return it == v.end() ? u16(-1) : u16(it - v.begin());
    };
    S->m_bone_element.assign(m_bone_element.size(), u16(-1));
    for (u16 id = 0; id < u16(m_bone_element.size()); ++id)
    {
        CJoltElement* e = bone_element[id];
        if (!e)
            continue;
        if (e->m_shell == S)
        {
            S->m_bone_element[id] = index_of(S->m_elements, e);
            m_bone_element[id] = u16(-1);
            if (m_pKinematics)
            {
                CBoneInstance& bi = m_pKinematics->LL_GetBoneInstance(id);
                if (bi.callback_type() == bctPhysics)
                    bi.set_callback(bctPhysics, &CJoltShell::FrozenBoneCallback, nullptr, TRUE);
            }
        }
        else
            m_bone_element[id] = index_of(m_elements, e);
    }
    m_elements_stub.resize(m_elements.size(), nullptr);
    S->m_elements_stub.resize(S->m_elements.size(), nullptr);

    // оболочка куска (как SplitJoint/ElementSingleSplit у ODE): поза источника, модели нет до
    // set_Kinematics в UnsplitSingle, объекта нет до set_PhysicsRefObject
    S->m_pKinematics = nullptr;
    S->mXFORM.set(mXFORM);
    S->m_object_in_root.set(m_object_in_root);
    S->m_active = m_active;
    S->m_activating = false;
    S->m_cl_group = m_cl_group;
    S->m_collide_bits = m_collide_bits;
    S->m_collide_class_bits = m_collide_class_bits;
    S->m_collision = m_collision;
    S->m_collision_disabled = m_collision_disabled;
    // группа: у объекта с not_collide_parts (RegisterToCLGroup) куски друг с другом не
    // сталкиваются (IsGroupObject у ODE) - прежняя; иначе своя - куски сталкиваются
    S->m_group = m_cl_group ? m_group : (S->m_elements.size() > 1 ? new_group() : 0);
    if (CPHJoltWorld* w = ph_jolt_world())
    {
        for (CJoltElement* e : S->m_elements)
            if (e->m_body.valid())
                w->World().set_group(e->m_body, S->m_group);
        if (S->m_active)
            w->AddShell(S);
    }
    S->set_PhysicsRefObject(nullptr);
    S->set_ObjectContactCallback(nullptr);
    S->m_awake_elements = moved_awake;
    S->UpdateBreakable();

    // источник: ушли проснувшиеся элементы - как OnSleep
    if (moved_awake > 0 && m_awake_elements > 0)
    {
        m_awake_elements = std::max(m_awake_elements - moved_awake, 0);
        if (m_awake_elements == 0)
        {
            VisUpdateDeactivate();
            DisableObject();
        }
    }

    static u32 s_logged = 0; // замер (первые 32)
    if (s_logged < 32)
    {
        ++s_logged;
        IPhysicsShellHolder* ref = m_element->PhysicsRefObject();
        DiagMsg("~ [ph] jolt split [%s]: bone %u -> piece %u elements, %u joints; left %u elements, %u joints",
            ref ? ref->ObjectName() : "?", u32(top->m_SelfID), u32(S->m_elements.size()), u32(S->m_joints.size()),
            u32(m_elements.size()), u32(m_joints.size()));
    }
    return S;
}

// ============================================================================
// net286 (P3.6): рэгдолл из позы - вне статики целиком. Поза смерти (или анимации) ставит
// кости как есть: ступня в склоне, ноги под столешницей, корпус над ней. У ODE тело за
// треугольником выталкивается (neg_tri), у Jolt обратной стороны нет, а правка net277 по одному
// элементу (ребёнок - на поверхность со стороны родителя) рвала тело: половина над столом,
// половина под ним, суставы тянут нижнюю часть вверх, а страж шага не пускает её сквозь доску
// (прогон net285: труп стоит в столе-катушке).
// Для каждой пары родитель-ребёнок - луч от верхнего центра масс к нижнему. Первая непроходимая
// поверхность статики лицом к лучу и лицом вверх (n.y >= 0.5) - нижний под полом/столешницей:
// весь рэгдолл (и предмет в руке) поднимается на наибольшую нужную высоту, до трёх раз, не
// выше 1.5 м в сумме. Стена (n.y < 0.5) - как раньше: ребёнок на сторону родителя
// ============================================================================

namespace
{
// луч по статике до первой непроходимой поверхности (кусты и сетки пропускаются)
bool SolidStaticRay(ph::IWorld& world, const Fvector& from, const Fvector& to, ph::RayHit& hit)
{
    Fvector dir;
    dir.sub(to, from);
    float len = dir.magnitude();
    if (len < 0.005f)
        return false;
    dir.mul(1.f / len);
    Fvector start = from;
    for (int i = 0; i < 4; ++i)
    {
        if (!world.ray_static(start, dir, len, hit))
            return false;
        const SGameMtl* mtl = GMLib.GetMaterialByIdx(hit.material);
        if (!(mtl && mtl->Flags.test(SGameMtl::flPassable)))
            return true;
        const float step = hit.distance + 0.01f;
        start.mad(dir, step);
        len -= step;
        if (len <= 0.f)
            return false;
    }
    return false;
}
} // namespace

void CJoltShell::LiftBodies(float dy)
{
    ph::IWorld& world = ph_jolt_world()->World();
    auto lift = [&](CJoltElement* e) {
        if (!e->m_body.valid())
            return;
        Fvector pos;
        Fquaternion rot;
        world.get_position(e->m_body, pos);
        world.get_rotation(e->m_body, rot);
        pos.y += dy;
        world.set_transform(e->m_body, pos, rot);
        e->mXFORM.c.y += dy;
        e->FillInterpolation();
    };
    for (CJoltElement* e : m_elements)
        lift(e);
    for (CJoltShell* a : m_attachments)
        for (CJoltElement* e : a->m_elements)
            lift(e);
}

void CJoltShell::ResolveStaticPose()
{
    if (m_elements.size() < 2 || m_collision_disabled ||
        (m_collision & (ph::CollisionFlags::ignore_static | ph::CollisionFlags::no_collision)))
        return;
    ph::IWorld& world = ph_jolt_world()->World();
    constexpr float margin = 0.12f; // центр масс нижней кости - над поверхностью
    constexpr float max_lift = 1.5f;
    float total = 0.f;
    u16 worst_bone = BI_NONE;
    ph::RayHit worst{};
    bool too_deep = false;
    for (int iter = 0; iter < 3; ++iter)
    {
        float lift = 0.f;
        for (CJoltElement* e : m_elements)
        {
            CJoltElement* p = e->m_parent;
            if (!p || !p->m_body.valid() || !e->m_body.valid() || e->m_fixed)
                continue;
            Fvector a, b;
            world.get_center_of_mass(p->m_body, a);
            world.get_center_of_mass(e->m_body, b);
            const Fvector& hi = b.y > a.y ? b : a;
            const Fvector& lo = b.y > a.y ? a : b;
            ph::RayHit hit;
            if (!SolidStaticRay(world, hi, lo, hit) || hit.normal.y < 0.5f)
                continue; // нет поверхности, стена или верхний сам под ней (обратная сторона)
            const float need = hit.point.y + margin - lo.y;
            if (need > lift)
            {
                lift = need;
                worst = hit;
                worst_bone = e->m_SelfID;
            }
        }
        if (lift <= 0.f)
            break;
        if (total + lift > max_lift)
        {
            too_deep = true;
            break;
        }
        LiftBodies(lift);
        total += lift;
    }
    // стены: ребёнок перешёл лицевую сторону со стороны родителя - на поверхность (net277)
    u32 walls = 0;
    for (CJoltElement* e : m_elements)
    {
        CJoltElement* p = e->m_parent;
        if (!p || !p->m_body.valid() || !e->m_body.valid())
            continue;
        Fvector from, to;
        world.get_center_of_mass(p->m_body, from);
        world.get_center_of_mass(e->m_body, to);
        ph::RayHit hit;
        if (!e->CrossesStatic(from, to, hit))
            continue;
        Fvector target, pos;
        Fquaternion rot;
        target.mad(hit.point, hit.normal, 0.05f);
        world.get_position(e->m_body, pos);
        world.get_rotation(e->m_body, rot);
        const Fvector shift = Fvector().sub(target, to);
        pos.add(shift);
        world.set_transform(e->m_body, pos, rot);
        e->mXFORM.c.add(shift);
        e->FillInterpolation();
        e->LogStaticGuard("pose", hit, from.distance_to(to));
        ++m_diag_guards;
        ++walls;
    }
    if (total <= 0.f && !too_deep)
        return;
    ++m_diag_guards;
    static u32 s_logged = 0;
    if (s_logged < 32)
    {
        ++s_logged;
        IPhysicsShellHolder* ref = m_element->PhysicsRefObject();
        const SGameMtl* mtl = GMLib.GetMaterialByIdx(worst.material);
        DiagMsg("~ [ph] jolt pose lift: [%s] %.2f m%s, deepest bone %u under %s at (%.1f %.1f %.1f), walls %u",
            ref ? ref->ObjectName() : "?", total, too_deep ? " (deeper than 1.5 m - left as is)" : "",
            u32(worst_bone), mtl ? mtl->m_Name.c_str() : "?", worst.point.x, worst.point.y, worst.point.z, walls);
    }
}

// ============================================================================
// net294 (P3.6, §2.8 п. 4): активный рэгдолл. Труп (смерть без анимации) и сбитый с ног
// падают «по-живому»: моторы суставов hold секунд держат позу, в которой тело стало
// рэгдоллом, и слабеют до нуля за fade - тело не складывается тряпкой сразу. Момент сустава -
// ph_rd_drive x 15 Н·м на кг поддерева ребёнка (нога ~25 кг - ~375 Н·м; держит её против
// 2g, 196 Н·м), скорость к цели - 8/с от ошибки, не больше 8 рад/с
// ============================================================================

void CJoltShell::DrivePose(float hold, float fade)
{
    if (!m_active || ph_console::ph_rd_drive <= 0.f || m_joints.empty())
        return;
    u32 n = 0;
    for (CJoltJoint* j : m_joints)
        n += j->DriveCapture() ? 1 : 0;
    if (!n)
        return;
    m_drive.active = true;
    m_drive.time = 0.f;
    m_drive.hold = std::max(hold, 0.f);
    m_drive.fade = std::max(fade, 0.01f);
    m_drive.joints = n;
    Enable();
    static u32 s_logged = 0;
    if (s_logged < 16)
    {
        ++s_logged;
        IPhysicsShellHolder* ref = m_element->PhysicsRefObject();
        DiagMsg("~ [ph] jolt drive pose: [%s] %u joints, hold %.2f s, fade %.2f s, strength %.2f",
            ref ? ref->ObjectName() : "?", n, m_drive.hold, m_drive.fade, ph_console::ph_rd_drive);
    }
}

void CJoltShell::DriveUpdate(float dt)
{
    m_drive.time += dt;
    const float t = m_drive.time;
    const float k = t < m_drive.hold ? 1.f : 1.f - (t - m_drive.hold) / m_drive.fade;
    if (k <= 0.f || ph_console::ph_rd_drive <= 0.f)
    {
        for (CJoltJoint* j : m_joints)
            j->DriveRelease();
        m_drive.active = false;
        return;
    }
    const float strength = 15.f * ph_console::ph_rd_drive * k;
    for (CJoltJoint* j : m_joints)
    {
        if (!j->Driving() || !j->SecondJolt())
            continue;
        j->DriveStep(strength * SubtreeMass(j->SecondJolt()), 8.f, 8.f);
    }
}

// ============================================================================
// net285 (P3.6): CollideAll. У ODE - столкновение оболочки с миром без шага: колбэки объекта
// получают контакты с глубиной. Им пользуется анимация смерти (imotion_position): тело идёт
// по анимации, пока кость не упрётся (глубина > 1 см), и тогда - рэгдолл. У Jolt здесь было
// пусто: анимация шла до конца сквозь землю и камни, и рэгдолл появлялся уже там (провалы
// тел при смерти, прогоны net276-277)
// ============================================================================

void CJoltShell::CollideAll()
{
    CPHJoltWorld* w = ph_jolt_world();
    if (!w || !m_active)
        return;
    ph::IWorld& world = w->World();
    IPhysicsShellHolder* self = m_element->PhysicsRefObject();
    ph::IWorld::BodyContact hits[16];
    float max_depth = 0.f;
    const SGameMtl* max_mtl = nullptr;
    for (CJoltElement* e : m_elements)
    {
        if (!e->m_body.valid() || !e->m_data.object_callbacks)
            continue;
        const u32 n = world.collide_body(e->m_body, hits, 16);
        for (u32 i = 0; i < n; ++i)
        {
            const ph::IWorld::BodyContact& h = hits[i];
            auto* other = reinterpret_cast<ph::GeomData*>(uintptr_t(h.user));
            if (other && self && other->ph_ref_object == self)
                continue; // своя капсула-прокси (персонаж ещё не убран)
            SGameMtl* m2 = GMLib.GetMaterialByIdx(h.material < GMLib.CountMaterial() ? h.material : 0);
            if (m2->Flags.test(SGameMtl::flPassable))
                continue; // кусты, вода
            SGameMtl* m1 = GMLib.GetMaterialByIdx(e->m_material < GMLib.CountMaterial() ? e->m_material : 0);
            ph::JoltContact jc;
            jc.data1 = &e->m_data;
            jc.data2 = other;
            jc.position = h.position;
            jc.normal = h.normal;
            jc.depth = h.depth;
            jc.friction = 1.f;
            ph::Contact contact(&jc);
            bool do_collide = true;
            e->m_data.object_callbacks->Call(do_collide, true, contact, m1, m2);
            if (h.depth > max_depth)
            {
                max_depth = h.depth;
                max_mtl = m2;
            }
        }
    }
    static u32 s_logged = 0; // замер: где анимация смерти упирается (первые 24)
    if (max_depth > 0.01f && s_logged < 24)
    {
        ++s_logged;
        DiagMsg("~ [ph] jolt collide all: [%s] depth %.3f m, %s", self ? self->ObjectName() : "?", max_depth,
            max_mtl ? max_mtl->m_Name.c_str() : "?");
    }
}

bool P_attach_item_jolt(CPhysicsElement* hand, IPhysicsShellHolder* item, IPhysicsShellHolder* ref, float mass)
{
    auto* e = dynamic_cast<CJoltElement*>(hand);
    return e && e->Shell() && e->Shell()->AttachItem(*e, item, ref, mass);
}

bool P_detach_item_jolt(CPhysicsElement* hand, CPhysicsElement* item_root)
{
    auto* e = dynamic_cast<CJoltElement*>(hand);
    return e && e->Shell() && e->Shell()->DetachItem(item_root);
}

// net741 (P9.4b): оболочка по умолчанию - Jolt (CPHShell ODE удалён)
CPhysicsShell* P_create_Shell()
{
    R_ASSERT2(ph_jolt_world(), "[ph] no Jolt world (net741: ODE shells removed)");
    return xr_new<CJoltShell>();
}

CPhysicsShell* P_create_SimpleJoltShell()
{
    if (!ph_backend_jolt() || !ph_jolt_world())
        return nullptr;
    return xr_new<CJoltShell>(); // один корневой элемент, без костей
}

// net739 (P9.2): при мире Jolt - всегда оболочка Jolt. Модель, которую не пропускает проверка, - тоже: типы
// суставов CJoltShell берёт все, разлом - фиксированными суставами (net276); лог - что не прошло проверку.
// Без мира Jolt (-ph_ode, до P9.3) - ODE, как было
static bool jolt_shell_wanted(IKinematics* K, pcstr what, bool model_ok)
{
    if (!K || !ph_backend_jolt() || !ph_jolt_world())
        return false;
    static u32 s_logged = 0;
    if (!model_ok && s_logged < 16)
    {
        ++s_logged;
        Msg("~ [ph] %s: model check failed - Jolt anyway (net739)", what);
    }
    return true;
}

CPhysicsShell* P_create_ItemShell(IKinematics* K)
{
    // net272: предметы - на Jolt, и с суставами (SupportsObject); net284: переключатель
    // ph_objects_jolt убран - Jolt, если мир Jolt есть (нет ключа -ph_ode); net739: без проверки модели
    if (jolt_shell_wanted(K, "item shell", K && CJoltShell::SupportsObject(*K)))
        return xr_new<CJoltShell>();
    return P_create_Shell();
}

// net267 (P3.3): физобъект уровня на Jolt (см. PHItemShell.h); net284: без ph_objects_jolt
CPhysicsShell* P_create_ObjectShell(IKinematics* K, const CInifile* spawn_ini)
{
    if (!jolt_shell_wanted(K, "object shell", K && CJoltShell::SupportsObject(*K))) // net739
        return nullptr;
    return xr_new<CJoltShell>();
}

CPhysicsShell* P_create_ShardsShell(IKinematics* K)
{
    jolt_shell_wanted(K, "shards shell", K && CJoltShell::SupportsObject(*K)); // net739: лог
    return xr_new<CJoltShell>(); // net741: CPHSplitedShell (ODE) удалён
}

void P_shards_shell_built(CPhysicsShell* shell)
{
    if (!P_is_jolt_shell(shell))
        return;
    shell->SetIgnoreDynamic();
    shell->DisableCharacterCollision();
}

bool P_is_jolt_shell(const CPhysicsShell* shell) { return dynamic_cast<const CJoltShell*>(shell) != nullptr; }

// net738 (P9.1): коллизия по анимации персонажа (physics_shell_animated, интерактивные анимации) - оболочка
// Jolt из костей модели, кинематическая; без мира Jolt (-ph_ode) или модель не годится - ODE, как было
CPhysicsShell* P_build_AnimatedShell(IPhysicsShellHolder* obj)
{
    IKinematics* K = obj ? obj->ObjectKinematics() : nullptr;
    if (!jolt_shell_wanted(K, "animated collision", K && CJoltShell::SupportsObject(*K))) // net739
    {
        static u32 s_ode = 0;
        if (obj && s_ode < 8)
        {
            ++s_ode;
            Msg("! [ph] animated collision [%s]: ODE (no Jolt world or model not supported)", obj->ObjectName());
        }
        return P_build_Shell(obj, true, (BONE_P_MAP*)nullptr, true);
    }
    auto* shell = xr_new<CJoltShell>();
    shell->build_FromKinematics(K, nullptr);
    shell->set_PhysicsRefObject(obj);
    shell->mXFORM.set(obj->ObjectXFORM());
    shell->SetAnimated(true); // до Activate: тела сразу кинематические
    shell->Activate(true, true);
    static u32 s_logged = 0;
    if (s_logged < 8)
    {
        ++s_logged;
        DiagMsg("~ [ph] animated collision [%s]: Jolt, %u elements (net738)", obj->ObjectName(),
            u32(shell->get_ElementsNumber()));
    }
    return shell;
}

CPhysicsShell* P_create_RagdollShell(IKinematics* K)
{
    // net264 (P3.2): труп - на Jolt; net284: без ph_ragdoll_jolt
    // net739: и с ломкими костями (у Jolt - фиксированные суставы, net276; было - ODE)
    if (jolt_shell_wanted(K, "ragdoll shell", K && CJoltShell::SupportsRagdoll(*K)))
    {
        return xr_new<CJoltShell>();
    }
    return P_create_Shell();
}

// net302 (§2.9): машина на Jolt - оболочка кузова без колёс и VehicleConstraint на её корне
#include "PhysicsVehicle.h"

CPhysicsShell* P_create_VehicleShell(IKinematics* K, const xr_vector<u16>& wheel_bones)
{
    if (!jolt_shell_wanted(K, "vehicle shell", K && CJoltShell::SupportsObject(*K))) // net739
        return nullptr;
    auto* shell = xr_new<CJoltShell>();
    shell->SetSkipBones(wheel_bones);
    return shell;
}

namespace
{
// μ земли под колесом - трение материала игры (как у контактов CPHJoltWorld::Decide)
float vehicle_ground_friction(u16 material, void*)
{
    const SGameMtl* m = material < GMLib.CountMaterial() ? GMLib.GetMaterialByIdx(material) : nullptr;
    return m ? m->fPHFriction : 1.f;
}

class CJoltVehicle final : public IPhysicsVehicle
{
public:
    CJoltVehicle(std::unique_ptr<ph::IVehicle> v, const ph::CarTuning& tuning, xr_vector<float> rest)
        : m_vehicle(std::move(v)), m_tuning(tuning), m_rest(std::move(rest))
    {
    }
    void SetInput(float forward, float right, float brake, float hand_brake) override
    {
        m_vehicle->set_input(forward, right, brake, hand_brake);
    }
    float Speed() const override { return m_vehicle->forward_speed(); }
    float EngineRPM() const override { return m_vehicle->engine_rpm(); }
    int Gear() const override { return m_vehicle->gear(); }
    u32 WheelCount() const override { return m_vehicle->wheel_count(); }
    PhysicsVehicleWheelState Wheel(u32 i) const override
    {
        PhysicsVehicleWheelState s;
        if (i >= m_vehicle->wheel_count())
            return s;
        m_vehicle->wheel_state(i, s.steer, s.angle, s.spin);
        s.lift = (i < m_rest.size() ? m_rest[i] : 0.f) - m_vehicle->wheel_suspension(i);
        s.contact = m_vehicle->wheel_contact(i);
        return s;
    }
    const ph::CarTuning& Tuning() const override { return m_tuning; }

private:
    std::unique_ptr<ph::IVehicle> m_vehicle;
    ph::CarTuning m_tuning;
    xr_vector<float> m_rest; // длина подвески в позе привязки (покой)
};
} // namespace

IPhysicsVehicle* P_create_Vehicle(CPhysicsShell* shell, const PhysicsVehicleSetup& s)
{
    auto* js = smart_cast<CJoltShell*>(shell);
    CJoltElement* root = js ? js->RootElement() : nullptr;
    ph::IWorld* world = root && ph_jolt_world() ? &ph_jolt_world()->World() : nullptr;
    if (!root || !world || !root->JoltBody().valid() || s.wheels.empty())
        return nullptr;

    ph::XrCarSpec spec = s.spec;
    spec.mass = std::max(shell->getMass(), 100.f);
    spec.wheels = u32(s.wheels.size());
    const ph::CarTuning t = ph::car_tuning(spec);

    // система тела кузова - корневая кость (поза привязки): колёса и оси - в неё
    Fmatrix to_body;
    to_body.invert(s.root_bind);
    ph::VehicleDesc d;
    to_body.transform_dir(d.up, Fvector{0.f, 1.f, 0.f});
    to_body.transform_dir(d.forward, Fvector{0.f, 0.f, 1.f});
    d.up.normalize();
    d.forward.normalize();
    const float w = 2.f * PI * s.frequency;
    const float sag = std::min(9.81f / (w * w), 0.8f * s.suspension_travel); // осадка под своим весом
    const float rest = s.suspension_travel - sag;
    xr_vector<float> rests;
    for (const PhysicsVehicleWheel& pw : s.wheels)
    {
        ph::VehicleWheelDesc wd;
        Fvector c;
        to_body.transform_tiny(c, pw.center);
        wd.position.mad(c, d.up, rest); // крепление - над центром колеса в покое
        wd.radius = pw.radius;
        wd.width = pw.width;
        wd.suspension_min = std::min(0.05f, 0.25f * s.suspension_travel);
        wd.suspension_max = s.suspension_travel;
        wd.frequency = s.frequency;
        wd.damping = s.damping;
        wd.max_steer = pw.steer ? s.max_steer : 0.f;
        wd.max_brake = t.brake_torque;
        wd.max_hand_brake = pw.hand_brake ? t.hand_brake_torque : 0.f;
        d.wheels.push_back(wd);
        rests.push_back(rest);
    }
    u32 driven = 0;
    for (size_t a = 0; a < s.axles.size(); ++a)
        if (a < s.axle_driven.size() && s.axle_driven[a])
            ++driven;
    for (size_t a = 0; a < s.axles.size(); ++a)
    {
        const bool is_driven = a < s.axle_driven.size() && s.axle_driven[a];
        if (is_driven)
            d.differentials.push_back({s.axles[a].first, s.axles[a].second, t.differential_ratio,
                1.f / float(std::max(driven, 1u)), 1.4f});
        if (s.axles[a].first >= 0 && s.axles[a].second >= 0)
            d.anti_roll.emplace_back(s.axles[a].first, s.axles[a].second);
    }
    d.anti_roll_stiffness = s.anti_roll;
    d.max_torque = t.max_torque;
    d.min_rpm = t.min_rpm;
    d.max_rpm = t.max_rpm;
    for (const auto& pt : t.curve)
        d.torque_curve.emplace_back(pt[0], pt[1]);
    d.engine_inertia = t.engine_inertia;
    d.gears.assign(t.gears.begin(), t.gears.end());
    d.reverse = {t.reverse};
    d.shift_up_rpm = t.shift_up_rpm;
    d.shift_down_rpm = t.shift_down_rpm;
    d.drag_area = spec.drag_area;
    d.ground_friction = &vehicle_ground_friction;

    std::unique_ptr<ph::IVehicle> v = world->create_vehicle(root->JoltBody(), d);
    if (!v || !v->wheel_count())
        return nullptr;
    DiagMsg("~ [ph] jolt vehicle: mass %.0f kg, %u wheels, %u driven axles | torque %.0f N*m, top %.0f km/h, final "
        "drive %.2f, gears %u (first %.2f), brake %.0f N*m",
        spec.mass, u32(d.wheels.size()), driven, t.max_torque, t.top_speed * 3.6f, t.differential_ratio,
        u32(t.gears.size()), t.gears.empty() ? 0.f : t.gears.front(), t.brake_torque);
    return xr_new<CJoltVehicle>(std::move(v), t, std::move(rests));
}

void P_destroy_Vehicle(IPhysicsVehicle*& vehicle)
{
    auto* v = static_cast<CJoltVehicle*>(vehicle);
    xr_delete(v);
    vehicle = nullptr;
}
