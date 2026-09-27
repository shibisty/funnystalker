#pragma once
// net242 (P2.1, doc/physics_plan.md §7): мир физики на Jolt - узкий интерфейс шага P2:
// статика (сетка треугольников с материалами), тела простых форм, шаг, луч, колбэк
// контакта (отклонить, поменять трение и отскок), перепись и хэш состояния для
// проверки детерминизма. Типы Jolt наружу не выходят; xrCore - только векторы.
//
// Соглашения: метры, секунды, килограммы; ось Y вверх (как у X-Ray). Поворот -
// Fquaternion с компонентами (x, y, z, w) в соглашении Jolt: v' = q * v * q^-1.
// Внимание (замер net242, тест "rotation convention"): кватернион X-Ray - сопряжённый.
// Fmatrix::rotation(q) и Fquaternion::set(Fmatrix) пишут матрицу столбцового соглашения,
// а X-Ray умножает строку на матрицу (v * M), поэтому XFORM объекта соответствует
// Fquaternion().set(XFORM) с обратным знаком оси. ODE получал матрицу транспонированной
// (FMX33toDMX); здесь - rotation_from_xform / xform_from_rotation ниже.
// Колбэк контакта Jolt зовёт с потоков решателя - здесь решатель однопоточный
// (JobSystemSingleThreaded), колбэк приходит из step().
#include "xrCore/xrCore.h" // Fvector (вызывающие уже с xrCore)
#include "xrCore/_quaternion.h"

#include <memory>
#include <vector>

namespace ph
{
struct BodyId
{
    u32 value{u32(-1)};
    [[nodiscard]] bool valid() const { return value != u32(-1); }
    bool operator==(const BodyId& o) const { return value == o.value; }
    bool operator!=(const BodyId& o) const { return value != o.value; }
};

enum class ShapeType : u8
{
    box, // half_extents
    sphere, // radius
    capsule, // radius, half_height (ось Y)
    cylinder, // net245: radius, half_height (ось Y)
};

// net245: флаги столкновений тела (как у CPHCollideValidator: SetIgnoreStatic и т. п.)
struct CollisionFlags
{
    enum : u32
    {
        ignore_static = 1u << 0, // не сталкиваться со статикой уровня
        ignore_dynamic = 1u << 1, // не сталкиваться с другими подвижными телами (не персонажами)
        ignore_characters = 1u << 2, // не сталкиваться с капсулами персонажей
        no_collision = 1u << 3, // ни с чем (DisableCollision)
    };
};

// net245: форма в составе твёрдого тела - положение и поворот в системе тела
struct SubShape
{
    ShapeType shape{ShapeType::box};
    Fvector half_extents{0.5f, 0.5f, 0.5f};
    float radius{0.5f};
    float half_height{0.5f};
    Fvector position{0.f, 0.f, 0.f};
    Fquaternion rotation{0.f, 0.f, 0.f, 1.f};
};

// net245: твёрдое тело из нескольких форм - предмет X-Ray (элемент оболочки). Начало
// тела - система элемента (корневая кость); центр масс задаётся явно (кости несут свои).
struct RigidDesc
{
    std::vector<SubShape> shapes;
    Fvector position{0.f, 0.f, 0.f};
    Fquaternion rotation{0.f, 0.f, 0.f, 1.f};
    float mass{1.f};
    bool has_center_of_mass{false};
    Fvector center_of_mass{0.f, 0.f, 0.f}; // в системе тела
    float friction{0.5f};
    float restitution{0.f};
    u16 material{0};
    u64 user{0};
    float linear_damping{0.05f};
    float angular_damping{0.05f};
    float max_linear_velocity{500.f};
    float max_angular_velocity{0.25f * 3.14159265f * 60.f};
    float gravity_factor{1.f};
    u32 collision{0}; // CollisionFlags
    bool active{true}; // иначе тело создаётся спящим
};

struct BodyDesc
{
    ShapeType shape{ShapeType::box};
    Fvector half_extents{0.5f, 0.5f, 0.5f};
    float radius{0.5f};
    float half_height{0.5f};

