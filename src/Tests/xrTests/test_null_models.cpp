// net358 (B2.5, шаг 2; doc/render_plan.md): модели null-рендера без модуля рендера и игры.
// Пул null-рендера (Layers/xrRenderNull/NullModels.*) грузит .ogf с диска: скелет, меши на ЦП,
// грани костей; проверяются IKinematics(Animated) через smart_cast-путь игры (dcast_*),
// PickBone и EnumBoneVertices по мешу на ЦП, счётчики пула.
//
// Нужны данные игры: XR_TEST_GAMEDATA - путь к распакованной gamedata ЗП (как у
// test_skeleton.cpp). Без неё тесты сообщают, что пропущены, и проходят.
#include "tests.h"

#include "Engine/xrEngine/api/engine/EnnumerateVertices.h"
#include "Engine/Render/xrRenderNull/NullModels.h"
#include "Core/xrCore/FMesh.hpp"

#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <vector>

using namespace xray::render::render_null;

namespace
{
std::string null_test_gamedata()
{
    const char* env = std::getenv("XR_TEST_GAMEDATA");
    if (!env || !env[0])
        return {};
    std::string root = env;
    if (root.size() >= 2 && root.front() == '"' && root.back() == '"')
        root = root.substr(1, root.size() - 2);
    if (root.empty())
        return {};
    if (root.back() != '\\' && root.back() != '/')
        root += '/';
    return root;
}

std::string null_native_path(std::string path)
{
#if !defined(XR_PLATFORM_WINDOWS)
    for (char& c : path)
        if (c == '\\')
            c = '/';
#endif
    return path;
}

constexpr u16 MTL_NAMED = 7;   // у кости есть имя материала
constexpr u16 MTL_DEFAULT = 3; // "default_object"

// Окружение пула без игры: файлы - с диска, время и кадр - от теста.
class TestNullEnv final : public NullModelEnv
{
    std::string m_meshes;
    std::map<IReader*, std::vector<char>> m_open;

    IReader* open(const std::string& path)
    {
        std::ifstream file(null_native_path(path), std::ios::binary | std::ios::ate);
        if (!file)
            return nullptr;
        std::vector<char> data(size_t(file.tellg()));
        file.seekg(0);
        if (!file.read(data.data(), std::streamsize(data.size())))
            return nullptr;
        IReader* reader = xr_new<IReader>(data.data(), data.size());
        m_open.emplace(reader, std::move(data));
        return reader;
    }

    void close(IReader* reader)
    {
        m_open.erase(reader);
        xr_delete(reader);
    }

public:
    u32 time{ 1000 };
    u32 frame{ 1 };

    explicit TestNullEnv(std::string meshes) : m_meshes(std::move(meshes)) {}

    ~TestNullEnv() override
    {
        CHECK(m_open.empty());
    }

    u32 TimeGlobal() override
    {
        return time;
    }

    u32 Frame() override
    {
        return frame;
    }

    IReader* OpenModel(pcstr name) override
    {
        return open(m_meshes + name + ".ogf");
    }

    void CloseModel(IReader* reader) override
    {
        close(reader);
    }

    u16 MaterialIdx(pcstr name) override
    {
        return name && name[0] ? MTL_NAMED : MTL_DEFAULT;
    }

    IReader* OpenMotions(xray::anim::ISkeletonHost&, pcstr omf_path) override
    {
        return open(m_meshes + omf_path);
    }

    void CloseMotions(xray::anim::ISkeletonHost&, IReader* reader) override
    {
        close(reader);
    }

    void ListMotions(xray::anim::ISkeletonHost&, pcstr, xr_vector<xr_string>&) override {}

    // #include в user data моделей сталкеров - конфиги игры; без FS игры пропускаются
    static bool no_includes(pcstr)
    {
        return false;
    }

    CInifile* CreateUserData(xray::anim::ISkeletonHost&, IReader* data) override
    {
        return xr_new<CInifile>(data, "xrTests\\", CInifile::allow_include_func_t(&no_includes));
    }

