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
// Колбэк контакта Jolt зовёт с потоков решателя: без set_jobs решатель однопоточный
// (JobSystemSingleThreaded) и колбэк приходит из step() на его потоке; net402 (T2) - с set_jobs
// задачи шага идут на потоки вызывающего (xrJobs) и колбэк зовут несколько потоков сразу.
#include "Core/xrCore/xrCore.h" // Fvector (вызывающие уже с xrCore)
#include "Engine/Physics/xrPhysics/xrPhysics.h" // net1169: XRPHYSICS_API - jolt/ внутри xrPhysics.dll, тесты зовут напрямую
#include "Core/xrCore/_quaternion.h"

#include <memory>
#include <utility> // net301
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
    // net263 (P3.1): тела одной группы (одна оболочка, рэгдолл) друг с другом не
    // сталкиваются - как геометрии одной оболочки ODE; 0 - без группы
    u32 group{0};
};

// net263 (P3.1, doc/physics_plan.md §2.10): сустав двух тел - как CPHJoint X-Ray.
// Углы и пределы - в смысле ODE: поворот ребёнка (body2) относительно родителя (body1),
// ноль - поза в момент создания (CPHJoint::CalcAxis сдвигает диапазон так, чтобы ноль
// был внутри, - это делает вызывающий).
struct JointId
{
    u32 value{u32(-1)};
    [[nodiscard]] bool valid() const { return value != u32(-1); }
};

enum class JointType : u8
{
    ball, // jtCloth: точка, повороты свободны
    hinge, // ось axis0, предел limits[0]
    full, // jtJoint с тремя осями (AMotor Euler ODE): axis0 - ось 0 (у родителя), axis2 - ось 2
          // (у ребёнка), ось 1 = axis2 x axis0; пределы limits[0..2] по этим осям
    slider, // jtSlider: сдвиг вдоль axis0 (limits[0], м) и поворот вокруг неё (limits[1])
    fixed,
    // net267: jtWheel (hinge2 ODE без подвески): axis0 - руль (limits[0]), axis2 - вращение
    // колеса (свободно)
    wheel,
};

struct JointLimit
{
    bool limited{false};
    float lo{0.f}, hi{0.f};
};

struct JointDesc
{
    BodyId body1; // родитель; недействительный - мир
    BodyId body2; // ребёнок
    JointType type{JointType::ball};
    Fvector anchor{0.f, 0.f, 0.f}; // в мире
    Fvector axis0{1.f, 0.f, 0.f}; // в мире, единичные
    Fvector axis2{0.f, 0.f, 1.f}; // full: перпендикулярна axis0
    JointLimit limits[3];
    float friction{0.f}; // момент (сила у сдвига) трения по свободным осям - SetForceAndVelocity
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
    u64 user{}; // net409: BodyDesc::user / RigidDesc::user тела (ray_particle)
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
    float recovery{1.f}; // net656: доля проникновения, убираемая за шаг (mPenetrationRecoverySpeed)
    BodyId ignore; // своё тело в мире (прокси персонажа ODE) - его не видеть
};

// Отбор контактов: false - касание не считается (кусты, вода - сквозь).
// net397: кроме материала и тела - высота касания; фильтр может отметить тело «пройти насквозь».
struct CharacterContactInfo
{
    u16 material{}; // материал игры
    u64 user{}; // BodyDesc::user / RigidDesc::user тела (0 у статики)
    float height{}; // высота точки касания над ступнями, м
    // net662: сторона треугольника - нормаль грани (по обходу) . нормаль касания (к персонажу): > 0 - лицевая,
    // < 0 - изнанка (ODE-коллайдер X-Ray изнанку треугольников не видит); 0 - не треугольник
    float face{};
    Fvector position{}; // net664: точка касания (мир)
    // net397: выход фильтра - касание отброшено, тело - «пройти насквозь» (труп): персонаж
    // толкает его ногами по ходу (ICharacter::update), как пинок, а не стену
    bool walk_through{};
};
using CharacterFilter = bool (*)(CharacterContactInfo& contact, void* ctx);

