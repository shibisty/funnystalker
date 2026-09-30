// net234 (M1.1, §4.5): выборка ozz против выборки X-Ray на тех же ключах.
// net233 (M1b.4, doc/physics_plan.md §4.4): скелет без рендера. Модуль xrAnimation сам
// грузит модель (.ogf) и её движения (.omf), проигрывает движение и считает позы -
// без окна, устройства и модуля рендера. Это то, на чём будет стоять null-рендер
// сервера и конвертер в ozz (M1).
//
// Нужны данные игры: переменная окружения XR_TEST_GAMEDATA - путь к распакованной
// gamedata ЗП (например C:\games\stalker\Call of Pripyat\gamedata). Без неё тесты
// сообщают, что пропущены, и проходят.
#include "tests.h"

#include "xrAnimation/SkeletonAnimated.h"
#include "xrAnimation/AnimationKeyCalculate.h" // net234: Dequantize - выборка X-Ray для сравнения
#include "xrAnimation/OzzMotions.h"
#include "xrCore/_fbox.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace xray::anim;

namespace
{
std::string test_gamedata()
{
    const char* env = std::getenv("XR_TEST_GAMEDATA");
    if (!env || !env[0])
        return {};
    std::string root = env;
    // set XR_TEST_GAMEDATA="C:\...\gamedata" в cmd оставляет кавычки в значении
    if (root.size() >= 2 && root.front() == '"' && root.back() == '"')
        root = root.substr(1, root.size() - 2);
    if (root.empty())
        return {};
    if (root.back() != '\\' && root.back() != '/')
        root += '/';
    return root;
}

std::string native_path(std::string path)
{
#if !defined(XR_PLATFORM_WINDOWS)
    for (char& c : path)
        if (c == '\\')
            c = '/';
#endif
    return path;
}

bool read_file(const std::string& path, std::vector<char>& out)
{
    std::ifstream file(native_path(path), std::ios::binary | std::ios::ate);
    if (!file)
        return false;
    out.resize(size_t(file.tellg()));
    file.seekg(0);
    return bool(file.read(out.data(), std::streamsize(out.size())));
}

// Хост без визуала: время и кадр задаёт тест, файлы движений - прямо с диска.
class TestHost final : public ISkeletonHost
{
    std::string m_meshes;
    std::map<IReader*, std::vector<char>> m_open;

public:
    u32 time{1000};
    u32 frame{1};
    int calc_begin{};
    int calc_end{};
    int bounds_updates{};
    Fbox bounds{};

    explicit TestHost(std::string meshes) : m_meshes(std::move(meshes)) {}
    ~TestHost() override { CHECK(m_open.empty()); }

    IKinematics* HostKinematics() override { return nullptr; }
    IKinematicsAnimated* HostAnimated() override { return nullptr; }
    u32 HostTimeGlobal() override { return time; }
    u32 HostFrame() override { return frame; }
    pcstr HostHudSection() override { return "xrTests"; }
    shared_str HostDebugName() override { return "xrTests"; }
    void OnPoseCalculateBegin() override { ++calc_begin; }
    void OnPoseCalculateEnd() override { ++calc_end; }
    void OnPoseBounds(const Fbox& box) override
    {
        bounds = box;
        ++bounds_updates;
    }
    void OnPoseVisibilityChanged() override {}

