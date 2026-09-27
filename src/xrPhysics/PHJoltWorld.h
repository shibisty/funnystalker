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

#include <unordered_map>

class CObjectSpace;
class CPHSimpleCharacter;
namespace CDB
{
class TRI;
}
class CJoltShell;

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

    static void OnContact(ph::ContactEvent& e, void* user);
    void Decide(ph::ContactEvent& e);
    void RunConsequences();

    void SyncProxy(CPHSimpleCharacter* character, Proxy& proxy, float dt);
    void StepWorld(float dt);

    std::unique_ptr<ph::IWorld> m_world;
    CObjectSpace* m_object_space{nullptr};
    xr_vector<StaticContact> m_static_contacts;
    u32 m_callback_calls{}; // колбэков объектов за шаг (перепись)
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
    u64 m_callback_rejects{}; // net251: колбэк объекта отменил контакт
    u32 m_callback_logged{};
};

// Мир Jolt процесса или nullptr. net248: мир есть при ph_backend jolt (предметы на Jolt)
// и при ph_actor_move 1 (актёр на CharacterVirtual) - тогда предметы остаются на ODE.
CPHJoltWorld* ph_jolt_world();
bool ph_backend_jolt(); // выбран при создании мира физики (ph_backend, ключ -ph_jolt)
void ph_jolt_world_create(CObjectSpace& object_space, float gravity); // из CPHWorld::Create
void ph_jolt_world_destroy(); // из CPHWorld::Destroy
void ph_jolt_character_add(CPHSimpleCharacter* character); // из CPHSimpleCharacter::Create
void ph_jolt_character_remove(CPHSimpleCharacter* character); // из CPHSimpleCharacter::Destroy
