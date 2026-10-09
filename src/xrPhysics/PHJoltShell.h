#pragma once
// net245 (P2.3b, doc/physics_plan.md §2.6): оболочка предмета на Jolt - CPhysicsShell с
// одним элементом (все кости модели на жёстких суставах: 247 из 277 визуалов предметов
// ЗП). Поведение повторяет CPHShell/CPHElement для такого случая (спецификация - в
// doc/physics_plan.md §2.6): элемент - система корневой физической кости, центр масс -
// взвешенный центр масс костей, объект = элемент ∘ m_object_in_root; первая выборка
// костей после Activate ставит элемент на позу корневой кости (ActivatingPos).
//
// Чего у Jolt-оболочки нет (перепись "[ph] jolt shell: <вызов>" - один раз на вызов):
// трассировка геометрий (у Jolt - LinearCast), CODEGeom, мягкость суставов.
//
// net276 (P3.4, doc/physics_plan.md §2.10): разлом. У ODE жёсткая ломкая кость - геометрии в
// элементе родителя и CPHFracture (порог по внутренней силе между частями тела), нежёсткая -
// сустав с CPHJointDestroyInfo (порог по dJointFeedback). У Jolt форму тела на ходу не
// поменять, поэтому жёсткая ломкая кость - свой элемент на суставе fixed: внутренняя сила
// между частями - это и есть сила, которую передаёт сустав (IWorld::joint_load). Пороги - как
// у ODE (ph_break_common_factor). Разлом: поддерево элемента сломанного сустава уходит в новую
// оболочку (CPHSkeleton::PHSplit -> SplitProcess -> копия объекта -> UnsplitSingle).
//
// net264 (P3.2, doc/physics_plan.md §2.10): оболочка из нескольких элементов с суставами
// (CJoltJoint) - как CPHShell: построение из костей - AddElementRecursive ODE (новый
// элемент - у видимой кости с формой не на жёстком суставе), суставы создаются при
// Build/RunSimulation в позе привязки (нули и пределы - как у ODE), первая выборка костей
// ставит каждый элемент на позу его корневой кости. Элементы одной оболочки друг с другом
// не сталкиваются (группа тел). Первыми на ней - трупы (ph_ragdoll_jolt).
// net246: колбэки контактов - как у ODE, через ph::GeomData элемента (одна на элемент:
// у Jolt одно тело, у ODE - своя на каждую геометрию), см. CPHJoltWorld.
#include "PhysicsShell.h"
#include "PHSynchronize.h"
#include "PhysicsGeomData.h"
#include "jolt/JoltWorld.h"

class CJoltShell;
class CJoltJoint;
class IBoneData;
class CBoneInstance;

class CJoltElement final : public CPhysicsElement, public CPHSynchronize
{
    friend class CJoltShell;
    friend class CJoltJoint;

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
    CPhysicsElement* parent_element() override { return m_parent; }
#endif
    bool has_geoms() override { return !m_geoms.empty(); }
    void add_Mass(const SBoneShape& shape, const Fmatrix& offset, const Fvector& mass_center, float mass,
        CPHFracture* fracture = nullptr) override;
    void set_ParentElement(CPhysicsElement* p) override { m_parent = static_cast<CJoltElement*>(p); }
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
    // net265: скорость, с которой тело за dt дойдёт до позы анимации (как CPHElement::AnimToVel)
    bool AnimToVel(float dt, float l_limit, float a_limit);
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
    // net277: провал под уровень - замер и возврат (у ODE тело за треугольником выталкивается)
    bool CrossesStatic(const Fvector& from, const Fvector& to, ph::RayHit& hit) const;
    void GuardStatic();
    void LogStaticGuard(pcstr what, const ph::RayHit& hit, float moved) const;
    void GeomExtensions(const Geom& g, const Fmatrix& frame, const Fvector& axis, float center_prg, float& lo,
        float& hi) const;
    float GeomVolume(const Geom& g) const;
    ph::IWorld* World() const;