    IReader* HostOpenMotions(pcstr omf_path) override
    {
        std::vector<char> data;
        if (!read_file(m_meshes + omf_path, data))
        {
            MESSAGE("motion file not found: " << native_path(m_meshes + omf_path));
            return nullptr;
        }
        IReader* reader = xr_new<IReader>(data.data(), data.size());
        m_open.emplace(reader, std::move(data));
        return reader;
    }
    void HostCloseMotions(IReader* reader) override
    {
        m_open.erase(reader);
        xr_delete(reader);
    }
    void HostListMotions(pcstr, xr_vector<xr_string>&) override {} // в тесте масок нет
    // user data моделей сталкеров содержит #include конфигов игры - без FS игры их не
    // подтянуть; позе они не нужны, поэтому включения пропускаются
    static bool no_includes(pcstr) { return false; }
    CInifile* HostCreateUserData(IReader* data) override
    {
        return xr_new<CInifile>(data, "xrTests\\", CInifile::allow_include_func_t(&no_includes));
    }
    void HostLoadPartition(CPartition&, SkeletonPose&, pcstr) override {} // части - из .omf, без .ltx
};

// Модель с диска: базовая (как в пуле моделей) и экземпляр от неё.
template <class Pose>
struct LoadedModel
{
    std::vector<char> file;
    std::unique_ptr<IReader> reader;
    std::unique_ptr<Pose> base;
    std::unique_ptr<Pose> instance;
    std::string path; // что пытались открыть - в сообщение об ошибке

    bool load(TestHost& host, const std::string& meshes, pcstr name)
    {
        path = native_path(meshes + name + ".ogf");
        if (!read_file(path, file))
            return false;
        reader = std::make_unique<IReader>(file.data(), file.size());
        base = std::make_unique<Pose>(host);
        base->LoadSkeleton(name, reader.get(), 0);
        if constexpr (std::is_same_v<Pose, SkeletonAnimated>)
            base->LoadMotions(name, reader.get());
        instance = std::make_unique<Pose>(host);
        instance->CopyShared(*base);
        instance->Spawn();
        return true;
    }

    ~LoadedModel()
    {
        instance.reset();
        if (base)
            base->ReleaseShared();
        base.reset();
    }
};

bool pose_is_valid(SkeletonPose& pose, float max_distance)
{
    for (u16 i = 0; i < pose.LL_BoneCount(); ++i)
    {
        const Fmatrix& m = pose.LL_GetTransform(i);
        if (!_valid(m) || m.c.magnitude() > max_distance)
            return false;
    }
    return true;
}

// Матрицы костей - без масштаба: строки поворота единичной длины (схлопнутая в ноль
// поза тоже "конечна", её ловит только это)
bool pose_is_rigid(SkeletonPose& pose)
{
    for (u16 i = 0; i < pose.LL_BoneCount(); ++i)
    {
        if (!pose.LL_GetBoneVisible(i))
            continue;
        const Fmatrix& m = pose.LL_GetTransform(i);
        if (!fsimilar(m.i.magnitude(), 1.f, 0.01f) || !fsimilar(m.j.magnitude(), 1.f, 0.01f) ||
            !fsimilar(m.k.magnitude(), 1.f, 0.01f))
            return false;
    }
    return true;
}

// Fidentity (корень позы считается от неё) заполняет Core._initialize -> _initialize_cpu;
// тесты Core не поднимают
void init_math() { Fidentity.identity(); }

struct MotionsContainerScope
{
    bool own{};
    MotionsContainerScope()
    {
        if (!g_pMotionsContainer)
        {
            g_pMotionsContainer = xr_new<motions_container>();
            own = true;
        }
    }
    ~MotionsContainerScope()
    {
        if (!own)
            return;
        g_pMotionsContainer->clean(false);
        xr_delete(g_pMotionsContainer);
    }
};
} // namespace

TEST_CASE("skeleton: rigid model without render")
{
    const std::string gamedata = test_gamedata();
    if (gamedata.empty())
    {
        MESSAGE("XR_TEST_GAMEDATA is not set - skipped");
        return;
    }
    const std::string meshes = gamedata + "meshes/";
    init_math();
    TestHost host(meshes);
    LoadedModel<SkeletonPose> model;
    const bool loaded = model.load(host, meshes, "dynamics\\door\\door_garbage_01");
    INFO("model file: " << model.path);
    REQUIRE(loaded);

    SkeletonPose& pose = *model.instance;
    CHECK(pose.LL_BoneCount() == 3);
    CHECK(pose.LL_GetBoneRoot() < pose.LL_BoneCount());
    CHECK(pose.LL_BoneID("bone_name_that_does_not_exist") == BI_NONE);

    pose.CalculateBones(TRUE);
    CHECK(host.calc_begin == 1);
    CHECK(host.calc_end == 1);
    CHECK(pose_is_valid(pose, 10.f));
    CHECK(pose_is_rigid(pose));
}

