#pragma once
// net232 (M1b.2): поза скелета без рендера. Перенесено из Layers/xrRender
// (CKinematics: SkeletonCustom.cpp, SkeletonRigid.cpp) - кости и их экземпляры,
// маска видимых костей, расчёт матриц, добавочные трансформы, UpdateCallback,
// загрузка скелетных чанков .ogf (OGF_S_BONE_NAMES, OGF_S_IKDATA, OGF_S_USERDATA).
// Рендер (визуал) держит позу и отдаёт игре IKinematics, переадресуя вызовы сюда;
// всё, что касается мешей (дети CSkeletonX, LOD, следы, пик), осталось в рендере.
// Связь с визуалом - ISkeletonHost. План - doc/physics_plan.md §4.4.

#include "Engine/xrEngine/animation/xrAnimation.h"
#include "Core/xrCore/Animation/Bone.hpp"
#include "Engine/xrEngine/api/render/Kinematics.h"

#include <atomic> // net406

class CInifile;
class IReader;
class IKinematicsAnimated;
class CPartition;

namespace xray::anim
{
// rs_skeleton_update: раз во сколько расчётов пересчитывать бокс по костям
extern XRANIMATION_API int psSkeletonUpdate;

// sanity check: один расчёт позы за раз
#ifdef DEBUG
struct dbg_marker
{
    BOOL* lock;
    dbg_marker(BOOL* b)
    {
        lock = b;
        VERIFY(*lock == FALSE);
        *lock = TRUE;
    }
    ~dbg_marker() { *lock = FALSE; }
};
#define _DBG_SINGLE_USE_MARKER ::xray::anim::dbg_marker _dbg_marker(&dbg_single_use_marker)
#else
#define _DBG_SINGLE_USE_MARKER
#endif

class SkeletonPose;

// Визуал, которому принадлежит поза: то, чего у позы своего нет.
class XRANIMATION_API ISkeletonHost
{
public:
    virtual ~ISkeletonHost() = default;

    virtual IKinematics* HostKinematics() = 0; // его получает UpdateCallback (игра приводит обратно)
    virtual IKinematicsAnimated* HostAnimated() = 0; // его получает IUpdateTracksCallback
    virtual u32 HostTimeGlobal() = 0; // время кадра, мс
    virtual u32 HostFrame() = 0; // номер кадра
    virtual pcstr HostHudSection() = 0; // для текста ошибок загрузки движений
    virtual shared_str HostDebugName() = 0;

    virtual void OnPoseCalculateBegin() = 0; // точный расчёт начинается: видимость детей, статистика
    virtual void OnPoseCalculateEnd() = 0;
    virtual void OnPoseBounds(const Fbox& box) = 0; // бокс по костям пересчитан
    virtual void OnPoseVisibilityChanged() = 0; // маска видимых костей изменилась

    // net233 (M1b.4): откуда брать файлы. По умолчанию - файловая система игры
    // ($level$, $game_meshes$, $game_config$), как было в рендере; тест и инструменты
    // без FS игры подставляют своё.
    virtual IReader* HostOpenMotions(pcstr omf_path); // nullptr - файла нет
    virtual void HostCloseMotions(IReader* reader);
    virtual void HostListMotions(pcstr mask, xr_vector<xr_string>& names); // "папка\\*.omf"
    // net1194 (MF-A A3): дополнительные наборы движений к набору omf_ref модели (без расширения, как в OGF_S_MOTION_REFS):
    // по умолчанию - $game_config$\animation_packs.ltx, секция [packs]: `actors\stalker_animation = actors\fc2_animation, ...`
    virtual void HostExtraMotions(pcstr omf_ref, xr_vector<xr_string>& names);
    virtual CInifile* HostCreateUserData(IReader* data); // user data модели (#include - из $game_config$)
    virtual void HostLoadPartition(CPartition& partition, SkeletonPose& pose, pcstr model_name); // части + .ltx
};

class XRANIMATION_API SkeletonPose
{
public:
    using BONE_TRANSFORM_VECTOR = xr_vector<KinematicsABT::additional_bone_transform>;
    using BONE_TRANSFORM_VECTOR_IT = BONE_TRANSFORM_VECTOR::iterator;

    // Данные открыты: визуал и скиннинг читают их напрямую, как раньше из CKinematics.
    BONE_TRANSFORM_VECTOR m_bones_offsets; //--#SM+#--

    CInifile* pUserData{};
    CBoneInstance* bone_instances{}; // экземпляры костей (свои у каждого экземпляра модели)
    vecBones* bones{}; // все кости (общие для модели)
    u16 iRoot{BI_NONE}; // корневая кость

    IKinematics::accel* bone_map_N{}; // имя -> кость, по строке (общее)
    IKinematics::accel* bone_map_P{}; // имя -> кость, по указателю shared_str (общее)

    u32 UCalc_Time{};
    s32 UCalc_Visibox{};
    std::atomic<u32> m_wanted_gen{0}; // net406: поколение кадра, в котором позу просили
    // net407: просили точный расчёт (рендер зовёт CalculateBones(TRUE), логика - FALSE с интервалом)
    std::atomic<bool> m_wanted_exact{false};
    void NoteWanted(bool exact); // net406
    void UnregisterWanted(); // net406: из списков стадии poses (Depart, разрушение)

    Flags64 visimask{};