// net397: труп (элемент рэгдолла) - не упор для персонажа ниже этой высоты над ступнями.
// Человек на земле - до 0.35 м: проходит насквозь, пиная руки и ноги. Выше - упор: груда
// тел, туша псевдогиганта, тело на заборе.
inline constexpr float walk_through_height = 0.6f;
// net397: сила пинка трупа ногами на 1 м/с скорости персонажа, Н (бег 3.8 м/с - 150 Н:
// рука 5 кг отлетает, торс 40 кг на трении покоя стоит)
inline constexpr float walk_through_push = 40.f;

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
    // net670: замер ступеньки - 0 не нужна (прошли), 1 нет опоры/упора (CanWalkStairs), 2 обе попытки WalkStairs не
    // прошли, 3 прошла полная, 4 прошла низкая; stair_edge - высота кромки упора над ступнями, м
    u8 stair{};
    float stair_edge{};
    u32 contacts{}, contacts_hit{}, contacts_discarded{}; // net673: активных касаний, из них со столкновением / отброшено
    bool on_ramp{}; // net274: касается пандуса (set_ramp_filter) - земля до его наклона
    static constexpr u32 max_hits = 16;
    CharacterHit hits[max_hits];
    u32 hit_count{};
    // net679: все активные касания (и упреждающие, без столкновения: Jolt и их берёт в ограничения хода) - для замера
    struct Contact
    {
        Fvector position{}, normal{};
        float distance{};
        u16 material{};
        bool hit{}, discarded{}, back{}, is_static{};
    };
    Contact all[max_hits];
    u32 all_count{};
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
    // net274: пандус для актёра (материал «fake» - Passable + ActorObstacle: невидимый пандус над
    // крутой лестницей, 57° у крана Затона) - земля до этого наклона, а не до max_slope
    virtual void set_ramp_filter(bool (*is_ramp)(u16 material, void* ctx), void* ctx, float ramp_slope_cos) = 0;
    virtual void set_ignore(BodyId body) = 0;
    // net283: предел наклона земли (косинус) - ph_mv_slope
    virtual void set_max_slope(float slope_cos) = 0;
    virtual void update(const CharacterMove& move, CharacterResult& out) = 0;
};

// net301 (§2.9): машина - VehicleConstraint Jolt (WheeledVehicleController) на готовом теле кузова.
// Система кузова: Y - вверх, Z - вперёд (как у моделей машин X-Ray). Колёса - лучами/цилиндрами к
// земле (VehicleCollisionTesterCastCylinder), подвеска - пружина с частотой и демпфированием.
struct VehicleWheelDesc
{
    Fvector position{}; // точка крепления подвески (верх хода), система кузова
    float radius{0.35f};
    float width{0.2f};
    float suspension_min{0.05f}; // длина подвески в сжатии и в отбое, м (колесо - ниже точки крепления)
    float suspension_max{0.3f};
    float frequency{1.5f}; // Гц
    float damping{0.5f}; // доля критического
    float max_steer{0.f}; // рад; 0 - не рулит
    float max_brake{1500.f}; // Н·м
    float max_hand_brake{0.f}; // Н·м
};

struct VehicleDifferentialDesc
{
    int left{-1}, right{-1}; // номера колёс
    float ratio{3.42f}; // главная пара
    float engine_torque_ratio{1.f}; // доля момента двигателя
    float limited_slip{1.4f}; // FLT_MAX - свободный
};

struct VehicleDesc
{
    Fvector up{0.f, 1.f, 0.f}, forward{0.f, 0.f, 1.f}; // net302: оси машины в системе тела кузова
    std::vector<VehicleWheelDesc> wheels;
    std::vector<VehicleDifferentialDesc> differentials;
    float center_limited_slip{1.4f}; // межосевой
    std::vector<std::pair<int, int>> anti_roll; // пары колёс
    float anti_roll_stiffness{1000.f}; // Н/м
    float max_torque{500.f}; // Н·м
    float min_rpm{1000.f}, max_rpm{6000.f};
    std::vector<std::pair<float, float>> torque_curve; // (доля max_rpm, доля момента); пусто - Jolt
    float engine_inertia{0.5f};
    std::vector<float> gears{2.66f, 1.78f, 1.3f, 1.f, 0.74f};
    std::vector<float> reverse{2.9f}; // положительные
    float shift_up_rpm{4000.f}, shift_down_rpm{2000.f};
    float clutch_strength{10.f};
    float drag_area{0.f}; // Cd·A, м²: сопротивление воздуха 0.5·1.2·CdA·v²
    // Сцепление шины: продольное - кулоново tire_grip·μ земли (кривая Jolt по проскальзыванию
    // не годится: решатель держит проскальзывание около нуля, и сцепление падало до 0.18 -
    // замер xrTests, разгон 2 м/с² вместо 5), боковое - кривая Jolt по углу увода x μ земли.
    // μ земли - по материалу игры (ground_friction), без него - трение тела земли
    float tire_grip{1.f};
    float (*ground_friction)(u16 material, void* ctx){};
    void* ground_friction_ctx{};
    float max_pitch_roll{3.14159265f}; // рад; пи - без ограничения
};

