// net244 (P2.3): мир Jolt рядом с миром ODE. См. PHJoltWorld.h.
#include "StdAfx.h"
#include "PHJoltWorld.h"
#include "PHSimpleCharacter.h"
#include "PHJoltShell.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "PHWorld.h"
#include "ExtendedGeom.h"
#include "IPhysicsShellHolder.h" // net251: имя объекта в логе колбэка
#include "params.h" // net252: object_damage_factor

dxGeomUserData* CPHSimpleCharacter::jolt_geom_data() const { return PHRetrieveGeomUserData(m_wheel); }
#include "console_vars.h"
#include "jolt/LevelStatic.h"

#include "xrCDB/xr_area.h"
#include "xrCore/frame_census.h"

#include <chrono>

namespace
{
std::unique_ptr<CPHJoltWorld> g_jolt_world;
bool g_backend_jolt = false;

// Ключ командной строки целиком: -ph_jolt не должен срабатывать на -ph_jolt_static
bool has_key(pcstr key)
{
    const size_t n = xr_strlen(key);
    for (pcstr p = strstr(Core.Params, key); p; p = strstr(p + 1, key))
    {
        const bool starts = p == Core.Params || p[-1] == ' ' || p[-1] == '\t';
        const bool ends = p[n] == 0 || p[n] == ' ' || p[n] == '\t';
        if (starts && ends)
            return true;
    }
    return false;
}

const SGameMtl* game_material(u16 idx) { return idx < GMLib.CountMaterial() ? GMLib.GetMaterialByIdx(idx) : nullptr; }

float ms_since(std::chrono::steady_clock::time_point t0)
{
    return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
}
} // namespace

CPHJoltWorld* ph_jolt_world() { return g_jolt_world.get(); }
bool ph_backend_jolt() { return g_backend_jolt; }

void ph_jolt_world_create(CObjectSpace& object_space, float gravity)
{
    g_jolt_world.reset();
    g_backend_jolt = ph_console::ph_backend == ph_console::backend_jolt || has_key("-ph_jolt");
    // net248: актёру на CharacterVirtual нужен мир со статикой и при ph_backend ode
    const bool actor_move = ph_console::ph_actor_move != 0;
    if (!g_backend_jolt && !actor_move)
        return;
    auto world = std::make_unique<CPHJoltWorld>();
    if (!world->Create(object_space, gravity))
    {
        Msg("! [ph] backend jolt: level static failed - physics stays on ODE");
        g_backend_jolt = false;
        return;
    }
    if (!g_backend_jolt)
        Msg("* [ph] jolt world for the actor (ph_actor_move 1), items stay on ODE");
    g_jolt_world = std::move(world);
}

void ph_jolt_character_add(CPHSimpleCharacter* character)
{
    if (g_jolt_world)
        g_jolt_world->AddCharacter(character);
}

void ph_jolt_character_remove(CPHSimpleCharacter* character)
{
    if (g_jolt_world)
        g_jolt_world->RemoveCharacter(character);
}

void ph_jolt_world_destroy()
{
    g_jolt_world.reset();
    g_backend_jolt = false;
}

CPHJoltWorld::~CPHJoltWorld()
{
    // net248: персонажи CharacterVirtual держат мир - отдать их до разрушения мира
    for (auto& [character, proxy] : m_proxies)
        character->OnJoltWorldDestroy();
    if (m_world)
        Msg("* [ph] backend jolt: world destroyed - %llu steps, %.1f us per step, proxies left %u, peak %u, "
            "shells left %u, peak %u, peak active bodies %u, static contact callbacks %llu, object callbacks %llu (pass through %llu), impacts on characters %llu",
            (unsigned long long)m_steps, m_steps ? double(m_step_ns) / double(m_steps) / 1000.0 : 0.0,
            u32(m_proxies.size()), m_peak_proxies, u32(m_shells.size()), m_peak_shells, m_peak_active,
            (unsigned long long)m_static_contacts_total, (unsigned long long)m_object_callbacks_total,
            (unsigned long long)m_callback_rejects, (unsigned long long)m_impacts_total);
}

