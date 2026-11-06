#pragma once
// net358 (B2.5, шаг 2; doc/render_plan.md): модели null-рендера - визуалы и скелеты без
// устройства. Сервер (-headless) получает от рендера только это: IRenderVisual с vis_data,
// IKinematics / IKinematicsAnimated (smart_cast от визуала, попадания по костям, физика) и
// меш на ЦП для PickBone / EnumBoneVertices. Шейдеров, буферов вершин, LOD и следов на теле нет.
//
// Скелет - то же ядро, что у R4: xray::anim::SkeletonPose / SkeletonAnimated (xrAnimation),
// визуал - тонкий фасад над ним, как CKinematics / CKinematicsAnimated в xrRender
// (Layers/xrRender/SkeletonCustom.h, SkeletonAnimated.h), но без классов рендера и заголовков
// D3D/GL. Пул моделей повторяет CModelPool (Layers/xrRender/ModelPool.cpp): базовые модели,
// экземпляры, свободные экземпляры по имени, отложенного удаления нет (сервер не рисует).
//
// Что нужно снаружи (файлы, материалы, время кадра) - NullModelEnv: игра даёт FS и GMLib,
// тест (xrTests/test_null_models.cpp) - файлы с диска.

#include "Engine/xrEngine/api/render/Kinematics.h"
#include "Engine/xrEngine/api/render/KinematicsAnimated.h"
#include "Engine/xrEngine/api/engine/vis_common.h"
#include "Engine/xrEngine/animation/SkeletonAnimated.h"

#include <memory>

namespace xray::render::render_null
{
class NullModelPool;
class NullKinematics;

// Что пулу и скелетам нужно снаружи.
class NullModelEnv
{
public:
    virtual ~NullModelEnv() = default;

    virtual u32 TimeGlobal() = 0; // время кадра, мс
    virtual u32 Frame() = 0; // номер кадра
    virtual pcstr HudSection() { return ""; } // для текста ошибок загрузки движений

    // Файл модели: name - в нижнем регистре, без расширения. nullptr - файла нет.
    virtual IReader* OpenModel(pcstr name) = 0;
    virtual void CloseModel(IReader* reader) = 0;

    // Материал кости (game_mtl_idx): имя из модели или nullptr - материал по умолчанию.
    virtual u16 MaterialIdx(pcstr game_mtl_name) = 0;

    // Файлы скелета - по умолчанию как у ISkeletonHost (FS игры: $level$, $game_meshes$,
    // $game_config$); тест подставляет свои.
    virtual IReader* OpenMotions(anim::ISkeletonHost& host, pcstr omf_path)
    {
        return host.ISkeletonHost::HostOpenMotions(omf_path);
    }
    virtual void CloseMotions(anim::ISkeletonHost& host, IReader* reader)
    {
        host.ISkeletonHost::HostCloseMotions(reader);
    }
    virtual void ListMotions(anim::ISkeletonHost& host, pcstr mask, xr_vector<xr_string>& names)
    {
        host.ISkeletonHost::HostListMotions(mask, names);
    }
    virtual CInifile* CreateUserData(anim::ISkeletonHost& host, IReader* data)
    {
        return host.ISkeletonHost::HostCreateUserData(data);
    }
    virtual void LoadPartition(anim::ISkeletonHost& host, CPartition& partition, anim::SkeletonPose& pose, pcstr model)
    {
        host.ISkeletonHost::HostLoadPartition(partition, pose, model);
    }
};

// Визуал без геометрии: тип, бокс и сфера из заголовка .ogf. Им же становятся обычные,
// прогрессивные и прочие не скелетные модели - серверу от них нужны только vis_data.
class NullVisual : public IRenderVisual
{
public:
    u32 Type{};
    vis_data vis;
#ifdef DEBUG
    shared_str dbg_name;
    shared_str getDebugName() override { return dbg_name; }
#endif

    explicit NullVisual(NullModelPool& pool) : m_pool(pool) { vis.clear(); }
    ~NullVisual() override = default;

    vis_data& getVisData() override { return vis; }
    u32 getType() const override { return Type; }

    virtual void Load(pcstr name, IReader* data);
    virtual void Copy(NullVisual& from); // экземпляр от базовой модели
    virtual void Spawn() {}
    virtual void Depart() {}
    virtual void Release() {} // общие данные - только у базовой модели