class IVehicle
{
public:
    virtual ~IVehicle() = default;
    // forward -1..1 (автомат: назад - задняя передача с места), right -1..1 (+1 - к +X, вправо в осях
    // X-Ray: поворот вокруг Y положительный), brake и hand_brake 0..1
    virtual void set_input(float forward, float right, float brake, float hand_brake) = 0;
    [[nodiscard]] virtual float forward_speed() const = 0; // м/с вдоль оси Z кузова
    [[nodiscard]] virtual float engine_rpm() const = 0;
    [[nodiscard]] virtual int gear() const = 0; // -1 задняя, 0 нейтраль
    [[nodiscard]] virtual u32 wheel_count() const = 0;
    [[nodiscard]] virtual bool wheel_contact(u32 i) const = 0;
    // мир: i - ось вращения колеса, j - вверх колеса, c - центр
    virtual void wheel_transform(u32 i, Fmatrix& out) const = 0;
    [[nodiscard]] virtual float wheel_suspension(u32 i) const = 0; // текущая длина подвески, м
    // net302: поворот руля (рад, + к +X - вокруг оси вверх, как Fmatrix::rotateY), угол вращения (рад,
    // растёт при езде вперёд - как Fmatrix::rotateX вокруг оси колеса) и его скорость (рад/с)
    virtual void wheel_state(u32 i, float& steer, float& angle, float& spin) const = 0;
};

// net373 (W3): ветер - сила сопротивления воздуха на лёгкие подвижные тела перед шагом:
// F = 0.5 * rho * Cd * A * |v| * v, v - ветер минус скорость тела по горизонтали, A - средняя
// площадь граней AABB тела. Спящее тело будится, если сила больше трения покоя (wake_friction *
// m * g); exposure - доля «снаружи» в точке (< 0 - неизвестно: тело в этот шаг не трогаем).
struct WindParams
{
    Fvector velocity{};        // м/с, горизонтально
    float air_density{ 1.2f }; // кг/м³
    float drag{ 1.f };         // Cd
    float max_mass{ 40.f };    // кг: тяжелее - не трогаем
    float wake_friction{ 0.3f };
    float lever{ 0.3f }; // net376: точка приложения - выше центра масс на долю высоты (момент)
    float (*exposure)(const Fvector& point, void* ctx){};
    void* ctx{};
};
struct WindStats
{
    u32 bodies{};  // лёгких подвижных
    u32 pushed{};  // получили силу
    u32 woken{};   // разбужено ветром
    u32 sheltered{}; // в помещении (доля «снаружи» 0)
    u32 unknown{};   // net375: доля неизвестна (бюджет проб) - в этот шаг не трогаем
    u32 moving{};    // net376: из толкаемых - едут быстрее 0.5 м/с
    float max_ratio{}; // net376: наибольшая сила ветра против веса (F / mg)
};

struct WorldStats
{
    u32 bodies{};
    u32 active_bodies{};
    u32 contact_events{}; // вызовов колбэка за последний шаг
    float step_ms{}; // последний шаг
    u32 threads{1}; // net402: потоков решателя на последнем шаге
    bool pool_eligible{}; // net403: шагу положен пул (пул есть, тел хватает) - даже если A/B дал один поток
};

