#pragma once
// net245 (P2.3b, doc/physics_plan.md §2.6): оболочка предмета на Jolt - CPhysicsShell с
// одним элементом (все кости модели на жёстких суставах: 247 из 277 визуалов предметов
// ЗП). Поведение повторяет CPHShell/CPHElement для такого случая (спецификация - в
// doc/physics_plan.md §2.6): элемент - система корневой физической кости, центр масс -
// взвешенный центр масс костей, объект = элемент ∘ m_object_in_root; первая выборка
// костей после Activate ставит элемент на позу корневой кости (ActivatingPos).
//
// Чего у Jolt-оболочки нет (перепись "[ph] jolt shell: <вызов>" - один раз на вызов):
// суставы, разлом, аниматор, трассировка геометрий (у Jolt - LinearCast), CODEGeom.
// net246: колбэки контактов - как у ODE, через ph::GeomData элемента (одна на элемент:
// у Jolt одно тело, у ODE - своя на каждую геометрию), см. CPHJoltWorld.
#include "PhysicsShell.h"
#include "PHSynchronize.h"
#include "PhysicsGeomData.h"
#include "jolt/JoltWorld.h"

class CJoltShell;
class CBoneInstance;

class CJoltElement final : public CPhysicsElement, public CPHSynchronize
{
    friend class CJoltShell;

public:
    explicit CJoltElement(CJoltShell* shell);
    ~CJoltElement() override;

    // --- CPhysicsBase ---
    void Activate(const Fmatrix& m0, float dt01, const Fmatrix& m2, bool disable = false) override;
    void Activate(const Fmatrix& transform, const Fvector& lin_vel, const Fvector& ang_vel, bool disable = false) override;
    void Activate(bool disable = false, bool not_set_bone_callbacks = false) override;
    void Activate(const Fmatrix& form, bool disable = false) override;
    void InterpolateGlobalTransform(Fmatrix* m) override;
    void InterpolateGlobalPosition(Fvector* v) override;
    void net_Import(NET_Packet& P) override;
    void net_Export(NET_Packet& P) override;
    void GetGlobalPositionDynamic(Fvector* v) override;
    bool isBreakable() override { return false; }
    bool isEnabled() const override;
    bool isActive() const override { return m_body.valid(); }
    bool isFullActive() const override { return isActive() && !m_activating; }
    void Deactivate() override;
    void Enable() override;
    void setMass(float M) override;
    void setDensity(float M) override;
    float getMass() override { return m_mass; }
    float getDensity() override;
    float getVolume() override;
    void get_Extensions(const Fvector& axis, float center_prg, float& lo_ext, float& hi_ext) const override;
    void applyForce(const Fvector& dir, float val) override;
    void applyForce(float x, float y, float z) override;
    void applyImpulse(const Fvector& dir, float val) override;
    void setTorque(const Fvector& torque) override;
    void setForce(const Fvector& force) override;
    void applyGravityAccel(const Fvector& accel) override;
    void SetAirResistance(float linear = default_k_l, float angular = default_k_w) override;
    void GetAirResistance(float& linear, float& angular) override;
    void set_DynamicLimits(float l_limit = default_l_limit, float w_limit = default_w_limit) override;
    void set_DynamicScales(float l_scale = default_l_scale, float w_scale = default_w_scale) override;
    void set_ContactCallback(ContactCallbackFun* callback) override { m_data.callback = callback; }
    void set_ObjectContactCallback(ObjectContactCallbackFun* callback) override;
    void SetAnimated(bool v) override;
    void add_ObjectContactCallback(ObjectContactCallbackFun* callback) override;
    void remove_ObjectContactCallback(ObjectContactCallbackFun* callback) override;
    void set_CallbackData(void* cd) override { m_data.callback_data = cd; }
    void* get_CallbackData() override { return m_data.callback_data; }
    void set_PhysicsRefObject(IPhysicsShellHolder* ref_object) override { m_data.ph_ref_object = ref_object; }
    void set_LinearVel(const Fvector& velocity) override;
    void set_AngularVel(const Fvector& velocity) override;
    void TransformPosition(const Fmatrix& form, motion_history_state history_state) override;
    void set_ApplyByGravity(bool flag) override;
    bool get_ApplyByGravity() override { return m_gravity; }
    void SetMaterial(u16 m) override { m_material = m_data.material = m; }
    void SetMaterial(LPCSTR m) override;
    void set_DisableParams(const SAllDDOParams& params) override;
    void SetTransform(const Fmatrix& m0, motion_history_state history_state) override;
#ifdef DEBUG
    void dbg_draw_velocity(float scale, u32 color) override {}
    void dbg_draw_force(float scale, u32 color) override {}
    void dbg_draw_geometry(float scale, u32 color, Flags32 flags = Flags32().assign(0)) const override {}
#endif