    NullModelPool& pool() const { return m_pool; }

protected:
    NullModelPool& m_pool;
};

// Иерархия: дети из OGF_CHILDREN (как FHierrarhyVisual).
class NullHierarchy : public NullVisual
{
public:
    xr_vector<NullVisual*> children;
    bool dont_delete{}; // дети чужие (OGF_CHILDREN_L - визуалы уровня)

    explicit NullHierarchy(NullModelPool& pool) : NullVisual(pool) {}
    ~NullHierarchy() override;

    void Load(pcstr name, IReader* data) override;
    void Copy(NullVisual& from) override;
    void Release() override;
    IRenderVisual* getSubModel(u8 idx) override { return idx < children.size() ? children[idx] : nullptr; }
};

// Меш скелета (MT_SKELETON_GEOMDEF_PM / _ST) на ЦП: позиции в позе привязки, до 4 костей на
// вершину и индексы старшего LOD - ровно то, что читают PickBone, EnumBoneVertices и сбор
// граней костей (CBoneData::child_faces) в CSkeletonX.
class NullSkinnedMesh final : public NullVisual
{
public:
    struct Vertex
    {
        Fvector P; // поза привязки
        u16 m[4]; // кости
        float w[4]; // веса: позиция = сумма w[i] * (кость[i] * P)
        u8 links; // сколько костей (1..4) - столько граней и получают кости, как в CSkeletonX
    };
    struct Mesh
    {
        xr_vector<Vertex> vertices;
        xr_vector<u16> indices; // окно старшего LOD: номер грани = индекс / 3
    };

    explicit NullSkinnedMesh(NullModelPool& pool) : NullVisual(pool) {}

    void Load(pcstr name, IReader* data) override;
    void Copy(NullVisual& from) override;

    void AfterLoad(NullKinematics& parent, u16 child_idx); // грани - в кости родителя
    void SetParent(NullKinematics* parent) { m_parent = parent; }

    bool PickBone(IKinematics::pick_result& r, float dist, const Fvector& start, const Fvector& dir, u16 bone_id) const;
    void EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id) const;

    const Mesh* mesh() const { return m_mesh.get(); }
    u16 child_idx() const { return m_child_idx; }

private:
    void skinned(const Vertex& v, Fvector& p) const;

    std::shared_ptr<const Mesh> m_mesh; // общий у базовой модели и экземпляров
    NullKinematics* m_parent{};
    u16 m_child_idx{u16(-1)};
};

// Скелет: фасад над позой xrAnimation (как CKinematics).
class NullKinematics : public NullHierarchy, public IKinematics, public anim::ISkeletonHost
{
    using inherited = NullHierarchy;

protected:
    anim::SkeletonPose* m_pose;
    NullKinematics(NullModelPool& pool, anim::SkeletonPose* pose); // анимированный подставляет свою позу

public:
    explicit NullKinematics(NullModelPool& pool) : NullKinematics(pool, nullptr) {}
    ~NullKinematics() override;

    anim::SkeletonPose& pose() { return *m_pose; }
    NullSkinnedMesh* LL_GetChild(u32 idx) const;

    // NullVisual
    void Load(pcstr name, IReader* data) override;
    void Copy(NullVisual& from) override;
    void Spawn() override;
    void Depart() override;
    void Release() override;

    // IRenderVisual / IKinematics
    IKinematics* dcast_PKinematics() override { return this; }
    IKinematicsAnimated* dcast_PKinematicsAnimated() override { return nullptr; }
    IRenderVisual* dcast_RenderVisual() override { return this; }

    void Bone_Calculate(CBoneData* bd, Fmatrix* parent) override { m_pose->Bone_Calculate(bd, parent); }
    void Bone_GetAnimPos(Fmatrix& pos, u16 id, u8 channel_mask, bool ignore_callbacks) override
    {
        m_pose->Bone_GetAnimPos(pos, id, channel_mask, ignore_callbacks);
    }