// net402 (T2, doc/threads_plan.md): чужой пул потоков для задач шага Jolt. Мир отдаёт задачу
// dispatch (выполнить fn(arg) на любом потоке, когда-нибудь); поток, позвавший step, ждёт
// барьер и сам выполняет готовые задачи - пул может быть занят, шаг не встанет.
// Задачи живут дольше шага: dispatch может выполнить fn(arg) после step (задача уже
// сделана - fn ничего не делает). При смене пула и разрушении мира мир ждёт их, зовя help -
// выполнить одну задачу пула на этом потоке (nullptr - уступить квант).
struct JobRunner
{
    void* ctx{};
    void (*dispatch)(void (*fn)(void*), void* arg, void* ctx){};
    void (*help)(void* ctx){};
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
    // net266: сила и момент только бодрствующему телу, без пробуждения и без сброса таймера сна
    // (сопротивление воздуха каждый шаг: через add_force тело не засыпало никогда)
    virtual void add_drag(BodyId id, const Fvector& force, const Fvector& torque) = 0;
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
    // net277: луч только по статике уровня, обе стороны треугольников; нормаль - лицевая сторона
    // треугольника (с какой стороны пришёл луч - по знаку dir·normal)
    virtual bool ray_static(const Fvector& from, const Fvector& dir, float range, RayHit& hit) const = 0;
    // net409 (F3, doc/fx_plan.md): луч частицы - статика (лицевая сторона) и подвижные тела, кроме персонажей и тел
    // без столкновений; hit.user - данные тела. Можно звать с нескольких потоков сразу (не во время шага)
    virtual bool ray_particle(const Fvector& from, const Fvector& dir, float range, RayHit& hit) const = 0;
    // net278: подвижные тела (не капсулы персонажей), которые пересекает капсула (ось Y) в center;
    // ignore - не считать; не больше max; kinematic - тело кинематическое (двери по сюжету,
    // закреплённые). Замер: проходит ли НПС сквозь тела Jolt
    struct Overlap
    {
        BodyId body;
        bool kinematic{};
        u64 user{};
    };
    virtual u32 overlap_capsule(const Fvector& center, float radius, float half_height, BodyId ignore, Overlap* out,
        u32 max) const = 0;
    // net280: капсула (ось Y, центр from) проходит move - первое подвижное тело или капсула
    // персонажа на пути (статика не в счёт); ignore - не видеть. fraction - доля move до касания
    // (0 - уже касается). Как step_single ODE в TryPosition НПС: статика там не участвует
    struct CastHit
    {
        BodyId body;
        float fraction{1.f};
        u64 user{};
        bool character{};
    };
    virtual bool cast_capsule_dynamic(const Fvector& from, const Fvector& move, float radius, float half_height,
        BodyId ignore, CastHit& hit) const = 0;
    // net285 (P3.6): пересечения формы тела в его текущей позе с миром (статика, тела, капсулы
    // персонажей; своя группа не в счёт) - глубина проникновения. Как CollideAll у ODE:
    // анимация смерти (imotion_position) останавливается, когда кость упёрлась в землю
    struct BodyContact
    {
        BodyId body;
        u64 user{};
        u16 material{};
        u32 triangle{u32(-1)};
        bool is_static{};
        Fvector position{}; // на другом теле
        Fvector normal{}; // от другого тела к этому
        float depth{};
    };
    virtual u32 collide_body(BodyId id, BodyContact* out, u32 max) const = 0;
    // net287: капсула против статики уровня, обе стороны треугольников - самое глубокое касание
    // (замер: НПС в стенах и опорах); false - не касается
    virtual bool collide_capsule_static(
        const Fvector& center, float radius, float half_height, BodyContact& out) const = 0;
    // net306: то же, но все касания (по треугольникам; при переполнении - самые глубокие). Чувства
    // персонажа: вода, болото, вредные материалы под капсулой - без тела ODE
    virtual u32 collide_capsule_static_hits(
        const Fvector& center, float radius, float half_height, BodyContact* out, u32 max) const = 0;
    // net299 (P5): бокс (xform - оси и центр как у Fmatrix X-Ray, без масштаба; half - полуразмеры)
    // против мира: statics - статика уровня (лицевые стороны), bodies - подвижные тела (без капсул
    // персонажей и тел без столкновений); по телу - самое глубокое касание. Коллизия камеры актёра
    // с предметами, трупами и дверями Jolt
    virtual u32 collide_box(const Fmatrix& xform, const Fvector& half, bool statics, bool bodies,
        BodyContact* out, u32 max) const = 0;
    // net305: то же, но каждое касание отдельно (у статики уровня - по треугольникам: пол и стена в
    // углу - два касания); при переполнении остаются самые глубокие. Бокс активации
    virtual u32 collide_box_hits(const Fmatrix& xform, const Fvector& half, bool statics, bool bodies,
        BodyContact* out, u32 max) const = 0;