bool CPHJoltWorld::Create(CObjectSpace& object_space, float gravity)
{
    ZoneScoped;
    const auto t0 = std::chrono::steady_clock::now();
    ph::WorldDesc desc;
    desc.gravity.set(0.f, -gravity, 0.f);
    m_world = ph::create_jolt_world(desc);

    const CDB::MODEL& model = *object_space.GetStaticModel();
    const bool use_cache = !strstr(Core.Params, "-no_cdb_cache");
    string_path cache;
    strconcat(cache, "cdb_cache" DELIMITER, FS.get_path("$level$")->m_Add, "jolt_static.bin");
    FS.update_path(cache, "$app_data_root$", cache);
    const ph::LevelStaticInfo info = ph::add_level_static(*m_world, model.get_verts(), u32(model.get_verts_count()),
        model.get_tris(), u32(model.get_tris_count()), use_cache ? cache : nullptr);
    if (!info.body.valid())
        return false;
    m_static = info.body;
    m_object_space = &object_space;
    m_world->set_contact_hook(&CPHJoltWorld::OnContact, this);
    m_world->step(fixed_step); // дерево широкой фазы
    Msg("* [ph] backend jolt: static %zu tris, %u materials, %s %.0f ms (key %.0f ms), total %.0f ms",
        size_t(model.get_tris_count()), info.materials, info.from_cache ? "cache" : "build", info.build_ms,
        info.key_ms, ms_since(t0));
    return true;
}

void CPHJoltWorld::AddCharacter(CPHSimpleCharacter* character)
{
    m_proxies.emplace(character, Proxy{});
    m_peak_proxies = std::max(m_peak_proxies, u32(m_proxies.size()));
}

void CPHJoltWorld::RemoveCharacter(CPHSimpleCharacter* character)
{
    const auto it = m_proxies.find(character);
    if (it == m_proxies.end())
        return;
    if (it->second.body.valid())
        m_world->destroy_body(it->second.body);
    m_proxies.erase(it);
}

ph::BodyId CPHJoltWorld::ProxyBody(const CPHSimpleCharacter* character) const
{
    const auto it = m_proxies.find(const_cast<CPHSimpleCharacter*>(character));
    return it != m_proxies.end() ? it->second.body : ph::BodyId{};
}

CDB::TRI* CPHJoltWorld::StaticTri(u32 index) const
{
    if (!m_object_space || index >= u32(m_object_space->GetStaticModel()->get_tris_count()))
        return nullptr;
    return m_object_space->GetStaticTris() + index;
}

void CPHJoltWorld::SyncProxy(CPHSimpleCharacter* character, Proxy& proxy, float dt)
{
    if (!character->b_exist)
        return;
    float radius, half_height;
    character->jolt_capsule(radius, half_height);
    Fvector center;
    character->get_body_position(center);
    center.y += half_height;
    if (!_valid(center))
        return;

    // размеры поменялись (присел, встал) - капсулу пересоздаём
    if (proxy.body.valid() && (!fsimilar(proxy.radius, radius) || !fsimilar(proxy.half_height, half_height)))
    {
        m_world->destroy_body(proxy.body);
        proxy.body = {};
    }
    if (!proxy.body.valid())
    {
        ph::BodyDesc d;
        d.shape = ph::ShapeType::capsule;
        d.radius = radius;
        d.half_height = std::max(half_height, 0.01f);
        d.position = center;
        d.kinematic = true;
        d.mass = 80.f;
        // net246: материал и данные контакта - персонажа (колесо): колбэки предметов видят
        // его как у ODE (ExitContactCallback гранаты узнаёт бросившего)
        ph::GeomData* data = character->jolt_geom_data();
        d.material = data ? data->material : u16(-1);
        d.user = u64(reinterpret_cast<uintptr_t>(data));
        proxy.body = m_world->create_body(d);
        proxy.radius = radius;
        proxy.half_height = half_height;
        return;
    }
    m_world->move_kinematic(proxy.body, center, Fquaternion{0.f, 0.f, 0.f, 1.f}, dt);
}

void CPHJoltWorld::OnContact(ph::ContactEvent& e, void* user) { static_cast<CPHJoltWorld*>(user)->Decide(e); }

