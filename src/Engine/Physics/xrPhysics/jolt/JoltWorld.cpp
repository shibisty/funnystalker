// net242 (P2.1): мир физики на Jolt. См. JoltWorld.h.
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"
#include "JoltWorld.h"
#include <cmath> // net1273
#include "Core/xrCore/Threading/Guards.h" // net770 (E5)

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/StreamIn.h>
#include <Jolt/Core/StreamOut.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/JobSystemWithBarrier.h> // net402
#include <Jolt/Core/FixedSizeFreeList.h> // net402
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/PhysicsMaterial.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/Shape/StaticCompoundShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Character/CharacterVirtual.h> // net248
#include <Jolt/Physics/Collision/GroupFilter.h> // net263
#include <Jolt/Physics/Body/BodyLockMulti.h> // net263
#include <Jolt/Physics/Constraints/SixDOFConstraint.h> // net263
#include <Jolt/Physics/Constraints/ConstraintPart/AngleConstraintPart.h> // net263
#include <Jolt/Physics/Constraints/ConstraintPart/PointConstraintPart.h> // net263
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h> // net277
#include <Jolt/Physics/Collision/CollideShape.h> // net278
#include <Jolt/Physics/Collision/ShapeCast.h> // net280
#include <Jolt/Physics/Vehicle/VehicleConstraint.h> // net301
#include <Jolt/Physics/Vehicle/VehicleCollisionTester.h>
#include <Jolt/Physics/Vehicle/WheeledVehicleController.h>
#include <Jolt/Physics/Collision/BroadPhase/BroadPhaseLayer.h> // net277

#include <algorithm> // net397: std::find
#include <atomic> // net402
#include <chrono>
#include <thread> // net402
#include <cstdarg>
#include <cstdio>
#include <map>
#include <mutex>

namespace ph
{
namespace
{
using namespace JPH;

// --- общая инициализация Jolt (аллокатор, фабрика типов) - на время жизни миров ---
std::mutex g_init_lock;
int g_init_count = 0;

void trace_impl(const char* fmt, ...)
{
    va_list list;
    va_start(list, fmt);
    char buffer[1024];
    vsnprintf(buffer, sizeof(buffer), fmt, list);
    va_end(list);
    std::fprintf(stderr, "jolt: %s\n", buffer);
}

void jolt_acquire()
{
    std::lock_guard guard(g_init_lock);
    if (g_init_count++ == 0)
    {
        RegisterDefaultAllocator();
        Trace = trace_impl;
        Factory::sInstance = new Factory();
        RegisterTypes();
    }
}

void jolt_release()
{
    std::lock_guard guard(g_init_lock);
    if (--g_init_count == 0)
    {
        UnregisterTypes();
        delete Factory::sInstance;
        Factory::sInstance = nullptr;
    }
}

// Первый член мира: фабрика Jolt живёт дольше всех остальных членов
struct JoltInit
{
    JoltInit() { jolt_acquire(); }
    ~JoltInit() { jolt_release(); }
    JoltInit(const JoltInit&) = delete;
    JoltInit& operator=(const JoltInit&) = delete;
};

// --- слои: биты ObjectLayer (net245) ---
// bit 0 - подвижное (иначе статика), bit 1 - персонаж (кинематическая капсула), выше -
// флаги столкновений тела (CollisionFlags, сдвинутые на 2). Слой - число, фильтры
// разбирают его по битам, поэтому любой набор флагов - готовый слой без таблиц.
namespace layers
{
constexpr ObjectLayer non_moving = 0;
constexpr ObjectLayer moving = 1;
constexpr ObjectLayer character_bit = 2;
constexpr u32 flags_shift = 2;

constexpr ObjectLayer make(bool is_moving, bool character, u32 flags)
{
    return ObjectLayer((is_moving ? moving : non_moving) | (character ? character_bit : 0) | (flags << flags_shift));
}
constexpr bool is_moving(ObjectLayer l) { return (l & moving) != 0; }
constexpr bool is_character(ObjectLayer l) { return (l & character_bit) != 0; }
constexpr bool has(ObjectLayer l, u32 flag) { return ((u32(l) >> flags_shift) & flag) != 0; }
} // namespace layers

namespace bp_layers
{
constexpr BroadPhaseLayer non_moving(0);
constexpr BroadPhaseLayer moving(1);
constexpr uint count = 2;
} // namespace bp_layers

class BPLayerInterface final : public BroadPhaseLayerInterface
{
public:
    uint GetNumBroadPhaseLayers() const override { return bp_layers::count; }
    BroadPhaseLayer GetBroadPhaseLayer(ObjectLayer layer) const override
    {
        return layers::is_moving(layer) ? bp_layers::moving : bp_layers::non_moving;
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(BroadPhaseLayer layer) const override
    {
        return layer == bp_layers::non_moving ? "non_moving" : "moving";
    }
#endif
};

class ObjectVsBPFilter final : public ObjectVsBroadPhaseLayerFilter
{
public:
    bool ShouldCollide(ObjectLayer layer, BroadPhaseLayer bp) const override
    {
        if (layers::has(layer, CollisionFlags::no_collision))
            return false;
        if (bp == bp_layers::non_moving) // статика: только подвижным, не игнорирующим статику
            return layers::is_moving(layer) && !layers::has(layer, CollisionFlags::ignore_static);
        return true;
    }
};

class ObjectPairFilter final : public ObjectLayerPairFilter
{
public:
    bool ShouldCollide(ObjectLayer a, ObjectLayer b) const override
    {
        if (layers::has(a, CollisionFlags::no_collision) || layers::has(b, CollisionFlags::no_collision))
            return false;
        const bool ma = layers::is_moving(a), mb = layers::is_moving(b);
        if (!ma && !mb)
            return false; // статика со статикой
        if (!ma || !mb) // подвижное со статикой
            return !layers::has(ma ? a : b, CollisionFlags::ignore_static);
        const bool ca = layers::is_character(a), cb = layers::is_character(b);
        if (ca && cb)
            return false; // капсулы персонажей друг с другом (их двигает ODE)
        if (ca || cb)
            return !layers::has(ca ? b : a, CollisionFlags::ignore_characters);
        return !layers::has(a, CollisionFlags::ignore_dynamic) && !layers::has(b, CollisionFlags::ignore_dynamic);
    }
};

// Материал игры на форме (тело целиком или треугольник статики)
class XrMaterial final : public PhysicsMaterial
{
public:
    explicit XrMaterial(u16 id) : id(id) {}
    u16 id;
};

u16 material_of(const Body& body, const SubShapeID& sub)
{
    const PhysicsMaterial* m = body.GetShape()->GetMaterial(sub);
    return m && m != PhysicsMaterial::sDefault.GetPtr() ? static_cast<const XrMaterial*>(m)->id : u16(0);
}

u32 triangle_of(const Body& body, const SubShapeID& sub)
{
    const Shape* shape = body.GetShape();
    if (shape->GetSubType() != EShapeSubType::Mesh)
        return u32(-1);
    const auto* mesh = static_cast<const MeshShape*>(shape);
    return mesh->GetTriangleUserData(sub);
}

// Потоки Jolt поверх памяти - для кэша статики
class VectorStreamOut final : public StreamOut
{
public:
    explicit VectorStreamOut(std::vector<u8>& out) : m_out(out) {}
    void WriteBytes(const void* data, size_t size) override
    {
        const auto* bytes = static_cast<const u8*>(data);
        m_out.insert(m_out.end(), bytes, bytes + size);
    }
    bool IsFailed() const override { return false; }

private:
    std::vector<u8>& m_out;
};

class MemoryStreamIn final : public StreamIn
{
public:
    MemoryStreamIn(const void* data, size_t size) : m_data(static_cast<const u8*>(data)), m_size(size) {}
    void ReadBytes(void* out, size_t size) override
    {
        if (m_failed || size > m_size - m_pos)
        {
            m_failed = true;
            std::memset(out, 0, size);
            return;
        }
        std::memcpy(out, m_data + m_pos, size);
        m_pos += size;
    }
    // как у std::istream: конец - когда чтение упёрлось в него, а не когда всё прочитано
    // (Jolt проверяет IsEOF после чтения последнего поля)
    bool IsEOF() const override { return m_failed; }
    bool IsFailed() const override { return m_failed; }

private:
    const u8* m_data;
    size_t m_size;
    size_t m_pos{};
    bool m_failed{};
};

// Заголовок кэша формы: своя метка, версия формата и сборка Jolt (JPH_VERSION_ID
// включает и флаги сборки - двойная точность, детерминизм и т. п.)
constexpr u32 cache_magic = 0x534c4a58; // "XJLS"
constexpr u32 cache_format = 1;

Vec3 to_jolt(const Fvector& v) { return Vec3(v.x, v.y, v.z); }
Fvector to_xr(Vec3Arg v) { return Fvector{v.GetX(), v.GetY(), v.GetZ()}; }

class JoltWorld;
class JoltCharacter; // net248
class JoltVehicle; // net301

// net263: тела одной группы (оболочка) друг с другом не сталкиваются
class ShellGroupFilter final : public GroupFilter
{
public:
    bool CanCollide(const CollisionGroup& a, const CollisionGroup& b) const override
    {
        return a.GetGroupID() == CollisionGroup::cInvalidGroup || a.GetGroupID() != b.GetGroupID();
    }
};

// net263: знаки осей сустава. ODE (замер probe 27.09) считает угол как поворот РОДИТЕЛЯ
// относительно ребёнка: ребёнок повёрнут на +a по правилу правой руки - AMotor Euler,
// hinge и поворот slider дают -a, сдвиг ребёнка на +d вдоль оси slider - -d. Jolt меряет
// ребёнка относительно родителя. Предел ODE [lo, hi] по оси, совпадающей по направлению с
// осью Jolt, - это [-hi, -lo] у Jolt; по оси, направленной против, - [lo, hi].
inline void jolt_limit(SixDOFConstraintSettings& s, SixDOFConstraintSettings::EAxis axis, const JointLimit& l,
    bool same_direction)
{
    if (!l.limited)
        return; // свободна
    if (l.hi - l.lo < 1.0e-4f)
    {
        s.MakeFixedAxis(axis);
        return;
    }
    if (same_direction)
        s.SetLimitedAxis(axis, -l.hi, -l.lo);
    else
        s.SetLimitedAxis(axis, l.lo, l.hi);
}

Vec3 any_perpendicular(Vec3Arg v) { return v.GetNormalizedPerpendicular(); }
uint g_joint_velocity_steps = 40, g_joint_position_steps = 10; // net263: замер 27.09 - выход за предел ≤ 3.7° на 400 случаях (20/6 - до 38°)
float g_joint_margin = 0.02f; // net263: строка предела включается за столько радиан до него

// net263: сустав jtJoint с тремя осями - как ODE (шар + AMotor в режиме Euler, CPHJoint::
// CreateFullControl). Ось 0 закреплена за родителем, ось 2 - за ребёнком, ось 1 = ось 2 x
// ось 0; углы - ровно как amotorComputeEulerAngles ODE, строки пределов и трения - вдоль
// этих осей (как getInfo2 AMotor). SixDOF Jolt раскладывает поворот на закрутку и качание:
// при трёх свободных осях его пределы расходятся с Euler до 40° на углах диапазона (замер
// 27.09, 200 случаев) - а их настраивали под ODE.
class EulerJointSettings final : public TwoBodyConstraintSettings
{
public:
    TwoBodyConstraint* Create(Body& b1, Body& b2) const override;

    RVec3 anchor;
    Vec3 axis0, axis2; // в мире на момент создания
    float lo[3]{}, hi[3]{};
    bool limited[3]{};
    float friction{};
};

class EulerJoint final : public TwoBodyConstraint
{
public:
    EulerJoint(Body& b1, Body& b2, const EulerJointSettings& s) : TwoBodyConstraint(b1, b2, s), m_settings(s)
    {
        m_local_position1 = Vec3(b1.GetInverseCenterOfMassTransform() * s.anchor);
        m_local_position2 = Vec3(b2.GetInverseCenterOfMassTransform() * s.anchor);
        const Quat inv1 = b1.GetRotation().Conjugated(), inv2 = b2.GetRotation().Conjugated();
        m_axis0 = inv1 * s.axis0.Normalized(); // у родителя
        m_axis2 = inv2 * s.axis2.Normalized(); // у ребёнка
        // опорные векторы - как amotorSetEulerReferenceVectors: ось 2 в системе родителя,
        // ось 0 в системе ребёнка (в момент создания)
        m_ref1 = inv1 * s.axis2.Normalized();
        m_ref2 = inv2 * s.axis0.Normalized();
        for (int i = 0; i < 3; ++i)
        {
            // угол ODE - поворот родителя относительно ребёнка (замер probe): у Jolt
            // phi = -angle, предел [lo, hi] ODE -> phi в [-hi, -lo]
            m_min[i] = -s.hi[i];
            m_max[i] = -s.lo[i];
            m_limited[i] = s.limited[i];
        }
        // у оси 1 при ±90° оси 0 и 2 совпадают, углы Euler вырождаются (и у ODE): держим
        // её дальше от вырождения - замер 27.09: пределы у 78-84° пробивались насквозь
        constexpr float axis1_max = 1.35f; // 77°
        m_limited[1] = true;
        m_min[1] = std::max(m_min[1], -axis1_max);
        m_max[1] = std::min(m_max[1], axis1_max);
        for (int i = 0; i < 3; ++i)
        {
            m_motor_force[i] = s.friction;
            m_motor_velocity[i] = 0.f;
        }
    }

    // net267: мотор оси (ODE: AMotor dParamFMax/dParamVel) - скорость угла ODE; трение - мотор
    // со скоростью 0
    void set_motor(int axis, float force, float velocity)
    {
        m_motor_force[axis] = force;
        m_motor_velocity[axis] = velocity;
    }

    // net276 (P3.4): импульсы решателя за последний шаг - нагрузка сустава для разлома
    Vec3 lambda_position() const { return m_point.GetTotalLambda(); }
    Vec3 lambda_rotation() const
    {
        Vec3 r = Vec3::sZero();
        for (int i = 0; i < 3; ++i)
            r += m_axis[i] * (m_limit[i].GetTotalLambda() + m_friction_part[i].GetTotalLambda());
        return r;
    }