    CJoltShell* m_shell;

public:
    CJoltShell* Shell() const { return m_shell; } // net275
    ph::BodyId JoltBody() const { return m_body; } // net282: захват

private:
    CJoltElement* m_parent{nullptr}; // net264: элемент родительской кости (nullptr у корня)
    xr_vector<Geom> m_geoms; // в системе элемента
    float m_mass{0.f};
    Fvector m_mass_center{0.f, 0.f, 0.f}; // в системе элемента
    mutable Fvector m_world_mass_center{0.f, 0.f, 0.f};
    u16 m_material{0};
    ph::BodyId m_body;
    bool m_activating{false};
    bool m_fixed{false};
    bool m_animated{false}; // net738 (P9.1): позу задаёт анимация - тело кинематическое (без тяжести и отклика)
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

// net264 (P3.2): сустав Jolt-оболочки - собирает то же, что CPHJoint (якорь, оси, пределы,
// трение), и создаёт сустав мира Jolt (ph::JointDesc) при Create: оси и якорь - по текущей
// позе элементов, пределы - как CPHJoint::CalcAxis (диапазон сдвигается, чтобы текущая поза
// была внутри). Мягкости суставов (erp/cfm ODE) у Jolt нет - пределы жёсткие.
class CJoltJoint final : public CPhysicsJoint
{
public:
    CJoltJoint(enumType type, CJoltElement* first, CJoltElement* second);
    ~CJoltJoint() override;