    void LoadPartition(xray::anim::ISkeletonHost&, CPartition&, xray::anim::SkeletonPose&, pcstr) override {}
};

struct CountVertices : SEnumVerticesCallback
{
    u32 count{};
    Fvector sum{ 0.f, 0.f, 0.f };

    void operator()(const Fvector& p) override
    {
        ++count;
        sum.add(p);
    }
};

size_t bone_faces(IKinematics& K, u16 bone)
{
    size_t n = 0;
    for (const auto& faces : K.LL_GetData(bone).child_faces)
        n += faces.size();
    return n;
}
} // namespace

TEST_CASE("null models: stalker skeleton, pick and pool")
{
    const std::string gamedata = null_test_gamedata();
    if (gamedata.empty())
    {
        MESSAGE("XR_TEST_GAMEDATA is not set - skipped");
        return;
    }
    Fidentity.identity(); // Core не поднят (см. test_skeleton.cpp)
    TestNullEnv env(gamedata + "meshes/");
    NullModelPool pool(env);

    pcstr name = "actors\\stalker_neutral\\stalker_neutral_1";
    IRenderVisual* V = pool.Create(name);
    REQUIRE(V != nullptr);
    CHECK(V->getType() == MT_SKELETON_ANIM);

    // путь игры: smart_cast от визуала
    IKinematics* K = V->dcast_PKinematics();
    IKinematicsAnimated* KA = V->dcast_PKinematicsAnimated();
    REQUIRE(K != nullptr);
    REQUIRE(KA != nullptr);
    CHECK(K->dcast_RenderVisual() == V);
    CHECK(KA->dcast_PKinematics() == K);
    CHECK(K->LL_BoneCount() == 47);

    // меши на ЦП и грани костей
    auto* NK = dynamic_cast<NullKinematics*>(V);
    REQUIRE(NK != nullptr);
    REQUIRE(!NK->children.empty());
    size_t vertices = 0, indices = 0;
    for (u32 i = 0; i < NK->children.size(); ++i)
    {
        const NullSkinnedMesh* mesh = NK->LL_GetChild(i);
        REQUIRE(mesh != nullptr);
        CHECK(mesh->child_idx() == i);
        vertices += mesh->mesh()->vertices.size();
        indices += mesh->mesh()->indices.size();
    }
    CHECK(vertices > 1000);
    CHECK(indices % 3 == 0);

    const u16 head = K->LL_BoneID("bip01_head");
    REQUIRE(head != BI_NONE);
    CHECK(bone_faces(*K, head) > 0);

    // материалы костей - от окружения
    for (u16 b = 0; b < K->LL_BoneCount(); ++b)
    {
        const u16 mtl = K->LL_GetData(b).game_mtl_idx;
        CHECK((mtl == MTL_NAMED || mtl == MTL_DEFAULT));
    }

    // поза: движения торса и ног (как test_skeleton.cpp), несколько кадров
    const MotionID torso = KA->ID_Cycle_Safe("norm_torso_0_idle_1");
    REQUIRE(torso.valid());
    MotionID legs;
    for (const auto& [motion, idx] : *KA->LL_MotionsSlot(0).cycle())
    {
        const MotionID id(0, idx);
        if (KA->LL_GetMotionDef(id)->bone_or_part == 0 && KA->get_animation_length(id) > 1.f)
        {
            legs = id;
            break;
        }
    }
    REQUIRE(legs.valid());
    CHECK(KA->PlayCycle(torso) != nullptr);
    CHECK(KA->PlayCycle(legs) != nullptr);
    for (int f = 0; f < 10; ++f)
    {
        env.time += 33;
        ++env.frame;
        KA->UpdateTracks();
        K->CalculateBones(TRUE);
    }
    const Fvector head_pos = K->LL_GetTransform(head).c;
    CHECK(head_pos.y > 1.f);
    CHECK(head_pos.y < 2.2f);
    Fvector size;
    K->GetBox().getsize(size);
    CHECK(size.y > 1.f); // бокс видимости обновлён позой (OnPoseBounds)

    // PickBone: лучи к голове с четырёх сторон - хоть один попадает в её грани рядом с ней
    Fmatrix xform;
    xform.identity();
    const Fvector dirs[] = {
        {  0, 0, -1 },
        {  0, 0,  1 },
        {  1, 0,  0 },
        { -1, 0,  0 }
    };
    int hits = 0;
    for (const Fvector& d : dirs)
    {
        Fvector start;
        start.mad(head_pos, d, -2.f);
        IKinematics::pick_result r;
        if (K->PickBone(xform, r, 5.f, start, d, head))
        {
            ++hits;
            Fvector center;
            center.add(r.tri[0], r.tri[1]).add(r.tri[2]).div(3.f);
            CHECK(center.distance_to(head_pos) < 0.5f);
            CHECK(r.dist < 2.5f); // от начала луча (2 м от начала кости) до поверхности головы
        }
    }
    CHECK(hits > 0);

    // EnumBoneVertices: вершины граней головы в позе привязки - вверху модели
    CountVertices cv;
    K->EnumBoneVertices(cv, head);
    REQUIRE(cv.count > 0);
    cv.sum.div(float(cv.count));
    CHECK(cv.sum.y > 1.f);

    const size_t head_faces = bone_faces(*K, head);
    const size_t meshes = NK->children.size(); // после ClearPool визуала уже нет

    // пул: экземпляры, свободные, повторное использование, выгрузка
    CHECK(pool.stats().models == 1);
    CHECK(pool.stats().instances == 1);
    IRenderVisual* V2 = pool.Create(name);
    REQUIRE(V2 != nullptr);
    CHECK(V2 != V);
    CHECK(V2->dcast_PKinematics()->LL_GetData(head).child_faces.size() == NK->children.size()); // общие кости
    CHECK(pool.stats().instances == 2);
    pool.Delete(V2);
    CHECK(V2 == nullptr);
    CHECK(pool.stats().free == 1);
    IRenderVisual* V3 = pool.Create(name); // свободный экземпляр
    CHECK(pool.stats().free == 0);
    CHECK(pool.stats().instances == 2);
    pool.Delete(V3);
    pool.Delete(V);
    CHECK(pool.stats().free == 2);
    pool.ClearPool(true);
    CHECK(pool.stats().free == 0);
    CHECK(pool.stats().instances == 0);
    CHECK(pool.stats().models == 0);

    MESSAGE("null stalker_neutral_1: meshes " << meshes << ", vertices " << vertices << ", triangles " << indices / 3 << ", head faces " << head_faces
                                              << ", pick hits " << hits << "/4");
}

TEST_CASE("null models: rigid skeleton")
{
    const std::string gamedata = null_test_gamedata();
    if (gamedata.empty())
    {
        MESSAGE("XR_TEST_GAMEDATA is not set - skipped");
        return;
    }
    Fidentity.identity();
    TestNullEnv env(gamedata + "meshes/");
    NullModelPool pool(env);

    IRenderVisual* V = pool.Create("dynamics\\door\\door_garbage_01");
    REQUIRE(V != nullptr);
    CHECK(V->getType() == MT_SKELETON_RIGID);
    IKinematics* K = V->dcast_PKinematics();
    REQUIRE(K != nullptr);
    CHECK(V->dcast_PKinematicsAnimated() == nullptr);
    CHECK(K->LL_BoneCount() == 3);
    K->CalculateBones(TRUE);
    for (u16 b = 0; b < K->LL_BoneCount(); ++b)
        CHECK(_valid(K->LL_GetTransform(b)));

    xr_vector<xr_vector<u16>> groups;
    CHECK(K->LL_GetBoneGroups(groups) > 0); // по граням мешей
    pool.Delete(V, true);                   // сразу выгрузить
    CHECK(pool.stats().models == 0);
}