    bool PickBone(const Fmatrix& parent_xform, pick_result& r, float dist, const Fvector& start, const Fvector& dir,
        u16 bone_id) override;
    void EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id) override;

    u16 LL_BoneID(LPCSTR B) override { return m_pose->LL_BoneID(B); }
    u16 LL_BoneID(const shared_str& B) override { return m_pose->LL_BoneID(B); }
    LPCSTR LL_BoneName_dbg(u16 ID) override { return m_pose->LL_BoneName_dbg(ID); }

    CInifile* LL_UserData() override { return m_pose->pUserData; }
    accel* LL_Bones() override { return m_pose->bone_map_N; }
    CBoneInstance& LL_GetBoneInstance(u16 bone_id) override { return m_pose->LL_GetBoneInstance(bone_id); }
    CBoneData& LL_GetData(u16 bone_id) override { return m_pose->LL_GetData(bone_id); }
    const IBoneData& GetBoneData(u16 bone_id) const override { return m_pose->LL_GetData(bone_id); }
    u16 LL_BoneCount() const override { return m_pose->LL_BoneCount(); }
    u16 LL_VisibleBoneCount() override { return m_pose->LL_VisibleBoneCount(); }
    Fmatrix& LL_GetTransform(u16 bone_id) override { return m_pose->LL_GetTransform(bone_id); }
    const Fmatrix& LL_GetTransform(u16 bone_id) const override
    {
        return static_cast<const anim::SkeletonPose&>(*m_pose).LL_GetTransform(bone_id);
    }
    Fmatrix& LL_GetTransform_R(u16 bone_id) override { return m_pose->LL_GetTransform_R(bone_id); }
    Fobb& LL_GetBox(u16 bone_id) override { return m_pose->LL_GetBox(bone_id); }
    const Fbox& GetBox() const override { return vis.box; }
    void LL_GetBindTransform(xr_vector<Fmatrix>& matrices) override { m_pose->LL_GetBindTransform(matrices); }
    int LL_GetBoneGroups(xr_vector<xr_vector<u16>>& groups) override;

    u16 LL_GetBoneRoot() override { return m_pose->LL_GetBoneRoot(); }
    void LL_SetBoneRoot(u16 bone_id) override { m_pose->LL_SetBoneRoot(bone_id); }

    BOOL LL_GetBoneVisible(u16 bone_id) override { return m_pose->LL_GetBoneVisible(bone_id); }
    void LL_SetBoneVisible(u16 bone_id, BOOL val, BOOL bRecursive) override
    {
        m_pose->LL_SetBoneVisible(bone_id, val, bRecursive);
    }
    u64 LL_GetBonesVisible() override { return m_pose->LL_GetBonesVisible(); }
    void LL_SetBonesVisible(u64 mask) override { m_pose->LL_SetBonesVisible(mask); }

    void LL_AddTransformToBone(KinematicsABT::additional_bone_transform& offset) override
    {
        m_pose->LL_AddTransformToBone(offset);
    }
    void LL_ClearAdditionalTransform(u16 bone_id) override { m_pose->LL_ClearAdditionalTransform(bone_id); }

    void CalculateBones(BOOL bForceExact = FALSE) override { m_pose->CalculateBones(bForceExact); }
    void CalculateBones_Invalidate() override { m_pose->CalculateBones_Invalidate(); }
    void Callback(UpdateCallback C, void* Param) override
    {
        m_pose->Update_Callback = C;
        m_pose->Update_Callback_Param = Param;
    }
    void SetUpdateCallback(UpdateCallback pCallback) override { m_pose->Update_Callback = pCallback; }
    void SetUpdateCallbackParam(void* pCallbackParam) override { m_pose->Update_Callback_Param = pCallbackParam; }
    UpdateCallback GetUpdateCallback() override { return m_pose->Update_Callback; }
    void* GetUpdateCallbackParam() override { return m_pose->Update_Callback_Param; }

#ifdef DEBUG
    void DebugRender(Fmatrix&) override {} // рисовать нечем
    shared_str getDebugName() override { return dbg_name; }
#endif

    // ISkeletonHost
    IKinematics* HostKinematics() override { return this; }
    IKinematicsAnimated* HostAnimated() override { return nullptr; }
    u32 HostTimeGlobal() override;
    u32 HostFrame() override;
    pcstr HostHudSection() override;
    shared_str HostDebugName() override;
    void OnPoseCalculateBegin() override {}
    void OnPoseCalculateEnd() override {}
    void OnPoseBounds(const Fbox& box) override;
    void OnPoseVisibilityChanged() override {} // невидимые меши прячет только отрисовка
    IReader* HostOpenMotions(pcstr omf_path) override;
    void HostCloseMotions(IReader* reader) override;
    void HostListMotions(pcstr mask, xr_vector<xr_string>& names) override;
    CInifile* HostCreateUserData(IReader* data) override;
    void HostLoadPartition(CPartition& partition, anim::SkeletonPose& target, pcstr model_name) override;

private:
    void LL_Validate();
};