    virtual void set_contact_hook(ContactHook hook, void* user) = 0;
    // net402 (T2): задачи шага - на пул runner, не больше concurrency потоков сразу (с ждущим), когда
    // бодрствующих тел не меньше min_active_bodies (меньше - один поток: раздача задач дороже шага).
    // runner nullptr или concurrency < 2 - однопоточный решатель, как раньше. Хук контакта
    // при этом зовут с нескольких потоков: он должен быть потокобезопасным. Результат шага от числа
    // потоков не зависит (детерминизм Jolt, тест net402). Не во время шага.
    // net403: alternate - замер A/B: шаги, которым положен пул, по очереди идут на пул и в один поток.
    // net405: ступени по стенду net404 - от min_active до 4 x min_active тел не больше 4 потоков, дальше - concurrency.
    virtual void set_jobs(const JobRunner* runner, u32 concurrency, u32 min_active_bodies = 0, bool alternate = false) = 0;

    // net263 (P3.1): суставы
    virtual JointId create_joint(const JointDesc& desc) = 0;
    virtual void destroy_joint(JointId id) = 0;
    // углы сустава в смысле ODE (full: по осям 0, 1, 2; hinge: x; slider: x - сдвиг, y - поворот;
    // wheel: x - поворот руля, y - вращение колеса)
    virtual void joint_angles(JointId id, Fvector& angles) const = 0;
    // net267: мотор оси как у ODE (CPHJoint::SetForceAndVelocity): скорость угла ODE velocity,
    // момент (сила у сдвига) не больше force; force <= 0 - ось свободна, velocity 0 - трение.
    // Оси: full 0-2, hinge 0, slider 0 - сдвиг, 1 - поворот, wheel 0 - руль, 1 - вращение
    virtual void joint_motor(JointId id, int axis, float force, float velocity) = 0;
    // net276 (P3.4): нагрузка сустава за последний шаг - сила (Н) и момент (Н·м), которые он
    // передал между телами (импульсы решателя / шаг), как dJointFeedback у ODE; false - сустава
    // нет или оба тела спят (решатель их не считал)
    virtual bool joint_load(JointId id, Fvector& force, Fvector& torque) const = 0;
    // net276: сменить группу тела (RigidDesc::group; 0 - без группы): куски после разлома -
    // разные оболочки и сталкиваются
    virtual void set_group(BodyId id, u32 group) = 0;

    // net248: персонаж CharacterVirtual; разрушить до мира
    virtual std::unique_ptr<ICharacter> create_character(const CharacterDesc& desc) = 0;
    // net301: машина на теле кузова chassis (create_rigid); разрушить до тела и до мира
    virtual std::unique_ptr<IVehicle> create_vehicle(BodyId chassis, const VehicleDesc& desc) = 0;

    [[nodiscard]] virtual WorldStats stats() const = 0;
    // net373 (W3): ветер на лёгкие тела - перед шагом (силы действуют до следующего шага).
    virtual WindStats apply_wind(const WindParams& wind) = 0;
    // net957: мировой океан - выталкивание и сопротивление воды подвижным телам ниже level (перед шагом); тело
    // плавает, если buoyancy * 1000 / плотность (масса / объём формы) > 1. Число всплывающих тел
    virtual u32 apply_ocean(float level, float buoyancy, float dt) { (void)level, (void)buoyancy, (void)dt; return 0; }
    // Хэш положений, поворотов и скоростей всех тел - один вход, один хэш
    [[nodiscard]] virtual u64 state_hash() const = 0;
};

XRPHYSICS_API std::unique_ptr<IWorld> create_jolt_world(const WorldDesc& desc);

// net305: бокс активации на Jolt (вместо шагов мира ODE в CPHActivationShape). Бокс (оси и центр
// xform, полуразмеры half) выводится из статики и тел сдвигами: касания - плоскости, сдвиг по ним
// Гаусс-Зейделем (угол пол-стена - за одну итерацию), до 32 итераций. Разрешён - глубина меньше 1 см
// (resolve_depth у ODE). Не разрешён (зажат, или ушёл дальше max_shift) - xform.c на лучшем месте.
// ignore - касание не в счёт (свой объект, проходимое); без поворота (у ODE - до pi/8)
using BoxContactFilter = bool (*)(const IWorld::BodyContact& c, void* ctx);
struct ResolveBoxResult
{
    bool resolved{};
    u32 iterations{};
    float depth{}; // самое глубокое касание на итоговом месте
    Fvector shift{}; // итоговое место минус начальное
};
XRPHYSICS_API ResolveBoxResult resolve_box(
    const IWorld& world, Fmatrix& xform, const Fvector& half, float max_shift, BoxContactFilter ignore, void* ctx);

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