    EConstraintSubType GetSubType() const override { return EConstraintSubType::User1; }
    void NotifyShapeChanged(const BodyID& id, Vec3Arg delta_com) override
    {
        if (mBody1->GetID() == id)
            m_local_position1 -= delta_com;
        else if (mBody2->GetID() == id)
            m_local_position2 -= delta_com;
    }
    void SetupVelocityConstraint(float dt) override
    {
        const Mat44 r1 = Mat44::sRotation(mBody1->GetRotation()), r2 = Mat44::sRotation(mBody2->GetRotation());
        m_point.CalculateConstraintProperties(*mBody1, r1, m_local_position1, *mBody2, r2, m_local_position2);
        calculate_axes();
        calculate_limits(dt);
        // phi = -угол ODE: цель скорости phi = -velocity; у AngleConstraintPart bias = -цель
        for (int i = 0; i < 3; ++i)
            if (m_motor_force[i] > 0.f)
                m_friction_part[i].CalculateConstraintProperties(*mBody1, *mBody2, m_axis[i], m_motor_velocity[i]);
            else
                m_friction_part[i].Deactivate();
    }
    void ResetWarmStart() override
    {
        m_point.Deactivate();
        for (int i = 0; i < 3; ++i)
        {
            m_limit[i].Deactivate();
            m_friction_part[i].Deactivate();
        }
    }
    void WarmStartVelocityConstraint(float ratio) override
    {
        m_point.WarmStart(*mBody1, *mBody2, ratio);
        for (int i = 0; i < 3; ++i)
        {
            m_friction_part[i].WarmStart(*mBody1, *mBody2, ratio);
            m_limit[i].WarmStart(*mBody1, *mBody2, ratio);
        }
    }
    bool SolveVelocityConstraint(float dt) override
    {
        bool any = false;
        for (int i = 0; i < 3; ++i)
            if (m_friction_part[i].IsActive())
            {
                const float f = m_motor_force[i] * dt;
                any |= m_friction_part[i].SolveVelocityConstraint(*mBody1, *mBody2, m_axis[i], -f, f);
            }
        any |= m_point.SolveVelocityConstraint(*mBody1, *mBody2);
        for (int i = 0; i < 3; ++i)
            if (m_limit[i].IsActive())
            {
                float lo = 0.f, hi = FLT_MAX; // у нижнего предела толкает к росту phi
                if (m_min[i] >= m_max[i])
                    lo = -FLT_MAX;
                else if (!min_closest(i))
                {
                    lo = -FLT_MAX;
                    hi = 0.f;
                }
                any |= m_limit[i].SolveVelocityConstraint(*mBody1, *mBody2, m_axis[i], lo, hi);
            }
        return any;
    }
    bool SolvePositionConstraint(float dt, float baumgarte) override
    {
        m_point.CalculateConstraintProperties(*mBody1, Mat44::sRotation(mBody1->GetRotation()), m_local_position1,
            *mBody2, Mat44::sRotation(mBody2->GetRotation()), m_local_position2);
        bool any = m_point.SolvePositionConstraint(*mBody1, *mBody2, baumgarte);
        calculate_axes();
        calculate_limits(dt);
        for (int i = 0; i < 3; ++i)
            if (m_limit[i].IsActive())
                any |= m_limit[i].SolvePositionConstraint(*mBody1, *mBody2, error(i), baumgarte);
        return any;
    }
#ifdef JPH_DEBUG_RENDERER
    void DrawConstraint(DebugRenderer*) const override {}
#endif
    void SaveState(StateRecorder& stream) const override
    {
        TwoBodyConstraint::SaveState(stream);
        m_point.SaveState(stream);
        for (int i = 0; i < 3; ++i)
        {
            m_limit[i].SaveState(stream);
            m_friction_part[i].SaveState(stream);
        }
    }
    void RestoreState(StateRecorder& stream) override
    {
        TwoBodyConstraint::RestoreState(stream);
        m_point.RestoreState(stream);
        for (int i = 0; i < 3; ++i)
        {
            m_limit[i].RestoreState(stream);
            m_friction_part[i].RestoreState(stream);
        }
    }
    Ref<ConstraintSettings> GetConstraintSettings() const override { return new EulerJointSettings(m_settings); }
    Mat44 GetConstraintToBody1Matrix() const override
    {
        const Vec3 x = m_axis0, y = m_ref1.Cross(x).NormalizedOr(x.GetNormalizedPerpendicular());
        return Mat44(Vec4(x, 0), Vec4(y, 0), Vec4(x.Cross(y), 0), Vec4(m_local_position1, 1));
    }
    Mat44 GetConstraintToBody2Matrix() const override
    {
        const Vec3 x = m_ref2, y = m_axis2.Cross(x).NormalizedOr(x.GetNormalizedPerpendicular());
        return Mat44(Vec4(x, 0), Vec4(y, 0), Vec4(x.Cross(y), 0), Vec4(m_local_position2, 1));
    }

    // углы в смысле ODE (amotorComputeEulerAngles)
    Vec3 ode_angles()
    {
        calculate_axes();
        return Vec3(-m_phi[0], -m_phi[1], -m_phi[2]);
    }

private:
    void calculate_axes()
    {
        const Quat q1 = mBody1->GetRotation(), q2 = mBody2->GetRotation();
        const Vec3 ax0 = q1 * m_axis0, ax2 = q2 * m_axis2;
        const Vec3 ax1 = ax2.Cross(ax0).NormalizedOr(ax0.GetNormalizedPerpendicular());
        const Vec3 ref1 = q1 * m_ref1, ref2 = q2 * m_ref2;
        m_axis[0] = ax0;
        m_axis[1] = ax1;
        m_axis[2] = ax2;
        const Vec3 qa = ax0.Cross(ref1);
        const Vec3 qb = ax0.Cross(ax1);
        const Vec3 qc = ax1.Cross(ax2);
        // phi = -angle ODE: поворот ребёнка относительно родителя
        m_phi[0] = std::atan2(ax2.Dot(qa), ax2.Dot(ref1));
        m_phi[1] = std::atan2(ax2.Dot(ax0), ax2.Dot(qb));
        m_phi[2] = std::atan2(ref2.Dot(ax1), ref2.Dot(qc));
    }
    // Строка предела включается заранее (за g_joint_margin): до предела она разрешает
    // подойти не быстрее зазор/dt (упреждающе, как контакт), за пределом - держит,
    // а выход за предел исправляет проход положений
    void calculate_limits(float dt)
    {
        for (int i = 0; i < 3; ++i)
        {
            if (!m_limited[i] || (m_phi[i] > m_min[i] + g_joint_margin && m_phi[i] < m_max[i] - g_joint_margin))
            {
                m_limit[i].Deactivate();
                continue;
            }
            float bias = 0.f;
            if (m_min[i] < m_max[i] && dt > 0.f)
                bias = min_closest(i) ? std::max(m_phi[i] - m_min[i], 0.f) / dt : -std::max(m_max[i] - m_phi[i], 0.f) / dt;
            m_limit[i].CalculateConstraintProperties(*mBody1, *mBody2, m_axis[i], bias);
        }
    }
    bool min_closest(int i) const { return std::abs(m_phi[i] - m_min[i]) < std::abs(m_phi[i] - m_max[i]); }
    // ошибка положения - только за пределом
    float error(int i) const
    {
        if (m_min[i] >= m_max[i])
            return m_phi[i] - m_min[i];
        return min_closest(i) ? std::min(m_phi[i] - m_min[i], 0.f) : std::max(m_phi[i] - m_max[i], 0.f);
    }

    EulerJointSettings m_settings;
    Vec3 m_local_position1, m_local_position2;
    Vec3 m_axis0, m_axis2, m_ref1, m_ref2;
    Vec3 m_axis[3];
    float m_phi[3]{};
    float m_min[3]{}, m_max[3]{};
    bool m_limited[3]{};
    float m_motor_force[3]{}, m_motor_velocity[3]{};
    PointConstraintPart m_point;
    AngleConstraintPart m_limit[3];
    AngleConstraintPart m_friction_part[3];
};

TwoBodyConstraint* EulerJointSettings::Create(Body& b1, Body& b2) const { return new EulerJoint(b1, b2, *this); }

// net402 (T2, doc/threads_plan.md): задачи шага Jolt - на чужой пул (JobRunner: xrJobs игры, пул
// потоков теста). Как JobSystemThreadPool, только очередь - у пула. Задачу может выполнить и пул,
// и барьер ждущего потока (Job::Execute выполняет её один раз - кто первый); ссылку пула задача
// держит до своего выполнения в пуле, поэтому пул может прийти к ней и после шага.
class RunnerJobSystem final : public JobSystemWithBarrier
{
public:
    RunnerJobSystem(const JobRunner& runner, u32 concurrency) : m_runner(runner), m_concurrency(concurrency)
    {
        JobSystemWithBarrier::Init(cMaxPhysicsBarriers);
        m_jobs.Init(cMaxPhysicsJobs, cMaxPhysicsJobs);
    }
    ~RunnerJobSystem() override
    {
        // задачи в очереди пула держат ссылки на m_jobs - дождаться
        while (m_in_pool.load(std::memory_order_acquire) != 0)
        {
            if (m_runner.help)
                m_runner.help(m_runner.ctx);
            else
                std::this_thread::yield();
        }
    }

    int GetMaxConcurrency() const override { return int(m_concurrency); }

    JobHandle CreateJob(const char* name, ColorArg color, const JobFunction& fn, uint32 dependencies) override
    {
        uint32 index;
        for (;;)
        {
            index = m_jobs.ConstructObject(name, color, this, fn, dependencies);
            if (index != Jobs::cInvalidObjectIndex)
                break;
            // все cMaxPhysicsJobs заняты - ждём, пока пул освободит
            if (m_runner.help)
                m_runner.help(m_runner.ctx);
            else
                std::this_thread::yield();
        }
        Job* job = &m_jobs.Get(index);
        JobHandle handle(job); // ссылка до постановки: задача может закончиться сразу
        if (dependencies == 0)
            QueueJob(job);
        return handle;
    }

protected:
    void QueueJob(Job* job) override
    {
        job->AddRef();
        m_in_pool.fetch_add(1, std::memory_order_relaxed);
        m_runner.dispatch(&RunnerJobSystem::run_in_pool, job, m_runner.ctx);
    }
    void QueueJobs(Job** jobs, uint count) override
    {
        for (uint i = 0; i < count; ++i)
            QueueJob(jobs[i]);
    }
    void FreeJob(Job* job) override { m_jobs.DestructObject(job); }

private:
    static void run_in_pool(void* arg)
    {
        Job* job = static_cast<Job*>(arg);
        auto* self = static_cast<RunnerJobSystem*>(job->GetJobSystem()); // до Release: задача может уйти
        job->Execute();
        job->Release();
        self->m_in_pool.fetch_sub(1, std::memory_order_release);
    }

    using Jobs = FixedSizeFreeList<Job>;
    Jobs m_jobs;
    JobRunner m_runner;
    u32 m_concurrency;
    std::atomic<u32> m_in_pool{0};
};

class ContactListenerImpl final : public ContactListener
{
public:
    JoltWorld* world{};

    void OnContactAdded(const Body& b1, const Body& b2, const ContactManifold& m, ContactSettings& s) override;
    void OnContactPersisted(const Body& b1, const Body& b2, const ContactManifold& m, ContactSettings& s) override;
};

class JoltWorld final : public IWorld
{
public:
    explicit JoltWorld(const WorldDesc& desc)
    {
        m_temp = std::make_unique<TempAllocatorImpl>(16 * 1024 * 1024);
        m_jobs = std::make_unique<JobSystemSingleThreaded>(cMaxPhysicsJobs);
        m_system.Init(desc.max_bodies, 0, desc.max_body_pairs, desc.max_contact_constraints, m_bp_layers,
            m_object_vs_bp, m_pair_filter);
        m_system.SetGravity(to_jolt(desc.gravity));
        m_listener.world = this;
        m_system.SetContactListener(&m_listener);
    }

    ~JoltWorld() override
    {
        for (Joint& j : m_joints) // net263: суставы - до тел
            if (j.constraint)
                m_system.RemoveConstraint(j.constraint);
        m_joints.clear();
        BodyInterface& bi = m_system.GetBodyInterface();
        for (const BodyID& id : m_bodies)
        {
            if (id.IsInvalid())
                continue;
            bi.RemoveBody(id);
            bi.DestroyBody(id);
        }
    }

    BodyId add_static_mesh(const Fvector* verts, u32 vert_count, const u32* indices, const u16* materials,
        u32 tri_count, const u32* tri_user) override
    {
        XR_ASSERT_FREE(m_excl, "jolt add_static_mesh during step on another thread"); // net770 (E5)
        MeshShapeSettings settings;
        settings.mTriangleVertices.resize(vert_count);
        for (u32 i = 0; i < vert_count; ++i)
            settings.mTriangleVertices[i] = Float3(verts[i].x, verts[i].y, verts[i].z);
        std::map<u16, u32> local; // материал игры -> номер в сетке
        settings.mIndexedTriangles.resize(tri_count);
        for (u32 t = 0; t < tri_count; ++t)
        {
            const u16 mtl = materials ? materials[t] : u16(0);
            const u32 index = local.emplace(mtl, u32(local.size())).first->second;
            settings.mIndexedTriangles[t] = IndexedTriangle(
                indices[t * 3], indices[t * 3 + 1], indices[t * 3 + 2], index, tri_user ? tri_user[t] : 0);
        }
        settings.mMaterials.resize(local.size());
        for (const auto& [mtl, index] : local)
            settings.mMaterials[index] = material(mtl);
        settings.mPerTriangleUserData = tri_user != nullptr;
        settings.Sanitize();
        const ShapeSettings::ShapeResult result = settings.Create();
        if (result.HasError())
        {
            trace_impl("static mesh: %s", result.GetError().c_str());
            return {};
        }
        BodyCreationSettings body(result.Get(), RVec3::sZero(), Quat::sIdentity(), EMotionType::Static, layers::non_moving);
        return add(body, EActivation::DontActivate);
    }

    bool save_static(BodyId id, std::vector<u8>& out) const override
    {
        BodyLockRead lock(m_system.GetBodyLockInterface(), jolt_id(id));
        if (!lock.Succeeded() || !lock.GetBody().IsStatic())
            return false;
        const Shape* shape = lock.GetBody().GetShape();
        PhysicsMaterialList materials;
        shape->SaveMaterialState(materials);

        out.clear();
        VectorStreamOut stream(out);
        stream.Write(cache_magic);
        stream.Write(cache_format);
        stream.Write(u32(JPH_VERSION_ID));
        stream.Write(u32(materials.size()));
        for (const PhysicsMaterialRefC& m : materials)
        {
            const bool ours = m != nullptr && m != PhysicsMaterial::sDefault;
            stream.Write(ours ? static_cast<const XrMaterial*>(m.GetPtr())->id : u16(-1));
        }
        shape->SaveBinaryState(stream);
        return true;
    }

