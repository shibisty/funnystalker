// net244 (P2.3): мир Jolt рядом с миром ODE. См. PHJoltWorld.h.
#include "StdAfx.h"
#include "PHJoltWorld.h"
#include "IPHCapture.h" // net282
#include "PHSimpleCharacter.h"
#include "PHJoltShell.h"
#include "Engine/xrEngine/materials/GameMtlLib.h"
#include "PHWorld.h"
#include "PhysicsGeomData.h" // net743: было ExtendedGeom.h (ODE)
#include "IPhysicsShellHolder.h" // net251: имя объекта в логе колбэка
#include "params.h" // net252: object_damage_factor

// net324: без ODE - данные персонажа m_jdata (WheelData)
dxGeomUserData* CPHSimpleCharacter::jolt_geom_data() const { return WheelData(); }
#include "console_vars.h"
#include "jolt/LevelStatic.h"

#include "Engine/xrEngine/xr_area.h"
#include "Core/xrCore/frame_census.h"
#include "Engine/xrEngine/world/World.h" // net373: ветер мира
#include "Core/xrCore/Threading/TaskManager.hpp" // net402
#include "Core/xrCore/Threading/ParallelFor.hpp" // net409
#include "ParticleRays.h" // net409

#include <chrono>
#include <thread> // net402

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

// net299: тело Jolt для бокса камеры - как cammera_shell_collide_callback_common у ODE: проходимое
// насквозь, свой объект, чужой актёр и отказавшиеся (IsCollideWithActorCamera) не в счёт; персонажи
// (ph_object) - у оболочки камеры ODE
bool camera_sees(const ph::IWorld::BodyContact& c, IPhysicsShellHolder* actor)
{
    const SGameMtl* m = game_material(c.material);
    if (m && m->Flags.test(SGameMtl::flPassable))
        return false;
    const auto* d = reinterpret_cast<const ph::GeomData*>(uintptr_t(c.user));
    if (!d)
        return true;
    if (d->ph_object)
        return false;
    IPhysicsShellHolder* o = d->ph_ref_object;
    if (!o)
        return true;
    return o != actor && o->IsCollideWithActorCamera() && !o->IsActor();
}

// net300: метка данных тела-бокса статической оболочки (GeomData::callback_data)
char static_box_tag;

// net402 (T2): колбэки контакта «после шага» (ph_contact_callback_after_step). Пишут при загрузке
// модулей (статические переменные файлов), читают потоки решателя - список не меняется во время шага
struct AfterStepCallback
{
    ObjectContactCallbackFun* callback;
    bool no_collide;
};
struct AfterStepCallbacks
{
    AfterStepCallback items[32];
    std::atomic<u32> count{0}; // запись - главный поток вне шага; элемент пишется до count
};
AfterStepCallbacks& after_step_callbacks()
{
    static AfterStepCallbacks list;
    return list;
}

// net402: задачи шага Jolt - на xrJobs. Поток шага (главный) - тоже работник пула
void jobs_dispatch(void (*fn)(void*), void* arg, void* /*ctx*/)
{
    TaskScheduler->AddTask([fn, arg] { fn(arg); });
}
void jobs_help(void* /*ctx*/)
{
    if (!TaskScheduler || !TaskScheduler->ExecuteOneTask())
        std::this_thread::yield();
}

constexpr float camera_skin = 0.02f; // как у ODE: касание - глубже camera_collision_sckin_depth / 2

float ms_since(std::chrono::steady_clock::time_point t0)
{
    return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t0).count();
}
} // namespace

CPHJoltWorld* ph_jolt_world() { return g_jolt_world.get(); }

// net409 (F3, doc/fx_plan.md): лучи частиц событий пачкой; большие пачки - на xrJobs (запросы Jolt читают мир)
bool ph_particle_rays(const ph_particle_ray* rays, ph_particle_hit* hits, u32 count)
{
    CPHJoltWorld* jw = g_jolt_world.get();
    if (!jw)
        return false;
    const ph::IWorld& world = jw->World();
    const auto cast = [&](u32 i) {
        ph::RayHit h;
        ph_particle_hit& out = hits[i];
        out.hit = world.ray_particle(rays[i].from, rays[i].dir, rays[i].range, h);
        if (!out.hit)
            return;
        out.point = h.point;
        out.normal = h.normal;
        out.distance = h.distance;
        out.triangle = h.triangle;
        out.material = h.material;
        const auto* data = reinterpret_cast<const ph::GeomData*>(uintptr_t(h.user));
        out.object = data ? data->ph_ref_object : nullptr;
    };
    const u64 t0 = frame_census::enabled() ? frame_census::now_ns() : 0;
    if (count >= ph_particle_rays_parallel && TaskScheduler)
        xr_parallel_for(TaskRange<u32>(0, count), [&](const TaskRange<u32>& range) {
            for (u32 i = range.begin(); i != range.end(); ++i)
                cast(i);
        });
    else
        for (u32 i = 0; i < count; ++i)
            cast(i);
    if (t0)
    {
        frame_census::add_time("fx", "rays", frame_census::now_ns() - t0);
        frame_census::add_count("fx", "ray_count", count);
    }
    return true;
}
bool ph_backend_jolt() { return g_backend_jolt; }