    // --- CPhysicsElement ---
    CPhysicsShell* PhysicsShell() override;
    IPhysicsShellHolder* PhysicsRefObject() override { return m_data.ph_ref_object; }
    void add_Sphere(const Fsphere& V) override;
    void add_Box(const Fobb& V) override;
    void add_Cylinder(const Fcylinder& V) override;
    void add_Shape(const SBoneShape& shape) override;
    void add_Shape(const SBoneShape& shape, const Fmatrix& offset) override;
    CODEGeom* last_geom() override { return nullptr; }
    CODEGeom* geometry(u16 i) override { return nullptr; }
    void add_geom(CODEGeom* g) override;
    void remove_geom(CODEGeom* g) override;
    const IPhysicsGeometry* geometry(u16 i) const override { return nullptr; }
#ifdef DEBUG
    CPhysicsElement* parent_element() override { return nullptr; }
#endif
    bool has_geoms() override { return !m_geoms.empty(); }
    void add_Mass(const SBoneShape& shape, const Fmatrix& offset, const Fvector& mass_center, float mass,
        CPHFracture* fracture = nullptr) override;
    void set_ParentElement(CPhysicsElement* p) override {}
    void set_BoxMass(const Fobb& box, float mass) override;
    void setMassMC(float M, const Fvector& mass_center) override;
    void applyImpulseVsMC(const Fvector& pos, const Fvector& dir, float val) override;
    void applyImpulseVsGF(const Fvector& pos, const Fvector& dir, float val) override;
    void applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val, const u16 id) override;
    void setDensityMC(float M, const Fvector& mass_center) override;
    void set_local_mass_center(const Fvector& mc) override { m_mass_center.set(mc); }
    void setQuaternion(const Fquaternion& quaternion) override;
    u16 setGeomFracturable(CPHFracture& fracture) override;
    CPHFracture& Fracture(u16 num) override;
    // Геометрии CODEGeom у Jolt нет: 0 - чтобы обходы по geometry(i) не разыменовали nullptr
    u16 numberOfGeoms() const override { return 0; }
    const Fvector& mass_Center() const override;
    const Fvector& local_mass_Center() override { return m_mass_center; }
    float getRadius() override;
    void GetGlobalTransformDynamic(Fmatrix* m) const override;
    void get_MaxAreaDir(Fvector& dir) override;
    ObjectContactCallbackFun* get_ObjectContactCallback() override;
    void Fix() override;
    void ReleaseFixed() override;
    bool isFixed() override { return m_fixed; }
    void GetPointVel(Fvector& res_vel, const Fvector& point) const override;
    void get_LinearVel(Fvector& velocity) const override;
    void get_AngularVel(Fvector& velocity) const override;

    // --- CPHSynchronize ---
    void get_State(SPHNetState& state) override;
    void set_State(const SPHNetState& state) override;
    void cv2obj_Xfrom(const Fquaternion& q, const Fvector& pos, Fmatrix& xform) override;
    void cv2bone_Xfrom(const Fquaternion& q, const Fvector& pos, Fmatrix& xform) override;

    // --- мир Jolt (CPHJoltWorld) ---
    ph::GeomData& GeomData() { return m_data; }
    void BeforeStep(float dt); // сопротивление воздуха
    void AfterStep(); // интерполяция, сон и пробуждение, выход за границы уровня