    BodyId add_static_cached(const void* data, size_t size) override
    {
        XR_ASSERT_FREE(m_excl, "jolt add_static_cached during step on another thread"); // net770 (E5)
        MemoryStreamIn stream(data, size);
        u32 magic{}, format{}, version{}, count{};
        stream.Read(magic);
        stream.Read(format);
        stream.Read(version);
        stream.Read(count);
        if (stream.IsFailed() || magic != cache_magic || format != cache_format || version != u32(JPH_VERSION_ID) ||
            count > 1024)
            return {};
        PhysicsMaterialList materials(count);
        for (u32 i = 0; i < count; ++i)
        {
            u16 id{};
            stream.Read(id);
            materials[i] = id == u16(-1) ? PhysicsMaterial::sDefault.GetPtr() : material(id);
        }
        if (stream.IsFailed())
            return {};
        Shape::ShapeResult result = Shape::sRestoreFromBinaryState(stream);
        if (stream.IsFailed() || result.HasError())
            return {};
        const Ref<Shape> shape = result.Get();
        shape->RestoreMaterialState(materials.data(), count);
        BodyCreationSettings body(shape, RVec3::sZero(), Quat::sIdentity(), EMotionType::Static, layers::non_moving);
        return add(body, EActivation::DontActivate);
    }

    u64 shape_bytes(BodyId id) const override
    {
        BodyLockRead lock(m_system.GetBodyLockInterface(), jolt_id(id));
        return lock.Succeeded() ? u64(lock.GetBody().GetShape()->GetStats().mSizeBytes) : 0;
    }

    // Форма простого вида с материалом; размеры не меньше 5 мм (как у X-Ray для коробок)
    Ref<ShapeSettings> make_shape(ShapeType type, const Fvector& half, float radius, float half_height,
        const PhysicsMaterial* mtl)
    {
        constexpr float min_size = 0.005f;
        switch (type)
        {
        case ShapeType::box:
        {
            const Vec3 h(std::max(half.x, min_size), std::max(half.y, min_size), std::max(half.z, min_size));
            return new BoxShapeSettings(h, std::min(cDefaultConvexRadius, 0.5f * h.ReduceMin()), mtl);
        }
        case ShapeType::sphere: return new SphereShapeSettings(std::max(radius, min_size), mtl);
        case ShapeType::capsule:
            return new CapsuleShapeSettings(std::max(half_height, min_size), std::max(radius, min_size), mtl);
        case ShapeType::cylinder:
        {
            const float hh = std::max(half_height, min_size), r = std::max(radius, min_size);
            return new CylinderShapeSettings(hh, r, std::min(cDefaultConvexRadius, 0.5f * std::min(hh, r)), mtl);
        }
        }
        return nullptr;
    }

    BodyId create_rigid(const RigidDesc& desc) override
    {
        XR_ASSERT_FREE(m_excl, "jolt create_rigid during step on another thread"); // net770 (E5)
        if (desc.shapes.empty())
            return {};
        const PhysicsMaterial* mtl = material(desc.material);
        const auto quat = [](const Fquaternion& q) { return Quat(q.x, q.y, q.z, q.w).Normalized(); };
        Ref<ShapeSettings> settings;
        if (desc.shapes.size() == 1)
        {
            const SubShape& sub = desc.shapes.front();
            settings = new RotatedTranslatedShapeSettings(to_jolt(sub.position), quat(sub.rotation),
                make_shape(sub.shape, sub.half_extents, sub.radius, sub.half_height, mtl));
        }
        else
        {
            auto* compound = new StaticCompoundShapeSettings;
            for (const SubShape& sub : desc.shapes)
                compound->AddShape(to_jolt(sub.position), quat(sub.rotation),
                    make_shape(sub.shape, sub.half_extents, sub.radius, sub.half_height, mtl));
            settings = compound;
        }
        ShapeSettings::ShapeResult shape = settings->Create();
        if (shape.HasError())
        {
            trace_impl("rigid shape: %s", shape.GetError().c_str());
            return {};
        }
        if (desc.has_center_of_mass) // центр масс костей, а не объёма форм
        {
            const Vec3 offset = to_jolt(desc.center_of_mass) - shape.Get()->GetCenterOfMass();
            OffsetCenterOfMassShapeSettings com(offset, shape.Get());
            shape = com.Create();
            if (shape.HasError())
            {
                trace_impl("rigid center of mass: %s", shape.GetError().c_str());
                return {};
            }
        }
        BodyCreationSettings body(shape.Get(), RVec3(desc.position.x, desc.position.y, desc.position.z),
            quat(desc.rotation), EMotionType::Dynamic, layers::make(true, false, desc.collision));
        body.mAllowDynamicOrKinematic = true; // Fix/ReleaseFixed
        body.mMotionQuality = EMotionQuality::LinearCast; // мелкие быстрые предметы не проходят сквозь стены
        body.mFriction = desc.friction;
        body.mRestitution = desc.restitution;
        body.mUserData = desc.user;
        body.mLinearDamping = desc.linear_damping;
        body.mAngularDamping = desc.angular_damping;
        body.mMaxLinearVelocity = desc.max_linear_velocity;
        body.mMaxAngularVelocity = desc.max_angular_velocity;
        body.mGravityFactor = desc.gravity_factor;
        body.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
        body.mMassPropertiesOverride.mMass = std::max(desc.mass, 0.001f);
        if (desc.group) // net263
            body.mCollisionGroup = CollisionGroup(m_group_filter, CollisionGroup::GroupID(desc.group), 0);
        return add(body, desc.active ? EActivation::Activate : EActivation::DontActivate);
    }

    BodyId create_body(const BodyDesc& desc) override
    {
        XR_ASSERT_FREE(m_excl, "jolt create_body during step on another thread"); // net770 (E5)
        const PhysicsMaterial* mtl = material(desc.material);
        ShapeSettings::ShapeResult shape;
        switch (desc.shape)
        {
        case ShapeType::box:
        {
            BoxShapeSettings s(to_jolt(desc.half_extents), std::min(cDefaultConvexRadius,
                0.5f * std::min(desc.half_extents.x, std::min(desc.half_extents.y, desc.half_extents.z))), mtl);
            shape = s.Create();
            break;
        }
        case ShapeType::sphere:
        {
            SphereShapeSettings s(desc.radius, mtl);
            shape = s.Create();
            break;
        }
        case ShapeType::capsule:
        {
            CapsuleShapeSettings s(desc.half_height, desc.radius, mtl);
            shape = s.Create();
            break;
        }
        }
        if (shape.HasError())
        {
            trace_impl("body shape: %s", shape.GetError().c_str());
            return {};
        }
        const bool dynamic = !desc.kinematic && desc.mass > 0.f;
        const EMotionType motion =
            desc.kinematic ? EMotionType::Kinematic : (dynamic ? EMotionType::Dynamic : EMotionType::Static);
        BodyCreationSettings body(shape.Get(), RVec3(desc.position.x, desc.position.y, desc.position.z),
            Quat(desc.rotation.x, desc.rotation.y, desc.rotation.z, desc.rotation.w).Normalized(), motion,
            layers::make(motion != EMotionType::Static, desc.kinematic, 0));
        body.mFriction = desc.friction;
        body.mRestitution = desc.restitution;
        body.mUserData = desc.user;
        if (dynamic)
        {
            body.mOverrideMassProperties = EOverrideMassProperties::CalculateInertia;
            body.mMassPropertiesOverride.mMass = desc.mass;
        }
        return add(body, motion == EMotionType::Static ? EActivation::DontActivate : EActivation::Activate);
    }

    void destroy_body(BodyId id) override
    {
        XR_ASSERT_FREE(m_excl, "jolt destroy_body during step on another thread"); // net770 (E5)
        if (!id.valid() || id.value >= m_bodies.size() || m_bodies[id.value].IsInvalid())
            return;
        BodyInterface& bi = m_system.GetBodyInterface();
        bi.RemoveBody(m_bodies[id.value]);
        bi.DestroyBody(m_bodies[id.value]);
        m_bodies[id.value] = BodyID();
    }

    void set_jobs(const JobRunner* runner, u32 concurrency, u32 min_active_bodies, bool alternate) override
    {
        m_jobs_alternate = alternate; // net403
        m_jobs_mt.reset(); // ждёт свои задачи в старом пуле
        m_jobs_mid.reset();
        if (runner && runner->dispatch && concurrency >= 2)
            m_jobs_mt = std::make_unique<RunnerJobSystem>(*runner, concurrency);
        // net405: средняя ступень - 4 потока (стенд net404: на 64-128 телах 4 потока быстрее 8 и 12)
        if (m_jobs_mt && concurrency > mid_concurrency)
            m_jobs_mid = std::make_unique<RunnerJobSystem>(*runner, mid_concurrency);
        m_jobs_min_active = min_active_bodies;
    }

    void step(float dt) override
    {
        XR_EXCLUSIVE(m_excl, "jolt step"); // net770 (E5)
        m_contact_events.store(0, std::memory_order_relaxed);
        const auto t0 = std::chrono::steady_clock::now();
        const u32 active = m_system.GetNumActiveBodies(EBodyType::RigidBody);
        m_pool_eligible = m_jobs_mt && active >= m_jobs_min_active;
        const bool pool = m_pool_eligible && (!m_jobs_alternate || (m_ab_flip = !m_ab_flip)); // net403: A/B
        // net405: ступень пула по числу бодрствующих тел
        RunnerJobSystem* pool_jobs = m_jobs_mid && active < m_jobs_min_active * 4 ? m_jobs_mid.get() : m_jobs_mt.get();
        JobSystem* jobs = pool ? static_cast<JobSystem*>(pool_jobs) : m_jobs.get();
        m_system.Update(dt, 1, m_temp.get(), jobs);
        m_last_threads = u32(jobs->GetMaxConcurrency());
        m_last_dt = dt; // net276: нагрузка суставов - импульс / шаг
        m_step_ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
    }

    void get_position(BodyId id, Fvector& pos) const override
    {
        pos = to_xr(Vec3(m_system.GetBodyInterface().GetPosition(jolt_id(id))));
    }
    void get_rotation(BodyId id, Fquaternion& rot) const override
    {
        const Quat q = m_system.GetBodyInterface().GetRotation(jolt_id(id));
        rot.x = q.GetX();
        rot.y = q.GetY();
        rot.z = q.GetZ();
        rot.w = q.GetW();
    }
    void get_linear_velocity(BodyId id, Fvector& vel) const override
    {
        vel = to_xr(m_system.GetBodyInterface().GetLinearVelocity(jolt_id(id)));
    }
    void set_linear_velocity(BodyId id, const Fvector& vel) override
    {
        m_system.GetBodyInterface().SetLinearVelocity(jolt_id(id), to_jolt(vel));
    }
    void add_impulse(BodyId id, const Fvector& impulse) override
    {
        m_system.GetBodyInterface().AddImpulse(jolt_id(id), to_jolt(impulse));
    }
    void move_kinematic(BodyId id, const Fvector& position, const Fquaternion& rotation, float dt) override
    {
        m_system.GetBodyInterface().MoveKinematic(jolt_id(id), RVec3(position.x, position.y, position.z),
            Quat(rotation.x, rotation.y, rotation.z, rotation.w).Normalized(), dt);
    }
    void set_transform(BodyId id, const Fvector& position, const Fquaternion& rotation) override
    {
        m_system.GetBodyInterface().SetPositionAndRotation(jolt_id(id), RVec3(position.x, position.y, position.z),
            Quat(rotation.x, rotation.y, rotation.z, rotation.w).Normalized(), EActivation::Activate);
    }
    bool is_active(BodyId id) const override { return m_system.GetBodyInterface().IsActive(jolt_id(id)); }

    void get_angular_velocity(BodyId id, Fvector& vel) const override
    {
        vel = to_xr(m_system.GetBodyInterface().GetAngularVelocity(jolt_id(id)));
    }
    void set_angular_velocity(BodyId id, const Fvector& vel) override
    {
        m_system.GetBodyInterface().SetAngularVelocity(jolt_id(id), to_jolt(vel));
    }
    void get_center_of_mass(BodyId id, Fvector& pos) const override
    {
        pos = to_xr(Vec3(m_system.GetBodyInterface().GetCenterOfMassPosition(jolt_id(id))));
    }
    void get_point_velocity(BodyId id, const Fvector& point, Fvector& vel) const override
    {
        vel = to_xr(m_system.GetBodyInterface().GetPointVelocity(jolt_id(id), RVec3(point.x, point.y, point.z)));
    }
    void add_force(BodyId id, const Fvector& force) override
    {
        m_system.GetBodyInterface().AddForce(jolt_id(id), to_jolt(force));
    }
    void add_torque(BodyId id, const Fvector& torque) override
    {
        m_system.GetBodyInterface().AddTorque(jolt_id(id), to_jolt(torque));
    }
    void add_drag(BodyId id, const Fvector& force, const Fvector& torque) override
    {
        m_system.GetBodyInterface().AddForceAndTorque(
            jolt_id(id), to_jolt(force), to_jolt(torque), EActivation::DontActivate);
    }
    void add_impulse_at(BodyId id, const Fvector& impulse, const Fvector& point) override
    {
        m_system.GetBodyInterface().AddImpulse(jolt_id(id), to_jolt(impulse), RVec3(point.x, point.y, point.z));
    }
    void activate(BodyId id) override { m_system.GetBodyInterface().ActivateBody(jolt_id(id)); }
    void deactivate(BodyId id) override { m_system.GetBodyInterface().DeactivateBody(jolt_id(id)); }
    void activate_in_box(const Fvector& min, const Fvector& max) override
    {
        m_system.GetBodyInterface().ActivateBodiesInAABox(
            AABox(to_jolt(min), to_jolt(max)), BroadPhaseLayerFilter(), ObjectLayerFilter());
    }
    void set_gravity_factor(BodyId id, float factor) override
    {
        m_system.GetBodyInterface().SetGravityFactor(jolt_id(id), factor);
    }
    void set_collision(BodyId id, u32 flags) override
    {
        BodyInterface& bi = m_system.GetBodyInterface();
        const BodyID jid = jolt_id(id);
        const ObjectLayer cur = bi.GetObjectLayer(jid);
        const ObjectLayer next = layers::make(layers::is_moving(cur), layers::is_character(cur), flags);
        if (next != cur)
            bi.SetObjectLayer(jid, next);
    }
    void set_fixed(BodyId id, bool fixed) override
    {
        BodyInterface& bi = m_system.GetBodyInterface();
        const BodyID jid = jolt_id(id);
        if (fixed)
        {
            bi.SetLinearAndAngularVelocity(jid, Vec3::sZero(), Vec3::sZero());
            bi.SetMotionType(jid, EMotionType::Kinematic, EActivation::DontActivate);
        }
        else
            bi.SetMotionType(jid, EMotionType::Dynamic, EActivation::Activate);
    }
    void set_damping(BodyId id, float linear, float angular) override
    {
        BodyLockWrite lock(m_system.GetBodyLockInterface(), jolt_id(id));
        if (lock.Succeeded() && lock.GetBody().GetMotionPropertiesUnchecked())
        {
            MotionProperties* mp = lock.GetBody().GetMotionPropertiesUnchecked();
            mp->SetLinearDamping(linear);
            mp->SetAngularDamping(angular);
        }
    }
    void set_max_velocity(BodyId id, float linear, float angular) override
    {
        BodyLockWrite lock(m_system.GetBodyLockInterface(), jolt_id(id));
        if (lock.Succeeded() && lock.GetBody().GetMotionPropertiesUnchecked())
        {
            MotionProperties* mp = lock.GetBody().GetMotionPropertiesUnchecked();
            mp->SetMaxLinearVelocity(linear);
            mp->SetMaxAngularVelocity(angular);
        }
    }
    void get_bounds(BodyId id, Fvector& min, Fvector& max) const override
    {
        BodyLockRead lock(m_system.GetBodyLockInterface(), jolt_id(id));
        if (!lock.Succeeded())
        {
            min.set(0.f, 0.f, 0.f);
            max.set(0.f, 0.f, 0.f);
            return;
        }
        const AABox box = lock.GetBody().GetWorldSpaceBounds();
        min = to_xr(box.mMin);
        max = to_xr(box.mMax);
    }
    float mass(BodyId id) const override
    {
        BodyLockRead lock(m_system.GetBodyLockInterface(), jolt_id(id));
        if (!lock.Succeeded() || !lock.GetBody().GetMotionPropertiesUnchecked())
            return 0.f;
        const float inv = lock.GetBody().GetMotionPropertiesUnchecked()->GetInverseMassUnchecked();
        return inv > 0.f ? 1.f / inv : 0.f;
    }