// Анимированный скелет: фасад над SkeletonAnimated (как CKinematicsAnimated).
class NullKinematicsAnimated final : public NullKinematics, public IKinematicsAnimated
{
    using inherited = NullKinematics;

public:
    explicit NullKinematicsAnimated(NullModelPool& pool);
    ~NullKinematicsAnimated() override = default;

    anim::SkeletonAnimated& anim() { return static_cast<anim::SkeletonAnimated&>(*m_pose); }
    const anim::SkeletonAnimated& anim() const { return static_cast<const anim::SkeletonAnimated&>(*m_pose); }

    void Load(pcstr name, IReader* data) override;

    IKinematicsAnimated* dcast_PKinematicsAnimated() override { return this; }
    IRenderVisual* dcast_RenderVisual() override { return this; }
    IKinematics* dcast_PKinematics() override { return this; }
    IKinematicsAnimated* HostAnimated() override { return this; }

    void OnCalculateBones() override { anim().OnCalculateBones(); }
#ifdef DEBUG
    std::pair<LPCSTR, LPCSTR> LL_MotionDefName_dbg(MotionID ID) override { return anim().LL_MotionDefName_dbg(ID); }
    void LL_DumpBlends_dbg() override { anim().LL_DumpBlends_dbg(); }
#endif
    u32 LL_PartBlendsCount(u32 bone_part_id) override { return anim().LL_PartBlendsCount(bone_part_id); }
    CBlend* LL_PartBlend(u32 bone_part_id, u32 n) override { return anim().LL_PartBlend(bone_part_id, n); }
    void LL_IterateBlends(IterateBlendsCallback& callback) override { anim().LL_IterateBlends(callback); }

    u16 LL_MotionsSlotCount() override { return anim().LL_MotionsSlotCount(); }
    const shared_motions& LL_MotionsSlot(u16 idx) override { return anim().LL_MotionsSlot(idx); }
    CMotionDef* LL_GetMotionDef(MotionID id) override { return anim().LL_GetMotionDef(id); }
    CMotion* LL_GetRootMotion(MotionID id) override { return anim().LL_GetRootMotion(id); }
    CMotion* LL_GetMotion(MotionID id, u16 bone_id) override { return anim().LL_GetMotion(id, bone_id); }
    void LL_BuldBoneMatrixDequatize(const CBoneData* bd, u8 channel_mask, SKeyTable& keys) override
    {
        anim().LL_BuldBoneMatrixDequatize(bd, channel_mask, keys);
    }
    void LL_BoneMatrixBuild(CBoneInstance& bi, const Fmatrix* parent, const SKeyTable& keys) override
    {
        anim().LL_BoneMatrixBuild(bi, parent, keys);
    }

    void LL_AddTransformToBone(KinematicsABT::additional_bone_transform& offset) override
    {
        inherited::LL_AddTransformToBone(offset);
    }
    void LL_ClearAdditionalTransform(u16 bone_id) override { inherited::LL_ClearAdditionalTransform(bone_id); }

    IBlendDestroyCallback* GetBlendDestroyCallback() override { return anim().GetBlendDestroyCallback(); }
    void SetBlendDestroyCallback(IBlendDestroyCallback* cb) override { anim().SetBlendDestroyCallback(cb); }
    void SetUpdateTracksCalback(IUpdateTracksCallback* callback) override { anim().SetUpdateTracksCalback(callback); }
    IUpdateTracksCallback* GetUpdateTracksCalback() override { return anim().GetUpdateTracksCalback(); }

    MotionID LL_MotionID(LPCSTR B) override { return anim().LL_MotionID(B); }
    u16 LL_PartID(LPCSTR B) override { return anim().LL_PartID(B); }

    CBlend* LL_PlayCycle(u16 partition, MotionID motion, BOOL bMixing, float blendAccrue, float blendFalloff,
        float Speed, BOOL noloop, PlayCallback callback, LPVOID CallbackParam, u8 channel = 0) override
    {
        return anim().LL_PlayCycle(
            partition, motion, bMixing, blendAccrue, blendFalloff, Speed, noloop, callback, CallbackParam, channel);
    }
    CBlend* LL_PlayCycle(u16 partition, MotionID motion, BOOL bMixIn, PlayCallback callback, LPVOID CallbackParam,
        u8 channel = 0) override
    {
        return anim().LL_PlayCycle(partition, motion, bMixIn, callback, CallbackParam, channel);
    }
    void LL_CloseCycle(u16 partition, u8 mask_channel = (1 << 0)) override { anim().LL_CloseCycle(partition, mask_channel); }
    void LL_SetChannelFactor(u16 channel, float factor) override { anim().LL_SetChannelFactor(channel, factor); }