TEST_CASE("skeleton: stalker plays motions without render")
{
    const std::string gamedata = test_gamedata();
    if (gamedata.empty())
    {
        MESSAGE("XR_TEST_GAMEDATA is not set - skipped");
        return;
    }
    const std::string meshes = gamedata + "meshes/";
    init_math();
    MotionsContainerScope motions;
    TestHost host(meshes);
    LoadedModel<SkeletonAnimated> model;
    const auto t_load = std::chrono::steady_clock::now();
    const bool loaded = model.load(host, meshes, "actors\\stalker_neutral\\stalker_neutral_1");
    INFO("model file: " << model.path);
    REQUIRE(loaded);
    const double load_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t_load).count();

    SkeletonAnimated& anim = *model.instance;
    CHECK(anim.LL_BoneCount() == 47);
    CHECK(anim.LL_MotionsSlotCount() == 4); // stalker_animation, scenario, scripts, smart_cover
    CHECK(anim.partitions().count() == 3); // legs, torso, head

    // движение торса и любое движение ног
    const MotionID torso = anim.ID_Cycle_Safe("norm_torso_0_idle_1");
    REQUIRE(torso.valid());
    MotionID legs;
    for (const auto& [name, idx] : *anim.LL_MotionsSlot(0).cycle())
    {
        const MotionID id(0, idx);
        if (anim.LL_GetMotionDef(id)->bone_or_part == 0 && anim.get_animation_length(id) > 1.f)
        {
            legs = id;
            break;
        }
    }
    REQUIRE(legs.valid());
    CHECK(anim.PlayCycle(torso) != nullptr);
    CHECK(anim.PlayCycle(legs) != nullptr);

    // 3 с игры по 33 мс
    xr_vector<Fvector> first(anim.LL_BoneCount());
    float moved = 0.f;
    double calc_ms = 0.;
    const int frames = 90;
    for (int f = 0; f < frames; ++f)
    {
        host.time += 33;
        ++host.frame;
        const auto t0 = std::chrono::steady_clock::now();
        anim.CalculateBones(TRUE);
        calc_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        REQUIRE(pose_is_valid(anim, 10.f));
        REQUIRE(pose_is_rigid(anim));
        for (u16 b = 0; b < anim.LL_BoneCount(); ++b)
        {
            const Fvector& p = anim.LL_GetTransform(b).c;
            if (f == 0)
                first[b] = p;
            else
                moved = std::max(moved, p.distance_to(first[b]));
        }
    }
    CHECK(host.calc_begin == frames);
    CHECK(moved > 0.01f); // поза меняется - движение действительно играет
    REQUIRE(host.bounds_updates > 0);
    Fvector size;
    host.bounds.getsize(size);
    CHECK(size.y > 0.3f);
    CHECK(size.y < 3.f);

    MESSAGE("stalker_neutral_1: load " << load_ms << " ms, CalculateBones " << (calc_ms * 1000. / frames)
                                       << " us per frame, max bone travel " << moved << " m");
}