    u16 BoneID() override { return m_bone; }
    void SetBoneID(u16 bone_id) override { m_bone = bone_id; }
    CPhysicsElement* PFirst_element() override { return m_first; }
    CPhysicsElement* PSecond_element() override { return m_second; }
    u16 GetAxesNumber() override;
    void Activate() override { Create(); }
    void Create() override;
    void RunSimulation() override {}
    void Deactivate() override;
    void SetBackRef(CPhysicsJoint** j) override { m_back_ref = j; }
    void SetAnchor(const Fvector& position) override { SetAnchor(position.x, position.y, position.z); }
    void SetAxisSDfactors(float spring_factor, float damping_factor, int axis_num) override {}
    void SetJointSDfactors(float spring_factor, float damping_factor) override {}
    void SetJointFudgefactorActive(float factor) override {}
    void SetAnchorVsFirstElement(const Fvector& position) override
    {
        SetAnchorVsFirstElement(position.x, position.y, position.z);
    }
    void SetAnchorVsSecondElement(const Fvector& position) override
    {
        SetAnchorVsSecondElement(position.x, position.y, position.z);
    }
    void SetAxisDir(const Fvector& orientation, const int axis_num) override { SetAxis(orientation, vs_global, axis_num); }
    void SetAxisDirVsFirstElement(const Fvector& orientation, const int axis_num) override
    {
        SetAxis(orientation, vs_first, axis_num);
    }
    void SetAxisDirVsSecondElement(const Fvector& orientation, const int axis_num) override
    {
        SetAxis(orientation, vs_second, axis_num);
    }
    void SetAnchor(const float x, const float y, const float z) override { SetAnchorVs(Fvector{x, y, z}, vs_global); }
    void SetAnchorVsFirstElement(const float x, const float y, const float z) override
    {
        SetAnchorVs(Fvector{x, y, z}, vs_first);
    }
    void SetAnchorVsSecondElement(const float x, const float y, const float z) override
    {
        SetAnchorVs(Fvector{x, y, z}, vs_second);
    }
    void SetAxisDir(const float x, const float y, const float z, const int axis_num) override
    {
        SetAxis(Fvector{x, y, z}, vs_global, axis_num);
    }
    void SetAxisDirVsFirstElement(const float x, const float y, const float z, const int axis_num) override
    {
        SetAxis(Fvector{x, y, z}, vs_first, axis_num);
    }
    void SetAxisDirVsSecondElement(const float x, const float y, const float z, const int axis_num) override
    {
        SetAxis(Fvector{x, y, z}, vs_second, axis_num);
    }
    void SetLimits(const float low, const float high, const int axis_num) override;
    void SetLimitsVsFirstElement(const float low, const float high, const int axis_num) override
    {
        SetLimits(low, high, axis_num);
    }
    void SetLimitsVsSecondElement(const float low, const float high, const int axis_num) override
    {
        SetLimits(low, high, axis_num);
    }
    void SetHiLimitDynamic(int axis_num, float limit) override;
    void SetLoLimitDynamic(int axis_num, float limit) override;
    void SetBreakable(float force, float torque) override; // net276: как CPHJointDestroyInfo
    void SetRigidBreakable(float force, float torque); // net276: жёсткая ломкая кость (CPHFracture)
    CPHJointDestroyInfo* JointDestroyInfo() override { return nullptr; }
    bool isBreakable() override { return m_break != Break::none; }
    bool CheckBreak(); // net276: после шага - нагрузка выше порога -> сломан
    bool Broken() const { return m_broken; }
    CJoltElement* SecondJolt() const { return m_second; }
    bool IsRigidBreakable() const { return m_break == Break::rigid; }
    bool BreakByImpact(float scaled_force); // net276: удар (сила * ph_break_common_factor)
    // net294: активный рэгдолл - цель (нынешние углы), шаг мотора к цели, возврат моторов игры
    bool DriveCapture();
    void DriveStep(float force, float kp, float vmax);
    void DriveRelease();
    bool Driving() const { return m_drive; }
    void SetForceAndVelocity(const float force, const float velocity = 0.f, const int axis_num = -1) override;
    void GetMaxForceAndVelocity(float& force, float& velocity, int axis_num) override
    {
        const Axis& a = m_axes[clampr(axis_num, 0, 2)];
        force = a.force;
        velocity = a.velocity;
    }
    float GetAxisAngle(int axis_num) override;
    float GetAxisAngleRate(int axis_num) override { return 0.f; }
    void GetAxisSDfactors(float& spring_factor, float& damping_factor, int axis_num) override
    {
        spring_factor = damping_factor = 1.f;
    }
    void GetJointSDfactors(float& spring_factor, float& damping_factor) override
    {
        spring_factor = damping_factor = 1.f;
    }
    void GetLimits(float& lo_limit, float& hi_limit, int axis_num) override;
    void GetAxisDir(int num, Fvector& axis, eVs& vs) override;
    void GetAxisDirDynamic(int num, Fvector& axis) override;
    void GetAnchorDynamic(Fvector& anchor) override;
    bool IsWheelJoint() override { return eType == hinge2; }
    bool IsHingeJoint() override { return eType == hinge; }
    void SetForce(const float force, const int axis_num = -1) override { SetForceAndVelocity(force, 0.f, axis_num); }
    void SetVelocity(const float velocity = 0.f, const int axis_num = -1) override;

private:
    struct Axis
    {
        Fvector direction{1.f, 0.f, 0.f};
        eVs vs{vs_second};
        float lo{-PI}, hi{PI};
        bool limited{false};
        float force{-1.f}, velocity{0.f}; // net267: мотор (у ODE force < 0 - не задан)
    };
    void ApplyMotor(int axis); // net267: мотор оси - в сустав мира Jolt
    bool ReversedOde() const; // net274: первый элемент закреплён - знаки чтения как у ODE
    void AxesRange(int axis_num, int& from, int& to) const; // как CPHJoint::LimitAxisNum
    void SetAxis(const Fvector& dir, eVs vs, int axis_num);
    void SetAnchorVs(const Fvector& pos, eVs vs);
    Fvector WorldAxis(int num, const Fmatrix& first, const Fmatrix& second) const;