    void UpdateTracks() override { anim().UpdateTracks(); }
    void LL_UpdateTracks(float dt, bool b_force, bool leave_blends) override
    {
        anim().LL_UpdateTracks(dt, b_force, leave_blends);
    }

    MotionID ID_Cycle(LPCSTR N) override { return anim().ID_Cycle(N); }
    MotionID ID_Cycle_Safe(LPCSTR N) override { return anim().ID_Cycle_Safe(N); }
    MotionID ID_Cycle(shared_str N) override { return anim().ID_Cycle(N); }
    MotionID ID_Cycle_Safe(shared_str N) override { return anim().ID_Cycle_Safe(N); }
    CBlend* PlayCycle(LPCSTR N, BOOL bMixIn = TRUE, PlayCallback callback = nullptr, LPVOID CallbackParam = nullptr,
        u8 channel = 0) override
    {
        return anim().PlayCycle(N, bMixIn, callback, CallbackParam, channel);
    }
    CBlend* PlayCycle(MotionID M, BOOL bMixIn = TRUE, PlayCallback callback = nullptr, LPVOID CallbackParam = nullptr,
        u8 channel = 0) override
    {
        return anim().PlayCycle(M, bMixIn, callback, CallbackParam, channel);
    }
    CBlend* PlayCycle(u16 partition, MotionID M, BOOL bMixIn = TRUE, PlayCallback callback = nullptr,
        LPVOID CallbackParam = nullptr, u8 channel = 0) override
    {
        return anim().PlayCycle(partition, M, bMixIn, callback, CallbackParam, channel);
    }

    MotionID ID_FX(LPCSTR N) override { return anim().ID_FX(N); }
    MotionID ID_FX_Safe(LPCSTR N) override { return anim().ID_FX_Safe(N); }
    CBlend* PlayFX(LPCSTR N, float power_scale) override { return anim().PlayFX(N, power_scale); }
    CBlend* PlayFX(MotionID M, float power_scale) override { return anim().PlayFX(M, power_scale); }
    CBlend* PlayFX_Safe(cpcstr N, float power_scale) override { return anim().PlayFX_Safe(N, power_scale); }

    const CPartition& partitions() const override { return anim().partitions(); }
    float get_animation_length(MotionID motion_ID) override { return anim().get_animation_length(motion_ID); }
};

// Пул моделей (как CModelPool): базовые модели по имени со счётчиком ссылок, реестр
// экземпляров, свободные экземпляры по имени. Создаёт g_pMotionsContainer, если его нет.
class NullModelPool
{
public:
    struct Stats
    {
        size_t models; // базовых моделей
        size_t instances; // экземпляров в реестре (занятых и свободных)
        size_t free; // свободных
    };

    explicit NullModelPool(NullModelEnv& env);
    ~NullModelPool();
    NullModelPool(const NullModelPool&) = delete;
    NullModelPool& operator=(const NullModelPool&) = delete;

    NullModelEnv& env() const { return m_env; }

    IRenderVisual* Create(pcstr name, IReader* data = nullptr); // IRender::model_Create
    IRenderVisual* CreateChild(pcstr name, IReader* data); // IRender::model_CreateChild
    IRenderVisual* Duplicate(IRenderVisual* V); // IRender::model_Duplicate
    void Delete(IRenderVisual*& V, bool discard = false); // IRender::model_Delete
    void ClearPool(bool complete); // IRender::models_Clear
    void Logging(bool enable) { m_logging = enable; }

    // для детей и копий внутри визуалов
    NullVisual* DuplicateVisual(NullVisual* V);
    void DeleteVisual(NullVisual*& V, bool discard = false);

    Stats stats() const;

private:
    struct ModelDef
    {
        shared_str name;
        NullVisual* model{};
        u32 refs{};
    };

    NullVisual* InstanceCreate(u32 type);
    NullVisual* InstanceLoad(pcstr name, IReader* data, bool allow_register);
    NullVisual* InstanceFind(pcstr name);
    void Discard(NullVisual*& V, bool complete);
    void Destroy();

    NullModelEnv& m_env;
    xr_vector<ModelDef> m_models;
    xr_map<NullVisual*, shared_str> m_registry;
    xr_multimap<shared_str, NullVisual*> m_free;
    bool m_logging{true};
    bool m_force_discard{};
    bool m_allow_children_duplicate{true};
    bool m_own_motions{};
};
} // namespace xray::render::render_null