    Fvector position{0.f, 0.f, 0.f};
    Fquaternion rotation{0.f, 0.f, 0.f, 1.f}; // x, y, z, w - единичный
    float mass{1.f}; // 0 - статичное тело
    // net244: кинематическое - двигает игра (move_kinematic), решатель его не толкает;
    // так в мире Jolt стоят персонажи, пока они на ODE (P2.3)
    bool kinematic{false};
    float friction{0.5f};
    float restitution{0.f};
    u16 material{0}; // материал игры (GMLib), приходит в колбэк контакта и луч
    u64 user{0};
};

struct WorldDesc
{
    Fvector gravity{0.f, -9.81f, 0.f};
    u32 max_bodies{16384};
    u32 max_body_pairs{16384};
    u32 max_contact_constraints{16384};
};

struct RayHit
{
    BodyId body;
    float distance{};
    Fvector point{};
    Fvector normal{};
    u16 material{}; // материал тела или треугольника статики
    u32 triangle{u32(-1)}; // net243: данные треугольника статики (номер TRI в CDB), иначе -1
};

// Контакт пары тел на этом шаге (добавлен или продолжается). Колбэк может отклонить
// его (тела проходят насквозь) или поменять трение и отскок - как колбэк контакта ODE.
struct ContactEvent
{
    BodyId body1, body2;
    u16 material1{}, material2{};
    u32 triangle1{u32(-1)}, triangle2{u32(-1)}; // net243: как RayHit::triangle
    u64 user1{}, user2{}; // net245: BodyDesc::user / RigidDesc::user тел пары
    // net246: скорость точки контакта каждого тела и масса (0 - статика/кинематика)
    Fvector velocity1{}, velocity2{};
    float mass1{}, mass2{};
    Fvector position{}; // точка на первом теле
    Fvector normal{}; // от первого тела ко второму
    float depth{};
    float friction{}; // уже смешанное для пары
    float restitution{};
    bool added{}; // net252: касание началось на этом шаге (иначе - продолжается)
    bool accept{true};
};
using ContactHook = void (*)(ContactEvent& e, void* user);

// net248 (P4.1, doc/physics_plan.md §2.7): персонаж на Jolt CharacterVirtual - капсула,
// которую двигают запросами к миру: скольжение вдоль стен, подъём на ступеньку, прижатие
// к полу на спуске. Скорость целиком задаёт вызывающий (правила движения - его), мир
// только двигает капсулу и сообщает, во что она упёрлась и на чём стоит.
// Положение - ступни (низ капсулы): Jolt держит капсулу на зазоре padding от поверхностей
// и сам поднимает её на этот зазор, так что на ровной земле положение = высота земли.
enum class GroundState : u8
{
    on_ground, // стоит на проходимой земле
    on_steep_ground, // касается земли круче max_slope - соскальзывает
    not_supported, // касается чего-то, но не держится (край)
    in_air,
};

struct CharacterDesc
{
    float radius{0.35f};
    float half_height{0.55f}; // половина цилиндра капсулы (без полусфер)
    // форма: цилиндр той же высоты (плоское дно, как у бокса в Source) - на кромке
    // бордюра не катится, как шар капсулы, а встаёт на неё; иначе - капсула
    bool cylinder{true};
    Fvector position{0.f, 0.f, 0.f}; // ступни
    float max_slope_cos{0.70710678f}; // круче - не земля (45°, как у ODE-персонажа)
    float padding{0.02f};
    float mass{80.f};
    float max_strength{500.f}; // Н: с какой силой толкает подвижные тела
    BodyId ignore; // своё тело в мире (прокси персонажа ODE) - его не видеть
};

// Отбор контактов: false - касание не считается (кусты, вода - сквозь). Материал игры,
// user - BodyDesc::user / RigidDesc::user тела (0 у статики).
using CharacterFilter = bool (*)(u16 material, u64 user, void* ctx);

struct CharacterMove
{
    float dt{0.01f};
    Fvector velocity{0.f, 0.f, 0.f}; // желаемая на этот шаг
    float step_up{0.f}; // подъём на ступеньку, м (0 - нет)
    float stick_down{0.f}; // прижатие к полу, м (0 - нет): только при сходе с опоры без подъёма
};

// Касание на этом шаге (было столкновение, не предсказанное)
struct CharacterHit
{
    Fvector position{};
    Fvector normal{}; // к персонажу
    Fvector body_velocity{}; // скорость точки касания у тела
    BodyId body;
    u16 material{};
    u32 triangle{u32(-1)};
    u64 user{};
    bool is_static{};
};

struct CharacterResult
{
    Fvector position{}; // ступни после шага
    GroundState ground{GroundState::in_air};
    Fvector ground_normal{0.f, 1.f, 0.f};
    Fvector ground_position{};
    Fvector ground_velocity{};
    u16 ground_material{};
    u32 ground_triangle{u32(-1)};
    u64 ground_user{};
    BodyId ground_body;
    float stepped{}; // высота подъёма ступенькой или прижатия (вниз - меньше нуля) на шаге
    static constexpr u32 max_hits = 16;
    CharacterHit hits[max_hits];
    u32 hit_count{};
};

class ICharacter
{
public:
    virtual ~ICharacter() = default;
    virtual void set_position(const Fvector& feet) = 0; // телепорт
    [[nodiscard]] virtual Fvector position() const = 0;
    // Размер капсулы (присел, встал). force - даже если новая капсула упирается;
    // иначе при упоре возвращает false и оставляет прежнюю.
    virtual bool set_capsule(float radius, float half_height, bool force) = 0;
    virtual void set_filter(CharacterFilter filter, void* ctx) = 0;
    virtual void set_ignore(BodyId body) = 0;
    virtual void update(const CharacterMove& move, CharacterResult& out) = 0;
};

struct WorldStats
{
    u32 bodies{};
    u32 active_bodies{};
    u32 contact_events{}; // вызовов колбэка за последний шаг
    float step_ms{}; // последний шаг
};

class IWorld
{
public:
    virtual ~IWorld() = default;