// Решение по контакту - как у ODE (CollideIntoGroup): трение - произведение трений материалов,
// отскок - если оба материала упругие, проходимая статика (кусты) - насквозь; затем колбэки
// объектов (могут отменить контакт или поменять трение), последствия со статикой - в очередь.
// Зовётся из шага Jolt (решатель однопоточный).
void CPHJoltWorld::Decide(ph::ContactEvent& e)
{
    SGameMtl* m1 = const_cast<SGameMtl*>(game_material(e.material1));
    SGameMtl* m2 = const_cast<SGameMtl*>(game_material(e.material2));
    const bool tri1 = e.triangle1 != u32(-1), tri2 = e.triangle2 != u32(-1);
    if ((tri1 && m1 && m1->Flags.test(SGameMtl::flPassable)) || (tri2 && m2 && m2->Flags.test(SGameMtl::flPassable)))
    {
        e.accept = false;
        return;
    }
    e.friction = (m1 ? m1->fPHFriction : 1.f) * (m2 ? m2->fPHFriction : 1.f);
    if (m1 && m2 && m1->Flags.test(SGameMtl::flBounceable) && m2->Flags.test(SGameMtl::flBounceable))
        e.restitution = std::min(m1->fPHBouncing, m2->fPHBouncing);
    else
        e.restitution = 0.f;

    auto* d1 = reinterpret_cast<ph::GeomData*>(uintptr_t(e.user1));
    auto* d2 = reinterpret_cast<ph::GeomData*>(uintptr_t(e.user2));
    if (!d1 && !d2)
        return;

    // нормаль ODE - от второго тела к первому, у Jolt - от первого ко второму
    ph::JoltContact jc;
    jc.data1 = d1;
    jc.data2 = d2;
    jc.position = e.position;
    jc.normal = Fvector().invert(e.normal);
    jc.depth = e.depth;
    jc.friction = e.friction;

    // колбэки - только у предметов Jolt (ph_object нет): у персонажа ODE они ждут dContact
    const bool cb1 = d1 && !d1->ph_object && d1->object_callbacks;
    const bool cb2 = d2 && !d2->ph_object && d2->object_callbacks;
    if (cb1 || cb2)
    {
        SGameMtl* cm1 = m1 ? m1 : GMLib.GetMaterialByIdx(0);
        SGameMtl* cm2 = m2 ? m2 : GMLib.GetMaterialByIdx(0);
        bool do_collide = true;
        ph::Contact contact(&jc);
        if (cb2)
            d2->object_callbacks->Call(do_collide, false, contact, cm1, cm2);
        if (cb1)
            d1->object_callbacks->Call(do_collide, true, contact, cm1, cm2);
        ++m_callback_calls;
        if (!do_collide)
            ++m_callback_rejects;
        // net251: первые вызовы - в лог (прогон net246-net250: object callbacks 0 - то ли
        // никто не бросал, то ли колбэк не доходит)
        if (m_callback_logged < 8)
        {
            ++m_callback_logged;
            const auto name = [](ph::GeomData* d) -> pcstr {
                return d && d->ph_ref_object ? d->ph_ref_object->ObjectName() : (d ? "?" : "static");
            };
            Msg("~ [ph] jolt object callback: [%s] vs [%s] - %s", name(d1), name(d2),
                do_collide ? "collide" : "pass through");
        }
        if (!do_collide)
        {
            e.accept = false;
            return;
        }
        e.friction = jc.friction;
    }

    if (e.added)
        NoteImpact(e, d1, d2); // net252

    // предмет о статику: колбэк треугольника (ContactShotMark) - после шага
    const auto queue_static = [&](ph::GeomData* data, u32 tri, const Fvector& normal, const Fvector& vel, float mass) {
        if (!data || data->ph_object || !data->callback || m_static_contacts.size() >= 512)
            return;
        StaticContact sc;
        sc.data = data;
        sc.triangle = tri;
        sc.contact = jc;
        sc.contact.data1 = data;
        sc.contact.data2 = nullptr;
        sc.contact.normal = normal; // от статики к предмету
        sc.contact.vel_cret = _abs(vel.dotproduct(normal)) * _sqrt(mass);
        m_static_contacts.push_back(sc);
    };
    if (tri2 && d1)
        queue_static(d1, e.triangle2, jc.normal, e.velocity1, e.mass1);
    else if (tri1 && d2)
        queue_static(d2, e.triangle1, e.normal, e.velocity2, e.mass2);
}

// net252: предмет Jolt ударил персонажа (его капсулу-прокси). Энергия удара - как у ODE в
// CPHSimpleCharacter::UpdateDynamicDamage (скорость по нормали, массы, множители урона), толчок -
// импульс при неупругом ударе с приведённой массой. Только начало касания: лежащий рядом ящик
// не бьёт каждый шаг.
void CPHJoltWorld::NoteImpact(const ph::ContactEvent& e, ph::GeomData* d1, ph::GeomData* d2)
{
    const auto character_of = [](ph::GeomData* d) -> CPHSimpleCharacter* {
        if (!d || !d->ph_object || d->ph_object->CastType() != CPHObject::tpCharacter)
            return nullptr;
        return static_cast<CPHSimpleCharacter*>(d->ph_object);
    };
    CPHSimpleCharacter* ch = character_of(d1);
    ph::GeomData* obj = d2;
    float obj_mass = e.mass2;
    Fvector v_ch = e.velocity1, v_obj = e.velocity2;
    u16 obj_material = e.material2;
    Fvector n = e.normal; // от первого ко второму; нужна - от предмета к персонажу
    n.invert();
    if (!ch)
    {
        ch = character_of(d2);
        obj = d1;
        obj_mass = e.mass1;
        v_ch = e.velocity2;
        v_obj = e.velocity1;
        obj_material = e.material1;
        n = e.normal;
    }
    if (!ch || !obj || obj->ph_object || obj_mass <= 0.f || !ch->b_exist || !m_world)
        return;
    const float approach = Fvector().sub(v_obj, v_ch).dotproduct(n); // предмет догоняет персонажа
    if (approach < 2.f || m_impacts.size() >= 64)
        return;
    const float m_ch = std::max(ch->Mass(), 1.f);
    const float vc = v_ch.dotproduct(n), vo = v_obj.dotproduct(n);
    if (vo < 1.f) // бьёт летящий предмет; сам персонаж, толкнув лежащий ящик, не ушибается
        return;
    const float k_self = vc * vc * m_ch * 0.5f, k_obj = vo * vo * obj_mass * 0.5f;
    const float p = vc * m_ch + vo * obj_mass;
    const float kk = p * p / (m_ch + obj_mass) * 0.5f;
    const float accepted = k_self * ch->CollisionDamageFactor() + k_obj * object_damage_factor - kk;
    const SGameMtl* mtl = game_material(obj_material);
    const float speed = accepted > 0.f ? _sqrt(accepted / m_ch * 2.f) * (mtl ? mtl->fBounceDamageFactor : 1.f) : 0.f;
    CharacterImpact im;
    im.character = ch;
    im.object = obj;
    im.speed = speed;
    im.position = e.position;
    im.dir = n;
    im.impulse = std::min(approach * m_ch * obj_mass / (m_ch + obj_mass), 8.f * m_ch);
    m_impacts.push_back(im);
}