    CJoltElement* m_first;
    CJoltElement* m_second;
    // net276 (P3.4): разлом - порог как у сустава ODE (joint) или у CPHFracture (rigid: сустав fixed)
    enum class Break : u8
    {
        none,
        joint,
        rigid,
    };
    Break m_break{Break::none};
    float m_break_force{0.f}, m_break_torque{0.f};
    bool m_broken{false};
    float m_peak_ratio{0.f}; // замер: пик нагрузки / порог
    float m_drive_target[3]{}; // net294: углы позы (ODE)
    bool m_drive{false};
    Axis m_axes[3];
    Fvector m_anchor{0.f, 0.f, 0.f};
    eVs m_anchor_vs{vs_second};
    u16 m_bone{u16(-1)};
    ph::JointId m_id;
    CPhysicsJoint** m_back_ref{nullptr};
};

class CJoltShell final : public CPhysicsShell
{
    friend class CJoltElement;
    friend class CJoltJoint;

public:
    CJoltShell();
    ~CJoltShell() override;

    // Годится ли модель для предмета: все кости с физической формой, кроме корневой, - на
    // жёстких суставах и не ломаются (иначе нужны суставы или разлом - остаётся ODE)
    static bool Supports(IKinematics& K);
    // net264: для рэгдолла - суставы jtJoint/jtCloth/jtRigid/jtNone, без разлома
    static bool SupportsRagdoll(IKinematics& K);
    static bool SupportsObject(IKinematics& K); // net267: физобъект уровня
    static void BonesCallback(CBoneInstance* B);

    CJoltElement& Root() { return *m_element; }
    void OnWake(CJoltElement& e); // тело элемента проснулось в мире Jolt (CPHObject::activate у ODE)
    void OnSleep(CJoltElement& e); // уснуло
    void BeforeStep(float dt); // net264: элементы - шаг мира (CPHJoltWorld)
    void AfterStep();
    // net269: замер - почему не спят (прогон net267: активны 85 % тел, шаг 0.2 -> 9-14 мс)
    struct AwakeDiag
    {
        int awake, elements, fixed;
        u32 wakes, enables, states, motors;
        float max_v, max_w;
    };
    AwakeDiag DiagAwake(bool reset);
    u32 m_diag_wakes{0}, m_diag_enables{0}, m_diag_states{0}, m_diag_motors{0};
    u32 m_diag_guards{0}; // net277: возвраты из-под уровня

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
    bool isBreakable() override { return m_breakable && !m_breaking_blocked; } // net276
    bool isEnabled() const override { return m_element->isEnabled(); }
    bool isActive() const override { return m_active; }
    bool isFullActive() const override { return m_active && !m_activating; }
    void Deactivate() override;
    void Enable() override;
    void setMass(float M) override;
    void setDensity(float M) override;
    float getMass() override;
    float getDensity() override;
    float getVolume() override;
    void get_Extensions(const Fvector& axis, float center_prg, float& lo_ext, float& hi_ext) const override;
    void applyForce(const Fvector& dir, float val) override;
    void applyForce(float x, float y, float z) override;
    void applyImpulse(const Fvector& dir, float val) override { m_element->applyImpulse(dir, val); }
    void setTorque(const Fvector& torque) override;
    void setForce(const Fvector& force) override;
    void applyGravityAccel(const Fvector& accel) override;
    void set_bounce(float restitution) override // net732
    {
        for (CJoltElement* e : m_elements)
            e->GeomData().bounce = restitution;
    }
    void SetAirResistance(float linear = default_k_l, float angular = default_k_w) override;
    void GetAirResistance(float& linear, float& angular) override { m_element->GetAirResistance(linear, angular); }
    void set_DynamicLimits(float l_limit = default_l_limit, float w_limit = default_w_limit) override;
    void set_DynamicScales(float l_scale = default_l_scale, float w_scale = default_w_scale) override;
    void set_ContactCallback(ContactCallbackFun* callback) override;
    void set_ObjectContactCallback(ObjectContactCallbackFun* callback) override;
    void SetAnimated(bool v) override;
    void add_ObjectContactCallback(ObjectContactCallbackFun* callback) override;
    void remove_ObjectContactCallback(ObjectContactCallbackFun* callback) override;
    void set_CallbackData(void* cd) override;
    void* get_CallbackData() override { return m_element->get_CallbackData(); }
    void set_PhysicsRefObject(IPhysicsShellHolder* ref_object) override;
    void set_LinearVel(const Fvector& velocity) override;
    void set_AngularVel(const Fvector& velocity) override;
    void TransformPosition(const Fmatrix& form, motion_history_state history_state) override;
    void set_ApplyByGravity(bool flag) override;
    bool get_ApplyByGravity() override { return m_element->get_ApplyByGravity(); }
    void SetMaterial(u16 m) override;
    void SetMaterial(LPCSTR m) override;
    void set_DisableParams(const SAllDDOParams& params) override;
    void SetTransform(const Fmatrix& m0, motion_history_state history_state) override;
#ifdef DEBUG
    void dbg_draw_velocity(float scale, u32 color) override {}
    void dbg_draw_force(float scale, u32 color) override {}
    void dbg_draw_geometry(float scale, u32 color, Flags32 flags = Flags32().assign(0)) const override {}
#endif

