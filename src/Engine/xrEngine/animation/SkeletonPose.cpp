#include "stdafx.h"

#include "SkeletonPose.h"

#include "Core/xrCore/FMesh.hpp"
#include "Core/xrCore/frame_census.h" // net224
#include "Core/xrCore/Threading/Lock.hpp"
#include "Core/xrCore/_fbox.h"
#include "Core/xrCore/Animation/SkeletonMotions.hpp" // CPartition (net233)

#include <algorithm> // net406
#include <mutex> // net406

// net232 (M1b.2): код перенесён из Layers/xrRender/SkeletonCustom.cpp и SkeletonRigid.cpp
// (CKinematics). Отличия от прежнего - только места, где нужен визуал: они идут через
// ISkeletonHost (время кадра, видимость детей, бокс, статистика рендера).
namespace xray::anim
{
int psSkeletonUpdate = 32;

namespace
{
Lock UCalc_Mutex
#ifdef CONFIG_PROFILE_LOCKS
    (MUTEX_PROFILE_ID(UCalc_Mutex))
#endif // CONFIG_PROFILE_LOCKS
    ;

// net406 (T3): позы, которые просили в этом кадре (current), и те, что считает стадия poses (running).
// Просить могут потоки теней - список под замком; разрушение позы убирает её из обоих.
struct WantedPoses
{
    std::mutex lock;
    xr_vector<SkeletonPose*> current, running;
    std::atomic<u32> gen{1};
};
WantedPoses& wanted_poses()
{
    static WantedPoses w;
    return w;
}
thread_local bool t_poses_stage = false; // расчёт из стадии poses не просит позу на следующий кадр

// MT-locker
struct UCalc_mtlock
{
    UCalc_mtlock() { UCalc_Mutex.Enter(); }
    ~UCalc_mtlock() { UCalc_Mutex.Leave(); }
};

#ifdef DEBUG
void check_kinematics(SkeletonPose* K, LPCSTR s)
{
    Fmatrix& MrootBone = K->LL_GetBoneInstance(K->LL_GetBoneRoot()).mTransform;
    if (MrootBone.c.y > 10000)
    {
        Msg("all bones transform:--------[%s]", s);

        for (u16 ii = 0; ii < K->LL_BoneCount(); ++ii)
        {
            Fmatrix tr;

            tr = K->LL_GetTransform(ii);
            Log("bone ", K->LL_BoneName_dbg(ii));
            Log("bone_matrix", tr);
        }
        Log("end-------");
        VERIFY3(0, "check_kinematics failed for ", s);
    }
}
#endif

void RecursiveBindTransform(SkeletonPose* K, xr_vector<Fmatrix>& matrices, u16 bone_id, const Fmatrix& parent)
{
    CBoneData& BD = K->LL_GetData(bone_id);
    Fmatrix& BM = matrices[bone_id];
    // Build matrix
    BM.mul_43(parent, BD.bind_transform);
    for (xr_vector<CBoneData*>::iterator C = BD.children.begin(); C != BD.children.end(); ++C)
        RecursiveBindTransform(K, matrices, (*C)->GetSelfID(), BM);
}
} // namespace

//////////////////////////////////////////////////////////////////////
// ISkeletonHost: файлы по умолчанию - через FS игры (net233)
//////////////////////////////////////////////////////////////////////
IReader* ISkeletonHost::HostOpenMotions(pcstr omf_path)
{
    string_path fn;
    if (!FS.exist(fn, "$level$", omf_path) && !FS.exist(fn, "$game_meshes$", omf_path))
        return nullptr;
    return FS.r_open(fn);
}

void ISkeletonHost::HostCloseMotions(IReader* reader) { FS.r_close(reader); }

void ISkeletonHost::HostListMotions(pcstr mask, xr_vector<xr_string>& names)
{
    FS_FileSet fset;
    FS.file_list(fset, "$game_meshes$", FS_ListFiles, mask);
    FS.file_list(fset, "$level$", FS_ListFiles, mask);
    for (const FS_File& file : fset)
        names.emplace_back(file.name.c_str());
}

// net1194: наборы движений, добавляемые к набору модели данными (моддинг: анимации из других игр без правки OGF)
void ISkeletonHost::HostExtraMotions(pcstr omf_ref, xr_vector<xr_string>& names)
{
    static CInifile* packs = nullptr;
    static bool tried = false;
    if (!tried)
    {
        tried = true;
        string_path fn;
        if (FS.exist(fn, "$game_config$", "animation_packs.ltx"))
            packs = xr_new<CInifile>(fn, TRUE, TRUE, FALSE);
    }
    if (!packs || !packs->section_exist("packs"))
        return;
    string_path key;
    xr_strcpy(key, omf_ref);
    xr_strlwr(key);
    for (char* c = key; *c; ++c)
        if (*c == '/')
            *c = '\\';
    if (!packs->line_exist("packs", key))
        return;
    pcstr list = packs->r_string("packs", key);
    const u32 cnt = _GetItemCount(list);
    string_path item;
    for (u32 k = 0; k < cnt; ++k)
    {
        _GetItem(list, k, item);
        if (!strext(item))
            xr_strcat(item, ".omf");
        names.emplace_back(item);
    }
}

CInifile* ISkeletonHost::HostCreateUserData(IReader* data)
{
    return xr_new<CInifile>(data, FS.get_path("$game_config$")->m_Path);
}

void ISkeletonHost::HostLoadPartition(CPartition& partition, SkeletonPose& pose, pcstr model_name)
{
    partition.load([&pose](pcstr bone) { return pose.LL_BoneID(bone); }, model_name);
}

SkeletonPose::SkeletonPose(ISkeletonHost& host) : m_host(host) {}

SkeletonPose::~SkeletonPose()
{
    UnregisterWanted(); // net406
    IBoneInstances_Destroy();
}

// net406 (T3): поза нужна в этом кадре - стадия poses следующего кадра посчитает её до рендера
void SkeletonPose::NoteWanted(bool exact)
{
    WantedPoses& w = wanted_poses();
    const u32 gen = w.gen.load(std::memory_order_relaxed);
    if (m_wanted_gen.load(std::memory_order_relaxed) == gen)
    {
        if (exact && !m_wanted_exact.load(std::memory_order_relaxed))
            m_wanted_exact.store(true, std::memory_order_relaxed); // net407
        return;
    }
    std::lock_guard guard(w.lock);
    const u32 now = w.gen.load(std::memory_order_relaxed);
    if (m_wanted_gen.load(std::memory_order_relaxed) == now)
    {
        if (exact)
            m_wanted_exact.store(true, std::memory_order_relaxed);
        return;
    }
    m_wanted_gen.store(now, std::memory_order_relaxed);
    m_wanted_exact.store(exact, std::memory_order_relaxed);
    w.current.push_back(this);
}

void SkeletonPose::UnregisterWanted()
{
    if (m_wanted_gen.load(std::memory_order_relaxed) == 0)
        return;
    WantedPoses& w = wanted_poses();
    std::lock_guard guard(w.lock);
    w.current.erase(std::remove(w.current.begin(), w.current.end(), this), w.current.end());
    std::replace(w.running.begin(), w.running.end(), this, static_cast<SkeletonPose*>(nullptr));
    m_wanted_gen.store(0, std::memory_order_relaxed);
}

u32 SkeletonPose::CalculateWantedPoses()
{
    WantedPoses& w = wanted_poses();
    {
        std::lock_guard guard(w.lock);
        w.running.swap(w.current);
        w.current.clear();
        if (w.gen.fetch_add(1, std::memory_order_relaxed) + 1 == 0) // 0 - «не просили»
            w.gen.store(1, std::memory_order_relaxed);
    }
    t_poses_stage = true;
    u32 count = 0;
    for (size_t i = 0;; ++i)
    {
        SkeletonPose* pose;
        {
            std::lock_guard guard(w.lock); // колбэк игры мог разрушить позу дальше по списку
            if (i >= w.running.size())
                break;
            pose = w.running[i];
        }
        if (!pose)
            continue;
        // net407: как просили - рендер точно (TRUE), логика с интервалом. Прогон net406: со всеми FALSE стадия
        // пропускала позы по интервалу, а рендер (TRUE) считал их сам - в poses 1 расчёт в секунду
        pose->CalculateBones(pose->m_wanted_exact.load(std::memory_order_relaxed) ? TRUE : FALSE);
        ++count;
    }
    t_poses_stage = false;
    {
        std::lock_guard guard(w.lock); // позы снова просят сами (рендер этого кадра) - в current
        w.running.clear();
    }
    if (frame_census::enabled())
        frame_census::add_count("anim", "poses_stage", count);
    return count;
}

//////////////////////////////////////////////////////////////////////
// Кости
//////////////////////////////////////////////////////////////////////
u16 SkeletonPose::LL_BoneID(LPCSTR B)
{
    const auto I = std::lower_bound(bone_map_N->begin(), bone_map_N->end(), B, [](const auto& N, pcstr B)
    {
        return xr_strcmp(N.first.c_str(), B) < 0;
    });
    if (I == bone_map_N->end())
        return BI_NONE;
    if (0 != xr_strcmp(I->first.c_str(), B))
        return BI_NONE;
    return u16(I->second);
}

u16 SkeletonPose::LL_BoneID(const shared_str& B)
{
    const auto I = std::lower_bound(bone_map_P->begin(), bone_map_P->end(), B, [](const auto& N, const shared_str& B)
    {
        return N.first._get() < B._get();
    });
    if (I == bone_map_P->end())
        return BI_NONE;
    if (I->first._get() != B._get())
        return BI_NONE;
    return u16(I->second);
}

LPCSTR SkeletonPose::LL_BoneName_dbg(u16 ID)
{
    for (const auto& [bone_name, bone_id] : *bone_map_N)
        if (bone_id == ID)
            return bone_name.c_str();
    return nullptr;
}

void SkeletonPose::IBoneInstances_Create()
{
    //VERIFY2(bones->size()<64, "More than 64 bones is a crazy thing!");
    u32 size = bones->size();
    bone_instances = xr_alloc<CBoneInstance>(size);
    for (u32 i = 0; i < size; i++)
        bone_instances[i].construct();
}

void SkeletonPose::IBoneInstances_Destroy()
{
    if (bone_instances)
    {
        xr_free(bone_instances);
        bone_instances = nullptr;
    }
}

//////////////////////////////////////////////////////////////////////
// Загрузка и жизненный цикл
//////////////////////////////////////////////////////////////////////
void SkeletonPose::LoadSkeleton(pcstr N, IReader* data, u32 child_count)
{
    pUserData = nullptr;

#ifndef _EDITOR
    // User data
    IReader* UD = data->open_chunk(OGF_S_USERDATA);
    pUserData = UD ? m_host.HostCreateUserData(UD) : 0;
    if (UD)
        UD->close();
#endif

    // Globals
    bone_map_N = xr_new<IKinematics::accel>();
    bone_map_P = xr_new<IKinematics::accel>();
    bones = xr_new<vecBones>();
    bone_instances = nullptr;

    // Load bones
#pragma todo("container is created in stack!")
    xr_vector<shared_str> L_parents;

    R_ASSERT(data->find_chunk(OGF_S_BONE_NAMES));

    visimask.zero();
    int dwCount = data->r_u32();
    VERIFY3(dwCount <= 64, "More than 64 bones is a crazy thing!", N);
    for (; dwCount; dwCount--)
    {
        string256 buf;

        // Bone
        u16 ID = u16(bones->size());
        data->r_stringZ(buf, sizeof(buf));
        xr_strlwr(buf);
        CBoneData* pBone = CreateBoneData(ID);
        pBone->name = shared_str(buf);
        pBone->child_faces.resize(child_count);
        bones->push_back(pBone);
        bone_map_N->push_back(std::make_pair(pBone->name, ID));
        bone_map_P->push_back(std::make_pair(pBone->name, ID));

        // It's parent
        data->r_stringZ(buf, sizeof(buf));
        xr_strlwr(buf);
        L_parents.push_back(buf);

        data->r(&pBone->obb, sizeof(Fobb));
        visimask.set(u64(1) << ID, TRUE);
    }
    std::sort(bone_map_N->begin(), bone_map_N->end(), [](const auto& A, const auto& B)
    {
        return xr_strcmp(A.first, B.first) < 0;
    });
    std::sort(bone_map_P->begin(), bone_map_P->end(), [](const auto& A, const auto& B)
    {
        return A.first._get() < B.first._get();
    });

    // Attach bones to their parents
    iRoot = BI_NONE;
    for (u32 i = 0; i < bones->size(); i++)
    {
        shared_str P = L_parents[i];
        CBoneData* B = (*bones)[i];
        if (!P || !P[0])
        {
            // no parent - this is root bone
            R_ASSERT(BI_NONE == iRoot);
            iRoot = u16(i);
            B->SetParentID(BI_NONE);
            continue;
        }
        else
        {
            u16 ID = LL_BoneID(P);
            R_ASSERT(ID != BI_NONE);
            (*bones)[ID]->children.push_back(B);
            B->SetParentID(ID);
        }
    }
    R_ASSERT(BI_NONE != iRoot);

    // Free parents
    L_parents.clear();

    // IK data
    IReader* IKD = data->open_chunk(OGF_S_IKDATA);
    if (IKD)
    {
        for (u32 i = 0; i < bones->size(); i++)
        {
            CBoneData* B = (*bones)[i];
            u16 vers = (u16)IKD->r_u32();
            IKD->r_stringZ(B->game_mtl_name);
            IKD->r(&B->shape, sizeof(SBoneShape));
            B->IK_data.Import(*IKD, vers);
            Fvector vXYZ, vT;
            IKD->r_fvector3(vXYZ);
            IKD->r_fvector3(vT);
            B->bind_transform.setXYZi(vXYZ);
            B->bind_transform.translate_over(vT);
            B->mass = IKD->r_float();
            IKD->r_fvector3(B->center_of_mass);
        }
        // calculate model to bone converting matrix
        (*bones)[LL_GetBoneRoot()]->CalculateM2B(Fidentity);
        IKD->close();
    }

    // reset update_callback
    Update_Callback = nullptr;
}

void SkeletonPose::CopyShared(const SkeletonPose& from)
{
    pUserData = from.pUserData;
    bones = from.bones;
    iRoot = from.iRoot;
    bone_map_N = from.bone_map_N;
    bone_map_P = from.bone_map_P;
    visimask = from.visimask;

    IBoneInstances_Create();
}

void SkeletonPose::ReleaseShared()
{
    // xr_free bones
    for (u32 i = 0; i < bones->size(); i++)
    {
        CBoneData*& B = (*bones)[i];
        xr_delete(B);
    }

    // destroy shared data
    xr_delete(pUserData);
    xr_delete(bones);
    xr_delete(bone_map_N);
    xr_delete(bone_map_P);
}

void SkeletonPose::Spawn()
{
    // bones
    for (u32 i = 0; i < bones->size(); i++)
        bone_instances[i].construct();
    Update_Callback = nullptr;
    CalculateBones_Invalidate();
    LL_SetBoneRoot(0);
}

void SkeletonPose::Depart()
{
    UnregisterWanted(); // net406: в пул - стадия poses её не считает
    // unmask all bones
    visimask.zero();
    if (bones)
    {
        u32 count = bones->size();
#ifdef DEBUG
        if (count > 64)
            Msg("ahtung !!! %d", count);
#endif // #ifdef DEBUG
        for (u32 b = 0; b < count; b++)
            visimask.set((u64(1) << b), TRUE);
    }
}

void SkeletonPose::CalculateBones_Invalidate()
{
    UCalc_Time = 0x0;
    UCalc_Visibox = psSkeletonUpdate;
}

//////////////////////////////////////////////////////////////////////
// Видимость костей
//////////////////////////////////////////////////////////////////////
void SkeletonPose::LL_SetBoneVisible(u16 bone_id, BOOL val, BOOL bRecursive)
{
    VERIFY(bone_id < LL_BoneCount());
    u64 mask = u64(1) << bone_id;
    visimask.set(mask, val);
    if (!visimask.is(mask))
    {
        bone_instances[bone_id].mTransform.scale(0.f, 0.f, 0.f);
    }
    else
    {
        CalculateBones_Invalidate();
    }
    bone_instances[bone_id].mRenderTransform.mul_43(
        bone_instances[bone_id].mTransform, (*bones)[bone_id]->m2b_transform);
    if (bRecursive)
    {
        for (xr_vector<CBoneData*>::iterator C = (*bones)[bone_id]->children.begin();
             C != (*bones)[bone_id]->children.end(); ++C)
            LL_SetBoneVisible((*C)->GetSelfID(), val, bRecursive);
    }
    m_host.OnPoseVisibilityChanged();
}

void SkeletonPose::LL_SetBonesVisible(u64 mask)
{
    visimask.assign(0);
    for (u32 b = 0; b < bones->size(); b++)
    {
        u64 bm = u64(1) << b;
        if (mask & bm)
        {
            visimask.set(bm, TRUE);
        }
        else
        {
            Fmatrix& A = bone_instances[b].mTransform;
            Fmatrix& B = bone_instances[b].mRenderTransform;
            A.scale(0.f, 0.f, 0.f);
            B.mul_43(A, (*bones)[b]->m2b_transform);
        }
    }
    CalculateBones_Invalidate();
    m_host.OnPoseVisibilityChanged();
}

void SkeletonPose::LL_GetBindTransform(xr_vector<Fmatrix>& matrices)
{
    matrices.resize(LL_BoneCount());
    RecursiveBindTransform(this, matrices, iRoot, Fidentity);
}

//////////////////////////////////////////////////////////////////////
// Расчёт (было SkeletonRigid.cpp)
//////////////////////////////////////////////////////////////////////
void SkeletonPose::CalculateBones(BOOL bForceExact)
{
    ZoneScoped;

    // early out.
    // check if the info is still relevant
    // skip all the computations - assume nothing changes in a small period of time :)
    if (!t_poses_stage)
        NoteWanted(bForceExact != FALSE); // net406: рендер, тени, логика - стадия poses следующего кадра посчитает позу заранее
    const u32 time_global = m_host.HostTimeGlobal();
    if (time_global == UCalc_Time)
        return; // early out for "fast" update
    UCalc_mtlock lock;
    OnCalculateBones();
    if (!bForceExact && (time_global < (UCalc_Time + UCalc_Interval)))
        return; // early out for "slow" update

    // визуал: видимость детей (если маска костей менялась) и статистика рендера
    m_host.OnPoseCalculateBegin();

    _DBG_SINGLE_USE_MARKER;
    // here we have either:
    //	1:	timeout elapsed
    //	2:	exact computation required
    UCalc_Time = time_global;

    // exact computation
    // Calculate bones
    {
        // net224: расчёт костей - сколько, чего (анимированный/жёсткий) и на
        // каком потоке; замер к шагу 15 (doc/physics_plan.md, M0).
        // net232: имя - по визуалу, как раньше (CKinematics/CKinematicsAnimated).
        IKinematics* census_owner = m_host.HostKinematics(); // net233: у теста визуала нет
        frame_census::Scope census_scope("bones", census_owner ? typeid(*census_owner).name() : "SkeletonPose");
        frame_census::Scope section_census("bones_by", frame_census::section()); // net400 (T0): в логике или в рендере
        OnPoseBlendBegin(); // net330
        Bone_Calculate(bones->at(iRoot), &Fidentity);
        OnPoseBlendEnd();
    }
#ifdef DEBUG
    check_kinematics(this, m_host.HostDebugName().c_str());
#endif
    m_host.OnPoseCalculateEnd();
    VERIFY(LL_GetBonesVisible() != 0);
    // Calculate BOXes/Spheres if needed
    UCalc_Visibox++;
    if (UCalc_Visibox >= psSkeletonUpdate)
    {
        ZoneScopedN("Skeleton update");

        // mark
        UCalc_Visibox = -(::Random.randI(psSkeletonUpdate - 1));

        // the update itself
        Fbox Box;
        Box.invalidate();
        for (u32 b = 0; b < bones->size(); b++)
        {
            if (!LL_GetBoneVisible(u16(b)))
                continue;
            Fobb& obb = (*bones)[b]->obb;
            Fmatrix& Mbone = bone_instances[b].mTransform;
            Fmatrix Mbox;
            obb.xform_get(Mbox);
            Fmatrix X;
            X.mul_43(Mbone, Mbox);
            Fvector& S = obb.m_halfsize;

            Fvector P, A;
            A.set(-S.x, -S.y, -S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
            A.set(-S.x, -S.y, S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
            A.set(S.x, -S.y, S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
            A.set(S.x, -S.y, -S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
            A.set(-S.x, S.y, -S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
            A.set(-S.x, S.y, S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
            A.set(S.x, S.y, S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
            A.set(S.x, S.y, -S.z);
            X.transform_tiny(P, A);
            Box.modify(P);
        }
        if (bones->size())
        {
            // previous frame we have updated box - update sphere
            m_host.OnPoseBounds(Box);
        }
    }

    //
    if (Update_Callback)
        Update_Callback(m_host.HostKinematics());
}

// Добавить скриптовое смещение для кости --#SM+#--
void SkeletonPose::LL_AddTransformToBone(KinematicsABT::additional_bone_transform& offset)
{
    m_bones_offsets.push_back(offset);
}

// Обнулить скриптовое смещение для конкретной кости или всех сразу (bone_id = BI_NONE) --#SM+#--
void SkeletonPose::LL_ClearAdditionalTransform(u16 bone_id)
{
    if (bone_id == BI_NONE)
    {
        m_bones_offsets.clear();
        return;
    }

    BONE_TRANSFORM_VECTOR_IT it = m_bones_offsets.begin();
    while (it != m_bones_offsets.end())
    {
        if (it->m_bone_id == bone_id)
        {
            it = m_bones_offsets.erase(it);
        }
        else
            ++it;
    }
}

void SkeletonPose::BuildBoneMatrix(
    const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 channel_mask /*= (1<<0)*/)
{
    bi.mTransform.mul_43(*parent, bd->bind_transform);
    CalculateBonesAdditionalTransforms(bd, bi, parent, channel_mask); //--#SM+#--
}

// Добавляем константные смещения к нужным костям --#SM+#--
void SkeletonPose::CalculateBonesAdditionalTransforms(
    const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 channel_mask /* = (1<<0)*/)
{
    // bi.mTransform.c - содержит смещение относительно первой кости модели\центра сцены (0, 0, 0)
    for (auto& it : m_bones_offsets)
    {
        if (it.m_bone_id == bd->GetSelfID())
        {
            const Fvector vOldPos = bi.mTransform.c;
            bi.mTransform.mulB_43(it.m_transform); // Rotation
            bi.mTransform.c.add(vOldPos, it.m_transform.c); // Translation
        }
    }
}

void SkeletonPose::CLBone(const CBoneData* bd, CBoneInstance& bi, const Fmatrix* parent, u8 channel_mask /*= (1<<0)*/)
{
    ZoneScoped;

    u16 SelfID = bd->GetSelfID();

    if (LL_GetBoneVisible(SelfID))
    {
        if (bi.callback_overwrite())
        {
            if (bi.callback())
                bi.callback()(&bi);
        }
        else
        {
            BuildBoneMatrix(bd, bi, parent, channel_mask);
#ifndef MASTER_GOLD
            R_ASSERT2(_valid(bi.mTransform), "anim kils bone matrix");
#endif // #ifndef MASTER_GOLD
            if (bi.callback())
            {
                bi.callback()(&bi);
#ifndef MASTER_GOLD
                R_ASSERT2(_valid(bi.mTransform), make_string("callback kils bone matrix bone: %s ", bd->name.c_str()));
#endif // #ifndef MASTER_GOLD
            }
        }
        bi.mRenderTransform.mul_43(bi.mTransform, bd->m2b_transform);
    }
}

void SkeletonPose::Bone_GetAnimPos(Fmatrix& pos, u16 id, u8 mask_channel, bool ignore_callbacks)
{
    ZoneScoped;

    R_ASSERT(id < LL_BoneCount());
    CBoneInstance bi = LL_GetBoneInstance(id);
    BoneChain_Calculate(&LL_GetData(id), bi, mask_channel, ignore_callbacks);
#ifndef MASTER_GOLD
    R_ASSERT(_valid(bi.mTransform));
#endif
    pos.set(bi.mTransform);
}

void SkeletonPose::Bone_Calculate(CBoneData* bd, Fmatrix* parent)
{
    ZoneScoped;

    u16 SelfID = bd->GetSelfID();
    CBoneInstance& BONE_INST = LL_GetBoneInstance(SelfID);
    CLBone(bd, BONE_INST, parent, u8(-1));
    // Calculate children
    for (xr_vector<CBoneData*>::iterator C = bd->children.begin(); C != bd->children.end(); ++C)
        Bone_Calculate(*C, &BONE_INST.mTransform);
}

void SkeletonPose::BoneChain_Calculate(const CBoneData* bd, CBoneInstance& bi, u8 mask_channel, bool ignore_callbacks)
{
    ZoneScoped;

    u16 SelfID = bd->GetSelfID();
    // ignore callbacks
    BoneCallback bc = bi.callback();
    BOOL ow = bi.callback_overwrite();
    if (ignore_callbacks)
    {
        bi.set_callback(bi.callback_type(), nullptr, bi.callback_param(), 0);
    }
    if (SelfID == LL_GetBoneRoot())
    {
        CLBone(bd, bi, &Fidentity, mask_channel);
        // restore callback
        bi.set_callback(bi.callback_type(), bc, bi.callback_param(), ow);
        return;
    }
    u16 ParentID = bd->GetParentID();
    R_ASSERT(ParentID != BI_NONE);
    CBoneData* ParrentDT = &LL_GetData(ParentID);
    CBoneInstance parrent_bi = LL_GetBoneInstance(ParentID);
    BoneChain_Calculate(ParrentDT, parrent_bi, mask_channel, ignore_callbacks);
    CLBone(bd, bi, &parrent_bi.mTransform, mask_channel);
    // restore callback
    bi.set_callback(bi.callback_type(), bc, bi.callback_param(), ow);
}

u32 SkeletonPose::mem_usage(bool bInstance)
{
    u32 sz = sizeof(*this);
    sz += bone_instances ? bone_instances->mem_usage() : 0;
    if (!bInstance)
    {
        for (vecBonesIt b_it = bones->begin(); b_it != bones->end(); ++b_it)
            sz += sizeof(vecBones::value_type) + (*b_it)->mem_usage();
    }
    return sz;
}
} // namespace xray::anim