namespace
{
// Расхождение двух выборок по всем движениям набора: угол поворота кости, град., и
// смещение, м. Допуск смещения растёт с его величиной: ozz хранит смещения в half
// float (11 бит мантиссы), у корня в сценарных движениях до 17 м - это до 8 мм.
struct SampleDiff
{
    double max_angle{}, sum_angle{}, max_excess_t{}, max_t{};
    u64 samples{};
    u32 motions{}, skipped{};
    std::string worst;
};

SampleDiff compare_sampling(SkeletonAnimated& anim, const OzzMotionSet& set, float t_tolerance)
{
    SampleDiff D;
    OzzSampler sampler;
    const u16 bones = anim.LL_BoneCount();
    xr_vector<u16> track_of(bones);
    for (u16 b = 0; b < bones; ++b)
        track_of[b] = set.TrackOf(anim.LL_GetData(b).name);
    xr_vector<CKey> ozz_keys(set.TrackCount());

    const u32 motions = anim.LL_MotionsSlot(0).motion_count();
    for (u32 m = 0; m < motions; ++m)
    {
        if (!set.HasMotion(u16(m)))
        {
            ++D.skipped;
            continue;
        }
        ++D.motions;
        const MotionID id(0, u16(m));
        const float length = anim.LL_GetRootMotion(id)->GetLength();
        CHECK(fsimilar(set.MotionLength(u16(m)), length));
        // время блендов X-Ray - от 0 до length - SPF (update_time), 40 точек: на ключах и между
        const float t_end = std::max(0.f, length - SAMPLE_SPF - 2.f * EPS);
        for (int i = 0; i < 40; ++i)
        {
            const float t = std::min(t_end, t_end * float(i / 2) / 19.f + ((i & 1) ? 0.5f * SAMPLE_SPF : 0.f));
            CBlend B;
            B.timeCurrent = t;
            set.Sample(sampler, u16(m), t, ozz_keys.data(), u16(ozz_keys.size()));
            for (u16 b = 0; b < bones; ++b)
            {
                if (track_of[b] == BI_NONE)
                    continue;
                CKey X;
                Dequantize(X, B, *anim.LL_GetMotion(id, b));
                const CKey& O = ozz_keys[track_of[b]];
                const float len = _sqrt(X.Q.magnitude());
                const float dot = _abs(X.Q.x * O.Q.x + X.Q.y * O.Q.y + X.Q.z * O.Q.z + X.Q.w * O.Q.w) / len;
                const double angle = 2.0 * std::acos(std::min(1.f, dot)) * 180.0 / PI;
                const double dt = X.T.distance_to(O.T);
                D.sum_angle += angle;
                ++D.samples;
                if (angle > D.max_angle)
                {
                    D.max_angle = angle;
                    D.worst = "motion " + std::to_string(m) + ", bone " + anim.LL_BoneName_dbg(b);
                }
                D.max_t = std::max(D.max_t, dt);
                D.max_excess_t = std::max(D.max_excess_t, dt - (t_tolerance + 0.001 * X.T.magnitude()));
            }
        }
    }
    return D;
}
} // namespace

