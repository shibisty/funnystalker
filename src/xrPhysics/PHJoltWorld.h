#pragma once
// net244 (P2.3, doc/physics_plan.md §2.6): мир Jolt рядом с миром ODE - бэкенд физики
// ph_backend jolt. Здесь - то, что общее для всех тел Jolt: статика уровня (из
// cdb_cache), шаг вместе с шагом ODE, персонажи ODE как кинематические капсулы
// (предметы Jolt от них отскакивают, но не толкают их - персонажи пока на ODE) и
// перепись. Тела предметов (оболочки) - следующим шагом.
//
// Мир один на процесс, живёт между CPHWorld::Create и CPHWorld::Destroy.
#include "jolt/JoltWorld.h"
#include "PhysicsContact.h"
#include "PhysicsGeomData.h"

#include <atomic> // net402
#include <mutex> // net402
#include <unordered_map>

class CObjectSpace;
class CPHSimpleCharacter;
namespace CDB
{
class TRI;
}
class CJoltShell;
class IClimableObject;
class CPHCharacter;
struct dxGeomUserData;

#include "IPHWorld.h" // net373: ph_set_wind_exposure

class CPHJoltWorld
{
public:
    CPHJoltWorld() = default;
    ~CPHJoltWorld();
    CPHJoltWorld(const CPHJoltWorld&) = delete;
    CPHJoltWorld& operator=(const CPHJoltWorld&) = delete;

    bool Create(CObjectSpace& object_space, float gravity); // false - статику построить не удалось
    void Step(float dt); // после шага ODE: персонажи ODE уже на новых местах

    // Персонажи - все созданные (CPHSimpleCharacter::Create/Destroy), в том числе
    // выключенные в ODE: стоящий НПС тоже должен держать предметы
    void AddCharacter(CPHSimpleCharacter* character);
    void RemoveCharacter(CPHSimpleCharacter* character);

    // net245: оболочки предметов - до шага (сопротивление воздуха) и после (интерполяция,
    // сон и пробуждение объекта)
    void AddShell(CJoltShell* shell);
    void RemoveShell(CJoltShell* shell);

    ph::IWorld& World() { return *m_world; }
    // net248: тело-капсула персонажа ODE в мире Jolt (его CharacterVirtual его не видит)
    ph::BodyId ProxyBody(const CPHSimpleCharacter* character) const;
    // net248: треугольник статики по номеру (данные треугольника Jolt) - для колбэка следа
    CDB::TRI* StaticTri(u32 index) const;

    // net299 (P5), net307: камера актёра целиком в мире Jolt (оболочки камеры ODE нет). box - оси и
    // центр бокса камеры, half - полуразмеры, cyl_radius - радиус цилиндра камеры против сталкеров.
    // CameraCollide: сдвиг, выводящий бокс из персонажей, затем из статики и тел; false - не касается.
    // CameraTest - касается ли (test_camera_box: выглядывание)
    bool CameraCollide(
        const Fmatrix& box, const Fvector& half, float cyl_radius, IPhysicsShellHolder* actor, Fvector& shift);
    bool CameraTest(const Fmatrix& box, const Fvector& half, float cyl_radius, IPhysicsShellHolder* actor);

    // net300 (P5): статическая оболочка ODE (CPHStaticGeomShell: стекло breakable_object) - и в мире
    // Jolt: неподвижный бокс (xform - объекта, half - полуразмеры) с колбэком объекта. Тела и персонажи
    // Jolt о него упираются, удар телом зовёт колбэк (урон стеклу); последствия - после шага
    // (enable_notificate объекта, как у ODE из PhDataUpdate оболочки)
    ph::BodyId AddStaticBox(IPhysicsShellHolder* obj, const Fmatrix& xform, const Fvector& half, u16 material,
        ObjectContactCallbackFun* callback);
    void RemoveStaticBox(ph::BodyId id);

    // net305: бокс активации (IActivationShape: куда встаёт выброшенный предмет, где развернуть
    // рэгдолл, бокс взрыва) - ph::resolve_box против статики и тел Jolt вместо шагов мира ODE.
    // box - оси и центр (центр меняется), half - полуразмеры, self - свои тела не в счёт; true - разрешён
    bool ActivationBox(Fmatrix& box, const Fvector& half, IPhysicsShellHolder* self, const char* who);