    bool ray(const Fvector& from, const Fvector& dir, float range, RayHit& hit) const override
    {
        const RRayCast ray{RVec3(from.x, from.y, from.z), to_jolt(dir) * range};
        RayCastResult result;
        if (!m_system.GetNarrowPhaseQuery().CastRay(ray, result))
            return false;
        const RVec3 point = ray.GetPointOnRay(result.mFraction);
        BodyLockRead lock(m_system.GetBodyLockInterface(), result.mBodyID);
        if (!lock.Succeeded())
            return false;
        const Body& body = lock.GetBody();
        hit.body = our_id(result.mBodyID);
        hit.distance = result.mFraction * range;
        hit.point = to_xr(Vec3(point));
        hit.normal = to_xr(body.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point));
        hit.material = material_of(body, result.mSubShapeID2);
        hit.triangle = triangle_of(body, result.mSubShapeID2);
        return true;
    }

    // net277: луч только по статике уровня, обе стороны треугольников (см. IWorld::ray_static)
    bool ray_static(const Fvector& from, const Fvector& dir, float range, RayHit& hit) const override
    {
        const RRayCast ray{RVec3(from.x, from.y, from.z), to_jolt(dir) * range};
        RayCastSettings settings;
        settings.SetBackFaceMode(EBackFaceMode::CollideWithBackFaces);
        ClosestHitCollisionCollector<CastRayCollector> collector;
        const SpecifiedBroadPhaseLayerFilter bp_filter(bp_layers::non_moving);
        m_system.GetNarrowPhaseQuery().CastRay(ray, settings, collector, bp_filter);
        if (!collector.HadHit())
            return false;
        const RayCastResult& result = collector.mHit;
        const RVec3 point = ray.GetPointOnRay(result.mFraction);
        BodyLockRead lock(m_system.GetBodyLockInterface(), result.mBodyID);
        if (!lock.Succeeded())
            return false;
        const Body& body = lock.GetBody();
        hit.body = our_id(result.mBodyID);
        hit.distance = result.mFraction * range;
        hit.point = to_xr(Vec3(point));
        hit.normal = to_xr(body.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point));
        hit.material = material_of(body, result.mSubShapeID2);
        hit.triangle = triangle_of(body, result.mSubShapeID2);
        return true;
    }

    // net409 (F3): луч частицы - см. IWorld::ray_particle
    bool ray_particle(const Fvector& from, const Fvector& dir, float range, RayHit& hit) const override
    {
        class NotCharacters final : public ObjectLayerFilter
        {
        public:
            bool ShouldCollide(ObjectLayer layer) const override
            {
                return !layers::is_character(layer) && !layers::has(layer, CollisionFlags::no_collision);
            }
        };
        const RRayCast ray{RVec3(from.x, from.y, from.z), to_jolt(dir) * range};
        RayCastSettings settings;
        ClosestHitCollisionCollector<CastRayCollector> collector;
        const BroadPhaseLayerFilter bp_filter;
        const NotCharacters ol;
        m_system.GetNarrowPhaseQuery().CastRay(ray, settings, collector, bp_filter, ol);
        if (!collector.HadHit())
            return false;
        const RayCastResult& result = collector.mHit;
        const RVec3 point = ray.GetPointOnRay(result.mFraction);
        BodyLockRead lock(m_system.GetBodyLockInterface(), result.mBodyID);
        if (!lock.Succeeded())
            return false;
        const Body& body = lock.GetBody();
        hit.body = our_id(result.mBodyID);
        hit.distance = result.mFraction * range;
        hit.point = to_xr(Vec3(point));
        hit.normal = to_xr(body.GetWorldSpaceSurfaceNormal(result.mSubShapeID2, point));
        hit.material = material_of(body, result.mSubShapeID2);
        hit.triangle = triangle_of(body, result.mSubShapeID2);
        hit.user = body.GetUserData();
        return true;
    }

    // net278: см. IWorld::overlap_capsule
    u32 overlap_capsule(const Fvector& center, float radius, float half_height, BodyId ignore, Overlap* out,
        u32 max) const override
    {
        class NotCharacters final : public ObjectLayerFilter
        {
        public:
            bool ShouldCollide(ObjectLayer layer) const override
            {
                return layers::is_moving(layer) && !layers::is_character(layer) &&
                    !layers::has(layer, CollisionFlags::no_collision);
            }
        };
        const RefConst<Shape> shape = new CapsuleShape(std::max(half_height, 0.01f), std::max(radius, 0.01f));
        CollideShapeSettings settings;
        AllHitCollisionCollector<CollideShapeCollector> collector;
        const SpecifiedBroadPhaseLayerFilter bp(bp_layers::moving);
        const NotCharacters ol;
        const IgnoreSingleBodyFilter bf(jolt_id(ignore));
        m_system.GetNarrowPhaseQuery().CollideShape(shape, Vec3::sReplicate(1.f),
            RMat44::sTranslation(RVec3(center.x, center.y, center.z)), settings, RVec3::sZero(), collector, bp, ol, bf);
        u32 n = 0;
        for (const CollideShapeResult& hit : collector.mHits)
        {
            if (n >= max)
                break;
            bool seen = false;
            for (u32 i = 0; i < n && !seen; ++i)
                seen = jolt_id(out[i].body) == hit.mBodyID2;
            if (seen)
                continue;
            BodyLockRead lock(m_system.GetBodyLockInterface(), hit.mBodyID2);
            if (!lock.Succeeded())
                continue;
            const Body& body = lock.GetBody();
            out[n].body = our_id(hit.mBodyID2);
            out[n].kinematic = body.IsKinematic();
            out[n].user = body.GetUserData();
            ++n;
        }
        return n;
    }