    UpdateCallback Update_Callback{};
    void* Update_Callback_Param{};

#ifdef DEBUG
    BOOL dbg_single_use_marker{FALSE};
#endif

protected:
    ISkeletonHost& m_host;

public:
    explicit SkeletonPose(ISkeletonHost& host);
    virtual ~SkeletonPose();
    SkeletonPose(const SkeletonPose&) = delete;
    SkeletonPose& operator=(const SkeletonPose&) = delete;

    ISkeletonHost& host() const { return m_host; }

    // --- жизненный цикл (зовёт визуал) ---
    // Скелетные чанки .ogf; child_count - сколько мешей-детей у визуала (под child_faces костей).
    void LoadSkeleton(pcstr N, IReader* data, u32 child_count);
    // Экземпляр из пула моделей: общие данные берутся у базовой модели, экземпляры костей - свои.
    virtual void CopyShared(const SkeletonPose& from);
    void ReleaseShared(); // удалить общие данные (только у базовой модели)
    virtual void Spawn();
    void Depart();

    virtual void IBoneInstances_Create();
    virtual void IBoneInstances_Destroy();
    virtual CBoneData* CreateBoneData(u16 ID) { return xr_new<CBoneData>(ID); }

    // --- расчёт ---
    void Bone_Calculate(CBoneData* bd, Fmatrix* parent);
    void CLBone(const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 mask_channel = (1 << 0));
    void BoneChain_Calculate(const CBoneData* bd, CBoneInstance& bi, u8 channel_mask, bool ignore_callbacks);
    void Bone_GetAnimPos(Fmatrix& pos, u16 id, u8 channel_mask, bool ignore_callbacks);

    virtual void BuildBoneMatrix(
        const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 mask_channel = (1 << 0));
    virtual void OnCalculateBones() {}
    // net330 (M2.1): точный расчёт костей (Bone_Calculate от корня) - начало и конец; поза может
    // заранее смешать бленды всех костей разом
    virtual void OnPoseBlendBegin() {}
    virtual void OnPoseBlendEnd() {}

    virtual void CalculateBonesAdditionalTransforms(
        const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 mask_channel = (1 << 0)); //--#SM+#--
    void LL_AddTransformToBone(KinematicsABT::additional_bone_transform& offset); //--#SM+#--
    void LL_ClearAdditionalTransform(u16 bone_id = BI_NONE); //--#SM+#--

    void CalculateBones(BOOL bForceExact = FALSE);
    void CalculateBones_Invalidate();

    // net406 (T3, doc/threads_plan.md): стадия кадра `poses` - позы, которые просили в прошлом кадре (рендер,
    // тени, логика), считаются до рендера, на главном потоке: UpdateTracks (колбэки игры) и колбэки костей - уже
    // не из рендера и не с воркеров теней. Рендер находит позу посчитанной (UCalc_Time) и не считает заново.
    // Возвращает число поз, которые взялся считать.
    static u32 CalculateWantedPoses();

    // --- кости ---
    u16 LL_BoneID(LPCSTR B);
    u16 LL_BoneID(const shared_str& B);
    LPCSTR LL_BoneName_dbg(u16 ID);

    CBoneInstance& LL_GetBoneInstance(u16 bone_id)
    {
        VERIFY(bone_id < LL_BoneCount());
        VERIFY(bone_instances);
        return bone_instances[bone_id];
    }
    const CBoneInstance& LL_GetBoneInstance(u16 bone_id) const
    {
        VERIFY(bone_id < LL_BoneCount());
        VERIFY(bone_instances);
        return bone_instances[bone_id];
    }
    CBoneData& LL_GetData(u16 bone_id) const
    {
        VERIFY(bone_id < LL_BoneCount());
        VERIFY(bones);
        return *((*bones)[bone_id]);
    }
    u16 LL_BoneCount() const { return u16(bones->size()); }
    u16 LL_VisibleBoneCount() const
    {
        const u64 F = visimask.flags & ((u64(1) << u64(LL_BoneCount())) - 1);
        return (u16)btwCount1(F);
    }
    Fmatrix& LL_GetTransform(u16 bone_id) { return LL_GetBoneInstance(bone_id).mTransform; }
    const Fmatrix& LL_GetTransform(u16 bone_id) const { return LL_GetBoneInstance(bone_id).mTransform; }
    Fmatrix& LL_GetTransform_R(u16 bone_id) { return LL_GetBoneInstance(bone_id).mRenderTransform; }
    Fobb& LL_GetBox(u16 bone_id)
    {
        VERIFY(bone_id < LL_BoneCount());
        return (*bones)[bone_id]->obb;
    }
    void LL_GetBindTransform(xr_vector<Fmatrix>& matrices);

    u16 LL_GetBoneRoot() const { return iRoot; }
    void LL_SetBoneRoot(u16 bone_id)
    {
        VERIFY(bone_id < LL_BoneCount());
        iRoot = bone_id;
    }

    BOOL LL_GetBoneVisible(u16 bone_id) const
    {
        VERIFY(bone_id < LL_BoneCount());
        return visimask.is(u64(1) << bone_id);
    }
    void LL_SetBoneVisible(u16 bone_id, BOOL val, BOOL bRecursive);
    u64 LL_GetBonesVisible() const { return visimask.get(); }
    void LL_SetBonesVisible(u64 mask);

    virtual u32 mem_usage(bool bInstance);
};
} // namespace xray::anim