    // net306 (§2.12, шаг 3): лестницы - без оболочки ODE. У ODE лестницу персонажу давал near_callback
    // оболочки CPHLeaderGeomShell (пересечение AABB в пространстве ODE); здесь - список лестниц и
    // проверка AABB персонажа на его шаге Jolt (дальше решает CElevatorState::SetElevator, как было)
    void AddLadder(IClimableObject* ladder, const Fmatrix& xform, const Fvector& half);
    void RemoveLadder(IClimableObject* ladder);
    void LadderTouch(CPHCharacter* character, const Fbox& aabb);

    // net306: чувства персонажа на Jolt - статика под капсулой, обе стороны треугольников (у ODE - его
    // контакты со статикой): проходимый материал (лужа - звук шагов), вредный, замедление (вода,
    // болото - как CPHContactBodyEffector), уровень воды; колбэк треугольника (брызги и звук -
    // ContactShotMark) - раз за шаг, по самому высокому проходимому касанию
    struct CharacterSense
    {
        u16 passable{u16(-1)}; // GAMEMTL_NONE_IDX
        u16 injurious{u16(-1)};
        float recip_flotation{0.f}; // max(1 - fFlotationFactor) замедляющих
        bool slow{};
        bool slow_passable{}; // замедляет проходимое (вода), иначе твёрдое (грязь)
        float level{}; // верх замедляющего касания (у воды - её поверхность)
    };
    void Sense(const Fvector& center, float radius, float half_height, const Fvector& velocity, float mass,
        dxGeomUserData* wheel, CharacterSense& out);

private:
    struct Proxy
    {
        ph::BodyId body;
        float radius{}, half_height{};
    };

    // net246: последствия контакта предмета со статикой (ContactShotMark: метки, звук,
    // частицы) - после шага, как у ODE колбэк треугольника
    struct StaticContact
    {
        ph::GeomData* data;
        u32 triangle;
        ph::JoltContact contact;
    };
    // net252: удар предмета Jolt по персонажу (капсуле-прокси) - игре, после шага
    struct CharacterImpact
    {
        CPHSimpleCharacter* character;
        ph::GeomData* object;
        float speed;
        Fvector position, dir;
        float impulse;
    };
    xr_vector<CharacterImpact> m_impacts;
    u64 m_impacts_total{};
    void NoteImpact(const ph::ContactEvent& e, ph::GeomData* d1, ph::GeomData* d2);

    // net402 (T2): колбэк объекта, который зовётся после шага (ph_contact_callback_after_step)
    struct DeferredCall
    {
        ObjectContactCallbackFun* callback;
        bool bo1;
        ph::JoltContact contact;
        SGameMtl* material1;
        SGameMtl* material2;
        u32 key1, key2; // тела пары (BodyId) - порядок вызова не зависит от потоков решателя
        u32 order; // номер в цепочке колбэков
    };
    xr_vector<DeferredCall> m_deferred;
    // net402: очереди последствий (m_deferred, m_static_contacts, m_impacts, m_notify) пополняют
    // потоки решателя - под замком; разбирает главный поток после шага
    std::mutex m_queue_lock;

    static void OnContact(ph::ContactEvent& e, void* user);
    void Decide(ph::ContactEvent& e);
    void RunConsequences();
    void RunDeferred(); // net402
    void UpdateJobs(); // net402: пул задач шага по ph_jolt_threads / ph_jolt_mt_bodies

    void SyncProxy(CPHSimpleCharacter* character, Proxy& proxy, float dt);
    // net307: сдвиг бокса камеры из капсул персонажей (touch - касается хоть одного)
    Fvector CameraCharacterPush(
        const Fmatrix& box, const Fvector& half, float cyl_radius, IPhysicsShellHolder* actor, bool& touch) const;
    void StepWorld(float dt);