    // net280: см. IWorld::cast_capsule_dynamic
    bool cast_capsule_dynamic(const Fvector& from, const Fvector& move, float radius, float half_height,
        BodyId ignore, CastHit& hit) const override
    {
        class Moving final : public ObjectLayerFilter
        {
        public:
            bool ShouldCollide(ObjectLayer layer) const override
            {
                return layers::is_moving(layer) && !layers::has(layer, CollisionFlags::no_collision); // net282
            }
        };
        // net1273: NaN/огромный ход давал NaN-долю попадания -> JPH_ASSERT в UpdateEarlyOutFraction
        const auto finite3 = [](const Fvector& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
        if (!finite3(from) || !finite3(move) || !std::isfinite(radius) || !std::isfinite(half_height) ||
            move.square_magnitude() > 1.e4f)
            return false;
        const RefConst<Shape> shape = new CapsuleShape(std::max(half_height, 0.01f), std::max(radius, 0.01f));
        const RShapeCast cast(shape, Vec3::sReplicate(1.f), RMat44::sTranslation(RVec3(from.x, from.y, from.z)),
            to_jolt(move));
        ShapeCastSettings settings;
        // net1273: как ClosestHitCollisionCollector, но попадания с нечисловой долей (тело с NaN-позой) отброшены
        class SafeClosest final : public CastShapeCollector
        {
        public:
            void AddHit(const ShapeCastResult& in) override
            {
                const float f = in.GetEarlyOutFraction();
                if (!std::isfinite(f) || f > GetEarlyOutFraction())
                    return;
                if (!mHadHit || f < mHit.GetEarlyOutFraction())
                {
                    UpdateEarlyOutFraction(f);
                    mHit = in;
                    mHadHit = true;
                }
            }
            bool HadHit() const { return mHadHit; }
            ShapeCastResult mHit;
            bool mHadHit = false;
        } collector;
        const SpecifiedBroadPhaseLayerFilter bp(bp_layers::moving);
        const Moving ol;
        const IgnoreSingleBodyFilter bf(jolt_id(ignore));
        m_system.GetNarrowPhaseQuery().CastShape(cast, settings, RVec3::sZero(), collector, bp, ol, bf);
        if (!collector.HadHit())
            return false;
        const ShapeCastResult& r = collector.mHit;
        BodyLockRead lock(m_system.GetBodyLockInterface(), r.mBodyID2);
        if (!lock.Succeeded())
            return false;
        const Body& body = lock.GetBody();
        hit.body = our_id(r.mBodyID2);
        hit.fraction = r.mFraction;
        hit.user = body.GetUserData();
        hit.character = layers::is_character(body.GetObjectLayer());
        return true;
    }

    // net285: см. IWorld::collide_body
    u32 collide_body(BodyId id, BodyContact* out, u32 max) const override
    {
        const BodyID self = jolt_id(id);
        if (self.IsInvalid() || !max)
            return 0;
        RefConst<Shape> shape;
        RMat44 transform;
        CollisionGroup group;
        ObjectLayer layer;
        {
            BodyLockRead lock(m_system.GetBodyLockInterface(), self);
            if (!lock.Succeeded())
                return 0;
            const Body& b = lock.GetBody();
            shape = b.GetShape();
            transform = b.GetCenterOfMassTransform();
            group = b.GetCollisionGroup();
            layer = b.GetObjectLayer();
        }
        class NotSelfGroup final : public BodyFilter
        {
        public:
            NotSelfGroup(const BodyID& self, const CollisionGroup& group) : m_self(self), m_group(group) {}
            bool ShouldCollide(const BodyID& id) const override { return id != m_self; }
            bool ShouldCollideLocked(const Body& b) const override { return m_group.CanCollide(b.GetCollisionGroup()); }

        private:
            BodyID m_self;
            const CollisionGroup& m_group;
        };
        CollideShapeSettings settings;
        AllHitCollisionCollector<CollideShapeCollector> collector;
        const DefaultBroadPhaseLayerFilter bp = m_system.GetDefaultBroadPhaseLayerFilter(layer);
        const DefaultObjectLayerFilter ol = m_system.GetDefaultLayerFilter(layer);
        const NotSelfGroup bf(self, group);
        m_system.GetNarrowPhaseQuery().CollideShape(
            shape, Vec3::sReplicate(1.f), transform, settings, RVec3::sZero(), collector, bp, ol, bf);
        u32 n = 0;
        for (const CollideShapeResult& hit : collector.mHits)
        {
            // по телу - самое глубокое (у сетки уровня - касание на каждый треугольник)
            u32 slot = n;
            for (u32 i = 0; i < n; ++i)
                if (jolt_id(out[i].body) == hit.mBodyID2)
                    slot = i;
            if (slot < n && out[slot].depth >= hit.mPenetrationDepth)
                continue;
            if (slot == n && n >= max)
                continue;
            BodyLockRead lock(m_system.GetBodyLockInterface(), hit.mBodyID2);
            if (!lock.Succeeded())
                continue;
            const Body& other = lock.GetBody();
            if (slot == n)
                ++n;
            BodyContact& c = out[slot];
            c.body = our_id(hit.mBodyID2);
            c.user = other.GetUserData();
            c.material = material_of(other, hit.mSubShapeID2);
            c.triangle = triangle_of(other, hit.mSubShapeID2);
            c.is_static = other.IsStatic();
            c.position = to_xr(Vec3(hit.mContactPointOn2));
            c.normal = to_xr(-hit.mPenetrationAxis.NormalizedOr(Vec3::sAxisY()));
            c.depth = hit.mPenetrationDepth;
        }
        return n;
    }

    bool collide_capsule_static(
        const Fvector& center, float radius, float half_height, BodyContact& out) const override
    {
        const RefConst<Shape> shape = new CapsuleShape(std::max(half_height, 0.01f), std::max(radius, 0.01f));
        CollideShapeSettings settings;
        settings.mBackFaceMode = EBackFaceMode::CollideWithBackFaces;
        AllHitCollisionCollector<CollideShapeCollector> collector;
        const SpecifiedBroadPhaseLayerFilter bp(bp_layers::non_moving);
        m_system.GetNarrowPhaseQuery().CollideShape(shape, Vec3::sReplicate(1.f),
            RMat44::sTranslation(RVec3(center.x, center.y, center.z)), settings, RVec3::sZero(), collector, bp);
        const CollideShapeResult* best = nullptr;
        for (const CollideShapeResult& hit : collector.mHits)
            if (!best || hit.mPenetrationDepth > best->mPenetrationDepth)
                best = &hit;
        if (!best)
            return false;
        BodyLockRead lock(m_system.GetBodyLockInterface(), best->mBodyID2);
        if (!lock.Succeeded())
            return false;
        const Body& other = lock.GetBody();
        out.body = our_id(best->mBodyID2);
        out.user = other.GetUserData();
        out.material = material_of(other, best->mSubShapeID2);
        out.triangle = triangle_of(other, best->mSubShapeID2);
        out.is_static = other.IsStatic();
        out.position = to_xr(Vec3(best->mContactPointOn2));
        out.normal = to_xr(-best->mPenetrationAxis.NormalizedOr(Vec3::sAxisY()));
        out.depth = best->mPenetrationDepth;
        return true;
    }

    u32 collide_capsule_static_hits(
        const Fvector& center, float radius, float half_height, BodyContact* out, u32 max) const override
    {
        if (!max)
            return 0;
        const RefConst<Shape> shape = new CapsuleShape(std::max(half_height, 0.01f), std::max(radius, 0.01f));
        CollideShapeSettings settings;
        settings.mBackFaceMode = EBackFaceMode::CollideWithBackFaces;
        AllHitCollisionCollector<CollideShapeCollector> collector;
        const SpecifiedBroadPhaseLayerFilter bp(bp_layers::non_moving);
        m_system.GetNarrowPhaseQuery().CollideShape(shape, Vec3::sReplicate(1.f),
            RMat44::sTranslation(RVec3(center.x, center.y, center.z)), settings, RVec3::sZero(), collector, bp);
        u32 n = 0;
        for (const CollideShapeResult& hit : collector.mHits)
        {
            u32 slot = n;
            if (n >= max)
            {
                slot = 0;
                for (u32 i = 1; i < n; ++i)
                    if (out[i].depth < out[slot].depth)
                        slot = i;
                if (out[slot].depth >= hit.mPenetrationDepth)
                    continue;
            }
            BodyLockRead lock(m_system.GetBodyLockInterface(), hit.mBodyID2);
            if (!lock.Succeeded())
                continue;
            const Body& other = lock.GetBody();
            if (slot == n)
                ++n;
            BodyContact& c = out[slot];
            c.body = our_id(hit.mBodyID2);
            c.user = other.GetUserData();
            c.material = material_of(other, hit.mSubShapeID2);
            c.triangle = triangle_of(other, hit.mSubShapeID2);
            c.is_static = other.IsStatic();
            c.position = to_xr(Vec3(hit.mContactPointOn2));
            c.normal = to_xr(-hit.mPenetrationAxis.NormalizedOr(Vec3::sAxisY()));
            c.depth = hit.mPenetrationDepth;
        }
        return n;
    }

    // net299: см. IWorld::collide_box
    u32 collide_box(const Fmatrix& xform, const Fvector& half, bool statics, bool bodies, BodyContact* out,
        u32 max) const override
    {
        return collide_box_impl(xform, half, statics, bodies, out, max, true);
    }
    u32 collide_box_hits(const Fmatrix& xform, const Fvector& half, bool statics, bool bodies, BodyContact* out,
        u32 max) const override
    {
        return collide_box_impl(xform, half, statics, bodies, out, max, false);
    }
    // merge - по телу одно, самое глубокое касание; иначе каждое, при переполнении - самые глубокие
    u32 collide_box_impl(const Fmatrix& xform, const Fvector& half, bool statics, bool bodies, BodyContact* out,
        u32 max, bool merge) const
    {
        if (!max || (!statics && !bodies))
            return 0;
        class Layers final : public ObjectLayerFilter
        {
        public:
            Layers(bool s, bool b) : m_statics(s), m_bodies(b) {}
            bool ShouldCollide(ObjectLayer layer) const override
            {
                if (layers::has(layer, CollisionFlags::no_collision) || layers::is_character(layer))
                    return false;
                return layers::is_moving(layer) ? m_bodies : m_statics;
            }

        private:
            bool m_statics, m_bodies;
        };
        class Broad final : public BroadPhaseLayerFilter
        {
        public:
            Broad(bool s, bool b) : m_statics(s), m_bodies(b) {}
            bool ShouldCollide(BroadPhaseLayer layer) const override
            {
                return layer == bp_layers::moving ? m_bodies : m_statics;
            }

        private:
            bool m_statics, m_bodies;
        };
        const Vec3 h(std::max(half.x, 0.005f), std::max(half.y, 0.005f), std::max(half.z, 0.005f));
        const RefConst<Shape> shape = new BoxShape(h, std::min(0.01f, h.ReduceMin()));
        // Fmatrix X-Ray: v' = x*i + y*j + z*k + c - столбцы матрицы Jolt
        const RMat44 transform(Vec4(xform.i.x, xform.i.y, xform.i.z, 0.f), Vec4(xform.j.x, xform.j.y, xform.j.z, 0.f),
            Vec4(xform.k.x, xform.k.y, xform.k.z, 0.f), RVec3(xform.c.x, xform.c.y, xform.c.z));
        CollideShapeSettings settings;
        AllHitCollisionCollector<CollideShapeCollector> collector;
        const Broad bp(statics, bodies);
        const Layers ol(statics, bodies);
        m_system.GetNarrowPhaseQuery().CollideShape(
            shape, Vec3::sReplicate(1.f), transform, settings, RVec3::sZero(), collector, bp, ol);
        u32 n = 0;
        for (const CollideShapeResult& hit : collector.mHits)
        {
            u32 slot = n;
            if (merge)
            {
                for (u32 i = 0; i < n; ++i)
                    if (jolt_id(out[i].body) == hit.mBodyID2)
                        slot = i;
                if (slot < n && out[slot].depth >= hit.mPenetrationDepth)
                    continue;
                if (slot == n && n >= max)
                    continue;
            }
            else if (n >= max)
            {
                // полон - вытесняем самое мелкое, если это глубже
                slot = 0;
                for (u32 i = 1; i < n; ++i)
                    if (out[i].depth < out[slot].depth)
                        slot = i;
                if (out[slot].depth >= hit.mPenetrationDepth)
                    continue;
            }
            BodyLockRead lock(m_system.GetBodyLockInterface(), hit.mBodyID2);
            if (!lock.Succeeded())
                continue;
            const Body& other = lock.GetBody();
            if (slot == n)
                ++n;
            BodyContact& c = out[slot];
            c.body = our_id(hit.mBodyID2);
            c.user = other.GetUserData();
            c.material = material_of(other, hit.mSubShapeID2);
            c.triangle = triangle_of(other, hit.mSubShapeID2);
            c.is_static = other.IsStatic();
            c.position = to_xr(Vec3(hit.mContactPointOn2));
            c.normal = to_xr(-hit.mPenetrationAxis.NormalizedOr(Vec3::sAxisY()));
            c.depth = hit.mPenetrationDepth;
        }
        return n;
    }

    void set_contact_hook(ContactHook hook, void* user) override
    {
        m_hook = hook;
        m_hook_user = user;
    }

    std::unique_ptr<ICharacter> create_character(const CharacterDesc& desc) override; // net248
    std::unique_ptr<IVehicle> create_vehicle(BodyId chassis, const VehicleDesc& desc) override; // net301

    WindStats apply_wind(const WindParams& w) override // net373
    {
        WindStats st;
        const float wind_sq = w.velocity.x * w.velocity.x + w.velocity.z * w.velocity.z;
        if (wind_sq < 0.25f)
            return st;
        BodyInterface& bi = m_system.GetBodyInterface();
        m_wind_wake.clear();
        for (const BodyID& id : m_bodies)
        {
            if (id.IsInvalid())
                continue;
            BodyLockWrite lock(m_system.GetBodyLockInterface(), id);
            if (!lock.Succeeded())
                continue;
            Body& body = lock.GetBody();
            if (!body.IsDynamic() || body.IsSensor())
                continue;
            const MotionProperties* mp = body.GetMotionPropertiesUnchecked();
            const float inv = mp ? mp->GetInverseMassUnchecked() : 0.f;
            if (inv <= 0.f || 1.f / inv > w.max_mass)
                continue;
            ++st.bodies;
            const Vec3 c = body.GetCenterOfMassPosition();
            const Fvector at = { c.GetX(), c.GetY(), c.GetZ() };
            const float exposure = w.exposure ? w.exposure(at, w.ctx) : 1.f;
            if (exposure <= 0.f)
            {
                ++(exposure < 0.f ? st.unknown : st.sheltered); // net375
                continue;
            }
            const AABox box = body.GetWorldSpaceBounds();
            const Vec3 e = box.GetSize();
            const float area = (e.GetX() * e.GetY() + e.GetY() * e.GetZ() + e.GetZ() * e.GetX()) / 3.f;
            const Vec3 v = body.GetLinearVelocity();
            const float rx = (w.velocity.x - v.GetX()) * exposure, rz = (w.velocity.z - v.GetZ()) * exposure;
            const float rel = std::sqrt(rx * rx + rz * rz);
            const float k = 0.5f * w.air_density * w.drag * area * rel;
            const Vec3 force(k * rx, 0.f, k * rz);
            // net376: сила против веса (F / mg) - видно ли что-то сдвинется; трение покоя - wake_friction
            const float ratio = k * rel * inv / 9.81f;
            const bool moving = v.GetX() * v.GetX() + v.GetZ() * v.GetZ() > 0.25f; // быстрее 0.5 м/с
            // net376: сила меньше трения покоя, а тело стоит - не толкаем, пусть спит (раньше ~150 тел
            // держались проснувшимися и дрожали на месте: ветер 20 м/с, прогон 30.09)
            if (ratio < w.wake_friction && !moving)
                continue;
            ++st.pushed;
            st.moving += moving ? 1 : 0;
            st.max_ratio = std::max(st.max_ratio, ratio);
            // net376: сила - в центре давления выше центра масс (треть высоты): даёт момент - ведро и
            // банка опрокидываются и катятся, доска переворачивается, а не ползёт по земле
            const RVec3 at_point = body.GetCenterOfMassPosition() + Vec3(0.f, e.GetY() * w.lever, 0.f);
            if (!body.IsActive())
            {
                m_wind_wake.push_back({ id, force, at_point }); // разбудить и толкнуть - вне замка тела
                continue;
            }
            body.AddForce(force, at_point);
        }
        for (const auto& [id, force, point] : m_wind_wake)
            bi.AddForce(id, force, point, EActivation::Activate); // будит тело
        st.woken = u32(m_wind_wake.size());
        return st;
    }

    u32 apply_ocean(float level, float buoyancy, float dt) override // net957
    {
        if (dt <= 0.f)
            return 0;
        BodyInterface& bi = m_system.GetBodyInterface();
        const Vec3 g = m_system.GetGravity();
        m_ocean_wake.clear();
        u32 n = 0;
        for (const BodyID& id : m_bodies)
        {
            if (id.IsInvalid())
                continue;
            BodyLockWrite lock(m_system.GetBodyLockInterface(), id);
            if (!lock.Succeeded())
                continue;
            Body& body = lock.GetBody();
            if (!body.IsDynamic() || body.IsSensor() || body.GetWorldSpaceBounds().mMin.GetY() >= level)
                continue;
            const MotionProperties* mp = body.GetMotionPropertiesUnchecked();
            const float inv = mp ? mp->GetInverseMassUnchecked() : 0.f;
            const float volume = body.GetShape()->GetVolume();
            if (inv <= 0.f || volume <= 1e-5f)
                continue;
            const float density = 1.f / inv / volume;
            const float b = std::clamp(buoyancy * 1000.f / std::max(density, 1.f), 0.2f, 3.f);
            if (!body.IsActive())
            {
                m_ocean_wake.push_back(id); // в воде не спит - разбудить вне замка
                continue;
            }
            if (body.ApplyBuoyancyImpulse(RVec3(0.f, level, 0.f), Vec3::sAxisY(), b, 0.5f, 0.05f, Vec3::sZero(), g, dt))
                ++n;
        }
        for (const BodyID& id : m_ocean_wake)
            bi.ActivateBody(id);
        return n;
    }

    WorldStats stats() const override
    {
        WorldStats s;
        s.bodies = m_system.GetNumBodies();
        s.active_bodies = m_system.GetNumActiveBodies(EBodyType::RigidBody);
        s.contact_events = m_contact_events.load(std::memory_order_relaxed);
        s.step_ms = m_step_ms;
        s.threads = m_last_threads;
        s.pool_eligible = m_pool_eligible;
        return s;
    }

    u64 state_hash() const override
    {
        u64 h = 1469598103934665603ull; // FNV-1a
        const auto mix = [&h](float f) {
            u32 bits;
            std::memcpy(&bits, &f, sizeof(bits));
            for (int i = 0; i < 4; ++i)
            {
                h ^= (bits >> (i * 8)) & 0xff;
                h *= 1099511628211ull;
            }
        };
        const BodyInterface& bi = m_system.GetBodyInterface();
        for (const BodyID& id : m_bodies)
        {
            if (id.IsInvalid())
                continue;
            const RVec3 p = bi.GetPosition(id);
            const Quat q = bi.GetRotation(id);
            const Vec3 v = bi.GetLinearVelocity(id);
            mix(float(p.GetX())), mix(float(p.GetY())), mix(float(p.GetZ()));
            mix(q.GetX()), mix(q.GetY()), mix(q.GetZ()), mix(q.GetW());
            mix(v.GetX()), mix(v.GetY()), mix(v.GetZ());
        }
        return h;
    }

    // --- net263 (P3.1): суставы ---
    JointId create_joint(const JointDesc& d) override
    {
        using EAxis = SixDOFConstraintSettings::EAxis;
        SixDOFConstraintSettings s;
        s.mSpace = EConstraintSpace::WorldSpace;
        s.mPosition1 = s.mPosition2 = RVec3(d.anchor.x, d.anchor.y, d.anchor.z);
        Vec3 x = to_jolt(d.axis0).NormalizedOr(Vec3::sAxisX());
        Vec3 y = any_perpendicular(x);
        for (int a = EAxis::TranslationX; a <= EAxis::TranslationZ; ++a)
            s.MakeFixedAxis(EAxis(a));
        switch (d.type)
        {
        case JointType::ball: // повороты свободны; net282: трение поворота (как AMotor ODE у ball,
                              // захват: гасит вращение схваченного)
            for (int a = EAxis::RotationX; a <= EAxis::RotationZ; ++a)
                s.mMaxFriction[a] = d.friction;
            break;
        case JointType::hinge:
            jolt_limit(s, EAxis::RotationX, d.limits[0], true);
            s.MakeFixedAxis(EAxis::RotationY);
            s.MakeFixedAxis(EAxis::RotationZ);
            s.mMaxFriction[EAxis::RotationX] = d.friction;
            break;
        case JointType::full: break; // EulerJoint ниже
        case JointType::slider:
            s.mLimitMin[EAxis::TranslationX] = -FLT_MAX; // свободна, если не задан предел
            s.mLimitMax[EAxis::TranslationX] = FLT_MAX;
            jolt_limit(s, EAxis::TranslationX, d.limits[0], true);
            jolt_limit(s, EAxis::RotationX, d.limits[1], true);
            s.MakeFixedAxis(EAxis::RotationY);
            s.MakeFixedAxis(EAxis::RotationZ);
            s.mMaxFriction[EAxis::TranslationX] = d.friction;
            s.mMaxFriction[EAxis::RotationX] = d.friction;
            break;
        case JointType::fixed:
            for (int a = EAxis::RotationX; a <= EAxis::RotationZ; ++a)
                s.MakeFixedAxis(EAxis(a));
            break;
        case JointType::wheel:
            // X - вращение колеса (свободно), Y - руль (предел по ODE, как у hinge), Z - заперта;
            // несимметричный предел руля - пирамида, а не конус
            x = to_jolt(d.axis2).NormalizedOr(Vec3::sAxisX());
            y = to_jolt(d.axis0);
            y = (y - y.Dot(x) * x).NormalizedOr(any_perpendicular(x));
            s.mSwingType = ESwingType::Pyramid;
            jolt_limit(s, EAxis::RotationY, d.limits[0], true);
            s.MakeFixedAxis(EAxis::RotationZ);
            break;
        }
        s.mAxisX1 = s.mAxisX2 = x;
        s.mAxisY1 = s.mAxisY2 = y;
        EulerJointSettings e;
        if (d.type == JointType::full)
        {
            e.anchor = s.mPosition1;
            e.axis0 = to_jolt(d.axis0).NormalizedOr(Vec3::sAxisZ());
            e.axis2 = to_jolt(d.axis2).NormalizedOr(Vec3::sAxisY());
            for (int i = 0; i < 3; ++i)
            {
                e.limited[i] = d.limits[i].limited;
                e.lo[i] = d.limits[i].lo;
                e.hi[i] = d.limits[i].hi;
            }
            e.friction = d.friction;
        }
        const TwoBodyConstraintSettings& settings = d.type == JointType::full
            ? static_cast<const TwoBodyConstraintSettings&>(e)
            : static_cast<const TwoBodyConstraintSettings&>(s);

        const BodyID ids[2] = {jolt_id(d.body1), jolt_id(d.body2)};
        if (ids[1].IsInvalid())
            return {};
        Ref<Constraint> constraint;
        if (ids[0].IsInvalid())
        {
            BodyLockWrite lock(m_system.GetBodyLockInterface(), ids[1]);
            if (!lock.Succeeded())
                return {};
            constraint = settings.Create(Body::sFixedToWorld, lock.GetBody());
        }
        else
        {
            BodyLockMultiWrite lock(m_system.GetBodyLockInterface(), ids, 2);
            Body* b1 = lock.GetBody(0);
            Body* b2 = lock.GetBody(1);
            if (!b1 || !b2)
                return {};
            constraint = settings.Create(*b1, *b2);
        }
        if (d.type == JointType::full)
        {
            // оси Euler не ортогональны - итерационному решателю нужно больше проходов
            constraint->SetNumVelocityStepsOverride(g_joint_velocity_steps);
            constraint->SetNumPositionStepsOverride(g_joint_position_steps);
        }
        m_system.AddConstraint(constraint);
        // net267: не будим - спящий физобъект уровня остаётся спать; если одно из тел не спит,
        // Jolt разбудит второе сам (TwoBodyConstraint::BuildIslands)
        for (u32 i = 0; i < m_joints.size(); ++i)
            if (!m_joints[i].constraint)
            {
                m_joints[i] = {constraint, d.type};
                return JointId{i};
            }
        m_joints.push_back({constraint, d.type});
        return JointId{u32(m_joints.size() - 1)};
    }

    void destroy_joint(JointId id) override
    {
        if (!id.valid() || id.value >= m_joints.size() || !m_joints[id.value].constraint)
            return;
        m_system.RemoveConstraint(m_joints[id.value].constraint);
        m_joints[id.value].constraint = nullptr;
    }

    // net276 (P3.4): нагрузка сустава за последний шаг (см. IWorld::joint_load)
    bool joint_load(JointId id, Fvector& force, Fvector& torque) const override
    {
        force.set(0.f, 0.f, 0.f);
        torque.set(0.f, 0.f, 0.f);
        if (!id.valid() || id.value >= m_joints.size() || !m_joints[id.value].constraint || m_last_dt <= 0.f)
            return false;
        const Joint& j = m_joints[id.value];
        const auto* c = static_cast<const TwoBodyConstraint*>(j.constraint.GetPtr());
        if (!c->GetBody1()->IsActive() && !c->GetBody2()->IsActive())
            return false; // спящий остров решатель не считал - импульсы старые
        Vec3 f, t;
        if (j.type == JointType::full)
        {
            const auto* e = static_cast<const EulerJoint*>(c);
            f = e->lambda_position();
            t = e->lambda_rotation();
        }
        else
        {
            const auto* s = static_cast<const SixDOFConstraint*>(c);
            f = s->GetTotalLambdaPosition() + s->GetTotalLambdaMotorTranslation();
            t = s->GetTotalLambdaRotation() + s->GetTotalLambdaMotorRotation();
        }
        force = to_xr(f / m_last_dt);
        torque = to_xr(t / m_last_dt);
        return true;
    }

    // net276: группа тела после создания (разлом: куски перестают быть одной оболочкой)
    void set_group(BodyId id, u32 group) override
    {
        const BodyID b = jolt_id(id);
        if (b.IsInvalid())
            return;
        m_system.GetBodyInterface().SetCollisionGroup(
            b, group ? CollisionGroup(m_group_filter, CollisionGroup::GroupID(group), 0) : CollisionGroup());
    }

    void joint_angles(JointId id, Fvector& angles) const override
    {
        angles.set(0.f, 0.f, 0.f);
        if (!id.valid() || id.value >= m_joints.size() || !m_joints[id.value].constraint)
            return;
        if (m_joints[id.value].type == JointType::full)
        {
            const Vec3 a = static_cast<EulerJoint*>(m_joints[id.value].constraint.GetPtr())->ode_angles();
            angles.set(a.GetX(), a.GetY(), a.GetZ());
            return;
        }
        const auto* c = static_cast<const SixDOFConstraint*>(m_joints[id.value].constraint.GetPtr());
        const Quat q = c->GetRotationInConstraintSpace(); // ребёнок относительно родителя
        Quat swing, twist;
        q.GetSwingTwist(swing, twist);
        const float tx = 2.f * std::atan2(twist.GetX(), twist.GetW());
        const float sy = 2.f * std::atan2(swing.GetY(), swing.GetW());
        const float sz = 2.f * std::atan2(swing.GetZ(), swing.GetW());
        // обратно в смысл ODE (см. jolt_limit): -tx, -sy, +sz по осям 2, 1, 0
        switch (m_joints[id.value].type)
        {
        case JointType::hinge: angles.set(-tx, 0.f, 0.f); break;
        case JointType::wheel: angles.set(-sy, -tx, 0.f); break;
        case JointType::slider:
        {
            const RMat44 f1 = c->GetBody1()->GetCenterOfMassTransform() * c->GetConstraintToBody1Matrix();
            const RMat44 f2 = c->GetBody2()->GetCenterOfMassTransform() * c->GetConstraintToBody2Matrix();
            angles.set(-float(Vec3(f2.GetTranslation() - f1.GetTranslation()).Dot(f1.GetAxisX())), -tx, 0.f);
            break;
        }
        default: angles.set(-tx, -sy, sz); break;
        }
    }

    // net267: мотор оси сустава (см. IWorld::joint_motor). У Jolt углы ребёнка относительно
    // родителя - цель скорости = -velocity ODE (как jolt_limit)
    void joint_motor(JointId id, int axis, float force, float velocity) override
    {
        if (!id.valid() || id.value >= m_joints.size() || !m_joints[id.value].constraint)
            return;
        Constraint* c = m_joints[id.value].constraint.GetPtr();
        const JointType type = m_joints[id.value].type;
        if (type == JointType::full)
        {
            static_cast<EulerJoint*>(c)->set_motor(clampr(axis, 0, 2), std::max(force, 0.f), velocity);
        }
        else if (type != JointType::ball && type != JointType::fixed)
        {
            using EAxis = SixDOFConstraintSettings::EAxis;
            auto* s = static_cast<SixDOFConstraint*>(c);
            EAxis a = EAxis::RotationX;
            if (type == JointType::slider && axis == 0)
                a = EAxis::TranslationX;
            else if (type == JointType::wheel && axis == 0)
                a = EAxis::RotationY;
            const bool linear = a == EAxis::TranslationX;
            if (force <= 0.f || std::abs(velocity) < 1.0e-5f)
            {
                s->SetMotorState(a, EMotorState::Off);
                s->SetMaxFriction(a, std::max(force, 0.f));
            }
            else
            {
                s->SetMaxFriction(a, 0.f);
                MotorSettings& m = s->GetMotorSettings(a);
                if (linear)
                    m.SetForceLimit(force);
                else
                    m.SetTorqueLimit(force);
                const int k = a == EAxis::RotationY ? 1 : 0;
                if (linear)
                {
                    Vec3 t = s->GetTargetVelocityCS();
                    t.SetComponent(k, -velocity);
                    s->SetTargetVelocityCS(t);
                }
                else
                {
                    Vec3 t = s->GetTargetAngularVelocityCS();
                    t.SetComponent(k, -velocity);
                    s->SetTargetAngularVelocityCS(t);
                }
                s->SetMotorState(a, EMotorState::Velocity);
            }
        }
        // будит только мотор, который крутит (ph_door открывает/закрывает); трение и
        // «свободно» - нет: у ODE dParamFMax тоже не будит, а трупы меняют трение суставов
        // каждый кадр (net270: прогон net269 - трупы не засыпали, 1800 вызовов за 5 с)
        if (force > 0.f && std::abs(velocity) >= 1.0e-5f)
            m_system.GetBodyInterface().ActivateConstraint(static_cast<TwoBodyConstraint*>(c));
    }

    // --- для слушателя контактов ---
    void on_contact(const Body& b1, const Body& b2, const ContactManifold& m, ContactSettings& s, bool added)
    {
        m_contact_events.fetch_add(1, std::memory_order_relaxed); // net402: с потоков решателя
        if (!m_hook)
            return;
        ContactEvent e;
        e.body1 = our_id(b1.GetID());
        e.body2 = our_id(b2.GetID());
        e.material1 = material_of(b1, m.mSubShapeID1);
        e.material2 = material_of(b2, m.mSubShapeID2);
        e.triangle1 = triangle_of(b1, m.mSubShapeID1);
        e.triangle2 = triangle_of(b2, m.mSubShapeID2);
        e.user1 = b1.GetUserData();
        e.user2 = b2.GetUserData();
        const RVec3 point = m.GetWorldSpaceContactPointOn1(0);
        e.velocity1 = to_xr(b1.GetPointVelocity(point));
        e.velocity2 = to_xr(b2.GetPointVelocity(point));
        const auto mass_of = [](const Body& b) {
            return b.IsDynamic() ? 1.f / b.GetMotionProperties()->GetInverseMass() : 0.f;
        };
        e.mass1 = mass_of(b1);
        e.mass2 = mass_of(b2);
        e.position = to_xr(Vec3(m.GetWorldSpaceContactPointOn1(0)));
        e.normal = to_xr(m.mWorldSpaceNormal);
        e.depth = m.mPenetrationDepth;
        e.friction = s.mCombinedFriction;
        e.restitution = s.mCombinedRestitution;
        e.added = added;
        m_hook(e, m_hook_user);
        if (!e.accept)
        {
            s.mIsSensor = true; // контакт без отклика - тела проходят насквозь
            return;
        }
        s.mCombinedFriction = e.friction;
        s.mCombinedRestitution = e.restitution;
    }

private:
    friend class JoltCharacter; // net248
    friend class JoltVehicle; // net301
    BodyId add(const BodyCreationSettings& settings, EActivation activation)
    {
        BodyInterface& bi = m_system.GetBodyInterface();
        const BodyID id = bi.CreateAndAddBody(settings, activation);
        if (id.IsInvalid())
            return {};
        const u32 index = id.GetIndex();
        if (index >= m_bodies.size())
            m_bodies.resize(index + 1);
        m_bodies[index] = id;
        return BodyId{index};
    }

    BodyID jolt_id(BodyId id) const { return id.value < m_bodies.size() ? m_bodies[id.value] : BodyID(); }
    static BodyId our_id(const BodyID& id) { return BodyId{id.GetIndex()}; }

    const PhysicsMaterial* material(u16 id)
    {
        auto it = m_materials.find(id);
        if (it == m_materials.end())
            it = m_materials.emplace(id, new XrMaterial(id)).first;
        return it->second.GetPtr();
    }

    JoltInit m_init; // первым: разрушается последним
    // net770 (E5): шаг держит мир; добавить/убрать тело другим потоком посреди шага - FATAL с обоими потоками
    Threading::ExclusiveGuard m_excl;
    BPLayerInterface m_bp_layers;
    ObjectVsBPFilter m_object_vs_bp;
    ObjectPairFilter m_pair_filter;
    ContactListenerImpl m_listener;
    PhysicsSystem m_system;
    std::unique_ptr<TempAllocatorImpl> m_temp;
    std::unique_ptr<JobSystemSingleThreaded> m_jobs;
    static constexpr u32 mid_concurrency = 4; // net405
    std::unique_ptr<RunnerJobSystem> m_jobs_mid; // net405: средняя ступень
    std::unique_ptr<RunnerJobSystem> m_jobs_mt; // net402: задачи шага на пул; после шага в пуле - только выполненные
    std::vector<BodyID> m_bodies; // по индексу тела Jolt (он же BodyId)
    struct WindWake // net373: разбудить ветром за шаг; net376: и точка приложения
    {
        BodyID id;
        Vec3 force;
        RVec3 point;
    };
    std::vector<WindWake> m_wind_wake;
    std::vector<BodyID> m_ocean_wake; // net957
    std::map<u16, RefConst<PhysicsMaterial>> m_materials;
    ContactHook m_hook{};
    void* m_hook_user{};
    Ref<ShellGroupFilter> m_group_filter{new ShellGroupFilter}; // net263
    struct Joint
    {
        Ref<Constraint> constraint;
        JointType type{};
    };
    std::vector<Joint> m_joints; // net263: по JointId
    std::atomic<u32> m_contact_events{0}; // net402: колбэк зовут потоки решателя
    u32 m_last_threads{1};
    u32 m_jobs_min_active{}; // net402
    bool m_jobs_alternate{}, m_ab_flip{}, m_pool_eligible{}; // net403
    float m_step_ms{};
    float m_last_dt{}; // net276
};

// net248 (P4.1): персонаж CharacterVirtual. Шаг - как CharacterVirtual::ExtendedUpdate,
// только с отчётом, сработали ли ступенька и прижатие (для сглаживания камеры и замера).
class JoltCharacter final : public ICharacter, public CharacterContactListener
{
public:
    JoltCharacter(JoltWorld& world, const CharacterDesc& d)
        : m_world(world), m_radius(d.radius), m_half_height(d.half_height), m_cylinder(d.cylinder)
    {
        m_ignore = m_world.jolt_id(d.ignore);
        Ref<CharacterVirtualSettings> s = new CharacterVirtualSettings;
        s->mShape = make_shape(d.radius, d.half_height, d.cylinder);
        s->mMaxSlopeAngle = ACos(Clamp(d.max_slope_cos, 0.f, 1.f));
        m_slope_angle = s->mMaxSlopeAngle;
        s->mMass = d.mass;
        s->mMaxStrength = d.max_strength;
        s->mCharacterPadding = d.padding;
        s->mPenetrationRecoverySpeed = d.recovery; // net656
        s->mPredictiveContactDistance = 0.1f;
        // стыки треугольников сетки не должны давать ложных упоров («запинается о ровное»)
        s->mEnhancedInternalEdgeRemoval = true;
        s->mBackFaceMode = EBackFaceMode::CollideWithBackFaces;
        // опора - только низ формы (полусфера капсулы, дно цилиндра): касание боком - стена
        s->mSupportingVolume = Plane(Vec3::sAxisY(), d.cylinder ? -0.1f : -d.radius);
        m_cv = new CharacterVirtual(s, RVec3(d.position.x, d.position.y, d.position.z), Quat::sIdentity(), 0,
            &m_world.m_system);
        m_cv->SetListener(this);
    }