    // --- CPhysicsShell ---
    void GetGlobalTransformDynamic(Fmatrix* m) override;
    // net270 (P3.5): у анимированной оболочки Jolt своё (JoltAnimator); CPhysicObject только
    // проверяет указатель на nullptr и зовёт AnimatorOnFrame - не разыменовывает
    CPhysicsShellAnimator* PPhysicsShellAnimator() override
    {
        return m_animator ? reinterpret_cast<CPhysicsShellAnimator*>(m_animator) : nullptr;
    }
    void set_JointResistance(float force) override;
    void add_Element(CPhysicsElement* E) override;
    void add_Joint(CPhysicsJoint* E) override;
    CPHIsland* PIsland() override { return nullptr; }
    const CGID& GetCLGroup() const override { return m_cl_group; }
    void RegisterToCLGroup(CGID g) override { m_cl_group = g; }
    bool IsGroupObject() override { return false; }
    void SetIgnoreStatic() override;
    void SetIgnoreDynamic() override;
    void SetRagDoll() override; // net289: элементы - рэгдолл (трение о статику ph_rd_friction)
    void SetIgnoreRagDoll() override {}
    const CLBits& collide_bits() const override { return m_collide_bits; }
    const _flags<CLClassBits>& collide_class_bits() const override { return m_collide_class_bits; }
    void CreateShellAnimator(CInifile const* ini, LPCSTR section) override;
    void SetIgnoreAnimated() override {}
    void AnimatorOnFrame() override;
    void SetSmall() override {}
    void SetIgnoreSmall() override {}
    // net276 (P3.4): разлом
    bool isFractured() override { return m_fractured; }
    CPHShellSplitterHolder* SplitterHolder() override { return nullptr; }
    void SplitterHolderActivate() override { m_split_inactive = false; }
    void SplitterHolderDeactivate() override { m_split_inactive = true; }
    void SplitProcess(PHSHELL_PAIR_VECTOR& out_shels) override;
    void BlockBreaking() override { m_breaking_blocked = true; }
    void UnblockBreaking() override { m_breaking_blocked = false; }
    bool IsBreakingBlocked() override { return m_breakable && m_breaking_blocked; }
    void applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val) override;
    void applyImpulseTrace(const Fvector& pos, const Fvector& dir, float val, const u16 id) override;
    void applyHit(const Fvector& pos, const Fvector& dir, float val, const u16 id, ALife::EHitType hit_type) override;
    BoneCallbackFun* GetBonesCallback() override { return &CJoltShell::BonesCallback; }
    BoneCallbackFun* GetStaticObjectBonesCallback() override { return &CJoltShell::BonesCallback; }
    void Update() override;
    void get_LinearVel(Fvector& velocity) const override { m_element->get_LinearVel(velocity); }
    void get_AngularVel(Fvector& velocity) const override { m_element->get_AngularVel(velocity); }
    void setMass1(float M) override;
    void SmoothElementsInertia(float k) override {}
    void MassAddBox(float mass, const Fvector& full_size) override;
    ELEMENT_STORAGE& Elements() override { return m_elements_stub; }
    CPhysicsElement* get_Element(u16 bone_id) override;
    CPhysicsElement* get_Element(const shared_str& bone_name) override;
    CPhysicsElement* get_Element(LPCSTR bone_name) override;
    CPhysicsElement* get_ElementByStoreOrder(u16 num) override { return num < m_elements.size() ? m_elements[num] : nullptr; }
    const CPhysicsElement* get_ElementByStoreOrder(u16 num) const override
    {
        return num < m_elements.size() ? m_elements[num] : nullptr;
    }
    CPhysicsElement* get_PhysicsParrentElement(u16 bone_id) override;
    u16 get_ElementsNumber() const override { return u16(m_elements.size()); }
    CPHSynchronize* get_ElementSync(u16 element) override
    {
        return element < m_elements.size() ? m_elements[element] : nullptr;
    }
    CPhysicsJoint* get_Joint(u16 bone_id) override;
    CPhysicsJoint* get_Joint(const shared_str& bone_name) override;
    CPhysicsJoint* get_Joint(LPCSTR bone_name) override;
    CPhysicsJoint* get_JointByStoreOrder(u16 num) override { return num < m_joints.size() ? m_joints[num] : nullptr; }
    u16 get_JointsNumber() override { return u16(m_joints.size()); }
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
    void CollideAll() override; // net285 (P3.6): глубина проникновения - колбэкам объекта
    void DrivePose(float hold, float fade) override; // net294: активный рэгдолл
    // net286: рэгдолл, вставший в позу, - из-под столешниц и склонов целиком (см. .cpp)
    void ResolveStaticPose();
    CPhysicsElement* NearestToPoint(const Fvector& point, NearestToPointCallback* cb = nullptr) override;
    void build_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map = nullptr) override;
    void preBuild_FromKinematics(IKinematics* K, BONE_P_MAP* p_geting_map = nullptr) override;
    void Build(bool disable = false) override;
    void ActivatingBonePoses(IKinematics& K) override;
    void AddTracedGeom(u16 element = 0, u16 geom = 0) override {}
    void SetAllGeomTraced() override {}
    void ClearTracedGeoms() override {}
    void DisableGeomTrace() override {}
    void EnableGeomTrace() override {}
    bool HasTracedGeoms() override { return false; }
    void RunSimulation(bool place_current_forms = true) override;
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
    void AddElementRecursive(CJoltElement* root_e, u16 id, const Fmatrix& global_parent, BONE_P_MAP* map);
    CJoltJoint* BuildJoint(const IBoneData& bone, CJoltElement* first, CJoltElement* second);
    void CreateBodies(bool disable); // тела всех элементов в позе привязки и суставы
    void VisUpdateActivate(); // счётчик обработки объекта - как у CPHShell
    void VisUpdateDeactivate();
    void DisableObject(); // on_physics_disable + сон
    void ApplyCollision();
    CJoltElement* ElementOfBone(u16 bone_id) const;
    void ClearElements();
    void LiftBodies(float dy); // net286: все тела оболочки и предметов в руке - вверх на dy
    // net276 (P3.4): разлом
    CJoltShell* SplitOff(CJoltJoint* j); // поддерево второго элемента j - в новую оболочку
    void UpdateBreakable();
    static void FrozenBoneCallback(CBoneInstance* B) {} // кость куска в модели источника до UnsplitSingle