    // Статика уровня: вершины и треугольники (по 3 индекса), материал на треугольник.
    // Возвращает тело статики; можно несколько (куски уровня, тестовые сетки).
    // net243: tri_user - число на треугольник (номер TRI в CDB), приходит в луч и контакт.
    // Лицевая сторона - куда смотрит Fvector::mknormal(v0, v1, v2); тела сталкиваются
    // только с ней (замер net242), у CDB уровня ЗП лицом наружу (замер net243).
    virtual BodyId add_static_mesh(const Fvector* verts, u32 vert_count, const u32* indices, const u16* materials,
        u32 tri_count, const u32* tri_user = nullptr) = 0;
    // net243: кэш статики - форма тела в байтах (с материалами) и обратно. Формат - свой у
    // версии Jolt: чужая версия или порча - add_static_cached вернёт недействительный BodyId.
    virtual bool save_static(BodyId id, std::vector<u8>& out) const = 0;
    virtual BodyId add_static_cached(const void* data, size_t size) = 0;
    [[nodiscard]] virtual u64 shape_bytes(BodyId id) const = 0; // память формы тела
    virtual BodyId create_body(const BodyDesc& desc) = 0;
    virtual BodyId create_rigid(const RigidDesc& desc) = 0; // net245
    virtual void destroy_body(BodyId id) = 0;

    virtual void step(float dt) = 0;

    virtual void get_position(BodyId id, Fvector& pos) const = 0;
    virtual void get_rotation(BodyId id, Fquaternion& rot) const = 0;
    virtual void get_linear_velocity(BodyId id, Fvector& vel) const = 0;
    virtual void set_linear_velocity(BodyId id, const Fvector& vel) = 0;
    virtual void add_impulse(BodyId id, const Fvector& impulse) = 0;
    // net244: кинематическое тело - прийти в положение за dt (скорость для контактов
    // решатель считает сам); телепорт любого тела - set_transform
    virtual void move_kinematic(BodyId id, const Fvector& position, const Fquaternion& rotation, float dt) = 0;
    virtual void set_transform(BodyId id, const Fvector& position, const Fquaternion& rotation) = 0;
    virtual bool is_active(BodyId id) const = 0; // не спит

    // net245: то, что нужно оболочке предмета
    virtual void get_angular_velocity(BodyId id, Fvector& vel) const = 0;
    virtual void set_angular_velocity(BodyId id, const Fvector& vel) = 0;
    virtual void get_center_of_mass(BodyId id, Fvector& pos) const = 0; // в мире
    virtual void get_point_velocity(BodyId id, const Fvector& point, Fvector& vel) const = 0;
    virtual void add_force(BodyId id, const Fvector& force) = 0; // до следующего шага
    virtual void add_torque(BodyId id, const Fvector& torque) = 0;
    virtual void add_impulse_at(BodyId id, const Fvector& impulse, const Fvector& point) = 0;
    virtual void activate(BodyId id) = 0;
    virtual void deactivate(BodyId id) = 0; // уложить спать
    virtual void activate_in_box(const Fvector& min, const Fvector& max) = 0; // разбудить тела в коробке
    virtual void set_gravity_factor(BodyId id, float factor) = 0;
    virtual void set_collision(BodyId id, u32 flags) = 0; // CollisionFlags
    // Закрепить (кинематическое без движения) и отпустить (снова динамическое)
    virtual void set_fixed(BodyId id, bool fixed) = 0;
    virtual void set_damping(BodyId id, float linear, float angular) = 0;
    virtual void set_max_velocity(BodyId id, float linear, float angular) = 0;
    virtual void get_bounds(BodyId id, Fvector& min, Fvector& max) const = 0; // AABB в мире
    [[nodiscard]] virtual float mass(BodyId id) const = 0;

    virtual bool ray(const Fvector& from, const Fvector& dir, float range, RayHit& hit) const = 0;

    virtual void set_contact_hook(ContactHook hook, void* user) = 0;

    // net248: персонаж CharacterVirtual; разрушить до мира
    virtual std::unique_ptr<ICharacter> create_character(const CharacterDesc& desc) = 0;

    [[nodiscard]] virtual WorldStats stats() const = 0;
    // Хэш положений, поворотов и скоростей всех тел - один вход, один хэш
    [[nodiscard]] virtual u64 state_hash() const = 0;
};

std::unique_ptr<IWorld> create_jolt_world(const WorldDesc& desc);

// Поворот мира физики из матрицы объекта X-Ray (XFORM) и обратно
inline Fquaternion rotation_from_xform(const Fmatrix& xform)
{
    Fquaternion q;
    q.set(xform);
    return q.inverse(); // сопряжение: единичный кватернион
}

inline Fmatrix xform_from_rotation(const Fquaternion& rotation, const Fvector& position)
{
    Fquaternion q = rotation;
    q.inverse();
    Fmatrix m;
    m.mk_xform(q, position);
    return m;
}
} // namespace ph