TEST_CASE("skeleton: ozz sampling matches x-ray")
{
    const std::string gamedata = test_gamedata();
    if (gamedata.empty())
    {
        MESSAGE("XR_TEST_GAMEDATA is not set - skipped");
        return;
    }
    const std::string meshes = gamedata + "meshes/";
    init_math();
    MotionsContainerScope motions;
    TestHost host(meshes);
    LoadedModel<SkeletonAnimated> model;
    const bool loaded = model.load(host, meshes, "actors\\stalker_neutral\\stalker_neutral_1");
    INFO("model file: " << model.path);
    REQUIRE(loaded);
    SkeletonAnimated& anim = *model.instance;
    const shared_motions& set_x = anim.LL_MotionsSlot(0); // stalker_animation
    const vecBones& bones = *anim.bones;

    // без оптимизатора: расходятся только slerp X-Ray / nlerp ozz и точность хранения
    OzzBuildParams exact;
    exact.optimize = false;
    const auto set_exact = OzzMotionSet::Build(set_x, bones, exact);
    REQUIRE(set_exact->stats().motions > 900);
    CHECK(set_exact->stats().failed == 0);
    CHECK(set_exact->TrackCount() == anim.LL_BoneCount());
    const SampleDiff de = compare_sampling(anim, *set_exact, 0.002f);
    CHECK(de.motions == set_exact->stats().motions);
    CHECK(de.max_angle < 1.0);
    CHECK(de.sum_angle / double(de.samples) < 0.05);
    CHECK(de.max_excess_t <= 0.0);

    // как в игре: оптимизатор с допуском 1 мм на 10 см от сустава
    const auto set_opt = OzzMotionSet::Build(set_x, bones, OzzBuildParams{});
    CHECK(set_opt->stats().failed == 0);
    const SampleDiff dopt = compare_sampling(anim, *set_opt, 0.005f);
    CHECK(dopt.max_angle < 2.0);
    CHECK(dopt.sum_angle / double(dopt.samples) < 0.1);
    CHECK(dopt.max_excess_t <= 0.0);
    CHECK(set_opt->stats().bytes < set_exact->stats().bytes);

    // кэш в наборе: второй запрос - тот же объект, без перевода
    const auto cached = OzzMotionSet::Get(set_x, bones);
    CHECK(cached == OzzMotionSet::Get(set_x, bones));
    CHECK(set_x.backend() != nullptr);
    // net236: движения переводятся по запросу, по одному
    CHECK(cached->stats().motions == 0);
    const MotionID idle = anim.ID_Cycle_Safe("norm_torso_0_idle_1");
    CHECK(!cached->HasMotion(idle.idx));
    CHECK(cached->Ensure(idle.idx, 1));
    CHECK(cached->HasMotion(idle.idx));
    CHECK(cached->stats().motions == 1);

    // цена выборки одного движения на все кости: X-Ray (Dequantize по костям) и ozz
    const MotionID probe = anim.ID_Cycle_Safe("norm_torso_0_idle_1");
    REQUIRE(probe.valid());
    const float probe_len = anim.LL_GetRootMotion(probe)->GetLength() - SAMPLE_SPF;
    const int iters = 20000;
    xr_vector<CKey> keys(std::max<size_t>(anim.LL_BoneCount(), set_opt->TrackCount()));
    CBlend B;
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < iters; ++i)
    {
        B.timeCurrent = probe_len * float(i % 997) / 997.f;
        for (u16 b = 0; b < anim.LL_BoneCount(); ++b)
            Dequantize(keys[b], B, *anim.LL_GetMotion(probe, b));
    }
    const double us_x = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / iters;
    OzzSampler sampler;
    t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < iters; ++i)
        set_opt->Sample(sampler, probe.idx, probe_len * float(i % 997) / 997.f, keys.data(), u16(keys.size()));
    const double us_o = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / iters;

    const auto mb = [](u64 bytes) { return double(bytes) / (1024.0 * 1024.0); };
    MESSAGE("stalker_animation: " << set_exact->stats().motions << " motions, x-ray keys "
                                  << mb(set_exact->stats().source_bytes) << " MB");
    MESSAGE("  exact: convert " << set_exact->stats().convert_ms << " ms, " << mb(set_exact->stats().bytes)
                                << " MB, max rot " << de.max_angle << " deg (" << de.worst << "), mean "
                                << de.sum_angle / double(de.samples) << " deg, max T " << de.max_t * 1000.0 << " mm");
    MESSAGE("  optimized: convert " << set_opt->stats().convert_ms << " ms, " << mb(set_opt->stats().bytes)
                                    << " MB, max rot " << dopt.max_angle << " deg (" << dopt.worst << "), mean "
                                    << dopt.sum_angle / double(dopt.samples) << " deg, max T " << dopt.max_t * 1000.0
                                    << " mm");
    MESSAGE("  sample all bones: x-ray " << us_x << " us, ozz " << us_o << " us");
}