private:
    struct Geom
    {
        u16 type; // SBoneShape::EShapeType
        u16 bone{u16(-1)}; // кость, чья форма (для взрыва: точка в системе кости)
        Fobb box;
        Fsphere sphere;
        Fcylinder cylinder;
    };

    void CreateBody(const Fmatrix& frame, const Fvector& lin_vel, const Fvector& ang_vel, bool disable);
    void DestroyBody();
    void SetFrame(const Fmatrix& frame); // система элемента в мире -> тело Jolt
    void FillInterpolation(); // оба слота - текущая поза
    void GetBodyState(Fvector& com, Fquaternion& q) const; // центр масс и кватернион X-Ray
    void BonesCallBack(CBoneInstance* B);
    void ActivatingPos(const Fmatrix& bone);
    void ApplyCollision(); // флаги столкновений оболочки -> тело
    void GeomExtensions(const Geom& g, const Fmatrix& frame, const Fvector& axis, float center_prg, float& lo,
        float& hi) const;
    float GeomVolume(const Geom& g) const;
    ph::IWorld* World() const;

    CJoltShell* m_shell;
    xr_vector<Geom> m_geoms; // в системе элемента
    float m_mass{0.f};
    Fvector m_mass_center{0.f, 0.f, 0.f}; // в системе элемента
    mutable Fvector m_world_mass_center{0.f, 0.f, 0.f};
    u16 m_material{0};
    ph::BodyId m_body;
    bool m_activating{false};
    bool m_fixed{false};
    bool m_gravity{true};
    bool m_awake{false}; // как CPHObject в списке активных мира
    float m_k_l{default_k_l}, m_k_w{default_k_w};
    float m_l_limit{default_l_limit}, m_w_limit{default_w_limit};
    float m_l_scale{default_l_scale}, m_w_scale{default_w_scale};
    // интерполяция между шагами: центр масс и кватернион X-Ray, [0] - прошлый шаг
    Fvector m_interp_pos[2];
    Fquaternion m_interp_rot[2];
    bool m_updated{false};
    // net246: данные контакта для колбэков игры - как dxGeomUserData геометрий ODE
    // (объект, материал, колбэк статики, список колбэков объекта, данные колбэка)
    ph::GeomData m_data;
    ObjectContactCallbackFun* m_first_object_callback{nullptr};
};

class CJoltShell final : public CPhysicsShell
{
    friend class CJoltElement;

public:
    CJoltShell();
    ~CJoltShell() override;

    // Годится ли модель: все кости с физической формой, кроме корневой, - на жёстких
    // суставах и не ломаются (иначе нужны суставы или разлом - остаётся ODE)
    static bool Supports(IKinematics& K);
    static void BonesCallback(CBoneInstance* B);

    CJoltElement& Root() { return *m_element; }
    void OnWake(); // тело проснулось в мире Jolt (CPHObject::activate у ODE)
    void OnSleep(); // уснуло

