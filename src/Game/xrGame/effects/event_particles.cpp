#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
// net409-410 (F2/F3, doc/fx_plan.md): частицы событий - см. event_particles.h
#include "event_particles.h"

#include "level/Level.h"
#include "objects/base/entity_alive.h" // net727
#include "Engine/xrEngine/IGame_Persistent.h" // net727: SpatialSpace
#include "objects/base/zone_api.h" // net731/net1217: ICampfire
#include "Engine/xrEngine/materials/GameMtlLib.h"
#include "Engine/Physics/xrPhysics/ParticleRays.h"
#include "Engine/xrEngine/api/render/WallMarkArray.h"
#include "Engine/xrEngine/api/render/FactoryPtr.h"
#include "Engine/xrEngine/api/render/ParticleCustom.h"
#include "Engine/xrEngine/PS_instance.h"
#include "Core/xrCore/frame_census.h"
#include "Engine/xrEngine/device.h"
#include "Engine/xrEngine/world/World.h" // net412

namespace fx
{
XRGAMEPLAY_DATA int fx_blood_drops = 1;
XRGAMEPLAY_DATA int fx_impact_particles = 1;

namespace
{
enum KindId : u8
{
    kind_blood,
    kind_sparks,
    kind_chips,
    kind_flame, // net412 (F7): огонь горящей клетки
    kind_smoke, // net412: дым
    kind_embers, // net414: угли - искры над сгоревшей клеткой
    kind_smolder, // net414: тлеет - тонкий дымок
    kind_count
};

// net410: пачка спрайтов вида - визуал старого эффекта, частицы задаёт симуляция (SetDrivenParticles); действия
// эффекта не идут. В DG тот же поток частиц пойдёт в новый рендер
class SpriteBatch final : public CPS_Instance
{
public:
    explicit SpriteBatch(pcstr effect) : CPS_Instance(false)
    {
        m_bAutoRemove = false;
        m_bScheduled = false; // net798: в расписание не ставится - деструктор не снимает
        renderable.visual = GEnv.Render->model_CreateParticles(effect);
        spatial.type = 0;
    }
    void Play(bool) override {}
    // в расписании не стоит (shedule_register не зовём) - чистые методы ISheduled
    bool shedule_Needed() override { return false; }
    float shedule_Scale() const override { return 1.f; }
    void renderable_Render(u32 context_id, IRenderable* root) override
    {
        if (m_count && renderable.visual)
            GEnv.Render->add_Visual(context_id, root, renderable.visual, renderable.xform);
    }
    bool set(const DrivenParticle* p, u32 count)
    {
        IParticleCustom* V = renderable.visual ? smart_cast<IParticleCustom*>(renderable.visual) : nullptr;
        if (!V || !V->SetDrivenParticles(p, count))
            return false;
        m_count = count;
        const vis_data& vis = renderable.visual->getVisData();
        if (!_valid(vis.sphere))
            return true;
        if (0 == spatial.type)
        {
            spatial.type = STYPE_RENDERABLE;
            spatial.sphere.set(vis.sphere.P, vis.sphere.R);
            spatial_register();
        }
        else if (!vis.sphere.P.similar(spatial.sphere.P, EPS_L * 10.f) || !fsimilar(vis.sphere.R, spatial.sphere.R, 0.15f))
        {
            spatial.sphere.set(vis.sphere.P, vis.sphere.R);
            spatial_move();
        }
        return true;
    }

private:
    u32 m_count{};
};

// Вид частиц (F2): рождение, полёт, касание, картинка
struct Kind
{
    pcstr section;
    u32 count_min{3}, count_max{12}; // при power 0 и 1 и больше
    float speed_min{1.5f}, speed_max{5.f}; // м/с
    float cone{0.55f}; // разброс направления, рад
    float up{0.6f}; // м/с вверх
    float gravity{9.81f};
    float drag{0.6f}; // 1/с
    float life{2.5f}; // с
    bool collide{true}; // net412: false - без лучей (огонь, дым)
    float grow{0.f}; // net412: размер растёт на долю в секунду
    float rate{0.f}; // net414: поток (огонь, угли) - частиц в секунду на клетку при силе 1; 0 - count_min
    // касание: отскок (доля скорости по нормали), трение (доля касательной), отскоков до смерти; медленнее
    // rest_speed - лежит до конца жизни
    float restitution{0.f}, friction{0.f}, rest_speed{0.f};
    u32 bounces{0};
    // след на статике (кровь): размер - по скорости касания
    bool marks_on_hit{};
    float mark_min{0.03f}, mark_max{0.11f}, mark_speed{6.f};
    bool need_bloodmark{true};
    shared_str marks_list;
    FactoryPtr<IWallMarkArray>* marks{}; // создаётся с уровнем (фабрика рендера), разрушается при сносе
    // картинка: эффект-образец (шейдер, текстура, кадры), размер, цвет ARGB, гаснет к концу жизни (доля)
    shared_str visual;
    float size{0.02f};
    u32 color{0xffffffff};
    float fade{0.3f};
    bool additive{}; // яркость гаснет (искры), иначе прозрачность
    // материалы попадания (подстроки имени SGameMtl), от которых рождается вид (spawn_impact)
    xr_vector<shared_str> materials;
    SpriteBatch* batch{};
};

struct Particle
{
    Fvector pos, vel;
    float age, life;
    const IPhysicsShellHolder* owner; // только сравнение указателей - объект мог уйти
    u32 seed;
    u8 kind;
    u8 bounces;
    bool resting;
    float scale{1.f}; // net416: размер к размеру вида (огонь на теле - меньше)
};

constexpr u32 max_alive = 4096;
// net413: огню (flame + smoke) - не больше стольких живых: кровь и искры не остаются без места
u32 g_fire_alive_max = 1600;
u32 g_fire_alive{};
// net414: углям и дымку тления - свой предел (не отнимают места у огня)
u32 g_ember_alive_max = 600;
u32 g_ember_alive{};

Kind g_kinds[kind_count];
bool g_loaded{};
xr_vector<Particle> g_alive;
xr_vector<ph_particle_ray> g_rays;
xr_vector<ph_particle_hit> g_hits;
xr_vector<u32> g_cast; // какие частицы бьют луч в этом кадре (не лежащие)
xr_vector<DrivenParticle> g_draw;
u64 g_spawned[kind_count]{}, g_marks{}, g_hits_total{}, g_bounces{};

void defaults()
{
    Kind& b = g_kinds[kind_blood];
    b = Kind{};
    b.section = "blood_drops";
    b.marks_on_hit = true;

    Kind& s = g_kinds[kind_sparks];
    s = Kind{};
    s.section = "sparks";
    s.count_min = 4;
    s.count_max = 10;
    s.speed_min = 3.f;
    s.speed_max = 9.f;
    s.cone = deg2rad(55.f);
    s.up = 0.5f;
    s.drag = 1.2f;
    s.life = 0.7f;
    s.restitution = 0.45f;
    s.friction = 0.3f;
    s.bounces = 3;
    s.visual = "hit_fx\\effects\\hit_sparks_out";
    s.size = 0.015f;
    s.color = 0xffffd9a0;
    s.fade = 0.6f;
    s.additive = true;
    s.materials = {"metal", "iron", "steel", "tin", "pipe", "setka", "barrel", "car_cabine"}; // имена gamemtl ЗП

    Kind& c = g_kinds[kind_chips];
    c = Kind{};
    c.section = "chips";
    c.count_min = 3;
    c.count_max = 7;
    c.speed_min = 1.5f;
    c.speed_max = 4.5f;
    c.cone = deg2rad(50.f);
    c.up = 0.8f;
    c.drag = 0.4f;
    c.life = 4.f;
    c.restitution = 0.25f;
    c.friction = 0.5f;
    c.rest_speed = 0.4f;
    c.bounces = 4;
    c.visual = "vehiclefx\\effects\\concrete_debris_01";
    c.size = 0.035f;
    c.color = 0xffffffff;
    c.fade = 0.25f;
    c.materials = {"concrete", "brick", "stucco", "stone", "asphalt", "tile", "plaster", "shifer"};

    // net412 (F7): огонь и дым горящих клеток (fire_world) - без лучей, рождаются потоком (emit_fire)
    Kind& f = g_kinds[kind_flame];
    f = Kind{};
    f.section = "flame";
    f.count_min = 6; // в секунду на клетку при силе 1
    f.count_max = 6;
    f.speed_min = 0.8f;
    f.speed_max = 1.6f;
    f.cone = deg2rad(15.f);
    f.up = 0.f;
    f.gravity = 0.f;
    f.drag = 0.f;
    f.life = 0.8f;
    f.collide = false;
    f.grow = -0.5f;
    f.visual = "weapons\\effects\\generic_flame_02a";
    f.size = 0.8f;
    f.color = 0xffffffff;
    f.fade = 0.5f;
    f.additive = true;

    Kind& m = g_kinds[kind_smoke];
    m = Kind{};
    m.section = "smoke";
    m.count_min = 1;
    m.count_max = 1;
    m.speed_min = 0.6f;
    m.speed_max = 1.1f;
    m.cone = deg2rad(20.f);
    m.up = 0.f;
    m.gravity = 0.f;
    m.drag = 0.2f;
    m.life = 5.f;
    m.collide = false;
    m.grow = 0.5f;
    m.visual = "explosions\\effects\\campfire_big_smoke";
    m.size = 1.2f;
    m.color = 0x90ffffff;
    m.fade = 0.6f;

    // net414 (F7): после огня - угли (искры, медленно вверх) и тление (тонкий дым) на сгоревших клетках
    Kind& e = g_kinds[kind_embers];
    e = Kind{};
    e.section = "embers";
    e.rate = 3.f;
    e.speed_min = 0.3f;
    e.speed_max = 0.9f;
    e.cone = deg2rad(25.f);
    e.up = 0.f;
    e.gravity = -0.3f; // тёплый воздух несёт вверх
    e.drag = 0.5f;
    e.life = 1.6f;
    e.collide = false;
    e.grow = -0.3f;
    e.visual = "explosions\\effects\\campfire_sparks";
    e.size = 0.06f;
    e.color = 0xffffb060;
    e.fade = 0.6f;
    e.additive = true;

    Kind& sm = g_kinds[kind_smolder];
    sm = Kind{};
    sm.section = "smolder";
    sm.rate = 0.4f;
    sm.speed_min = 0.3f;
    sm.speed_max = 0.6f;
    sm.cone = deg2rad(15.f);
    sm.up = 0.f;
    sm.gravity = -0.15f;
    sm.drag = 0.3f;
    sm.life = 4.f;
    sm.collide = false;
    sm.grow = 0.6f;
    sm.visual = "explosions\\effects\\campfire_smoke";
    sm.size = 0.5f;
    sm.color = 0x60ffffff;
    sm.fade = 0.6f;
}

void load_kind(CInifile* ini, Kind& k)
{
    pcstr section = k.section;
    if (!ini || !ini->section_exist(section))
        return;
    k.count_min = READ_IF_EXISTS(ini, r_u32, section, "count_min", k.count_min);
    k.count_max = READ_IF_EXISTS(ini, r_u32, section, "count_max", k.count_max);
    k.speed_min = READ_IF_EXISTS(ini, r_float, section, "speed_min", k.speed_min);
    k.speed_max = READ_IF_EXISTS(ini, r_float, section, "speed_max", k.speed_max);
    k.cone = deg2rad(READ_IF_EXISTS(ini, r_float, section, "cone_deg", rad2deg(k.cone)));
    k.up = READ_IF_EXISTS(ini, r_float, section, "up", k.up);
    k.gravity = READ_IF_EXISTS(ini, r_float, section, "gravity", k.gravity);
    k.drag = READ_IF_EXISTS(ini, r_float, section, "drag", k.drag);
    k.life = READ_IF_EXISTS(ini, r_float, section, "life", k.life);
    k.collide = READ_IF_EXISTS(ini, r_bool, section, "collide", k.collide);
    k.grow = READ_IF_EXISTS(ini, r_float, section, "grow", k.grow);
    k.rate = READ_IF_EXISTS(ini, r_float, section, "rate", k.rate);
    k.restitution = READ_IF_EXISTS(ini, r_float, section, "restitution", k.restitution);
    k.friction = READ_IF_EXISTS(ini, r_float, section, "friction", k.friction);
    k.rest_speed = READ_IF_EXISTS(ini, r_float, section, "rest_speed", k.rest_speed);
    k.bounces = READ_IF_EXISTS(ini, r_u32, section, "bounces", k.bounces);
    k.mark_min = READ_IF_EXISTS(ini, r_float, section, "mark_min", k.mark_min);
    k.mark_max = READ_IF_EXISTS(ini, r_float, section, "mark_max", k.mark_max);
    k.mark_speed = READ_IF_EXISTS(ini, r_float, section, "mark_speed", k.mark_speed);
    k.need_bloodmark = READ_IF_EXISTS(ini, r_bool, section, "need_bloodmark", k.need_bloodmark);
    if (ini->line_exist(section, "wallmarks"))
        k.marks_list = ini->r_string(section, "wallmarks");
    if (ini->line_exist(section, "visual"))
        k.visual = ini->r_string(section, "visual");
    k.size = READ_IF_EXISTS(ini, r_float, section, "size", k.size);
    if (ini->line_exist(section, "color"))
        k.color = u32(strtoul(ini->r_string(section, "color"), nullptr, 16));
    k.fade = READ_IF_EXISTS(ini, r_float, section, "fade", k.fade);
    k.additive = READ_IF_EXISTS(ini, r_bool, section, "additive", k.additive);
    if (ini->line_exist(section, "materials"))
    {
        k.materials.clear();
        pcstr list = ini->r_string(section, "materials");
        string128 tmp;
        for (int i = 0, n = _GetItemCount(list); i < n; ++i)
            k.materials.emplace_back(_GetItem(list, i, tmp));
    }
}

void ensure_loaded()
{
    if (g_loaded)
        return;
    g_loaded = true;
    defaults();
    g_kinds[kind_blood].marks_list = pSettings->line_exist("bloody_marks", "wallmarks") ?
        pSettings->r_string("bloody_marks", "wallmarks") :
        "wm\\wm_blood_1,wm\\wm_blood_2,wm\\wm_blood_3";
    string_path path;
    CInifile* ini = nullptr;
    if (FS.exist(path, "$game_config$", "fx\\event_particles.ltx"))
        ini = xr_new<CInifile>(path, TRUE, TRUE, FALSE);
    if (ini)
        g_fire_alive_max = READ_IF_EXISTS(ini, r_u32, "flame", "fire_alive_max", g_fire_alive_max);
    g_fire_alive_max = std::min(g_fire_alive_max, max_alive);
    if (ini)
        g_ember_alive_max = READ_IF_EXISTS(ini, r_u32, "embers", "ember_alive_max", g_ember_alive_max);
    g_ember_alive_max = std::min(g_ember_alive_max, max_alive);
    for (Kind& k : g_kinds)
    {
        load_kind(ini, k);
        clamp(k.count_min, 0u, 64u);
        clamp(k.count_max, k.count_min, 64u);
        if (k.marks_on_hit && k.marks_list.size() && !k.marks)
        {
            k.marks = xr_new<FactoryPtr<IWallMarkArray>>();
            string256 tmp;
            for (int i = 0, n = _GetItemCount(k.marks_list.c_str()); i < n; ++i)
                (*k.marks)->AppendMark(_GetItem(k.marks_list.c_str(), i, tmp));
        }
        // net628: эффекта нет в игре (ТЧ/ЧН: частицы ЗП, напр. vehiclefx\\effects\\concrete_debris_01) - без рисования
        // этого вида, а не вылет в model_CreateParticles
        if (k.visual.size() && !GEnv.Render->model_ParticlesExist(k.visual.c_str()))
        {
            Msg("! fx: event particles: no particle effect [%s] - this kind is not drawn", k.visual.c_str());
            k.visual = "";
        }
        if (k.visual.size() && !k.batch)
            k.batch = xr_new<SpriteBatch>(k.visual.c_str());
    }
    Msg("* fx: event particles%s - blood %u..%u, sparks %u..%u [%s], chips %u..%u [%s]",
        ini ? " (fx\\event_particles.ltx)" : " (defaults)", g_kinds[kind_blood].count_min,
        g_kinds[kind_blood].count_max, g_kinds[kind_sparks].count_min, g_kinds[kind_sparks].count_max,
        g_kinds[kind_sparks].visual.c_str(), g_kinds[kind_chips].count_min, g_kinds[kind_chips].count_max,
        g_kinds[kind_chips].visual.c_str());
    xr_delete(ini);
}

bool client_with_render() { return !GEnv.isDedicatedServer && !g_headless && g_pGameLevel; }

void emit(KindId id, const Fvector& start, const Fvector& dir, float power, const IPhysicsShellHolder* owner)
{
    const Kind& k = g_kinds[id];
    const float p = std::clamp(power, 0.f, 1.f);
    u32 count = k.count_min + u32(float(k.count_max - k.count_min) * p + 0.5f);
    count = std::min(count, max_alive - std::min(max_alive, u32(g_alive.size())));
    Fvector axis = dir, side, up;
    axis.normalize_safe();
    Fvector::generate_orthonormal_basis_normalized(axis, up, side);
    for (u32 i = 0; i < count; ++i)
    {
        // направление в конусе вокруг оси
        const float a = ::Random.randF(0.f, PI_MUL_2), r = ::Random.randF(0.f, k.cone);
        Fvector d = axis;
        d.mad(side, _cos(a) * _sin(r));
        d.mad(up, _sin(a) * _sin(r));
        d.normalize_safe();
        Particle pt;
        pt.pos = start;
        pt.vel.mul(d, ::Random.randF(k.speed_min, k.speed_max) * (0.5f + 0.5f * p));
        pt.vel.y += k.up * ::Random.randF(0.f, 1.f);
        pt.age = 0.f;
        pt.life = k.life * ::Random.randF(0.7f, 1.f);
        pt.owner = owner;
        pt.seed = u32(::Random.randI(0, 0x7fffffff));
        pt.kind = id;
        pt.bounces = 0;
        pt.resting = false;
        g_alive.push_back(pt);
    }
    g_spawned[id] += count;
}

// Касание: след (кровь), отскок или смерть; true - частица живёт дальше
bool on_hit(Particle& p, const ph_particle_hit& h)
{
    ++g_hits_total;
    const Kind& k = g_kinds[p.kind];
    if (k.marks_on_hit && k.marks && !h.object && h.triangle != u32(-1))
    {
        const SGameMtl* mtl = GMLib.GetMaterialByIdx(h.material);
        CObjectSpace& os = Level().ObjectSpace;
        if ((!k.need_bloodmark || (mtl && mtl->Flags.is(SGameMtl::flBloodmark))) &&
            h.triangle < u32(os.GetStaticModel()->get_tris_count()))
        {
            const float t = std::clamp(p.vel.magnitude() / std::max(k.mark_speed, 0.1f), 0.f, 1.f);
            const float size = k.mark_min + (k.mark_max - k.mark_min) * t;
            GEnv.Render->add_StaticWallmark(&**k.marks, h.point, size, os.GetStaticTris() + h.triangle, os.GetStaticVerts());
            ++g_marks;
        }
    }
    if (p.bounces >= k.bounces || k.restitution <= 0.f)
        return false;
    // отскок: нормальная часть - с потерей, касательная - с трением
    Fvector n = h.normal;
    if (n.dotproduct(p.vel) > 0.f)
        n.invert();
    const float vn = p.vel.dotproduct(n);
    Fvector vt;
    vt.mad(p.vel, n, -vn);
    p.vel.mul(vt, 1.f - k.friction);
    p.vel.mad(n, -vn * k.restitution);
    p.pos.mad(h.point, n, 0.004f);
    ++p.bounces;
    ++g_bounces;
    if (k.rest_speed > 0.f && p.vel.magnitude() < k.rest_speed && n.y > 0.5f)
    {
        p.resting = true; // лёг на пол - без лучей до конца жизни
        p.vel.set(0.f, 0.f, 0.f);
    }
    return true;
}

// Без Jolt (-ph_ode) - лучи по CDB, только статика
void cast_cdb(const ph_particle_ray& r, ph_particle_hit& h)
{
    collide::rq_result res;
    h.hit = Level().ObjectSpace.RayPick(r.from, r.dir, r.range, collide::rqtStatic, res, nullptr);
    if (!h.hit)
        return;
    CDB::TRI* tri = Level().ObjectSpace.GetStaticTris() + res.element;
    h.point.mad(r.from, r.dir, res.range);
    h.distance = res.range;
    h.triangle = u32(res.element);
    h.material = tri->material;
    h.object = nullptr;
    const Fvector* v = Level().ObjectSpace.GetStaticVerts();
    h.normal.mknormal(v[tri->verts[0]], v[tri->verts[1]], v[tri->verts[2]]);
}

u32 fade_color(const Kind& k, const Particle& p)
{
    const float t = p.age / std::max(p.life, 0.001f);
    const float f = k.fade > 0.f ? std::clamp((1.f - t) / k.fade, 0.f, 1.f) : 1.f;
    if (k.additive)
    {
        const u32 r = u32(float((k.color >> 16) & 0xff) * f), g = u32(float((k.color >> 8) & 0xff) * f),
                  b = u32(float(k.color & 0xff) * f);
        return (k.color & 0xff000000) | (r << 16) | (g << 8) | b;
    }
    return (u32(float(k.color >> 24) * f) << 24) | (k.color & 0x00ffffff);
}

void draw_batches()
{
    for (u8 id = 0; id < kind_count; ++id)
    {
        Kind& k = g_kinds[id];
        if (!k.batch)
            continue;
        g_draw.clear();
        for (const Particle& p : g_alive)
            if (p.kind == id)
                g_draw.push_back({p.pos, p.vel, std::max(0.01f, k.size * p.scale * (1.f + k.grow * p.age)), fade_color(k, p), p.seed});
        if (!k.batch->set(g_draw.data(), u32(g_draw.size())) && g_draw.size())
        {
            Msg("! fx: [%s] can't draw particles with [%s] (not a particle effect) - no picture", k.section,
                k.visual.c_str());
            k.batch->PSI_destroy();
            k.batch = nullptr;
        }
    }
}

KindId impact_kind(const SGameMtl* mtl)
{
    if (!mtl)
        return kind_count;
    pcstr name = mtl->m_Name.c_str();
    for (u8 id : {u8(kind_sparks), u8(kind_chips)})
        for (const shared_str& m : g_kinds[id].materials)
            if (strstr(name, m.c_str()))
                return KindId(id);
    return kind_count;
}
} // namespace

void spawn_blood(const Fvector& start, const Fvector& dir, float power, const IPhysicsShellHolder* owner)
{
    if (!client_with_render())
        return;
    ensure_loaded();
    emit(kind_blood, start, dir, power, owner);
}

void spawn_impact(u16 material, const Fvector& point, const Fvector& normal, const Fvector& shot_dir, float power)
{
    if (!fx_impact_particles || !client_with_render())
        return;
    ensure_loaded();
    const KindId id = impact_kind(GMLib.GetMaterialByIdx(material));
    if (id == kind_count)
        return;
    // разлёт - отражение выстрела, наполовину к нормали
    Fvector n = normal;
    n.normalize_safe();
    if (n.dotproduct(shot_dir) > 0.f)
        n.invert();
    Fvector refl = shot_dir;
    refl.mad(n, -2.f * shot_dir.dotproduct(n));
    Fvector axis;
    axis.add(refl, n).normalize_safe();
    Fvector start;
    start.mad(point, n, 0.01f);
    emit(id, start, axis, power, nullptr);
}

namespace
{
// net414: поток частиц вида над клеткой: в секунду rate (или count_min) x сила (дробная часть - случайно); lift -
// высота рождения над землёй; alive/cap - счётчик и предел своей группы (огонь или угли)
void emit_stream(KindId id, const Fvector& ground, float cell_size, float strength, float dt, float lift,
    const Fvector& wind_dir, u32& alive, u32 cap, float scale = 1.f)
{
    const Kind& k = g_kinds[id];
    const float want = (k.rate > 0.f ? k.rate : float(k.count_min)) * strength * dt;
    u32 n = u32(want);
    if (::Random.randF(0.f, 1.f) < want - float(n))
        ++n;
    u32 born = 0;
    for (; born < n && g_alive.size() < max_alive && alive < cap; ++born)
    {
        ++alive;
        Fvector p = ground;
        p.x += ::Random.randF(-0.5f, 0.5f) * cell_size;
        p.z += ::Random.randF(-0.5f, 0.5f) * cell_size;
        p.y += lift;
        const float a = ::Random.randF(0.f, PI_MUL_2), r = ::Random.randF(0.f, k.cone);
        Fvector d{_cos(a) * _sin(r), _cos(r), _sin(a) * _sin(r)};
        Particle pt;
        pt.pos = p;
        pt.vel.mul(d, ::Random.randF(k.speed_min, k.speed_max) * (0.6f + 0.4f * strength));
        pt.vel.add(wind_dir);
        pt.age = 0.f;
        pt.life = k.life * ::Random.randF(0.7f, 1.f);
        pt.owner = nullptr;
        pt.seed = u32(::Random.randI(0, 0x7fffffff));
        pt.kind = u8(id);
        pt.bounces = 0;
        pt.resting = false;
        pt.scale = scale;
        g_alive.push_back(pt);
    }
    g_spawned[id] += born;
}

Fvector wind_drift(float k)
{
    const world::State& st = world::instance().state();
    Fvector w;
    w.setHP(st.wind_direction, 0.f).mul(st.wind_speed * k);
    return w;
}
} // namespace

// net731 (B1): поток GPU-частиц рендера DG на этот кадр
XRGAMEPLAY_API bool gpu_stream(pcstr kind, const Fvector& p, const Fvector& dir, float rate)
{
    return client_with_render() && GEnv.Render && GEnv.Render->particles_stream(p, dir, kind, rate);
}

XRGAMEPLAY_API bool gpu_fire()
{
    static u32 frame = u32(-1);
    static bool ok = false;
    if (frame != Device.dwFrame)
    {
        frame = Device.dwFrame;
        Fvector p, up;
        p.set(0.f, -10000.f, 0.f);
        up.set(0.f, 1.f, 0.f);
        ok = gpu_stream("flame", p, up, 1e-6f); // частота ~0 - только проверка вида
    }
    return ok;
}

// net412 (F7): огонь и дым горящей клетки - поток частиц
void emit_fire(const Fvector& ground, float cell_size, float intensity, float dt, float scale)
{
    if (!client_with_render())
        return;
    // net731 (B1): в DG - пламя (мелкое у тел), дым дерева; клонит ветер рендера. dt - доля кадра (LOD, тела)
    if (gpu_fire())
    {
        const float k = dt / std::max(Device.fTimeDelta, 1e-4f);
        const float area = _sqr(std::clamp(cell_size, 0.5f, 2.f));
        Fvector up, p = ground;
        up.set(0.f, 1.f, 0.f);
        p.x += ::Random.randF(-0.4f, 0.4f) * cell_size;
        p.z += ::Random.randF(-0.4f, 0.4f) * cell_size;
        p.y += 0.05f * scale;
        gpu_stream(scale < 0.8f ? "flame_small" : "flame", p, up, 22.f * intensity * k * area);
        p.y += 0.8f * scale;
        gpu_stream("smoke_wood", p, up, 3.f * intensity * k * area);
        return;
    }
    ensure_loaded();
    const Fvector wind_dir = wind_drift(0.3f); // огонь и дым клонит ветер
    emit_stream(
        kind_flame, ground, cell_size, intensity, dt, 0.1f * scale, wind_dir, g_fire_alive, g_fire_alive_max, scale);
    emit_stream(
        kind_smoke, ground, cell_size, intensity, dt, 0.8f * scale, wind_dir, g_fire_alive, g_fire_alive_max, scale);
}

// net414 (F7): угли и тление сгоревшей клетки
void emit_embers(const Fvector& ground, float cell_size, float strength, float dt)
{
    if (!client_with_render())
        return;
    if (gpu_fire()) // net731 (B1): угли - искры вверх, тление - тонкий дымок
    {
        const float k = dt / std::max(Device.fTimeDelta, 1e-4f);
        Fvector up, p = ground;
        up.set(0.f, 1.f, 0.f);
        p.x += ::Random.randF(-0.4f, 0.4f) * cell_size;
        p.z += ::Random.randF(-0.4f, 0.4f) * cell_size;
        p.y += 0.05f;
        gpu_stream("ember", p, up, 3.f * strength * k);
        p.y += 0.15f;
        gpu_stream("smolder", p, up, 1.5f * strength * k);
        return;
    }
    ensure_loaded();
    const Fvector wind_dir = wind_drift(0.2f);
    emit_stream(kind_embers, ground, cell_size, strength, dt, 0.05f, wind_dir, g_ember_alive, g_ember_alive_max);
    emit_stream(kind_smolder, ground, cell_size, strength, dt, 0.2f, wind_dir, g_ember_alive, g_ember_alive_max);
}

// net727 (A2): живые в 30 м от камеры (до 24) - капсулы: раздвигают частицы и тянут за собой (скорость - по
// смещению за кадр). Радиус и высота - от размера модели
XRGAMEPLAY_API void push_force_fields()
{
    if (!client_with_render() || !GEnv.Render)
        return;
    static xr_vector<ISpatial*> found;
    static xr_unordered_map<u16, Fvector> prev;
    static xr_unordered_map<u16, Fvector> next;
    found.clear();
    next.clear();
    g_pGamePersistent->SpatialSpace.q_sphere(found, 0, STYPE_COLLIDEABLE, Device.vCameraPosition, 30.f);
    const float dt = std::max(Device.fTimeDelta, 1e-3f);
    u32 n = 0;
    for (ISpatial* sp : found)
    {
        CEntityAlive* e = smart_cast<CEntityAlive*>(sp->dcast_GameObject());
        if (!e || !e->g_Alive() || n >= 24)
            continue;
        const Fvector& p = e->Position();
        Fvector vel{};
        const auto it = prev.find(e->ID());
        if (it != prev.end() && it->second.distance_to_sqr(p) < 4.f)
            vel.sub(p, it->second).div(dt);
        next[e->ID()] = p;
        const float r = std::clamp(e->Radius() * 0.45f, 0.35f, 1.5f);
        const float h = std::clamp(e->Radius() * 1.8f, 0.6f, 3.f);
        GEnv.Render->force_field(p, r, vel, 8.f, 3, h);
        ++n;
    }
    prev.swap(next);
}

// net731 (B1): костры - список живых, огонь на GPU каждый кадр (костёр сам знает, горит ли и пар ли)
namespace
{
xr_vector<ICampfire*> g_gpu_campfires;
}
XRGAMEPLAY_API void campfire_add(ICampfire* cf) { g_gpu_campfires.push_back(cf); }
XRGAMEPLAY_API void campfire_remove(ICampfire* cf)
{
    g_gpu_campfires.erase(std::remove(g_gpu_campfires.begin(), g_gpu_campfires.end(), cf), g_gpu_campfires.end());
}
XRGAMEPLAY_API void update_campfires_gpu()
{
    if (g_gpu_campfires.empty() || !gpu_fire())
        return;
    for (ICampfire* cf : g_gpu_campfires)
        cf->campfire_gpu_emit();
}

XRGAMEPLAY_API void update_event_particles()
{
    if (g_alive.empty() && !g_loaded)
        return;
    if (!client_with_render())
    {
        g_alive.clear();
        return;
    }
    const float dt = std::clamp(Device.fTimeDelta, 0.f, 0.05f);
    if (dt > 0.f && !g_alive.empty())
    {
        g_cast.clear();
        g_rays.clear();
        xr_vector<Fvector> next(g_alive.size());
        for (u32 i = 0; i < u32(g_alive.size()); ++i)
        {
            Particle& p = g_alive[i];
            if (p.resting)
                continue;
            if (!g_kinds[p.kind].collide) // net412: огонь, дым - без лучей
            {
                const Kind& k = g_kinds[p.kind];
                p.vel.mul(1.f - std::min(k.drag * dt, 0.5f));
                p.vel.y -= k.gravity * dt;
                p.pos.mad(p.vel, dt);
                continue;
            }
            const Kind& k = g_kinds[p.kind];
            p.vel.mul(1.f - std::min(k.drag * dt, 0.5f));
            p.vel.y -= k.gravity * dt;
            next[i].mad(p.pos, p.vel, dt);
            Fvector d;
            d.sub(next[i], p.pos);
            const float len = d.magnitude();
            ph_particle_ray r;
            r.from = p.pos;
            r.range = std::max(len, 0.001f);
            if (len > EPS_S)
                r.dir.div(d, len);
            else
                r.dir.set(0.f, -1.f, 0.f);
            g_cast.push_back(i);
            g_rays.push_back(r);
        }
        const u32 n = u32(g_rays.size());
        g_hits.resize(n);
        for (ph_particle_hit& h : g_hits)
            h.hit = false;
        if (n && !ph_particle_rays(g_rays.data(), g_hits.data(), n))
            for (u32 i = 0; i < n; ++i)
                cast_cdb(g_rays[i], g_hits[i]);
        // последствия - на главном потоке, по порядку
        xr_vector<bool> dead(g_alive.size(), false);
        for (u32 j = 0; j < n; ++j)
        {
            Particle& p = g_alive[g_cast[j]];
            const ph_particle_hit& h = g_hits[j];
            if (h.hit && !(h.object && h.object == p.owner)) // своё тело (рэгдолл) - дальше
            {
                if (!on_hit(p, h))
                    dead[g_cast[j]] = true;
            }
            else
                p.pos = next[g_cast[j]];
        }
        u32 kept = 0;
        g_fire_alive = g_ember_alive = 0;
        for (u32 i = 0; i < u32(g_alive.size()); ++i)
        {
            Particle& p = g_alive[i];
            p.age += dt;
            if (!dead[i] && p.age < p.life)
            {
                g_fire_alive += p.kind == kind_flame || p.kind == kind_smoke; // net413
                g_ember_alive += p.kind == kind_embers || p.kind == kind_smolder; // net414
                g_alive[kept++] = p;
            }
        }
        g_alive.resize(kept);
        if (frame_census::enabled())
        {
            frame_census::add_count("fx", "alive", kept);
            frame_census::add_count("fx", "fire_alive", g_fire_alive);
            frame_census::add_count("fx", "ember_alive", g_ember_alive);
            frame_census::add_count("fx", "cast", n);
        }
    }
    draw_batches();
}

void clear_event_particles()
{
    if (g_spawned[kind_blood] || g_spawned[kind_sparks] || g_spawned[kind_chips])
        Msg("* fx: event particles - spawned blood %llu, sparks %llu, chips %llu; hits %llu, bounces %llu, marks %llu",
            (unsigned long long)g_spawned[kind_blood], (unsigned long long)g_spawned[kind_sparks],
            (unsigned long long)g_spawned[kind_chips], (unsigned long long)g_hits_total,
            (unsigned long long)g_bounces, (unsigned long long)g_marks);
    g_alive.clear();
    g_fire_alive = g_ember_alive = 0;
    for (u64& s : g_spawned)
        s = 0;
    g_marks = g_hits_total = g_bounces = 0;
    for (Kind& k : g_kinds)
    {
        xr_delete(k.marks);
        if (k.batch)
            k.batch->PSI_destroy();
        k.batch = nullptr;
    }
    g_loaded = false; // следующий уровень перечитает описание
}
} // namespace fx