public:
    // net276: удар по элементу (applyImpulseTrace) - в порог жёстких ломких костей после шага,
    // как у ODE (AddImpact: импульс / шаг в силу, доли масс частей); решатель Jolt итерационный
    // и размазывает резкий удар по суставам цепочки на несколько шагов
    void OnImpact(CJoltElement& e, const Fvector& impulse, const Fvector& point);
private:
    float SubtreeMass(const CJoltElement* top) const;
    void DriveUpdate(float dt); // net294: из BeforeStep
    struct PoseDrive
    {
        bool active{false};
        float time{0.f}, hold{0.f}, fade{0.f};
        u32 joints{0};
    } m_drive;
    void CheckImpacts(); // после шага: удары с прошлой проверки -> порог жёстких костей
    struct Impact
    {
        CJoltElement* element;
        Fvector impulse, point;
    };
    xr_vector<Impact> m_impacts; // удары до разлома: кусок получит их ещё раз (ApplyImpactsToElement ODE)
    size_t m_impacts_checked{0};
    bool m_breakable{false}; // есть ломкие суставы
    bool m_fractured{false}; // сломан сустав - ждёт SplitProcess
    bool m_breaking_blocked{false}; // BlockBreaking (скрипт)
    bool m_split_inactive{false}; // SplitterHolderDeactivate (машина с актёром)

    xr_vector<CJoltElement*> m_elements; // [0] - корень
    CJoltElement* m_element; // корень (m_elements[0])
    xr_vector<CJoltJoint*> m_joints;
    ELEMENT_STORAGE m_elements_stub; // размер = число элементов, элементы - не CPHElement (только .size())
    xr_vector<u16> m_bone_element; // кость -> номер элемента (u16(-1) - нет)
    Fmatrix m_object_in_root;
    bool m_active{false};
    bool m_activating{false};
    int m_active_count{0};
    int m_awake_elements{0}; // net264: сколько элементов не спят
    // net270 (P3.5): анимированная оболочка (секция animated_object: двери по сюжету, лифты) -
    // управляемые элементы кинематические и идут за анимацией костей (move_kinematic)
    struct JoltAnimator
    {
        Fmatrix start;
        xr_vector<CJoltElement*> elements;
    };
    JoltAnimator* m_animator{nullptr};
    u32 m_group{0}; // net264: группа тел оболочки (элементы друг с другом не сталкиваются)