void ph_jolt_world_create(CObjectSpace& object_space, float gravity)
{
    g_jolt_world.reset();
    // net284 (P7): Jolt по умолчанию; -ph_ode - всё на ODE, как в оригинале (мира Jolt нет:
    // и актёр, и НПС - персонажи ODE)
    // net740 (P9.3): ODE убран - Jolt всегда; ключи -ph_ode и -ph_char_ode больше ничего не делают
    g_backend_jolt = true;
    if (has_key("-ph_ode") || has_key("-ph_char_ode"))
        Msg("! [ph] -ph_ode / -ph_char_ode removed (net740): physics is Jolt only");
    auto world = std::make_unique<CPHJoltWorld>();
    if (!world->Create(object_space, gravity))
    {
        Msg("! [ph] backend jolt: level static failed");
        FATAL("[ph] Jolt world not created (level static failed) - no ODE fallback since net740");
    }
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

// net278 (P4, замер): движение НПС. Сводка раз в 10 с (первые 30): TryPosition и провалы,
// шаги под физикой ODE, прыжки; и главное - сколько раз НПС после удачного TryPosition стоит
// внутри тела Jolt (предмет, труп, дверь): персонаж ODE тел Jolt не видит и идёт сквозь них
namespace
{
struct NpcCensus
{
    u64 tries{}, fails{}, substeps{}, ns{}, max_ns{}, phys_steps{}, jumps{};
    u64 checks{}, inside_dynamic{}, inside_kinematic{};
    u64 jolt_tries{}, jolt_blocked{}, jolt_steps{}; // net279
    u64 jolt_jumps{}; // net281
    u64 static_checks{}, static_in[3]{}; // net287: капсула НПС в статике (ai, set, step)
    xr_map<const void*, u64> static_last; // net287: проверка персонажа не чаще 4 раз в секунду на место
    u32 jolt_characters{}; // net279: создано капсул за всё время (не сбрасывается)
    xr_map<shared_str, u32> objects, npcs; // сквозь что и кто
    xr_set<const void*> phys_npcs;
    u64 last_step{};
    u32 reports{};
};
NpcCensus g_npc;

pcstr census_name(const IPhysicsShellHolder* o) { return o ? o->ObjectName() : "?"; }
} // namespace

void ph_npc_census_try(CPHSimpleCharacter* character, bool ok, u32 substeps, u64 ns)
{
    ++g_npc.tries;
    g_npc.fails += ok ? 0 : 1;
    g_npc.substeps += substeps;
    g_npc.ns += ns;
    g_npc.max_ns = std::max(g_npc.max_ns, ns);
    if (!ok || !g_jolt_world || !character->b_exist)
        return;
    ph_npc_census_static(character, 0, nullptr); // net287
    float radius, half_height;
    character->jolt_capsule(radius, half_height);
    Fvector center;
    character->get_body_position(center);
    center.y += half_height;
    ph::IWorld::Overlap hits[8];
    const u32 n = g_jolt_world->World().overlap_capsule(center, radius * 0.9f, half_height, {}, hits, 8);
    ++g_npc.checks;
    bool any = false;
    for (u32 i = 0; i < n; ++i)
    {
        auto* d = reinterpret_cast<ph::GeomData*>(uintptr_t(hits[i].user));
        if (!d || d->ph_object) // не предмет Jolt (персонаж ODE)
            continue;
        any = true;
        (hits[i].kinematic ? g_npc.inside_kinematic : g_npc.inside_dynamic) += 1;
        if (g_npc.objects.size() < 64 || g_npc.objects.count(d->ph_ref_object ? d->ph_ref_object->ObjectName() : "?"))
            ++g_npc.objects[census_name(d->ph_ref_object)];
    }
    if (any && g_npc.npcs.size() < 64)
        ++g_npc.npcs[census_name(character->PhysicsRefObject())];
}

// net287: НПС «ходят сквозь объекты» (прогон net286: двое в опоре моста). TryPosition статику
// не видит - как у ODE (step_single); путь ведёт ИИ по сетке. Замер: после хода (ai - TryPosition
// хоста, set - позиция задана снаружи: у клиента с сервера, телепорт, step - шаг капсулы Jolt под физикой) капсула НПС
// (радиус x0.8) пересекает статику глубже 5 см - сколько и где
void ph_npc_census_static(CPHSimpleCharacter* character, u8 where, const Fvector* feet)
{
    if (!g_jolt_world || !character->b_exist || where > 2)
        return;
    const u64 now = u64(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
    u64& last = g_npc.static_last[(const char*)character + where];
    if (now - last < 250)
        return;
    last = now;
    float radius, half_height;
    character->jolt_capsule(radius, half_height);
    Fvector center;
    if (feet)
        center.set(feet->x, feet->y + radius + half_height, feet->z);
    else
    {
        character->get_body_position(center);
        center.y += half_height;
    }
    ++g_npc.static_checks;
    ph::IWorld::BodyContact c;
    if (!g_jolt_world->World().collide_capsule_static(center, radius * 0.8f, half_height, c) || c.depth < 0.05f)
        return;
    const SGameMtl* mtl = GMLib.GetMaterialByIdx(c.material);
    if (mtl && mtl->Flags.test(SGameMtl::flPassable))
        return;
    ++g_npc.static_in[where];
    static u32 s_logged = 0;
    if (s_logged < 32)
    {
        ++s_logged;
        static const pcstr names[3] = {"ai", "set", "step"};
        DiagMsg("~ [ph] npc in static (%s): [%s] depth %.2f m, %s n(%.2f %.2f %.2f) at (%.2f %.2f %.2f)", names[where],
            census_name(character->PhysicsRefObject()), c.depth, mtl ? mtl->m_Name.c_str() : "?", c.normal.x,
            c.normal.y, c.normal.z, center.x, center.y - radius * 0.8f - half_height, center.z);
    }
}

void ph_npc_census_phys_step(CPHSimpleCharacter* character)
{
    ++g_npc.phys_steps;
    if (g_npc.phys_npcs.size() < 512)
        g_npc.phys_npcs.insert(character);
}

void ph_npc_census_jump() { ++g_npc.jumps; }
void ph_npc_census_jolt_character() { ++g_npc.jolt_characters; }
void ph_npc_census_jolt_try(bool blocked)
{
    ++g_npc.jolt_tries;
    g_npc.jolt_blocked += blocked ? 1 : 0;
}
void ph_npc_census_jolt_step() { ++g_npc.jolt_steps; }
void ph_npc_census_jolt_jump() { ++g_npc.jolt_jumps; }

static void report_npc_census(u64 steps)
{
    if (g_npc.reports >= 30 || steps - g_npc.last_step < 1000)
        return;
    g_npc.last_step = steps;
    if (!g_npc.tries && !g_npc.phys_steps && !g_npc.jolt_steps)
        return;
    ++g_npc.reports;
    const auto top = [](const xr_map<shared_str, u32>& m, string512& out) {
        xr_vector<std::pair<u32, pcstr>> v;
        for (const auto& [name, count] : m)
            v.emplace_back(count, name.c_str());
        std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        out[0] = 0;
        for (size_t i = 0; i < v.size() && i < 5; ++i)
        {
            string64 item;
            xr_sprintf(item, "%s%s %u", i ? ", " : "", v[i].second, v[i].first);
            xr_strcat(out, sizeof(string512), item);
        }
    };
    string512 objects, npcs;
    top(g_npc.objects, objects);
    top(g_npc.npcs, npcs);
    DiagMsg("~ [ph] npc move 10s: try %llu (fail %llu), substeps %.1f, %.1f us (max %.0f); physics steps %llu (%u npc), "
        "jumps %llu; inside jolt bodies %llu of %llu (dynamic %llu, kinematic %llu) - [%s] by [%s]; jolt: try %llu "
        "(blocked %llu), steps %llu, jumps %llu, capsules %u",
        (unsigned long long)g_npc.tries, (unsigned long long)g_npc.fails,
        g_npc.tries ? double(g_npc.substeps) / double(g_npc.tries) : 0.0,
        g_npc.tries ? double(g_npc.ns) / double(g_npc.tries) / 1000.0 : 0.0, double(g_npc.max_ns) / 1000.0,
        (unsigned long long)g_npc.phys_steps, u32(g_npc.phys_npcs.size()), (unsigned long long)g_npc.jumps,
        (unsigned long long)(g_npc.inside_dynamic + g_npc.inside_kinematic), (unsigned long long)g_npc.checks,
        (unsigned long long)g_npc.inside_dynamic, (unsigned long long)g_npc.inside_kinematic, objects, npcs,
        (unsigned long long)g_npc.jolt_tries, (unsigned long long)g_npc.jolt_blocked,
        (unsigned long long)g_npc.jolt_steps, (unsigned long long)g_npc.jolt_jumps, g_npc.jolt_characters);
    DiagMsg("~ [ph] npc in static 10s: ai %llu, set %llu, step %llu of %llu checks", (unsigned long long)g_npc.static_in[0],
        (unsigned long long)g_npc.static_in[1], (unsigned long long)g_npc.static_in[2],
        (unsigned long long)g_npc.static_checks);
    const u32 reports = g_npc.reports;
    const u64 last = g_npc.last_step;
    const u32 characters = g_npc.jolt_characters;
    g_npc = NpcCensus{};
    g_npc.reports = reports;
    g_npc.last_step = last;
    g_npc.jolt_characters = characters;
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
            (unsigned long long)m_callback_rejects.load(), (unsigned long long)m_impacts_total);
    if (m_world)
        Msg("* [ph] jolt solver threads: %d (ph_jolt_threads %d, pool from %d active bodies), after-step object callbacks %llu",
            m_jobs_threads_used, m_jobs_threads, m_jobs_min_bodies, (unsigned long long)m_deferred_total);
    // net403: замер A/B (ph_jolt_ab 1): шаги с пулом и те же по нагрузке в один поток
    const auto avg = [](u64 v, u64 n) { return n ? double(v) / double(n) : 0.0; };
    if (m_world && (m_pool_steps || m_one_steps))
        Msg("* [ph] jolt pool steps: %llu on pool %.1f us (%.0f active bodies), %llu on one thread %.1f us (%.0f active "
            "bodies)",
            (unsigned long long)m_pool_steps, avg(m_pool_ns, m_pool_steps) / 1000.0, avg(m_pool_active, m_pool_steps),
            (unsigned long long)m_one_steps, avg(m_one_ns, m_one_steps) / 1000.0, avg(m_one_active, m_one_steps));
    if (m_world && (!m_static_boxes.empty() || m_static_box_hits.load()))
        Msg("* [ph] jolt static boxes (glass): left %u, hits by bodies %llu", u32(m_static_boxes.size()),
            (unsigned long long)m_static_box_hits.load());
    for (auto& [id, data] : m_static_boxes)
        xr_delete(data->object_callbacks);
    if (m_world && (m_senses || m_ladder_touches))
        Msg("* [ph] jolt character sense: %llu queries, passable %llu, slow-down %llu, splash callbacks %llu, "
            "ladder touches %llu (ladders left %u)",
            (unsigned long long)m_senses, (unsigned long long)m_sense_passable, (unsigned long long)m_sense_slow,
            (unsigned long long)m_sense_callbacks, (unsigned long long)m_ladder_touches, u32(m_ladders.size()));
    if (m_world && m_activations)
        Msg("* [ph] jolt activation boxes: %llu, unresolved %llu, %.2f ms total",
            (unsigned long long)m_activations, (unsigned long long)m_activations_unresolved, m_activation_ms);
    if (m_world && (m_camera_pushes || m_camera_vetoes))
        Msg("* [ph] jolt camera: moved %llu frames, not resolved %llu",
            (unsigned long long)m_camera_pushes, (unsigned long long)m_camera_vetoes);
}

// net307 (§2.12, шаг 3): камера актёра целиком на Jolt - оболочка камеры ODE (100 шагов PureStep) не
// нужна. Как у ODE: бокс камеры не входит в статику, тела и персонажей (кроме актёров), у сталкеров
// ещё вертикальный цилиндр камеры (радиус бокса + 0.4, на 0.8 м ниже и 0.3 м вперёд, высота 1.8) -
// камера не влезает в голову соседа. Персонажи - аналитически по их капсулам (прокси Jolt в запросы
// тел не входят), статика и тела - ph::resolve_box
namespace
{
constexpr float camera_cyl_down = 0.8f, camera_cyl_forward = 0.3f, camera_cyl_half = 0.9f;

bool camera_ignores(const ph::IWorld::BodyContact& c, void* ctx)
{
    return c.depth <= camera_skin * 0.5f || !camera_sees(c, static_cast<IPhysicsShellHolder*>(ctx));
}
} // namespace

Fvector CPHJoltWorld::CameraCharacterPush(
    const Fmatrix& box, const Fvector& half, float cyl_radius, IPhysicsShellHolder* actor, bool& touch) const
{
    Fvector push{0.f, 0.f, 0.f};
    const float rb = std::max(half.x, half.y);
    Fvector fwd{box.k.x, 0.f, box.k.z};
    if (fwd.square_magnitude() > EPS_S)
        fwd.normalize();
    else
        fwd.set(0.f, 0.f, 0.f);
    for (const auto& [ch, proxy] : m_proxies)
    {
        if (!ch->b_exist)
            continue;
        IPhysicsShellHolder* o = ch->PhysicsRefObject();
        if (!o || o == actor || o->IsActor() || !o->IsCollideWithActorCamera())
            continue;
        float r, hh;
        ch->jolt_capsule(r, hh);
        const Fvector b = ch->BodyPosition(); // центр шара колеса; ось капсулы - до центра шапки
        const float lo = b.y, hi = b.y + 2.f * hh;
        const Fvector c = Fvector().add(box.c, push);
        // бокс (шар по большему полуразмеру лица) против капсулы
        {
            const Fvector q{b.x, std::clamp(c.y, lo, hi), b.z};
            Fvector d = Fvector().sub(c, q);
            const float dist = d.magnitude();
            const float pen = r + rb - dist;
            if (pen > camera_skin * 0.5f)
            {
                touch = true;
                if (dist > EPS_L)
                    push.mad(d, pen / dist);
                else
                    push.mad(fwd, -pen);
            }
        }
        // сталкер: цилиндр камеры
        if (o->IsStalker() && cyl_radius > 0.f)
        {
            Fvector cc = Fvector().add(box.c, push);
            cc.y -= camera_cyl_down;
            cc.mad(fwd, camera_cyl_forward);
            if (cc.y + camera_cyl_half > lo - r && cc.y - camera_cyl_half < hi + r)
            {
                Fvector h{cc.x - b.x, 0.f, cc.z - b.z};
                const float hd = h.magnitude();
                const float pen = cyl_radius + r - hd;
                if (pen > camera_skin * 0.5f)
                {
                    touch = true;
                    if (hd > EPS_L)
                        push.mad(h, pen / hd);
                    else
                        push.mad(fwd, -pen);
                }
            }
        }
    }
    return push;
}

bool CPHJoltWorld::CameraCollide(
    const Fmatrix& box, const Fvector& half, float cyl_radius, IPhysicsShellHolder* actor, Fvector& shift)
{
    shift.set(0.f, 0.f, 0.f);
    if (!m_world)
        return false;
    bool touch = false;
    Fmatrix b = box;
    b.c.add(CameraCharacterPush(box, half, cyl_radius, actor, touch));
    // стены и тела - после персонажей: сосед не выталкивает камеру в стену
    const ph::ResolveBoxResult r = ph::resolve_box(*m_world, b, half, 1.f, camera_ignores, actor);
    shift.sub(b.c, box.c);
    if (shift.square_magnitude() < EPS_S)
        return false;
    ++m_camera_pushes;
    if (!r.resolved)
        ++m_camera_vetoes;
    if (m_camera_pushes <= 12)
        DiagMsg("~ [ph] jolt camera: shift %.3f (characters %s, walls and bodies %u it%s)", shift.magnitude(),
            touch ? "yes" : "no", r.iterations, r.resolved ? "" : ", not resolved");
    return true;
}

bool CPHJoltWorld::CameraTest(const Fmatrix& box, const Fvector& half, float cyl_radius, IPhysicsShellHolder* actor)
{
    if (!m_world)
        return false;
    ph::IWorld::BodyContact c[16];
    const u32 n = m_world->collide_box(box, half, true, true, c, 16);
    for (u32 i = 0; i < n; ++i)
        if (!camera_ignores(c[i], actor))
            return true;
    bool touch = false;
    CameraCharacterPush(box, half, cyl_radius, actor, touch);
    return touch;
}

ph::BodyId CPHJoltWorld::AddStaticBox(IPhysicsShellHolder* obj, const Fmatrix& xform, const Fvector& half,
    u16 material, ObjectContactCallbackFun* callback)
{
    if (!m_world || !obj)
        return {};
    auto data = std::make_unique<ph::GeomData>();
    data->pushing_neg = data->pushing_b_neg = false;
    data->b_static_colide = true;
    data->neg_tri = data->b_neg_tri = nullptr;
    data->last_pos[0] = data->last_pos[1] = data->last_pos[2] = -std::numeric_limits<float>::infinity();
    data->last_pos[3] = 0.f;
    data->ph_object = nullptr;
    data->ph_ref_object = obj;
    data->material = material;
    data->tri_material = 0;
    data->callback = nullptr;
    data->callback_data = &static_box_tag;
    data->object_callbacks = callback ? xr_new<CObjectContactCallback>(callback) : nullptr;
    data->element_position = 0;
    data->bone_id = u16(-1);
    data->last_aabb_size.set(0.f, 0.f, 0.f);
    data->last_aabb_pos.set(0.f, 0.f, 0.f);

    ph::BodyDesc d;
    d.shape = ph::ShapeType::box;
    d.half_extents.set(std::max(half.x, 0.01f), std::max(half.y, 0.01f), std::max(half.z, 0.01f));
    d.position = xform.c;
    d.rotation = ph::rotation_from_xform(xform);
    d.mass = 0.f; // статичное
    d.material = material;
    d.user = u64(reinterpret_cast<uintptr_t>(data.get()));
    const ph::BodyId id = m_world->create_body(d);
    if (!id.valid())
    {
        xr_delete(data->object_callbacks);
        return {};
    }
    static u32 logged = 0;
    if (logged < 4)
    {
        ++logged;
        DiagMsg("~ [ph] jolt static box: [%s] %.2f x %.2f x %.2f m", obj->ObjectName(), d.half_extents.x * 2.f,
            d.half_extents.y * 2.f, d.half_extents.z * 2.f);
    }
    m_static_boxes.emplace(id.value, std::move(data));
    return id;
}

void CPHJoltWorld::RemoveStaticBox(ph::BodyId id)
{
    const auto it = m_static_boxes.find(id.value);
    if (!m_world || it == m_static_boxes.end())
        return;
    m_world->destroy_body(id);
    m_notify.erase(std::remove(m_notify.begin(), m_notify.end(), it->second->ph_ref_object), m_notify.end());
    xr_delete(it->second->object_callbacks);
    m_static_boxes.erase(it);
}

namespace
{
// net305: касание бокса активации не в счёт - свой объект, персонаж, проходимый материал
bool activation_ignores(const ph::IWorld::BodyContact& c, void* ctx)
{
    const SGameMtl* m = game_material(c.material);
    if (m && m->Flags.test(SGameMtl::flPassable))
        return true;
    const auto* d = reinterpret_cast<const ph::GeomData*>(uintptr_t(c.user));
    if (!d)
        return false;
    if (d->ph_object)
        return true;
    return ctx && d->ph_ref_object == static_cast<IPhysicsShellHolder*>(ctx);
}
} // namespace

bool CPHJoltWorld::ActivationBox(Fmatrix& box, const Fvector& half, IPhysicsShellHolder* self, const char* who)
{
    if (!m_world)
        return false;
    const auto t0 = std::chrono::steady_clock::now();
    // сдвиг не дальше размера бокса (не меньше 1 м): у ODE - скорость, ограниченная размером, за
    // 15 итераций на шаг размера
    const float max_shift = std::max(1.f, 2.f * std::max(half.x, std::max(half.y, half.z)));
    const ph::ResolveBoxResult r = ph::resolve_box(*m_world, box, half, max_shift, activation_ignores, self);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    m_activation_ms += ms;
    ++m_activations;
    if (!r.resolved)
        ++m_activations_unresolved;
    if ((m_activations <= 32 || !r.resolved || ms > 2.) && m_activation_logged++ < 96)
        DiagMsg("~ [ph] jolt activation [%s]: %s, size %.2fx%.2fx%.2f, it %u, shift %.3f, depth %.3f, %.2f ms",
            self ? self->ObjectName() : "?", who, 2.f * half.x, 2.f * half.y, 2.f * half.z, r.iterations,
            r.shift.magnitude(), r.depth, ms);
    return r.resolved;
}

void CPHJoltWorld::AddLadder(IClimableObject* ladder, const Fmatrix& xform, const Fvector& half)
{
    if (!ladder)
        return;
    RemoveLadder(ladder);
    Fbox local;
    local.set(Fvector().invert(half), half);
    Fbox world;
    world.xform(local, xform);
    m_ladders.push_back({ladder, world});
    if (m_ladder_logged++ < 16)
        DiagMsg("~ [ph] jolt ladder: added, box %.2fx%.2fx%.2f at %.1f %.1f %.1f (%u)", 2.f * half.x, 2.f * half.y,
            2.f * half.z, xform.c.x, xform.c.y, xform.c.z, u32(m_ladders.size()));
}

void CPHJoltWorld::RemoveLadder(IClimableObject* ladder)
{
    for (auto it = m_ladders.begin(); it != m_ladders.end(); ++it)
        if (it->ladder == ladder)
        {
            m_ladders.erase(it);
            return;
        }
}

void CPHJoltWorld::LadderTouch(CPHCharacter* character, const Fbox& aabb)
{
    for (const Ladder& l : m_ladders)
        if (l.aabb.intersect(aabb))
        {
            character->SetElevator(l.ladder);
            ++m_ladder_touches;
        }
}

void CPHJoltWorld::Sense(const Fvector& center, float radius, float half_height, const Fvector& velocity, float mass,
    dxGeomUserData* wheel, CharacterSense& out)
{
    out = CharacterSense{};
    if (!m_world)
        return;
    ++m_senses;
    ph::IWorld::BodyContact c[32];
    const u32 n = m_world->collide_capsule_static_hits(center, radius, half_height, c, 32);
    const ph::IWorld::BodyContact* splash = nullptr;
    float passable_depth = -1.f;
    for (u32 i = 0; i < n; ++i)
    {
        const SGameMtl* m = game_material(c[i].material);
        if (!m || c[i].triangle == u32(-1))
            continue;
        const bool passable = m->Flags.test(SGameMtl::flPassable);
        if (passable)
        {
            if (c[i].depth > passable_depth)
            {
                passable_depth = c[i].depth;
                out.passable = c[i].material;
            }
            if (m->Flags.test(SGameMtl::flInjurious))
                out.injurious = c[i].material;
            if (!splash || c[i].position.y > splash->position.y)
                splash = &c[i];
        }
        if (m->Flags.test(SGameMtl::flSlowDown))
        {
            const float recip = 1.f - m->fFlotationFactor;
            if (!out.slow || recip > out.recip_flotation)
            {
                out.recip_flotation = recip;
                out.slow_passable = passable;
            }
            out.level = out.slow ? std::max(out.level, c[i].position.y) : c[i].position.y;
            out.slow = true;
        }
    }
    if (out.passable != u16(-1))
        ++m_sense_passable;
    if (out.slow)
        ++m_sense_slow;
    // брызги и звук шагов по воде (у ODE - колбэк треугольника коллайдера на каждый контакт)
    if (splash && wheel && wheel->callback)
        if (CDB::TRI* tri = StaticTri(splash->triangle))
        {
            ph::JoltContact jc;
            jc.data1 = wheel;
            jc.position = splash->position;
            jc.normal = splash->normal;
            jc.friction = 1.f;
            jc.vel_cret = _abs(velocity.dotproduct(splash->normal)) * _sqrt(mass);
            ph::ContactGeom geom(&jc);
            wheel->callback(tri, geom);
            ++m_sense_callbacks;
        }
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
    Msg("* [ph] backend jolt: static %zu tris (%u facing down - two-sided, net314), %u materials, %s %.0f ms "
        "(key %.0f ms), total %.0f ms",
        size_t(model.get_tris_count()), info.two_sided, info.materials, info.from_cache ? "cache" : "build", info.build_ms,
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

bool ph_contact_callback_after_step(ObjectContactCallbackFun* callback, bool no_collide)
{
    AfterStepCallbacks& list = after_step_callbacks();
    const u32 count = list.count.load(std::memory_order_acquire);
    for (u32 i = 0; i < count; ++i)
        if (list.items[i].callback == callback)
            return true;
    R_ASSERT2(count < std::size(list.items), "ph_contact_callback_after_step: list is full");
    list.items[count] = {callback, no_collide};
    list.count.store(count + 1, std::memory_order_release);
    return true;
}

bool ph_contact_callback_is_after_step(ObjectContactCallbackFun* callback, bool* no_collide)
{
    const AfterStepCallbacks& list = after_step_callbacks();
    const u32 count = list.count.load(std::memory_order_acquire);
    for (u32 i = 0; i < count; ++i)
        if (list.items[i].callback == callback)
        {
            if (no_collide)
                *no_collide = list.items[i].no_collide;
            return true;
        }
    return false;
}

// net402 (T2): пул задач шага - по ph_jolt_threads и ph_jolt_mt_bodies (меняются на лету)
void CPHJoltWorld::UpdateJobs()
{
    const s32 threads = ph_console::ph_jolt_threads, min_bodies = ph_console::ph_jolt_mt_bodies;
    const s32 ab = ph_console::ph_jolt_ab;
    if (threads == m_jobs_threads && min_bodies == m_jobs_min_bodies && ab == m_jobs_ab)
        return;
    m_jobs_threads = threads;
    m_jobs_min_bodies = min_bodies;
    m_jobs_ab = ab;
    // net404: замер A/B - с момента смены настроек (прогон net403: в «пул» попали шаги загрузки до ph_jolt_ab 1)
    m_pool_steps = m_pool_ns = m_pool_active = 0;
    m_one_steps = m_one_ns = m_one_active = 0;
    const u32 workers = TaskScheduler ? u32(TaskScheduler->GetWorkersCount()) : 1;
    // net405: 0 - не больше 8 (стенд net404, 12 потоков: 8 быстрее 12 при любом числе тел)
    const u32 n = threads <= 0 ? std::min(workers, 8u) : std::min(u32(threads), workers);
    static const ph::JobRunner runner{nullptr, &jobs_dispatch, &jobs_help};
    m_world->set_jobs(n >= 2 ? &runner : nullptr, n, u32(std::max(min_bodies, 0)), ab != 0);
    m_jobs_threads_used = n >= 2 ? s32(n) : 1;
    Msg("* [ph] jolt solver: %d thread(s) on xrJobs (ph_jolt_threads %d, %u workers), pool from %d active bodies%s",
        m_jobs_threads_used, threads, workers, min_bodies, ab ? ", A/B: pool and one thread by turns" : "");
}

void CPHJoltWorld::OnContact(ph::ContactEvent& e, void* user) { static_cast<CPHJoltWorld*>(user)->Decide(e); }

// Решение по контакту - как у ODE (CollideIntoGroup): трение - произведение трений материалов,
// отскок - если оба материала упругие, проходимая статика (кусты) - насквозь; затем колбэки
// объектов (могут отменить контакт или поменять трение), последствия со статикой - в очередь.
// Зовётся из шага Jolt. net402 (T2): с потоков решателя, несколько сразу - главный поток ждёт шаг,
// игра стоит. Здесь только чтение и решения; колбэки-последствия (ph_contact_callback_after_step) и
// очереди - после шага на главном потоке (RunConsequences), очереди пополняются под m_queue_lock.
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
    // net289: рэгдолл о статику уровня - трение x ph_rd_friction (net293: в скольжении). Замер
    // net287-288 (ragdoll response, ODE против Jolt, АК ~595 на 94 кг): ODE после падения скользит и катится ещё
    // 0.5-1 с, торможение 2-6 м/с2 - трение по факту 0.1-0.3 от материалов (мягкие контакты,
    // приближение трения ODE); Jolt тормозит честным кулоновым 0.8 x 2g = 15.7 м/с2 и встаёт
    // за 0.2 с. Материалы тела и земли те же - доля трения только у рэгдолла
    {
        const auto* u1 = reinterpret_cast<const ph::GeomData*>(uintptr_t(e.user1));
        const auto* u2 = reinterpret_cast<const ph::GeomData*>(uintptr_t(e.user2));
        const bool rd1 = tri2 && u1 && u1->ragdoll, rd2 = tri1 && u2 && u2->ragdoll;
        if (rd1 || rd2)
        {
            // net293: только в скольжении. С долей на любом ходу рэгдолл не держался на склоне
            // (прогон net292: сбитые с ног уезжали на 12-20 м вниз, на 4-5 м ниже) - у ODE труп
            // на склоне лежит. Касание скользит быстрее 2 м/с - доля ph_rd_friction; медленнее
            // 0.5 м/с - полное трение материалов (трогается и останавливается как раньше)
            const Fvector& v = rd1 ? e.velocity1 : e.velocity2;
            const float vn = v.dotproduct(e.normal);
            const float slide = Fvector().mad(v, e.normal, -vn).magnitude();
            const float k = std::clamp(ph_console::ph_rd_friction, 0.f, 1.f);
            const float t = std::clamp((slide - 0.5f) / 1.5f, 0.f, 1.f);
            e.friction *= 1.f + (k - 1.f) * t;
        }
    }
    if (m1 && m2 && m1->Flags.test(SGameMtl::flBounceable) && m2->Flags.test(SGameMtl::flBounceable))
        e.restitution = std::min(m1->fPHBouncing, m2->fPHBouncing);
    else
        e.restitution = 0.f;

    auto* d1 = reinterpret_cast<ph::GeomData*>(uintptr_t(e.user1));
    auto* d2 = reinterpret_cast<ph::GeomData*>(uintptr_t(e.user2));
    if (!d1 && !d2)
        return;
    // net732: своя упругость тела (брошенная граната - «резиновый мячик»): отскок не меньше её, трение вдвое меньше
    {
        const float b = std::max(d1 ? d1->bounce : 0.f, d2 ? d2->bounce : 0.f);
        if (b > 0.f)
        {
            e.restitution = std::max(e.restitution, b);
            e.friction *= 0.5f;
        }
    }
    // net282: капсула персонажа и то, что он держит захватом, - сквозь (колбэк захвата у ODE)
    if (d1 && d2 && ((d1->ph_object && ph_captured_by(d1->ph_ref_object, d2->ph_ref_object)) ||
                        (d2->ph_object && ph_captured_by(d2->ph_ref_object, d1->ph_ref_object))))
    {
        e.accept = false;
        return;
    }

    // нормаль ODE - от второго тела к первому, у Jolt - от первого ко второму
    ph::JoltContact jc;
    jc.data1 = d1;
    jc.data2 = d2;
    jc.position = e.position;
    jc.normal = Fvector().invert(e.normal);
    jc.depth = e.depth;
    jc.friction = e.friction;
    jc.velocity1 = e.velocity1; // net300
    jc.velocity2 = e.velocity2;
    jc.mass1 = e.mass1;
    jc.mass2 = e.mass2;

    // колбэки - только у предметов Jolt (ph_object нет): у персонажа ODE они ждут dContact
    const bool cb1 = d1 && !d1->ph_object && d1->object_callbacks;
    const bool cb2 = d2 && !d2->ph_object && d2->object_callbacks;
    if (cb1 || cb2)
    {
        SGameMtl* cm1 = m1 ? m1 : GMLib.GetMaterialByIdx(0);
        SGameMtl* cm2 = m2 ? m2 : GMLib.GetMaterialByIdx(0);
        bool do_collide = true;
        ph::Contact contact(&jc);
        // net402 (T2): колбэки-решения - сразу (с потока решателя), колбэки-последствия - копией
        // контакта в очередь после шага (по T0: урон GE_HIT, ракета, Bast, стекло, вертолёт, глубина)
        DeferredCall later[8];
        u32 later_count = 0;
        const auto call_chain = [&](ph::GeomData* d, bool bo1) {
            u32 order = 0;
            d->object_callbacks->ForEach([&](ObjectContactCallbackFun* fn) {
                bool no_collide = false;
                if (ph_contact_callback_is_after_step(fn, &no_collide))
                {
                    if (no_collide)
                        do_collide = false;
                    if (later_count < std::size(later))
                        later[later_count++] = {fn, bo1, jc, cm1, cm2, e.body1.value, e.body2.value, bo1 ? 8 + order : order};
                }
                else
                    fn(do_collide, bo1, contact, cm1, cm2);
                ++order;
            });
        };
        // net400 (T0, doc/threads_plan.md): колбэки игры из шага Jolt - по классам объектов
        if (cb2)
        {
            frame_census::Scope cb_census("ph_cb", d2->ph_ref_object ? typeid(*d2->ph_ref_object).name() : "?");
            call_chain(d2, false);
        }
        if (cb1)
        {
            frame_census::Scope cb_census("ph_cb", d1->ph_ref_object ? typeid(*d1->ph_ref_object).name() : "?");
            call_chain(d1, true);
        }
        m_callback_calls.fetch_add(1, std::memory_order_relaxed);
        if (!do_collide)
            m_callback_rejects.fetch_add(1, std::memory_order_relaxed);
        {
            std::lock_guard lock(m_queue_lock);
            if (m_deferred.size() < 1024)
                m_deferred.insert(m_deferred.end(), later, later + later_count);
            // net300: стекло (бокс статической оболочки) - урон отметит колбэк, отправит объект после шага
            for (ph::GeomData* d : {cb1 ? d1 : nullptr, cb2 ? d2 : nullptr})
                if (d && d->callback_data == &static_box_tag && d->ph_ref_object &&
                    std::find(m_notify.begin(), m_notify.end(), d->ph_ref_object) == m_notify.end())
                {
                    m_notify.push_back(d->ph_ref_object);
                    m_static_box_hits.fetch_add(1, std::memory_order_relaxed);
                }
        }
        // net251: первые вызовы - в лог (прогон net246-net250: object callbacks 0 - то ли
        // никто не бросал, то ли колбэк не доходит)
        if (m_callback_logged.load(std::memory_order_relaxed) < 8 && m_callback_logged.fetch_add(1) < 8)
        {
            const auto name = [](ph::GeomData* d) -> pcstr {
                return d && d->ph_ref_object ? d->ph_ref_object->ObjectName() : (d ? "?" : "static");
            };
            DiagMsg("~ [ph] jolt object callback: [%s] vs [%s] - %s", name(d1), name(d2),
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
        if (!data || data->ph_object || !data->callback)
            return;
        StaticContact sc;
        sc.data = data;
        sc.triangle = tri;
        sc.contact = jc;
        sc.contact.data1 = data;
        sc.contact.data2 = nullptr;
        sc.contact.normal = normal; // от статики к предмету
        sc.contact.vel_cret = _abs(vel.dotproduct(normal)) * _sqrt(mass);
        std::lock_guard lock(m_queue_lock); // net402
        if (m_static_contacts.size() < 512)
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
    if (approach < 2.f)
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
    std::lock_guard lock(m_queue_lock); // net402: с потоков решателя
    if (m_impacts.size() < 64)
        m_impacts.push_back(im);
}

// net402 (T2): колбэки-последствия, отложенные Decide, - на главном потоке, в порядке пар тел
// (потоки решателя кладут их в очередь как придётся). Копия контакта - на момент шага.
void CPHJoltWorld::RunDeferred()
{
    if (m_deferred.empty())
        return;
    std::sort(m_deferred.begin(), m_deferred.end(), [](const DeferredCall& a, const DeferredCall& b) {
        if (a.key1 != b.key1)
            return a.key1 < b.key1;
        if (a.key2 != b.key2)
            return a.key2 < b.key2;
        if (a.order != b.order)
            return a.order < b.order;
        const Fvector &pa = a.contact.position, &pb = b.contact.position;
        return pa.x != pb.x ? pa.x < pb.x : (pa.y != pb.y ? pa.y < pb.y : pa.z < pb.z);
    });
    for (DeferredCall& c : m_deferred)
    {
        bool do_collide = true; // решение уже принято в шаге
        ph::Contact contact(&c.contact);
        c.callback(do_collide, c.bo1, contact, c.material1, c.material2);
    }
    m_deferred_total += m_deferred.size();
    if (frame_census::enabled())
        frame_census::add_count("ph", "jolt_deferred_cb", u64(m_deferred.size()));
    m_deferred.clear();
}

void CPHJoltWorld::RunConsequences()
{
    RunDeferred(); // net402: до m_notify - стекло отмечает урон в отложенном колбэке
    // net300: статические оболочки, о которые ударились тела Jolt (стекло: урон -> GE_HIT)
    for (IPhysicsShellHolder* o : m_notify)
        o->enable_notificate();
    m_notify.clear();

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

// net269: раз в 5 с (первые 12 раз) - сколько оболочек не спит и кто: элементы, закреплённые,
// пробуждения, Enable, set_State (сеть), моторы за 5 с, скорости
static void report_awake_shells(const xr_vector<CJoltShell*>& shells, u64 steps)
{
    static u32 s_reports = 0;
    if (steps % 500 != 0 || s_reports >= 12)
        return;
    ++s_reports;
    struct Row
    {
        CJoltShell* shell;
        CJoltShell::AwakeDiag d;
    };
    xr_vector<Row> rows;
    u32 awake_shells = 0, awake_elements = 0, elements = 0;
    for (CJoltShell* s : shells)
    {
        const CJoltShell::AwakeDiag d = s->DiagAwake(true);
        elements += d.elements;
        if (d.awake > 0)
        {
            ++awake_shells;
            awake_elements += d.awake;
            rows.push_back({s, d});
        }
    }
    DiagMsg("~ [ph] jolt awake: %u of %u shells, %u of %u elements", awake_shells, u32(shells.size()), awake_elements,
        elements);
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.d.max_v + a.d.max_w > b.d.max_v + b.d.max_w; });
    for (size_t i = 0; i < rows.size() && i < 10; ++i)
    {
        const Row& r = rows[i];
        IPhysicsShellHolder* ref = r.shell->get_ElementByStoreOrder(0) ? r.shell->get_ElementByStoreOrder(0)->PhysicsRefObject() : nullptr;
        DiagMsg("~ [ph]   [%s] awake %d/%d, fixed %d, wakes %u, enable %u, set_state %u, motors %u, v %.3f, w %.3f",
            ref ? ref->ObjectName() : "?", r.d.awake, r.d.elements, r.d.fixed, r.d.wakes, r.d.enables, r.d.states,
            r.d.motors, r.d.max_v, r.d.max_w);
    }
    // медленные - самые подозрительные (должны были уснуть): их тоже
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.d.max_v + a.d.max_w < b.d.max_v + b.d.max_w; });
    for (size_t i = 0; i < rows.size() && i < 6; ++i)
    {
        const Row& r = rows[i];
        IPhysicsShellHolder* ref = r.shell->get_ElementByStoreOrder(0) ? r.shell->get_ElementByStoreOrder(0)->PhysicsRefObject() : nullptr;
        // net398: и где - найти его в игре (ящик на решётке не засыпал минутами)
        const Fvector at = ref ? ref->ObjectXFORM().c : Fvector{0.f, 0.f, 0.f};
        DiagMsg("~ [ph]   slow [%s] awake %d/%d, fixed %d, wakes %u, enable %u, set_state %u, motors %u, v %.4f, w %.4f, at (%.1f %.1f %.1f)",
            ref ? ref->ObjectName() : "?", r.d.awake, r.d.elements, r.d.fixed, r.d.wakes, r.d.enables, r.d.states,
            r.d.motors, r.d.max_v, r.d.max_w, at.x, at.y, at.z);
    }
}

// net373 (W3): ветер по лёгким телам.
static PHWindExposure s_wind_exposure{};
static void* s_wind_ctx{};
void ph_set_wind_exposure(PHWindExposure exposure, void* ctx)
{
    s_wind_exposure = exposure;
    s_wind_ctx = ctx;
}

static void apply_world_wind(ph::IWorld& world)
{
    if (!s_wind_exposure || ph_console::ph_wind <= 0.f || !world::instance().valid())
        return;
    const world::State& st = world::instance().state();
    ph::WindParams w;
    w.velocity.setHP(st.wind_direction, 0.f).mul(st.wind_speed * ph_console::ph_wind);
    w.max_mass = ph_console::ph_wind_mass;
    w.exposure = s_wind_exposure;
    w.ctx = s_wind_ctx;
    const ph::WindStats s = world.apply_wind(w);
    if (frame_census::enabled() && s.bodies)
    {
        frame_census::add_count("ph", "wind_pushed", s.pushed);
        frame_census::add_count("ph", "wind_woken", s.woken);
        frame_census::add_count("ph", "wind_sheltered", s.sheltered);
        frame_census::add_count("ph", "wind_unknown", s.unknown); // net375
        frame_census::add_count("ph", "wind_moving", s.moving); // net376
        frame_census::add_count("ph", "wind_force_pct", u64(s.max_ratio * 100.f)); // net376: F/mg, %
    }
}

void CPHJoltWorld::Step(float dt)
{
    for (auto& [character, proxy] : m_proxies)
        SyncProxy(character, proxy, dt);
    m_shells_step = m_shells;
    for (CJoltShell* shell : m_shells_step)
        shell->BeforeStep(dt); // net264: все элементы
    m_callback_calls = 0;
    apply_world_wind(*m_world); // net373
    if (xrOcean::on) // net957: мировой океан - выталкивание тел ниже уровня
    {
        const u32 floating = m_world->apply_ocean(xrOcean::level, xrOcean::buoyancy, dt);
        if (frame_census::enabled() && floating)
            frame_census::add_count("ph", "ocean_bodies", floating);
    }
    UpdateJobs(); // net402
    StepWorld(dt);
    m_object_callbacks_total += m_callback_calls;
    RunConsequences();
    m_shells_step = m_shells;
    for (CJoltShell* shell : m_shells_step)
    {
        // оболочку могли убрать колбэком предыдущей (on_physics_disable) - проверка по списку
        if (std::find(m_shells.begin(), m_shells.end(), shell) != m_shells.end())
            shell->AfterStep();
    }
    report_awake_shells(m_shells, m_steps);
    report_npc_census(m_steps); // net278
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
        frame_census::add_count("ph", "jolt_threads", s.threads); // net402
    }
    // net403: шаги, которым положен пул, - отдельно на пуле и в один поток (в один - только при ph_jolt_ab)
    if (s.pool_eligible)
    {
        const bool pool = s.threads > 1;
        (pool ? m_pool_steps : m_one_steps) += 1;
        (pool ? m_pool_ns : m_one_ns) += ns;
        (pool ? m_pool_active : m_one_active) += s.active_bodies;
        if (frame_census::enabled())
            frame_census::add_time("ph", pool ? "jolt_step_pool" : "jolt_step_pool_off", ns);
    }
}