// net235 (M1.2): вся поза (бленды торса и ног, иерархия, колбэки) с anim_ozz 1 против 0 -
// в одном кадре, на тех же временах блендов
TEST_CASE("skeleton: pose with anim_ozz matches x-ray")
{
    const std::string gamedata = test_gamedata();
    if (gamedata.empty())
    {
        MESSAGE("XR_TEST_GAMEDATA is not set - skipped");
        return;
    }
    const std::string meshes = gamedata + "meshes/";
    init_math();
    MotionsContainerScope motions;
    TestHost host(meshes);
    LoadedModel<SkeletonAnimated> model;
    const bool loaded = model.load(host, meshes, "actors\\stalker_neutral\\stalker_neutral_1");
    INFO("model file: " << model.path);
    REQUIRE(loaded);
    SkeletonAnimated& anim = *model.instance;

    const MotionID torso = anim.ID_Cycle_Safe("norm_torso_0_idle_1");
    REQUIRE(torso.valid());
    MotionID legs; // то же движение ног, что в тесте выше
    for (const auto& [name, idx] : *anim.LL_MotionsSlot(0).cycle())
    {
        const MotionID id(0, idx);
        if (anim.LL_GetMotionDef(id)->bone_or_part == 0 && anim.get_animation_length(id) > 1.f)
        {
            legs = id;
            break;
        }
    }
    REQUIRE(legs.valid());
    anim.PlayCycle(torso);
    anim.PlayCycle(legs);

    struct RestoreOzz
    {
        int saved{psAnimOzz}, saved_blend{psAnimOzzBlend};
        ~RestoreOzz()
        {
            psAnimOzz = saved;
            psAnimOzzBlend = saved_blend;
        }
    } restore;
    psAnimOzzBlend = 0; // net331: смешивание по умолчанию на ozz - здесь сравниваем только выборку

    const u16 bones = anim.LL_BoneCount();
    xr_vector<Fvector> pos_x(bones);
    float max_diff = 0.f;
    u16 worst = 0;
    double us[2] = {};
    const int frames = 90;
    for (int f = 0; f < frames; ++f)
    {
        host.time += 33;
        ++host.frame;
        for (int ozz = 0; ozz < 2; ++ozz)
        {
            psAnimOzz = ozz;
            // net330: без сброса второй расчёт в том же времени кадра выходит сразу (UCalc_Time)
            // и сравнивал позу X-Ray с ней же
            anim.CalculateBones_Invalidate();
            const auto t0 = std::chrono::steady_clock::now();
            anim.CalculateBones(TRUE);
            if (f > 0) // первый кадр с ozz - ещё и перевод набора
                us[ozz] += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
            REQUIRE(pose_is_valid(anim, 10.f));
            REQUIRE(pose_is_rigid(anim));
            for (u16 b = 0; b < bones; ++b)
            {
                const Fvector& p = anim.LL_GetTransform(b).c;
                if (!ozz)
                    pos_x[b] = p;
                else if (p.distance_to(pos_x[b]) > max_diff)
                {
                    max_diff = p.distance_to(pos_x[b]);
                    worst = b;
                }
            }
        }
    }
    CHECK(max_diff < 0.01f); // 1 см по всей цепочке от корня до кончиков пальцев
    MESSAGE("anim_ozz pose: max bone offset " << max_diff * 1000.f << " mm (" << std::string(anim.LL_BoneName_dbg(worst))
                                              << "), CalculateBones x-ray " << us[0] / (frames - 1) << " us, ozz "
                                              << us[1] / (frames - 1) << " us");
}