public:
    // net302 (§2.9): кости колёс машины - не элементы (колёса ведёт VehicleConstraint);
    // задаётся до build_FromKinematics
    void SetSkipBones(const xr_vector<u16>& bones) { m_skip_bones = bones; }
    CJoltElement* RootElement() const { return m_element; }

private:
    xr_vector<u16> m_skip_bones;

public:
    // net275: предмет в руке трупа (оружие) - своя оболочка Jolt той же группы, суставом fixed
    // к элементу кисти; оболочка трупа ими владеет и при выключении снимает. У ODE формы
    // оружия переносятся в элемент кисти (add_geom) - у тела Jolt форму на ходу не поменять
    bool AttachItem(CJoltElement& hand, IPhysicsShellHolder* item, IPhysicsShellHolder* ref, float mass);
    // снять: поза и скорости - корню оболочки самого предмета (он выпал из руки)
    bool DetachItem(CPhysicsElement* item_root);
private:
    void DetachJoints();
    void DestroyAttachments();
    CJoltShell* m_attached_to{nullptr};
    xr_vector<ph::JointId> m_attach_joints;
    xr_vector<CJoltShell*> m_attachments;
    // столкновения (CPHCollideValidator у ODE)
    CGID m_cl_group{0};
    CLBits m_collide_bits{0};
    _flags<CLClassBits> m_collide_class_bits{};
    u32 m_collision{0}; // ph::CollisionFlags
    bool m_collision_disabled{false};
    bool m_remove_character_collision_after_disable{false};
};

#include "PHItemShell.h"