    std::unique_ptr<ph::IWorld> m_world;
    CObjectSpace* m_object_space{nullptr};
    xr_vector<StaticContact> m_static_contacts;
    std::atomic<u32> m_callback_calls{0}; // колбэков объектов за шаг (перепись); net402: с потоков решателя
    u64 m_deferred_total{}; // net402
    s32 m_jobs_threads{-1}, m_jobs_min_bodies{-1}; // net402: применённые значения переменных
    s32 m_jobs_threads_used{1};
    s32 m_jobs_ab{-1}; // net403
    // net403: шаги, которым положен пул: на пуле и в один поток (A/B) - число, время, бодрствующих тел
    u64 m_pool_steps{}, m_pool_ns{}, m_pool_active{};
    u64 m_one_steps{}, m_one_ns{}, m_one_active{};
    ph::BodyId m_static;
    std::unordered_map<CPHSimpleCharacter*, Proxy> m_proxies;
    xr_vector<CJoltShell*> m_shells;
    xr_vector<CJoltShell*> m_shells_step; // копия на время обхода: колбэки могут убрать оболочку
    // сводка для лога при разрушении
    u64 m_steps{};
    u64 m_step_ns{};
    u32 m_peak_proxies{};
    u32 m_peak_active{};
    u32 m_peak_shells{};
    u64 m_static_contacts_total{};
    u64 m_object_callbacks_total{};
    std::atomic<u64> m_callback_rejects{0}; // net251: колбэк объекта отменил контакт
    std::atomic<u32> m_callback_logged{0};
    u64 m_camera_pushes{}; // net299
    // net300: данные тел-боксов статических оболочек и объекты, которым после шага - enable_notificate
    std::unordered_map<u32, std::unique_ptr<ph::GeomData>> m_static_boxes;
    xr_vector<IPhysicsShellHolder*> m_notify;
    std::atomic<u64> m_static_box_hits{0};
    u64 m_activations{}, m_activations_unresolved{}; // net305
    double m_activation_ms{};
    u32 m_activation_logged{};
    u64 m_camera_vetoes{};
    struct Ladder
    {
        IClimableObject* ladder;
        Fbox aabb;
    };
    xr_vector<Ladder> m_ladders; // net306
    u64 m_ladder_touches{}, m_senses{}, m_sense_passable{}, m_sense_slow{}, m_sense_callbacks{};
    u32 m_ladder_logged{};
};

// Мир Jolt процесса или nullptr. net284 (P7): мир есть всегда, кроме ключа -ph_ode.
CPHJoltWorld* ph_jolt_world();
bool ph_backend_jolt(); // net284: Jolt, если нет ключа -ph_ode (решается при создании мира)
void ph_jolt_world_create(CObjectSpace& object_space, float gravity); // из CPHWorld::Create
void ph_jolt_world_destroy(); // из CPHWorld::Destroy
void ph_jolt_character_add(CPHSimpleCharacter* character); // из CPHSimpleCharacter::Create
void ph_jolt_character_remove(CPHSimpleCharacter* character); // из CPHSimpleCharacter::Destroy
// net278 (P4, замер движения НПС): TryPosition (ИИ двигает НПС сквозь персонажа ODE - удалось
// или нет, сколько подшагов, время) и шаги под физикой (Calculate: персонаж ODE ведёт сам)
void ph_npc_census_try(CPHSimpleCharacter* character, bool ok, u32 substeps, u64 ns);
void ph_npc_census_phys_step(CPHSimpleCharacter* character);
void ph_npc_census_jump();
// net279: НПС на Jolt (ph_npc_move) - капсулы, TryPosition (упёрся в тело/персонажа), шаги
void ph_npc_census_jolt_character();
void ph_npc_census_jolt_try(bool blocked);
void ph_npc_census_jolt_step();
void ph_npc_census_jolt_jump(); // net281
// net287: капсула НПС в статике после хода: where 0 - ai (TryPosition), 1 - set (позиция снаружи: с сервера, телепорт),
// 2 - step (шаг капсулы Jolt); feet - ступни капсулы, nullptr - по телу персонажа
void ph_npc_census_static(CPHSimpleCharacter* character, u8 where, const Fvector* feet);