    // --- CPhysicsBase ---
    void Activate(const Fmatrix& m0, float dt01, const Fmatrix& m2, bool disable = false) override;
    void Activate(const Fmatrix& transform, const Fvector& lin_vel, const Fvector& ang_vel, bool disable = false) override;
    void Activate(bool disable = false, bool not_set_bone_callbacks = false) override;
    void Activate(const Fmatrix& form, bool disable = false) override {}
    void InterpolateGlobalTransform(Fmatrix* m) override;
    void InterpolateGlobalPosition(Fvector* v) override;
    void net_Import(NET_Packet& P) override;
    void net_Export(NET_Packet& P) override;
    void GetGlobalPositionDynamic(Fvector* v) override { m_element->GetGlobalPositionDynamic(v); }
    bool isBreakable() override { return false; }
    bool isEnabled() const override { return m_element->isEnabled(); }
    bool isActive() const override { return m_active; }
    bool isFullActive() const override { return m_active && !m_activating; }
    void Deactivate() override;
    void Enable() override;
    void setMass(float M) override { m_element->setMass(M); }
    void setDensity(float M) override { m_element->setDensity(M); }
    float getMass() override { return m_element->getMass(); }
    float getDensity() override { return m_element->getDensity(); }
    float getVolume() override { return m_element->getVolume(); }
    void get_Extensions(const Fvector& axis, float center_prg, float& lo_ext, float& hi_ext) const override
    {
        m_element->get_Extensions(axis, center_prg, lo_ext, hi_ext);
    }
    void applyForce(const Fvector& dir, float val) override { m_element->applyForce(dir, val); }
    void applyForce(float x, float y, float z) override { m_element->applyForce(x, y, z); }
    void applyImpulse(const Fvector& dir, float val) override { m_element->applyImpulse(dir, val); }
    void setTorque(const Fvector& torque) override { m_element->setTorque(torque); }
    void setForce(const Fvector& force) override { m_element->setForce(force); }
    void applyGravityAccel(const Fvector& accel) override { m_element->applyGravityAccel(accel); }
    void SetAirResistance(float linear = default_k_l, float angular = default_k_w) override
    {
        m_element->SetAirResistance(linear, angular);
    }
    void GetAirResistance(float& linear, float& angular) override { m_element->GetAirResistance(linear, angular); }
    void set_DynamicLimits(float l_limit = default_l_limit, float w_limit = default_w_limit) override
    {
        m_element->set_DynamicLimits(l_limit, w_limit);
    }
    void set_DynamicScales(float l_scale = default_l_scale, float w_scale = default_w_scale) override
    {
        m_element->set_DynamicScales(l_scale, w_scale);
    }
    void set_ContactCallback(ContactCallbackFun* callback) override { m_element->set_ContactCallback(callback); }
    void set_ObjectContactCallback(ObjectContactCallbackFun* callback) override
    {
        m_element->set_ObjectContactCallback(callback);
    }
    void SetAnimated(bool v) override { m_element->SetAnimated(v); }
    void add_ObjectContactCallback(ObjectContactCallbackFun* callback) override
    {
        m_element->add_ObjectContactCallback(callback);
    }
    void remove_ObjectContactCallback(ObjectContactCallbackFun* callback) override
    {
        m_element->remove_ObjectContactCallback(callback);
    }
    void set_CallbackData(void* cd) override { m_element->set_CallbackData(cd); }
    void* get_CallbackData() override { return m_element->get_CallbackData(); }
    void set_PhysicsRefObject(IPhysicsShellHolder* ref_object) override { m_element->set_PhysicsRefObject(ref_object); }
    void set_LinearVel(const Fvector& velocity) override { m_element->set_LinearVel(velocity); }
    void set_AngularVel(const Fvector& velocity) override { m_element->set_AngularVel(velocity); }
    void TransformPosition(const Fmatrix& form, motion_history_state history_state) override
    {
        m_element->TransformPosition(form, history_state);
    }
    void set_ApplyByGravity(bool flag) override { m_element->set_ApplyByGravity(flag); }
    bool get_ApplyByGravity() override { return m_element->get_ApplyByGravity(); }
    void SetMaterial(u16 m) override { m_element->SetMaterial(m); }
    void SetMaterial(LPCSTR m) override { m_element->SetMaterial(m); }
    void set_DisableParams(const SAllDDOParams& params) override { m_element->set_DisableParams(params); }
    void SetTransform(const Fmatrix& m0, motion_history_state history_state) override;
#ifdef DEBUG
    void dbg_draw_velocity(float scale, u32 color) override {}
    void dbg_draw_force(float scale, u32 color) override {}
    void dbg_draw_geometry(float scale, u32 color, Flags32 flags = Flags32().assign(0)) const override {}
#endif