void CPHJoltWorld::RunConsequences()
{
    // net252: удары по персонажам - игре (урон, толчок)
    if (!m_impacts.empty())
    {
        CharacterImpactFun* fn = ph_world ? ph_world->character_impact_callback() : nullptr;
        for (const CharacterImpact& im : m_impacts)
        {
            IPhysicsShellHolder* who = im.character->PhysicsRefObject();
            if (fn && who && im.object->ph_ref_object)
                fn(who, im.object->ph_ref_object, im.speed, im.position, im.dir, im.impulse);
        }
        m_impacts_total += m_impacts.size();
        m_impacts.clear();
    }
    if (m_static_contacts.empty())
        return;
    CDB::TRI* tris = m_object_space ? m_object_space->GetStaticTris() : nullptr;
    const u32 tri_count = m_object_space ? u32(m_object_space->GetStaticModel()->get_tris_count()) : 0;
    for (StaticContact& sc : m_static_contacts)
    {
        if (!tris || sc.triangle >= tri_count || !sc.data->callback)
            continue;
        ph::ContactGeom geom(&sc.contact);
        sc.data->callback(tris + sc.triangle, geom);
    }
    m_static_contacts_total += m_static_contacts.size();
    m_static_contacts.clear();
}

void CPHJoltWorld::AddShell(CJoltShell* shell)
{
    if (std::find(m_shells.begin(), m_shells.end(), shell) == m_shells.end())
        m_shells.push_back(shell);
    m_peak_shells = std::max(m_peak_shells, u32(m_shells.size()));
}

void CPHJoltWorld::RemoveShell(CJoltShell* shell)
{
    const auto it = std::find(m_shells.begin(), m_shells.end(), shell);
    if (it != m_shells.end())
    {
        *it = m_shells.back();
        m_shells.pop_back();
    }
}

void CPHJoltWorld::Step(float dt)
{
    for (auto& [character, proxy] : m_proxies)
        SyncProxy(character, proxy, dt);
    m_shells_step = m_shells;
    for (CJoltShell* shell : m_shells_step)
        shell->Root().BeforeStep(dt);
    m_callback_calls = 0;
    StepWorld(dt);
    m_object_callbacks_total += m_callback_calls;
    RunConsequences();
    m_shells_step = m_shells;
    for (CJoltShell* shell : m_shells_step)
    {
        // оболочку могли убрать колбэком предыдущей (on_physics_disable) - проверка по списку
        if (std::find(m_shells.begin(), m_shells.end(), shell) != m_shells.end())
            shell->Root().AfterStep();
    }
}

void CPHJoltWorld::StepWorld(float dt)
{
    const auto t0 = std::chrono::steady_clock::now();
    m_world->step(dt);
    const u64 ns = u64(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
    ++m_steps;
    m_step_ns += ns;
    const ph::WorldStats s = m_world->stats();
    m_peak_active = std::max(m_peak_active, s.active_bodies);
    if (frame_census::enabled())
    {
        frame_census::add_time("ph", "jolt_step", ns);
        frame_census::add_count("ph", "jolt_bodies", s.bodies);
        frame_census::add_count("ph", "jolt_active", s.active_bodies);
        frame_census::add_count("ph", "jolt_proxies", u64(m_proxies.size()));
        frame_census::add_count("ph", "jolt_shells", u64(m_shells.size()));
        frame_census::add_count("ph", "jolt_static_contacts", u64(m_static_contacts.size()));
        frame_census::add_count("ph", "jolt_contacts", s.contact_events);
    }
}