    ~JoltCharacter() override
    {
        if (m_cv)
            m_cv->SetListener(nullptr);
    }

    void set_position(const Fvector& feet) override { m_cv->SetPosition(RVec3(feet.x, feet.y, feet.z)); }
    Fvector position() const override { return to_xr(Vec3(m_cv->GetPosition())); }

    bool set_capsule(float radius, float half_height, bool force) override
    {
        if (fsimilar(radius, m_radius) && fsimilar(half_height, m_half_height))
            return true;
        const RefConst<Shape> shape = make_shape(radius, half_height, m_cylinder);
        const ObjectLayer layer = layers::make(true, false, 0);
        const DefaultBroadPhaseLayerFilter bp = m_world.m_system.GetDefaultBroadPhaseLayerFilter(layer);
        const DefaultObjectLayerFilter ol = m_world.m_system.GetDefaultLayerFilter(layer);
        const IgnoreSingleBodyFilter bf(m_ignore);
        const ShapeFilter sf;
        // net672: уменьшение (уже и ниже, низ на месте) - новая форма внутри прежней, новых проникновений нет: без
        // проверки. Было: проверка с допуском 3 см - стоя вплотную к ступени или на пандусе «fake» (капсула уже чуть в
        // нём) уменьшение отказывало: не приседал на лестнице, не пригибался у кромки (лог 07.10 14:39: box 1.25 blocked)
        const bool shrink = radius <= m_radius + 1.0e-4f && half_height + radius <= m_half_height + m_radius + 1.0e-4f;
        const float max_penetration = force || shrink ? FLT_MAX : 1.5f * m_cv->GetCharacterPadding();
        if (!m_cv->SetShape(shape, max_penetration, bp, ol, bf, sf, *m_world.m_temp))
            return false;
        m_radius = radius;
        m_half_height = half_height;
        return true;
    }