    // --- CPhysicsShell ---
    void GetGlobalTransformDynamic(Fmatrix* m) override;
    CPhysicsShellAnimator* PPhysicsShellAnimator() override { return nullptr; }
    void set_JointResistance(float force) override {}
    void add_Element(CPhysicsElement* E) override;
    void add_Joint(CPhysicsJoint* E) override;
    CPHIsland* PIsland() override { return nullptr; }
    const CGID& GetCLGroup() const override { return m_cl_group; }
    void RegisterToCLGroup(CGID g) override { m_cl_group = g; }
    bool IsGroupObject() override { return false; }
    void SetIgnoreStatic() override;
    void SetIgnoreDynamic() override;
    void SetRagDoll() override {}
    void SetIgnoreRagDoll() override {}
    const CLBits& collide_bits() const override { return m_collide_bits; }
    const _flags<CLClassBits>& collide_class_bits() const override { return m_collide_class_bits; }
    void CreateShellAnimator(CInifile const* ini, LPCSTR section) override;
    void SetIgnoreAnimated() override {}
    void AnimatorOnFrame() override {}
    void SetSmall() override {}
    void SetIgnoreSmall() override {}
    bool isFractured() override { return false; }
    CPHShellSplitterHolder* SplitterHolder() override { return nullptr; }
    void SplitterHolderActivate() override {}
    void SplitterHolderDeactivate() override {}
    void SplitProcess(PHSHELL_PAIR_VECTOR& out_shels) override {}
    void BlockBreaking() override {}
    void UnblockBreaking() override {}
    bool IsBreakingBlocked() override { return true; }
    void applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val) override;
    void applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val, const u16 id) override;
    void applyHit(const Fvector& pos, const Fvector& dir, float val, const u16 id, ALife::EHitType hit_type) override;
    BoneCallbackFun* GetBonesCallback() override { return &CJoltShell::BonesCallback; }
    BoneCallbackFun* GetStaticObjectBonesCallback() override { return &CJoltShell::BonesCallback; }
    void Update() override;
    void get_LinearVel(Fvector& velocity) const override { m_element->get_LinearVel(velocity); }
    void get_AngularVel(Fvector& velocity) const override { m_element->get_AngularVel(velocity); }
    void setMass1(float M) override { m_element->setMass(M); }
    void SmoothElementsInertia(float k) override {}
    void MassAddBox(float mass, const Fvector& full_size) override;
    ELEMENT_STORAGE& Elements() override { return m_elements_stub; }
    CPhysicsElement* get_Element(u16 bone_id) override;
    CPhysicsElement* get_Element(const shared_str& bone_name) override;
    CPhysicsElement* get_Element(LPCSTR bone_name) override;
    CPhysicsElement* get_ElementByStoreOrder(u16 num) override { return num == 0 ? m_element : nullptr; }
    const CPhysicsElement* get_ElementByStoreOrder(u16 num) const override { return num == 0 ? m_element : nullptr; }
    CPhysicsElement* get_PhysicsParrentElement(u16 bone_id) override { return m_element; }
    u16 get_ElementsNumber() const override { return 1; }
    CPHSynchronize* get_ElementSync(u16 element) override { return element == 0 ? m_element : nullptr; }
    CPhysicsJoint* get_Joint(u16 bone_id) override { return nullptr; }
    CPhysicsJoint* get_Joint(const shared_str& bone_name) override { return nullptr; }
    CPhysicsJoint* get_Joint(LPCSTR bone_name) override { return nullptr; }
    CPhysicsJoint* get_JointByStoreOrder(u16 num) override { return nullptr; }
    u16 get_JointsNumber() override { return 0; }
    CODEGeom* get_GeomByID(u16 bone_id) override { return nullptr; }
    void Freeze() override;
    void UnFreeze() override;
    void NetInterpolationModeON() override {}
    void NetInterpolationModeOFF() override {}
    void Disable() override;
    void DisableCollision() override;
    void EnableCollision() override;
    void SetRemoveCharacterCollLADisable() override { m_remove_character_collision_after_disable = true; }
    void DisableCharacterCollision() override;
    void PureStep(float step = fixed_step) override;
    void SetGlTransformDynamic(const Fmatrix& form) override;
    void CollideAll() override {}
    CPhysicsElement* NearestToPoint(const Fvector& point, NearestToPointCallback* cb = nullptr) override;
    void build_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map = nullptr) override;
    void preBuild_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map = nullptr) override;
    void Build(bool disable = false) override {}
    void ActivatingBonePoses(IKinematics& K) override;
    void AddTracedGeom(u16 element = 0, u16 geom = 0) override {}
    void SetAllGeomTraced() override {}
    void ClearTracedGeoms() override {}
    void DisableGeomTrace() override {}
    void EnableGeomTrace() override {}
    bool HasTracedGeoms() override { return false; }
    void RunSimulation(bool place_current_forms = true) override {}
    void UpdateRoot() override;
    void ZeroCallbacks() override;
    void ResetCallbacks(u16 id, Flags64& mask) override;
    void SetCallbacks() override;
    void EnabledCallbacks(BOOL val) override;
    void ToAnimBonesPositions(motion_history_state history_state) override;
    bool AnimToVelocityState(float dt, float l_limit, float a_limit) override;
    void SetBonesCallbacksOverwrite(bool v) override;
    Fmatrix& ObjectInRoot() override { return m_object_in_root; }
    void ObjectToRootForm(const Fmatrix& form) override;
    void SetPrefereExactIntegration() override {}

private:
    void AddBoneRecursive(u16 id, const Fmatrix& parent, BONE_P_MAP* map);
    void VisUpdateActivate(); // счётчик обработки объекта - как у CPHShell
    void VisUpdateDeactivate();
    void DisableObject(); // on_physics_disable + сон
    void ApplyCollision();

    CJoltElement* m_element;
    ELEMENT_STORAGE m_elements_stub; // размер 1, элемент - не CPHElement (только .size())
    xr_vector<u16> m_bones; // кости модели, отнесённые к элементу
    Fmatrix m_object_in_root;
    bool m_active{false};
    bool m_activating{false};
    int m_active_count{0};
    // столкновения (CPHCollideValidator у ODE)
    CGID m_cl_group{0};
    CLBits m_collide_bits{0};
    _flags<CLClassBits> m_collide_class_bits{};
    u32 m_collision{0}; // ph::CollisionFlags
    bool m_collision_disabled{false};
    bool m_remove_character_collision_after_disable{false};
};
#include "PHItemShell.h"