// net330 (M2.1, §4.6): смешивание позы на ozz BlendingJob против X-Ray по костям. Ключи -
// X-Ray (anim_ozz 0) в обоих расчётах, отличается только смешивание. Там, где у кости в канале
// один бленд (часть тела, аддитивный канал 2), ozz обязан дать то же с точностью float.
// Где блендов канала два и больше (переход, FX), ozz смешивает nlerp, X-Ray - slerp
// последовательно по весам; прототип на ключах сталкера (doc/physics_plan.md §4.6): при
// ключах костей ближе 60° - до 0.4 см, 60-90° - до 2.5 см. Здесь - порог 5 см и отчёт.
TEST_CASE("skeleton: pose with anim_ozz_blend matches x-ray")
{
    const std::string gamedata = test_gamedata();
    if (gamedata.empty())
    {
        MESSAGE("XR_TEST_GAMEDATA is not set - skipped");
        return;
    }
    const std::string meshes = gamedata + "meshes/";
    init_math();
    MotionsContainerScope motions;
    TestHost host(meshes);
    LoadedModel<SkeletonAnimated> model;
    const bool loaded = model.load(host, meshes, "actors\\stalker_neutral\\stalker_neutral_1");
    INFO("model file: " << model.path);
    REQUIRE(loaded);
    SkeletonAnimated& anim = *model.instance;

    const MotionID torso = anim.ID_Cycle_Safe("norm_torso_0_idle_1");
    REQUIRE(torso.valid());
    const u16 torso_part = anim.LL_GetMotionDef(torso)->bone_or_part;
    MotionID legs, torso2;
    bool torso2_group = false;
    for (const auto& [name, idx] : *anim.LL_MotionsSlot(0).cycle())
    {
        const MotionID id(0, idx);
        const CMotionDef* def = anim.LL_GetMotionDef(id);
        if (!legs.valid() && def->bone_or_part == 0 && anim.get_animation_length(id) > 1.f)
            legs = id;
        // второе движение торса для переходов: лучше из той же группы (похожая поза)
        if (id != torso && def->bone_or_part == torso_part && anim.get_animation_length(id) > 1.f)
        {
            const bool group = strstr(name.c_str(), "norm_torso_0_") == name.c_str();
            if (!torso2.valid() || (group && !torso2_group))
            {
                torso2 = id;
                torso2_group = group;
            }
        }
    }
    REQUIRE(legs.valid());
    REQUIRE(torso2.valid());
    MotionID fx;
    for (const auto& [name, idx] : *anim.LL_MotionsSlot(0).fx())
    {
        fx = MotionID(0, idx);
        break;
    }
    anim.PlayCycle(torso);
    anim.PlayCycle(legs);

    struct Restore
    {
        int ozz{psAnimOzz}, blend{psAnimOzzBlend};
        ~Restore()
        {
            psAnimOzz = ozz;
            psAnimOzzBlend = blend;
        }
    } restore;
    psAnimOzz = 0;

    const u16 bones = anim.LL_BoneCount();
    // кадр со смешиванием: у какой-то кости в канале два бленда с весом
    auto mixed_frame = [&] {
        for (u16 b = 0; b < bones; ++b)
        {
            int count[MAX_CHANNELS]{};
            for (const CBlend* B : anim.LL_GetBlendInstance(b).blend_vector())
                if (B->blendAmount > 1e-3f && ++count[B->channel] > 1)
                    return true;
        }
        return false;
    };
    xr_vector<Fvector> pos_x(bones);
    float max_single = 0.f, max_mixed = 0.f;
    u16 worst_single = 0, worst_mixed = 0;
    int frames_mixed = 0;
    int rigid_reports = 0;
    int not_rigid[2] = {};
    double us[2] = {};
    const int frames = 120;
    for (int f = 0; f < frames; ++f)
    {
        // переходы торса, FX поверх, аддитивный канал 2
        if (f == 30)
            anim.PlayCycle(torso2, TRUE);
        if (f == 50)
            anim.PlayCycle(torso, TRUE);
        if (f == 70 && fx.valid())
            anim.PlayFX(fx, 1.f);
        if (f == 90)
            anim.LL_PlayCycle(torso_part, torso2, FALSE, nullptr, nullptr, 2);
        host.time += 33;
        ++host.frame;
        bool mixed = false;
        for (int ozz = 0; ozz < 2; ++ozz)
        {
            psAnimOzzBlend = ozz;
            anim.CalculateBones_Invalidate();
            const auto t0 = std::chrono::steady_clock::now();
            anim.CalculateBones(TRUE);
            us[ozz] += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
            REQUIRE(pose_is_valid(anim, 10.f));
            if (!ozz)
            {
                // веса - после UpdateTracks первого расчёта: до него только что начатый
                // переход ещё с весом 0 и кадр сошёл бы за кадр без смешивания
                mixed = mixed_frame();
                frames_mixed += mixed;
            }
            // net330: вместо REQUIRE(pose_is_rigid) - какая кость, в каком расчёте и из каких блендов
            {
                float worst_row = 0.f;
                u16 worst_bone = BI_NONE;
                for (u16 b = 0; b < bones; ++b)
                {
                    if (!anim.LL_GetBoneVisible(b))
                        continue;
                    const Fmatrix& m = anim.LL_GetTransform(b);
                    for (const float len : {m.i.magnitude(), m.j.magnitude(), m.k.magnitude()})
                        if (_abs(len - 1.f) > worst_row)
                        {
                            worst_row = _abs(len - 1.f);
                            worst_bone = b;
                        }
                }
                if (worst_row > 0.01f && ozz && rigid_reports < 6)
                {
                    ++rigid_reports;
                    const Fmatrix& m = anim.LL_GetTransform(worst_bone);
                    std::ostringstream os;
                    os << "not rigid: frame " << f << (ozz ? " ozz" : " x-ray") << ", bone "
                       << anim.LL_BoneName_dbg(worst_bone) << " rows " << m.i.magnitude() << " "
                       << m.j.magnitude() << " " << m.k.magnitude() << "; blends:";
                    for (const CBlend* B : anim.LL_GetBlendInstance(worst_bone).blend_vector())
                        os << " [ch " << int(B->channel) << " w " << B->blendAmount << " t " << B->timeCurrent
                           << " motion " << B->motionID.slot << ":" << B->motionID.idx << "]";
                    // ключи X-Ray этой кости и их длины (единичны ли кватернионы)
                    SKeyTable keys;
                    anim.LL_BuldBoneMatrixDequatize(&anim.LL_GetData(worst_bone), u8(-1), keys);
                    os << "; |Q| x-ray:";
                    for (int c = 0; c < MAX_CHANNELS; ++c)
                        for (int k = 0; k < keys.chanel_blend_conts[c]; ++k)
                            os << " ch" << c << "=" << _sqrt(keys.keys[c][k].Q.magnitude());
                    // родитель - вдруг кривизна пришла сверху
                    const u16 parent = anim.LL_GetData(worst_bone).GetParentID();
                    if (parent != BI_NONE)
                    {
                        const Fmatrix& pm = anim.LL_GetTransform(parent);
                        os << "; parent " << anim.LL_BoneName_dbg(parent) << " rows " << pm.i.magnitude() << " "
                           << pm.j.magnitude() << " " << pm.k.magnitude();
                    }
                    MESSAGE(os.str());
                }
                if (worst_row > 0.01f)
                    ++not_rigid[ozz];
            }
            for (u16 b = 0; b < bones; ++b)
            {
                const Fvector& p = anim.LL_GetTransform(b).c;
                if (!ozz)
                {
                    pos_x[b] = p;
                    continue;
                }
                const float d = p.distance_to(pos_x[b]);
                float& max = mixed ? max_mixed : max_single;
                if (d > max)
                {
                    max = d;
                    (mixed ? worst_mixed : worst_single) = b;
                }
            }
        }
    }
    MESSAGE("not rigid frames: x-ray " << not_rigid[0] << ", ozz " << not_rigid[1]);
    // X-Ray в переходах сам даёт кости с масштабом до 3%: slerp у Fquaternion считает угол
    // приближённым _acos_ (многочлен), и смесь двух единичных ключей - не единичная (замер:
    // палец и кисть при весах 0.5/0.5 - строки 0.97). У ozz выход нормирован. Поэтому здесь
    // жёсткость требуется только от ozz, у X-Ray - отчёт.
    CHECK(not_rigid[1] == 0);
    CHECK(frames_mixed > 0); // переходы действительно смешивались
    CHECK(max_single < 0.001f); // один бленд в канале - 1 мм
    CHECK(max_mixed < 0.05f);
    MESSAGE("anim_ozz_blend pose: one blend per channel max " << max_single * 1000.f << " mm ("
                                                              << std::string(anim.LL_BoneName_dbg(worst_single)) << "), mixing "
                                                              << frames_mixed << " frames max " << max_mixed * 1000.f
                                                              << " mm (" << std::string(anim.LL_BoneName_dbg(worst_mixed))
                                                              << "), CalculateBones x-ray " << us[0] / frames
                                                              << " us, ozz " << us[1] / frames << " us");
}
