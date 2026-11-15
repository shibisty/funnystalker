#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_API
// net1226 (G2.1): компоненты игрового объекта - каркас (game_plan.md G2, blueprint-ak74.svg).
//
// Объект собирается из данных: строка `components = a, b, c` в секции объекта (ltx-наследование `[x]:base` работает
// как обычно) создаёт компоненты по именам из реестра; у каждого - свои поля в той же секции (`a.field = …`).
// Без строки `components` у объекта нет ни списка, ни накладных расходов - старые секции ведут себя как раньше.
// Порядок событий: spawn (конец CGameObject::net_Spawn, до скриптового биндера), update (каждый UpdateCL - только
// компонентам с wants_update), destroy (начало CGameObject::net_Destroy).
// Сохранение (G2.3): блок компонентов между данными класса и скриптовым биндером (net_Save/net_Load), с меткой - сейв без
// блока (до появления компонентов у секции) читается как раньше.
#include "Core/xrCore/xrstring.h"
#include <cstdarg>
#include <cstdio>

class CGameObject;
class IGameObject;
class NET_Packet;
class IReader;
struct SHit;

namespace gameplay
{
// net1227 (G2.4): игровые события объекта - всем его компонентам
struct component_event
{
    enum kind : u8
    {
        hit, // попадание по объекту (CGameObject::OnEvent GE_HIT, после Hit)
        use, // объект использован (CGameObject::use): other - кто
        attach, // стал ребёнком (взят в инвентарь/руки): other - родитель
        detach, // перестаёт быть ребёнком (выброшен): other - родитель
        hud_state, // смена состояния худа (CHudItem::OnStateSwitch): state, old_state
        shell_on, // net1236 (G2.14): физическая оболочка создана и активна (CPhysicsShellHolder::activate_physic_shell)
        shell_off, // net1236: оболочка снимается (deactivate_physics_shell) - предмет взят, объект уходит
        death, // net1237 (G2.16): первая смерть (CEntity::Die): other - убийца (может быть nullptr)
        zone_enter, // net1239 (G2.18): объект вошёл в зону (feel_touch_new): other - объект
        zone_exit, // net1239: объект вышел (feel_touch_delete): other - объект, nullptr если уходит с уровня
        zone_blowout, // net1239: зона перешла в выброс (OnStateSwitch)
        weapon_shot, // net1258 (G3.3): выстрел (CWeaponMagazined::OnShot)
        weapon_reload, // net1258: перезарядка завершена (ReloadMagazine): state - патронов в магазине
    } type;
    const SHit* hit_data{};
    IGameObject* other{};
    u32 state{}, old_state{};
};

// net1231 (G2.9): поле компонента - для bp_info, Lua (component_get/set) и будущего редактора SDK (G7)
struct component_field
{
    shared_str name;
    shared_str value; // текстом: число или строка
    bool writable{};
};

// net1362: одна на все компоненты (раньше - копия `field` в анонимном пространстве каждого *_component.cpp,
// в unity-сборке Release они сталкивались: C2084)
inline void add_field(xr_vector<component_field>& out, pcstr name, bool writable, pcstr fmt, ...)
{
    string256 v;
    va_list args;
    va_start(args, fmt);
    vsnprintf(v, sizeof(v), fmt, args);
    va_end(args);
    out.push_back({shared_str(name), shared_str(v), writable});
}

class IComponent
{
public:
    virtual ~IComponent() = default;
    virtual pcstr name() const = 0;
    virtual u16 version() const { return 1; } // для сохранения по блокам (G2.3)
    virtual bool wants_update() const { return false; }

    virtual void on_spawn(CGameObject& owner) {}
    virtual void on_update(CGameObject& owner) {}
    virtual void on_destroy(CGameObject& owner) {}
    virtual void on_event(CGameObject& owner, const component_event& e) {} // net1227

    // net1231: рефлексия полей; set_field - false, если поля нет или оно только для чтения
    virtual void get_fields(xr_vector<component_field>& out) const {}
    virtual bool set_field(pcstr field, pcstr value) { return false; }

    // net1227 (G2.3): состояние компонента в сейве; блок пишется, если хоть один компонент save_relevant
    virtual bool save_relevant() const { return false; }
    virtual void save(NET_Packet& packet) {}
    virtual void load(IReader& reader, u16 saved_version) {} // saved_version - версия при записи
};

// фабрика компонента: owner - объект, section - его секция; поля читаются как `<name>.<поле>`
using component_factory = IComponent* (*)(CGameObject& owner, const shared_str& section);
void register_component(pcstr name, component_factory factory);

class component_list;
// net1230 (G2.7): компоненты-фасады от класса объекта (item - CInventoryItem, hud_item - CHudItem): тот же доступ, что у
// будущих вырезанных компонентов; код пока в классах - перенос по одному без изменения поведения
void add_class_components(CGameObject& owner, component_list& list);

class XRGAMEPLAY_API component_list
{
public:
    ~component_list();
    // собрать по строке `components` секции; false - строки нет (список не нужен).
    // net1228 (G2.6): `blueprint = bp_x` в секции объекта - компоненты и их поля берутся из секции блюпринта
    // (configs/blueprints/*.ltx); без неё - из своей секции (ltx-наследование работает в обоих случаях)
    bool build(CGameObject& owner, const shared_str& section);
    const shared_str& blueprint() const { return m_blueprint; } // пусто - без блюпринта
    void add(IComponent* c); // net1230: компонент от класса (фасад), до компонентов из данных
    void spawn(CGameObject& owner);
    void update(CGameObject& owner);
    void destroy(CGameObject& owner);
    void dispatch(CGameObject& owner, const component_event& e); // net1227
    bool save_relevant() const; // net1227
    void save(NET_Packet& packet);
    void load(IReader& reader); // нет метки блока - ничего не читает

    IComponent* find(pcstr name) const;
    template <class T>
    T* find() const
    {
        for (IComponent* c : m_items)
            if (T* t = dynamic_cast<T*>(c))
                return t;
        return nullptr;
    }
    const xr_vector<IComponent*>& items() const { return m_items; }

private:
    xr_vector<IComponent*> m_items;
    xr_vector<IComponent*> m_update; // wants_update
    shared_str m_blueprint; // net1228
};
} // namespace gameplay