    void set_filter(CharacterFilter filter, void* ctx) override
    {
        m_filter = filter;
        m_filter_ctx = ctx;
    }

    void set_ignore(BodyId body) override { m_ignore = m_world.jolt_id(body); }

    void set_max_slope(float slope_cos) override // net283
    {
        const float angle = ACos(Clamp(slope_cos, 0.f, 1.f));
        if (std::abs(angle - m_slope_angle) < 1.0e-4f)
            return;
        m_slope_angle = angle;
        m_cv->SetMaxSlopeAngle(angle);
    }

    void set_ramp_filter(bool (*is_ramp)(u16, void*), void* ctx, float ramp_slope_cos) override
    {
        m_ramp_filter = is_ramp;
        m_ramp_ctx = ctx;
        m_ramp_angle = ACos(Clamp(ramp_slope_cos, 0.f, 1.f));
    }

    void update(const CharacterMove& mv, CharacterResult& out) override
    {
        TempAllocator& temp = *m_world.m_temp;
        const ObjectLayer layer = layers::make(true, false, 0);
        const DefaultBroadPhaseLayerFilter bp = m_world.m_system.GetDefaultBroadPhaseLayerFilter(layer);
        const DefaultObjectLayerFilter ol = m_world.m_system.GetDefaultLayerFilter(layer);
        const IgnoreSingleBodyFilter bf(m_ignore);
        const ShapeFilter sf;
        const Vec3 up = Vec3::sAxisY();
        const float dt = std::max(mv.dt, 1.0e-4f);

        m_cv->StartTrackingContactChanges();
        // net274: на пандусе (касание с прошлого шага) - предел наклона пандуса
        bool ramp = false;
        if (m_ramp_filter)
            for (const CharacterContact& c : m_cv->GetActiveContacts())
                if (c.mHadCollision && !c.mWasDiscarded && m_ramp_filter(xr_material(c.mMaterial), m_ramp_ctx))
                {
                    ramp = true;
                    break;
                }
        if (m_ramp_filter)
            m_cv->SetMaxSlopeAngle(ramp ? m_ramp_angle : m_slope_angle);
        const Vec3 desired = to_jolt(mv.velocity);
        m_cv->SetLinearVelocity(m_cv->CancelVelocityTowardsSteepSlopes(desired));
        const RVec3 old_position = m_cv->GetPosition();
        const bool was_on_ground = m_cv->GetGroundState() == CharacterBase::EGroundState::OnGround;
        m_cv->Update(dt, m_world.m_system.GetGravity(), bp, ol, bf, sf, temp);

        float stepped = 0.f;
        out.stair = 0; // net670
        out.stair_edge = 0.f;
        // прижатие к полу: был на земле и потерял её (спуск, край ступеньки, гребень подъёма,
        // стена приподняла на сантиметр). Прыжок сюда не попадает - вызывающий не просит
        // прижатия в шаг прыжка.
        // net673: прижатие - когда просит вызывающий (на земле или 0,2 с после схода не прыжком), не только при потере
        // земли на этом шаге: после крутой опоры (край ступени) прошлого шага прижатия не было
        (void)was_on_ground;
        if (m_cv->GetGroundState() != CharacterBase::EGroundState::OnGround && mv.stick_down > 0.f)
        {
            const RVec3 before = m_cv->GetPosition();
            if (m_cv->StickToFloor(Vec3(0.f, -mv.stick_down, 0.f), bp, ol, bf, sf, temp))
                stepped += float(Vec3(m_cv->GetPosition() - before).Dot(up));
        }
        // ступенька: сдвинулись меньше желаемого и упор - в крутое (как ExtendedUpdate)
        if (mv.step_up > 0.f)
        {
            Vec3 want = desired * dt;
            want -= want.Dot(up) * up;
            const float want_len = want.Length();
            if (want_len > 0.f)
            {
                Vec3 done = Vec3(m_cv->GetPosition() - old_position);
                done -= done.Dot(up) * up;
                const Vec3 fwd = want / want_len;
                done = std::max(0.f, done.Dot(fwd)) * fwd;
                const float done_len = done.Length();
                const bool blocked = done_len + 1.0e-4f < want_len;
                const bool can = blocked && m_cv->CanWalkStairs(desired);
                if (blocked && !can)
                    out.stair = 1; // net670: упор есть, а ступенька не пробуется (нет опоры или упор не крутой)
                if (can)
                {
                    const CharacterVirtual::ExtendedUpdateSettings es;
                    Vec3 dir = fwd;
                    float max_dot = es.mWalkStairsCosAngleForwardContact;
                    for (const CharacterContact& c : m_cv->GetActiveContacts())
                        if (c.mHadCollision && !c.mWasDiscarded && c.mSurfaceNormal.Dot(desired - c.mLinearVelocity) < 0.f &&
                            m_cv->IsSlopeTooSteep(c.mSurfaceNormal))
                        {
                            Vec3 test = c.mSurfaceNormal.Dot(up) * up - c.mSurfaceNormal;
                            const float len = test.Length();
                            if (len > 1.0e-6f)
                            {
                                test /= len;
                                const float dot = test.Dot(fwd);
                                if (dot > max_dot)
                                {
                                    dir = test;
                                    max_dot = dot;
                                }
                            }
                        }
                    const Vec3 step_forward = dir * std::max(es.mWalkStairsMinStepForward, want_len - done_len);
                    const Vec3 step_test = dir * es.mWalkStairsStepForwardTest;
                    const RVec3 before = m_cv->GetPosition();
                    // net274: порог в дверном проёме (7 см, Затон): подъём на полный шаг (0.45 м)
                    // упирается головой в перемычку - тогда ещё раз, на высоту упора + 4 см
                    float edge = 0.f;
                    for (const CharacterContact& c : m_cv->GetActiveContacts())
                        if (c.mHadCollision && !c.mWasDiscarded && m_cv->IsSlopeTooSteep(c.mSurfaceNormal) &&
                            c.mSurfaceNormal.Dot(desired - c.mLinearVelocity) < 0.f)
                            edge = std::max(edge, float(Vec3(c.mPosition - before).Dot(up)));
                    const float low_step = std::min(mv.step_up, edge + 0.04f);
                    out.stair = 2;
                    out.stair_edge = edge;
                    if (m_cv->WalkStairs(dt, Vec3(0.f, mv.step_up, 0.f), step_forward, step_test, es.mWalkStairsStepDownExtra,
                            bp, ol, bf, sf, temp))
                    {
                        out.stair = 3;
                        stepped += float(Vec3(m_cv->GetPosition() - before).Dot(up));
                    }
                    else if (edge > 0.f && low_step < mv.step_up - 0.05f &&
                        m_cv->WalkStairs(dt, Vec3(0.f, low_step, 0.f), step_forward, step_test,
                            es.mWalkStairsStepDownExtra, bp, ol, bf, sf, temp))
                    {
                        out.stair = 4;
                        stepped += float(Vec3(m_cv->GetPosition() - before).Dot(up));
                    }
                }
            }
        }
        m_cv->FinishTrackingContactChanges();

        // net397: тела, сквозь которые прошли (трупы), - пинок ногами по ходу
        {
            Vec3 h = desired;
            h.SetY(0.f);
            const float speed = h.Length();
            if (speed > 0.5f)
            {
                BodyInterface& bi = m_world.m_system.GetBodyInterface();
                const Vec3 impulse = h / speed * (walk_through_push * std::min(speed, 6.f) * dt);
                for (u32 i = 0; i < m_walk_through_count; ++i)
                    if (bi.GetMotionType(m_walk_through[i]) == EMotionType::Dynamic)
                        bi.AddImpulse(m_walk_through[i], impulse);
            }
            m_walk_through_count = 0;
        }

        out.position = position();
        switch (m_cv->GetGroundState())
        {
        case CharacterBase::EGroundState::OnGround: out.ground = GroundState::on_ground; break;
        case CharacterBase::EGroundState::OnSteepGround: out.ground = GroundState::on_steep_ground; break;
        case CharacterBase::EGroundState::NotSupported: out.ground = GroundState::not_supported; break;
        default: out.ground = GroundState::in_air; break;
        }
        out.ground_normal = to_xr(m_cv->GetGroundNormal());
        out.ground_position = to_xr(Vec3(m_cv->GetGroundPosition()));
        out.ground_velocity = to_xr(m_cv->GetGroundVelocity());
        out.ground_material = xr_material(m_cv->GetGroundMaterial());
        out.ground_user = m_cv->GetGroundUserData();
        out.ground_body = m_cv->GetGroundBodyID().IsInvalid() ? BodyId{} : JoltWorld::our_id(m_cv->GetGroundBodyID());
        out.ground_triangle = triangle(m_cv->GetGroundBodyID(), m_cv->GetGroundSubShapeID());
        out.stepped = stepped;
        out.on_ramp = ramp || (m_ramp_filter && m_ramp_filter(out.ground_material, m_ramp_ctx));
        out.hit_count = 0;
        out.contacts = out.contacts_hit = out.contacts_discarded = 0; // net673
        out.all_count = 0; // net679
        for (const CharacterContact& c : m_cv->GetActiveContacts())
        {
            ++out.contacts;
            if (out.all_count < CharacterResult::max_hits)
            {
                CharacterResult::Contact& a = out.all[out.all_count++];
                a.position = to_xr(Vec3(c.mPosition));
                a.normal = to_xr(c.mContactNormal);
                a.distance = c.mDistance;
                a.material = xr_material(c.mMaterial);
                a.hit = c.mHadCollision;
                a.discarded = c.mWasDiscarded;
                a.back = c.mSurfaceNormal.Dot(c.mContactNormal) < 0.f;
                a.is_static = c.mMotionTypeB == EMotionType::Static;
            }
            out.contacts_hit += c.mHadCollision ? 1u : 0u;
            out.contacts_discarded += c.mWasDiscarded ? 1u : 0u;
            if (!c.mHadCollision || c.mWasDiscarded || c.mIsSensorB || c.mBodyB.IsInvalid())
                continue;
            if (out.hit_count >= CharacterResult::max_hits)
                break;
            CharacterHit& h = out.hits[out.hit_count++];
            h.position = to_xr(Vec3(c.mPosition));
            h.normal = to_xr(c.mContactNormal);
            h.body_velocity = to_xr(c.mLinearVelocity);
            h.body = JoltWorld::our_id(c.mBodyB);
            h.material = xr_material(c.mMaterial);
            h.triangle = triangle(c.mBodyB, c.mSubShapeIDB);
            h.user = c.mUserData;
            h.is_static = c.mMotionTypeB == EMotionType::Static;
        }
    }

    // --- CharacterContactListener ---
    bool OnContactValidate(const CharacterVirtual* character, const CharacterContact& c) override
    {
        if (c.mBodyB == m_ignore)
            return false;
        if (!m_filter)
            return true;
        CharacterContactInfo info; // net397: и высота касания
        info.material = xr_material(c.mMaterial);
        info.user = c.mUserData;
        info.height = float(c.mPosition.GetY() - character->GetPosition().GetY());
        info.position = to_xr(Vec3(c.mPosition)); // net664
        if (c.mMotionTypeB == EMotionType::Static && !c.mBodyB.IsInvalid()) // net662
        {
            BodyLockRead lock(m_world.m_system.GetBodyLockInterfaceNoLock(), c.mBodyB);
            if (lock.Succeeded())
                info.face = lock.GetBody().GetWorldSpaceSurfaceNormal(c.mSubShapeIDB, c.mPosition).Dot(c.mContactNormal);
        }
        const bool use = m_filter(info, m_filter_ctx);
        if (!use && info.walk_through && !c.mBodyB.IsInvalid() && m_walk_through_count < max_walk_through &&
            std::find(m_walk_through, m_walk_through + m_walk_through_count, c.mBodyB) == m_walk_through + m_walk_through_count)
            m_walk_through[m_walk_through_count++] = c.mBodyB;
        return use;
    }

private:
    static u16 xr_material(const PhysicsMaterial* m)
    {
        return m && m != PhysicsMaterial::sDefault.GetPtr() ? static_cast<const XrMaterial*>(m)->id : u16(0);
    }

