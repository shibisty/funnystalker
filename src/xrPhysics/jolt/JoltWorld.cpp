// net242 (P2.1): мир физики на Jolt. См. JoltWorld.h.
#include "Common/Common.hpp"
#include "xrCore/xrCore.h"
#include "JoltWorld.h"

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/StreamIn.h>
#include <Jolt/Core/StreamOut.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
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

#include <chrono>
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
        return add(body, desc.active ? EActivation::Activate : EActivation::DontActivate);
    }

    BodyId create_body(const BodyDesc& desc) override
    {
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
        if (!id.valid() || id.value >= m_bodies.size() || m_bodies[id.value].IsInvalid())
            return;
        BodyInterface& bi = m_system.GetBodyInterface();
        bi.RemoveBody(m_bodies[id.value]);
        bi.DestroyBody(m_bodies[id.value]);
        m_bodies[id.value] = BodyID();
    }

    void step(float dt) override
    {
        m_contact_events = 0;
        const auto t0 = std::chrono::steady_clock::now();
        m_system.Update(dt, 1, m_temp.get(), m_jobs.get());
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

    void set_contact_hook(ContactHook hook, void* user) override
    {
        m_hook = hook;
        m_hook_user = user;
    }

    std::unique_ptr<ICharacter> create_character(const CharacterDesc& desc) override; // net248

    WorldStats stats() const override
    {
        WorldStats s;
        s.bodies = m_system.GetNumBodies();
        s.active_bodies = m_system.GetNumActiveBodies(EBodyType::RigidBody);
        s.contact_events = m_contact_events;
        s.step_ms = m_step_ms;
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

    // --- для слушателя контактов ---
    void on_contact(const Body& b1, const Body& b2, const ContactManifold& m, ContactSettings& s, bool added)
    {
        ++m_contact_events;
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
    BPLayerInterface m_bp_layers;
    ObjectVsBPFilter m_object_vs_bp;
    ObjectPairFilter m_pair_filter;
    ContactListenerImpl m_listener;
    PhysicsSystem m_system;
    std::unique_ptr<TempAllocatorImpl> m_temp;
    std::unique_ptr<JobSystemSingleThreaded> m_jobs;
    std::vector<BodyID> m_bodies; // по индексу тела Jolt (он же BodyId)
    std::map<u16, RefConst<PhysicsMaterial>> m_materials;
    ContactHook m_hook{};
    void* m_hook_user{};
    u32 m_contact_events{};
    float m_step_ms{};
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
        s->mMass = d.mass;
        s->mMaxStrength = d.max_strength;
        s->mCharacterPadding = d.padding;
        s->mPenetrationRecoverySpeed = 1.f;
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
        const float max_penetration = force ? FLT_MAX : 1.5f * m_cv->GetCharacterPadding();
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
        const Vec3 desired = to_jolt(mv.velocity);
        m_cv->SetLinearVelocity(m_cv->CancelVelocityTowardsSteepSlopes(desired));
        const RVec3 old_position = m_cv->GetPosition();
        const bool was_on_ground = m_cv->GetGroundState() == CharacterBase::EGroundState::OnGround;
        m_cv->Update(dt, m_world.m_system.GetGravity(), bp, ol, bf, sf, temp);

        float stepped = 0.f;
        // прижатие к полу: был на земле и потерял её (спуск, край ступеньки, гребень подъёма,
        // стена приподняла на сантиметр). Прыжок сюда не попадает - вызывающий не просит
        // прижатия в шаг прыжка.
        if (was_on_ground && m_cv->GetGroundState() != CharacterBase::EGroundState::OnGround && mv.stick_down > 0.f)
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
                if (done_len + 1.0e-4f < want_len && m_cv->CanWalkStairs(desired))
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
                    if (m_cv->WalkStairs(dt, Vec3(0.f, mv.step_up, 0.f), step_forward, step_test, es.mWalkStairsStepDownExtra,
                            bp, ol, bf, sf, temp))
                        stepped += float(Vec3(m_cv->GetPosition() - before).Dot(up));
                }
            }
        }
        m_cv->FinishTrackingContactChanges();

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
        out.hit_count = 0;
        for (const CharacterContact& c : m_cv->GetActiveContacts())
        {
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
    bool OnContactValidate(const CharacterVirtual*, const CharacterContact& c) override
    {
        if (c.mBodyB == m_ignore)
            return false;
        return !m_filter || m_filter(xr_material(c.mMaterial), c.mUserData, m_filter_ctx);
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
};

std::unique_ptr<ICharacter> JoltWorld::create_character(const CharacterDesc& desc)
{
    return std::make_unique<JoltCharacter>(*this, desc);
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
} // namespace ph