    u32 triangle(const BodyID& id, const SubShapeID& sub) const
    {
        if (id.IsInvalid())
            return u32(-1);
        // без блокировки: мир однопоточный, запросы персонажа идут вне шага
        BodyLockRead lock(m_world.m_system.GetBodyLockInterfaceNoLock(), id);
        return lock.Succeeded() ? triangle_of(lock.GetBody(), sub) : u32(-1);
    }

    static RefConst<Shape> make_shape(float radius, float half_height, bool cylinder)
    {
        const float r = std::max(radius, 0.01f), hh = std::max(half_height, 0.01f);
        Ref<ShapeSettings> inner;
        if (cylinder) // та же высота: 2r + 2hh
            inner = new CylinderShapeSettings(hh + r, r, std::min(0.05f, 0.5f * r));
        else
            inner = new CapsuleShapeSettings(hh, r);
        RotatedTranslatedShapeSettings settings(Vec3(0.f, hh + r, 0.f), Quat::sIdentity(), inner);
        return settings.Create().Get();
    }

    JoltWorld& m_world;
    Ref<CharacterVirtual> m_cv;
    float m_radius, m_half_height;
    bool m_cylinder;
    BodyID m_ignore;
    CharacterFilter m_filter{};
    void* m_filter_ctx{};
    bool (*m_ramp_filter)(u16, void*){};
    void* m_ramp_ctx{};
    float m_ramp_angle{}, m_slope_angle{};
    // net397: тела «пройти насквозь», задетые за шаг (пинок - в конце update)
    static constexpr u32 max_walk_through = 8;
    BodyID m_walk_through[max_walk_through];
    u32 m_walk_through_count{};
};

std::unique_ptr<ICharacter> JoltWorld::create_character(const CharacterDesc& desc)
{
    return std::make_unique<JoltCharacter>(*this, desc);
}

// net301 (§2.9): машина - VehicleConstraint с WheeledVehicleController на теле кузова. Ограничение
// и слушатель шага живут, пока жив объект; сопротивление воздуха - силой перед шагом машины.
class JoltVehicle final : public IVehicle
{
public:
    JoltVehicle(JoltWorld& world, BodyID chassis, const VehicleDesc& d) : m_world(world), m_chassis(chassis)
    {
        VehicleConstraintSettings vs;
        const Vec3 up = to_jolt(d.up).NormalizedOr(Vec3::sAxisY());
        const Vec3 fwd = to_jolt(d.forward).NormalizedOr(Vec3::sAxisZ());
        m_forward = fwd;
        vs.mUp = up;
        vs.mForward = fwd;
        vs.mMaxPitchRollAngle = d.max_pitch_roll;
        for (const VehicleWheelDesc& w : d.wheels)
        {
            auto* ws = new WheelSettingsWV;
            ws->mPosition = to_jolt(w.position);
            ws->mSuspensionDirection = -up;
            ws->mSteeringAxis = up;
            ws->mWheelUp = up;
            ws->mWheelForward = fwd;
            ws->mSuspensionMinLength = w.suspension_min;
            ws->mSuspensionMaxLength = std::max(w.suspension_max, w.suspension_min + 0.01f);
            ws->mSuspensionSpring.mFrequency = w.frequency;
            ws->mSuspensionSpring.mDamping = w.damping;
            ws->mRadius = w.radius;
            ws->mWidth = w.width;
            ws->mMaxSteerAngle = w.max_steer;
            ws->mMaxBrakeTorque = w.max_brake;
            ws->mMaxHandBrakeTorque = w.max_hand_brake;
            vs.mWheels.push_back(ws);
        }
        for (const auto& [l, r] : d.anti_roll)
        {
            VehicleAntiRollBar bar;
            bar.mLeftWheel = l;
            bar.mRightWheel = r;
            bar.mStiffness = d.anti_roll_stiffness;
            vs.mAntiRollBars.push_back(bar);
        }
        auto* cs = new WheeledVehicleControllerSettings;
        cs->mEngine.mMaxTorque = d.max_torque;
        cs->mEngine.mMinRPM = d.min_rpm;
        cs->mEngine.mMaxRPM = d.max_rpm;
        cs->mEngine.mInertia = d.engine_inertia;
        if (!d.torque_curve.empty())
        {
            cs->mEngine.mNormalizedTorque.Clear();
            for (const auto& [x, y] : d.torque_curve)
                cs->mEngine.mNormalizedTorque.AddPoint(x, y);
        }
        cs->mTransmission.mMode = ETransmissionMode::Auto;
        cs->mTransmission.mGearRatios.clear();
        for (float g : d.gears)
            cs->mTransmission.mGearRatios.push_back(g);
        cs->mTransmission.mReverseGearRatios.clear();
        for (float g : d.reverse)
            cs->mTransmission.mReverseGearRatios.push_back(-std::abs(g));
        cs->mTransmission.mShiftUpRPM = d.shift_up_rpm;
        cs->mTransmission.mShiftDownRPM = d.shift_down_rpm;
        cs->mTransmission.mClutchStrength = d.clutch_strength;
        for (const VehicleDifferentialDesc& dd : d.differentials)
        {
            VehicleDifferentialSettings ds;
            ds.mLeftWheel = dd.left;
            ds.mRightWheel = dd.right;
            ds.mDifferentialRatio = dd.ratio;
            ds.mEngineTorqueRatio = dd.engine_torque_ratio;
            ds.mLimitedSlipRatio = dd.limited_slip;
            cs->mDifferentials.push_back(ds);
        }
        cs->mDifferentialLimitedSlipRatio = d.center_limited_slip;
        vs.mController = cs;

        BodyLockWrite lock(world.m_system.GetBodyLockInterface(), chassis);
        if (!lock.Succeeded())
            return;
        Body& body = lock.GetBody();
        m_constraint = new VehicleConstraint(body, vs);
        m_tester = new VehicleCollisionTesterCastCylinder(layers::make(true, false, 0));
        m_constraint->SetVehicleCollisionTester(m_tester);
        // сцепление: μ земли по материалу, продольное - кулоново (см. VehicleDesc::tire_grip)
        m_ground_mu.assign(d.wheels.size(), 1.f);
        m_constraint->SetCombineFriction([this, fn = d.ground_friction, ctx = d.ground_friction_ctx](uint wheel,
                                             float& io_long, float& io_lat, const Body& ground, const SubShapeID& sub) {
            const float mu = fn ? fn(material_of(ground, sub), ctx) : ground.GetFriction();
            if (wheel < m_ground_mu.size())
                m_ground_mu[wheel] = mu;
            io_long *= mu;
            io_lat *= mu;
        });
        static_cast<WheeledVehicleController*>(m_constraint->GetController())
            ->SetTireMaxImpulseCallback([this, grip = d.tire_grip](uint wheel, float& out_long, float& out_lat,
                                            float suspension, float, float lateral, float, float, float) {
                const float mu = wheel < m_ground_mu.size() ? m_ground_mu[wheel] : 1.f;
                out_long = grip * mu * suspension;
                out_lat = lateral * suspension;
            });
        const float drag = 0.5f * 1.2f * std::max(d.drag_area, 0.f);
        if (drag > 0.f)
            m_constraint->SetPreStepCallback([drag](VehicleConstraint& v, const PhysicsStepListenerContext&) {
                Body* b = v.GetVehicleBody();
                const Vec3 vel = b->GetLinearVelocity();
                b->AddForce(-drag * vel.Length() * vel);
            });
        lock.ReleaseLock();
        world.m_system.AddConstraint(m_constraint);
        world.m_system.AddStepListener(m_constraint);
    }

    ~JoltVehicle() override
    {
        if (!m_constraint)
            return;
        m_world.m_system.RemoveStepListener(m_constraint);
        m_world.m_system.RemoveConstraint(m_constraint);
    }

    void set_input(float forward, float right, float brake, float hand_brake) override
    {
        if (!m_constraint)
            return;
        auto* c = static_cast<WheeledVehicleController*>(m_constraint->GetController());
        // net302: у Jolt руль +1 уводит к -X (его оси правые, «право» - к -X), у X-Ray право - +X
        c->SetDriverInput(std::clamp(forward, -1.f, 1.f), -std::clamp(right, -1.f, 1.f),
            std::clamp(brake, 0.f, 1.f), std::clamp(hand_brake, 0.f, 1.f));
        // ручник не будит: стоящая на ручнике машина засыпает
        if (forward != 0.f || right != 0.f || brake != 0.f)
            m_world.m_system.GetBodyInterface().ActivateBody(m_chassis);
    }

    float forward_speed() const override
    {
        BodyLockRead lock(m_world.m_system.GetBodyLockInterface(), m_chassis);
        if (!lock.Succeeded())
            return 0.f;
        const Body& b = lock.GetBody();
        return (b.GetRotation().Conjugated() * b.GetLinearVelocity()).Dot(m_forward);
    }

    float engine_rpm() const override
    {
        return m_constraint ?
            static_cast<const WheeledVehicleController*>(m_constraint->GetController())->GetEngine().GetCurrentRPM() :
            0.f;
    }

    int gear() const override
    {
        return m_constraint ? static_cast<const WheeledVehicleController*>(m_constraint->GetController())
                                  ->GetTransmission()
                                  .GetCurrentGear() :
                              0;
    }

    u32 wheel_count() const override { return m_constraint ? u32(m_constraint->GetWheels().size()) : 0; }
    bool wheel_contact(u32 i) const override { return i < wheel_count() && m_constraint->GetWheel(i)->HasContact(); }
    float wheel_suspension(u32 i) const override
    {
        return i < wheel_count() ? m_constraint->GetWheel(i)->GetSuspensionLength() : 0.f;
    }

    void wheel_state(u32 i, float& steer, float& angle, float& spin) const override
    {
        steer = angle = spin = 0.f;
        if (i >= wheel_count())
            return;
        const Wheel* w = m_constraint->GetWheel(i);
        steer = w->GetSteerAngle();
        angle = w->GetRotationAngle();
        spin = w->GetAngularVelocity();
    }

    void wheel_transform(u32 i, Fmatrix& out) const override
    {
        out.identity();
        if (i >= wheel_count())
            return;
        const RMat44 m = m_constraint->GetWheelWorldTransform(i, Vec3::sAxisX(), Vec3::sAxisY());
        const Vec3 x = m.GetAxisX(), y = m.GetAxisY(), z = m.GetAxisZ();
        const RVec3 p = m.GetTranslation();
        out.i.set(x.GetX(), x.GetY(), x.GetZ());
        out.j.set(y.GetX(), y.GetY(), y.GetZ());
        out.k.set(z.GetX(), z.GetY(), z.GetZ());
        out.c.set(float(p.GetX()), float(p.GetY()), float(p.GetZ()));
    }

private:
    JoltWorld& m_world;
    BodyID m_chassis;
    Vec3 m_forward{Vec3::sAxisZ()};
    Ref<VehicleConstraint> m_constraint;
    Ref<VehicleCollisionTester> m_tester;
    std::vector<float> m_ground_mu; // μ земли под колесом на этом шаге
};

std::unique_ptr<IVehicle> JoltWorld::create_vehicle(BodyId chassis, const VehicleDesc& desc)
{
    const BodyID id = jolt_id(chassis);
    if (id.IsInvalid())
        return nullptr;
    return std::make_unique<JoltVehicle>(*this, id, desc);
}

void ContactListenerImpl::OnContactAdded(const Body& b1, const Body& b2, const ContactManifold& m, ContactSettings& s)
{
    world->on_contact(b1, b2, m, s, true);
}

void ContactListenerImpl::OnContactPersisted(const Body& b1, const Body& b2, const ContactManifold& m, ContactSettings& s)
{
    world->on_contact(b1, b2, m, s, false);
}
} // namespace

std::unique_ptr<IWorld> create_jolt_world(const WorldDesc& desc) { return std::make_unique<JoltWorld>(desc); }

ResolveBoxResult resolve_box(
    const IWorld& world, Fmatrix& xform, const Fvector& half, float max_shift, BoxContactFilter ignore, void* ctx)
{
    constexpr float resolve_depth = 0.01f;
    constexpr u32 max_hits = 64, max_iterations = 32;
    ResolveBoxResult r;
    const Fvector start = xform.c;
    Fvector best = start;
    float best_depth = flt_max;
    // шаг за итерацию - не больше размера бокса: из толстой стены не выпрыгиваем на другую сторону
    const float max_step = std::max(std::max(half.x, std::max(half.y, half.z)), 0.1f);
    IWorld::BodyContact c[max_hits];
    u32 stall = 0; // итерации без улучшения: зажат - дальше не ищем
    for (r.iterations = 1; r.iterations <= max_iterations; ++r.iterations)
    {
        u32 n = world.collide_box_hits(xform, half, true, true, c, max_hits);
        float deepest = 0.f;
        u32 kept = 0;
        for (u32 i = 0; i < n; ++i)
        {
            if (c[i].depth <= 0.f || (ignore && ignore(c[i], ctx)))
                continue;
            deepest = std::max(deepest, c[i].depth);
            c[kept++] = c[i];
        }
        if (deepest < best_depth - 0.001f)
        {
            best_depth = deepest;
            best = xform.c;
            stall = 0;
        }
        else if (++stall >= 6)
            break;
        if (deepest < resolve_depth)
        {
            r.resolved = true;
            break;
        }
        if (r.iterations == max_iterations)
            break;
        // сдвиг d: для каждого касания dot(n, d) >= depth; проекции по очереди
        Fvector d{0.f, 0.f, 0.f};
        for (int pass = 0; pass < 8; ++pass)
            for (u32 i = 0; i < kept; ++i)
            {
                const float need = c[i].depth - c[i].normal.dotproduct(d);
                if (need > 0.f)
                    d.mad(c[i].normal, need);
            }
        const float len = d.magnitude();
        if (len < EPS_L)
            break; // касания противоположны - зажат
        if (len > max_step)
            d.mul(max_step / len);
        xform.c.add(d);
        if (xform.c.distance_to(start) > max_shift)
            break;
    }
    if (!r.resolved)
        xform.c = best;
    r.depth = best_depth;
    r.shift.sub(xform.c, start);
    return r;
}
} // namespace ph
