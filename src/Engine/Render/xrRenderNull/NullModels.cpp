// net358 (B2.5, шаг 2): модели null-рендера. Описание - NullModels.h.
#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"

#include "NullModels.h"

#include "Core/xrCore/FMesh.hpp"
#include "Core/xrCore/Animation/SkeletonMotions.hpp"
#include "Core/xrCore/cdb/Intersect.hpp"
#include "Engine/xrEngine/api/engine/EnnumerateVertices.h"

#include <algorithm>

namespace xray::render::render_null
{
//////////////////////////////////////////////////////////////////////
// NullVisual
//////////////////////////////////////////////////////////////////////
void NullVisual::Load(pcstr name, IReader* data)
{
#ifdef DEBUG
    dbg_name = name;
#endif
    // заголовок - как dxRender_Visual::Load; шейдер (OGF_TEXTURE, shader_id) не нужен
    ogf_header hdr;
    if (!data->r_chunk_safe(OGF_HEADER, &hdr, sizeof(hdr)))
        xrDebug::Fatal(DEBUG_INFO, "Invalid visual '%s': no header", name);
    R_ASSERT2(hdr.format_version == xrOGF_FormatVersion, "Invalid visual version");
    Type = hdr.type;
    vis.box.set(hdr.bb.min, hdr.bb.max);
    vis.sphere.set(hdr.bs.c, hdr.bs.r);
}

void NullVisual::Copy(NullVisual& from)
{
    Type = from.Type;
    vis = from.vis;
#ifdef DEBUG
    dbg_name = from.dbg_name;
#endif
}

//////////////////////////////////////////////////////////////////////
// NullHierarchy
//////////////////////////////////////////////////////////////////////
NullHierarchy::~NullHierarchy()
{
    if (!dont_delete)
    {
        for (NullVisual*& child : children)
            m_pool.DeleteVisual(child);
    }
    children.clear();
}

void NullHierarchy::Release()
{
    if (!dont_delete)
    {
        for (NullVisual* child : children)
            child->Release();
    }
}

void NullHierarchy::Load(pcstr name, IReader* data)
{
    NullVisual::Load(name, data);
    if (data->find_chunk(OGF_CHILDREN_L))
    {
        // дети - визуалы уровня (level.geom): у null-рендера их нет, серверу не нужны
        dont_delete = true;
        return;
    }
    if (!data->find_chunk(OGF_CHILDREN))
        xrDebug::Fatal(DEBUG_INFO, "Invalid visual '%s': no children", name);

    // как FHierrarhyVisual::Load: имена детей "<модель>:<номер>"
    IReader* OBJ = data->open_chunk(OGF_CHILDREN);
    if (OBJ)
    {
        IReader* O = OBJ->open_chunk(0);
        for (int count = 1; O; count++)
        {
            string_path name_load, short_name, num;
            xr_strcpy(short_name, name);
            if (strext(short_name))
                *strext(short_name) = 0;
            strconcat(sizeof(name_load), name_load, short_name, ":", xr_itoa(count, num, 10));
            children.push_back(static_cast<NullVisual*>(m_pool.CreateChild(name_load, O)));
            O->close();
            O = OBJ->open_chunk(count);
        }
        OBJ->close();
    }
    dont_delete = false;
}

void NullHierarchy::Copy(NullVisual& from)
{
    NullVisual::Copy(from);
    auto& src = static_cast<NullHierarchy&>(from);
    children.clear();
    children.reserve(src.children.size());
    for (NullVisual* child : src.children)
        children.push_back(m_pool.DuplicateVisual(child));
    dont_delete = false;
}

//////////////////////////////////////////////////////////////////////
// NullSkinnedMesh
//////////////////////////////////////////////////////////////////////
namespace
{
template <class T>
void read_vertices(IReader* data, u32 count, xr_vector<T>& out)
{
    out.resize(count);
    data->r(out.data(), count * sizeof(T)); // структуры упакованы (pack 2) - копируем, а не читаем на месте
}
} // namespace

void NullSkinnedMesh::Load(pcstr name, IReader* data)
{
    NullVisual::Load(name, data);
    auto mesh = std::make_shared<Mesh>();

    // вершины - как CSkeletonX::_Load (там же решается, где скинить; здесь - только ЦП)
    R_ASSERT3(data->find_chunk(OGF_VERTICES), "No vertices in skinned model", name);
    const u32 vert_type = data->r_u32();
    const u32 vert_count = data->r_u32();
    mesh->vertices.resize(vert_count);
    switch (vert_type)
    {
    case OGF_VERTEXFORMAT_FVF_1L:
    case 1:
    {
        xr_vector<vertBoned1W> src;
        read_vertices(data, vert_count, src);
        for (u32 i = 0; i < vert_count; ++i)
        {
            Vertex& v = mesh->vertices[i];
            v.P = src[i].P;
            v.links = 1;
            v.m[0] = v.m[1] = v.m[2] = v.m[3] = u16(src[i].matrix);
            v.w[0] = 1.f;
            v.w[1] = v.w[2] = v.w[3] = 0.f;
        }
        break;
    }
    case OGF_VERTEXFORMAT_FVF_2L:
    case 2:
    {
        xr_vector<vertBoned2W> src;
        read_vertices(data, vert_count, src);
        for (u32 i = 0; i < vert_count; ++i)
        {
            Vertex& v = mesh->vertices[i];
            v.P = src[i].P;
            v.links = 2;
            v.m[0] = src[i].matrix0;
            v.m[1] = v.m[2] = v.m[3] = src[i].matrix1;
            // get_pos_bones: lerp(P0, P1, w)
            v.w[0] = 1.f - src[i].w;
            v.w[1] = src[i].w;
            v.w[2] = v.w[3] = 0.f;
        }
        break;
    }
    case OGF_VERTEXFORMAT_FVF_3L:
    case 3:
    {
        xr_vector<vertBoned3W> src;
        read_vertices(data, vert_count, src);
        for (u32 i = 0; i < vert_count; ++i)
        {
            Vertex& v = mesh->vertices[i];
            v.P = src[i].P;
            v.links = 3;
            v.m[0] = src[i].m[0];
            v.m[1] = src[i].m[1];
            v.m[2] = v.m[3] = src[i].m[2];
            v.w[0] = src[i].w[0];
            v.w[1] = src[i].w[1];
            v.w[2] = 1.f - src[i].w[0] - src[i].w[1];
            v.w[3] = 0.f;
        }
        break;
    }
    case OGF_VERTEXFORMAT_FVF_4L:
    case 4:
    {
        xr_vector<vertBoned4W> src;
        read_vertices(data, vert_count, src);
        for (u32 i = 0; i < vert_count; ++i)
        {
            Vertex& v = mesh->vertices[i];
            v.P = src[i].P;
            v.links = 4;
            for (int k = 0; k < 4; ++k)
                v.m[k] = src[i].m[k];
            v.w[0] = src[i].w[0];
            v.w[1] = src[i].w[1];
            v.w[2] = src[i].w[2];
            v.w[3] = 1.f - src[i].w[0] - src[i].w[1] - src[i].w[2];
        }
        break;
    }
    default: xrDebug::Fatal(DEBUG_INFO, "Invalid vertex type in skinned model '%s'", name); break;
    }

    // индексы - как Fvisual::Load; у прогрессивного меша - окно старшего LOD (nSWI.sw[0]),
    // как в CSkeletonX_PM::AfterLoad / PickBone
    R_ASSERT3(data->find_chunk(OGF_INDICES), "No indices in skinned model", name);
    const u32 index_count = data->r_u32();
    xr_vector<u16> indices(index_count);
    data->r(indices.data(), index_count * sizeof(u16));

    u32 first = 0, count = index_count;
    if (Type == MT_SKELETON_GEOMDEF_PM && data->find_chunk(OGF_SWIDATA))
    {
        IReader* lods = data->open_chunk(OGF_SWIDATA);
        lods->advance(4 * sizeof(u32)); // reserved
        const u32 sw_count = lods->r_u32();
        if (sw_count)
        {
            FSlideWindow sw;
            lods->r(&sw, sizeof(sw));
            first = sw.offset;
            count = u32(sw.num_tris) * 3;
        }
        lods->close();
    }
    R_ASSERT3(first + count <= index_count, "Invalid LOD window in skinned model", name);
    mesh->indices.assign(indices.begin() + first, indices.begin() + first + count);
    for (u16 idx : mesh->indices)
        R_ASSERT3(idx < vert_count, "Index out of range in skinned model", name);

    m_mesh = std::move(mesh);
}

void NullSkinnedMesh::Copy(NullVisual& from)
{
    NullVisual::Copy(from);
    auto& src = static_cast<NullSkinnedMesh&>(from);
    m_mesh = src.m_mesh;
    m_child_idx = src.m_child_idx;
    m_parent = nullptr; // ставит скелет-экземпляр
}

void NullSkinnedMesh::AfterLoad(NullKinematics& parent, u16 child_idx)
{
    m_parent = &parent;
    m_child_idx = child_idx;
    // грани костей - как CSkeletonX_ext::_CollectBoneFaces: каждая кость вершины получает грань
    const xr_vector<u16>& indices = m_mesh->indices;
    for (u32 idx = 0; idx < indices.size(); ++idx)
    {
        const Vertex& v = m_mesh->vertices[indices[idx]];
        for (u8 k = 0; k < v.links; ++k)
        {
            R_ASSERT(v.m[k] < parent.LL_BoneCount());
            parent.LL_GetData(v.m[k]).AppendFace(child_idx, u16(idx / 3));
        }
    }
}

void NullSkinnedMesh::skinned(const Vertex& v, Fvector& p) const
{
    p.set(0.f, 0.f, 0.f);
    for (u8 k = 0; k < v.links; ++k)
    {
        Fvector t;
        m_parent->LL_GetBoneInstance(v.m[k]).mRenderTransform.transform_tiny(t, v.P);
        p.mad(t, v.w[k]);
    }
}

bool NullSkinnedMesh::PickBone(
    IKinematics::pick_result& r, float dist, const Fvector& start, const Fvector& dir, u16 bone_id) const
{
    // как pick_bone в SkeletonX.h: первая грань кости, пересечённая ближе dist
    VERIFY(m_parent && m_child_idx != u16(-1));
    const CBoneData::FacesVec& faces = m_parent->LL_GetData(bone_id).child_faces[m_child_idx];
    for (u16 face : faces)
    {
        const u32 idx = u32(face) * 3;
        for (u32 k = 0; k < 3; ++k)
            skinned(m_mesh->vertices[m_mesh->indices[idx + k]], r.tri[k]);
        float u, v;
        r.dist = flt_max;
        if (CDB::TestRayTri(start, dir, r.tri, u, v, r.dist, true) && r.dist < dist)
        {
            r.normal.mknormal(r.tri[0], r.tri[1], r.tri[2]);
            return true;
        }
    }
    return false;
}

void NullSkinnedMesh::EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id) const
{
    // как TEnumBoneVertices: вершины граней кости в позе привязки
    VERIFY(m_parent && m_child_idx != u16(-1));
    const CBoneData::FacesVec& faces = m_parent->LL_GetData(bone_id).child_faces[m_child_idx];
    for (u16 face : faces)
    {
        const u32 idx = u32(face) * 3;
        for (u32 k = 0; k < 3; ++k)
            C(m_mesh->vertices[m_mesh->indices[idx + k]].P);
    }
}

//////////////////////////////////////////////////////////////////////
// NullKinematics
//////////////////////////////////////////////////////////////////////
NullKinematics::NullKinematics(NullModelPool& pool, anim::SkeletonPose* pose)
    : NullHierarchy(pool), m_pose(pose ? pose : xr_new<anim::SkeletonPose>(*this))
{
}

NullKinematics::~NullKinematics() { xr_delete(m_pose); } // экземпляры костей уходят с позой

NullSkinnedMesh* NullKinematics::LL_GetChild(u32 idx) const { return dynamic_cast<NullSkinnedMesh*>(children[idx]); }

void NullKinematics::Load(pcstr name, IReader* data)
{
    inherited::Load(name, data); // заголовок и меши-дети; LOD (OGF_S_LODS) серверу не нужен

    m_pose->LoadSkeleton(name, data, u32(children.size()));

    for (u16 child_idx = 0; child_idx < u16(children.size()); ++child_idx)
    {
        NullSkinnedMesh* mesh = LL_GetChild(child_idx);
        R_ASSERT3(mesh, "Skeleton child is not a skinned mesh", name);
        mesh->AfterLoad(*this, child_idx);
    }

    // грани костей без повторов (как CKinematics::Load)
    for (CBoneData* B : *m_pose->bones)
    {
        for (CBoneData::FacesVec& faces : B->child_faces)
        {
            std::sort(faces.begin(), faces.end());
            faces.erase(std::unique(faces.begin(), faces.end()), faces.end());
        }
    }
    LL_Validate();
}

namespace
{
void build_groups(CBoneData* B, xr_vector<u16>& tgt, u16 id, u16& last_id)
{
    if (B->IK_data.ik_flags.is(SJointIKData::flBreakable))
        id = ++last_id;
    tgt[B->GetSelfID()] = id;
    for (CBoneData* child : B->children)
        build_groups(child, tgt, id, last_id);
}
} // namespace

void NullKinematics::LL_Validate()
{
    // ломаемые кости - как CKinematics::LL_Validate
    bool check_breakable = false;
    for (u16 k = 0; k < LL_BoneCount(); ++k)
    {
        if (LL_GetData(k).IK_data.ik_flags.is(SJointIKData::flBreakable) && LL_GetData(k).IK_data.type != jtNone)
        {
            check_breakable = true;
            break;
        }
    }
    if (!check_breakable)
        return;

    xr_vector<xr_vector<u16>> groups;
    LL_GetBoneGroups(groups);
    xr_vector<u16> b_parts(LL_BoneCount(), BI_NONE);
    u16 last_id = 0;
    build_groups(&LL_GetData(LL_GetBoneRoot()), b_parts, 0, last_id);

    bool valid = true;
    for (const xr_vector<u16>& group : groups)
    {
        if (group.empty())
            continue;
        const u16 bp_id = b_parts[group[0]];
        for (u16 b : group)
        {
            if (b_parts[b] != bp_id)
            {
                valid = false;
                break;
            }
        }
    }
    if (!valid)
    {
        for (u16 k = 0; k < LL_BoneCount(); ++k)
            LL_GetData(k).IK_data.ik_flags.set(SJointIKData::flBreakable, FALSE);
#ifdef DEBUG
        Msg("! ERROR: Invalid breakable object: '%s'", dbg_name.c_str());
#endif
    }
}

void NullKinematics::Copy(NullVisual& from)
{
    inherited::Copy(from); // меши-дети - копии
    auto& src = static_cast<NullKinematics&>(from);
    m_pose->CopyShared(*src.m_pose); // общие данные модели + свои экземпляры костей
    for (u32 i = 0; i < children.size(); ++i)
        LL_GetChild(i)->SetParent(this);
    CalculateBones_Invalidate();
}

void NullKinematics::Spawn()
{
    inherited::Spawn();
    m_pose->Spawn();
}

void NullKinematics::Depart()
{
    inherited::Depart();
    m_pose->Depart();
}

void NullKinematics::Release()
{
    m_pose->ReleaseShared();
    inherited::Release();
}

bool NullKinematics::PickBone(const Fmatrix& parent_xform, pick_result& r, float dist, const Fvector& start,
    const Fvector& dir, u16 bone_id)
{
    // луч - в пространство модели (как CKinematics::PickBone)
    Fvector S, D;
    Fmatrix P;
    P.invert(parent_xform);
    P.transform_tiny(S, start);
    P.transform_dir(D, dir);
    for (u32 i = 0; i < children.size(); ++i)
    {
        if (LL_GetChild(i)->PickBone(r, dist, S, D, bone_id))
        {
            parent_xform.transform_dir(r.normal);
            parent_xform.transform_tiny(r.tri[0]);
            parent_xform.transform_tiny(r.tri[1]);
            parent_xform.transform_tiny(r.tri[2]);
            return true;
        }
    }
    return false;
}

void NullKinematics::EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id)
{
    for (u32 i = 0; i < children.size(); ++i)
        LL_GetChild(i)->EnumBoneVertices(C, bone_id);
}

int NullKinematics::LL_GetBoneGroups(xr_vector<xr_vector<u16>>& groups)
{
    groups.resize(children.size());
    for (u16 bone_idx = 0; bone_idx < u16(m_pose->bones->size()); ++bone_idx)
    {
        const CBoneData* B = (*m_pose->bones)[bone_idx];
        for (u32 child_idx = 0; child_idx < children.size(); ++child_idx)
        {
            if (!B->child_faces[child_idx].empty())
                groups[child_idx].push_back(bone_idx);
        }
    }
    return int(groups.size());
}

u32 NullKinematics::HostTimeGlobal() { return m_pool.env().TimeGlobal(); }
u32 NullKinematics::HostFrame() { return m_pool.env().Frame(); }
pcstr NullKinematics::HostHudSection() { return m_pool.env().HudSection(); }

shared_str NullKinematics::HostDebugName()
{
#ifdef DEBUG
    return dbg_name;
#else
    return {};
#endif
}

void NullKinematics::OnPoseBounds(const Fbox& box)
{
    vis.box.vMin = box.vMin;
    vis.box.vMax = box.vMax;
    vis.box.getsphere(vis.sphere.P, vis.sphere.R);
}

IReader* NullKinematics::HostOpenMotions(pcstr omf_path) { return m_pool.env().OpenMotions(*this, omf_path); }
void NullKinematics::HostCloseMotions(IReader* reader) { m_pool.env().CloseMotions(*this, reader); }
void NullKinematics::HostListMotions(pcstr mask, xr_vector<xr_string>& names)
{
    m_pool.env().ListMotions(*this, mask, names);
}
CInifile* NullKinematics::HostCreateUserData(IReader* data) { return m_pool.env().CreateUserData(*this, data); }
void NullKinematics::HostLoadPartition(CPartition& partition, anim::SkeletonPose& target, pcstr model_name)
{
    m_pool.env().LoadPartition(*this, partition, target, model_name);
}

//////////////////////////////////////////////////////////////////////
// NullKinematicsAnimated
//////////////////////////////////////////////////////////////////////
// Поза - анимированная; базовый конструктор получает её уже готовой (как у
// CKinematicsAnimated, только без подмены после создания).
NullKinematicsAnimated::NullKinematicsAnimated(NullModelPool& pool) : NullKinematics(pool, nullptr)
{
    xr_delete(m_pose);
    m_pose = xr_new<anim::SkeletonAnimated>(*this);
}

void NullKinematicsAnimated::Load(pcstr name, IReader* data)
{
    inherited::Load(name, data);
    anim().LoadMotions(name, data); // слоты движений, части, пул блендов
}

//////////////////////////////////////////////////////////////////////
// NullModelPool
//////////////////////////////////////////////////////////////////////
NullModelPool::NullModelPool(NullModelEnv& env) : m_env(env)
{
    if (!g_pMotionsContainer)
    {
        g_pMotionsContainer = xr_new<motions_container>();
        m_own_motions = true;
    }
}

NullModelPool::~NullModelPool()
{
    Destroy();
    if (m_own_motions)
    {
        g_pMotionsContainer->clean(false);
        xr_delete(g_pMotionsContainer);
    }
}

NullVisual* NullModelPool::InstanceCreate(u32 type)
{
    NullVisual* V = nullptr;
    switch (type)
    {
    case MT_SKELETON_ANIM: V = xr_new<NullKinematicsAnimated>(*this); break;
    case MT_SKELETON_RIGID: V = xr_new<NullKinematics>(*this); break;
    case MT_SKELETON_GEOMDEF_PM:
    case MT_SKELETON_GEOMDEF_ST: V = xr_new<NullSkinnedMesh>(*this); break;
    case MT_HIERRARHY: V = xr_new<NullHierarchy>(*this); break;
    case MT_NORMAL:
    case MT_PROGRESSIVE:
    case MT_LOD:
    case MT_TREE_ST:
    case MT_TREE_PM:
    case MT_PARTICLE_EFFECT:
    case MT_PARTICLE_GROUP: V = xr_new<NullVisual>(*this); break;
    default: xrDebug::Fatal(DEBUG_INFO, "Unknown visual type %u", type); break;
    }
    V->Type = type;
    return V;
}

NullVisual* NullModelPool::DuplicateVisual(NullVisual* V)
{
    R_ASSERT(V);
    NullVisual* N = InstanceCreate(V->Type);
    N->Copy(*V);
    N->Spawn();
    for (ModelDef& def : m_models)
    {
        if (def.model == V)
        {
            def.refs++;
            break;
        }
    }
    return N;
}

IRenderVisual* NullModelPool::Duplicate(IRenderVisual* V)
{
    return V ? DuplicateVisual(static_cast<NullVisual*>(V)) : nullptr;
}

NullVisual* NullModelPool::InstanceLoad(pcstr name, IReader* data, bool allow_register)
{
    IReader* file = nullptr;
    if (!data)
    {
        file = m_env.OpenModel(name);
        if (!file)
            xrDebug::Fatal(DEBUG_INFO, "Can't find model file '%s'.", name);
        data = file;
#ifdef DEBUG
        if (m_logging)
            Msg("- Uncached model loading: %s", name);
#endif
    }

    ogf_header H;
    data->r_chunk_safe(OGF_HEADER, &H, sizeof(H));
    NullVisual* V = InstanceCreate(H.type);
    V->Load(name, data);

    // материалы костей (как CModelPool::Instance_Load) - только у моделей из файла
    if (file)
    {
        if (auto* K = dynamic_cast<NullKinematics*>(V))
        {
            for (u16 k = 0; k < K->LL_BoneCount(); ++k)
            {
                CBoneData& bd = K->LL_GetData(k);
                bd.game_mtl_idx = m_env.MaterialIdx(bd.game_mtl_name.c_str());
            }
        }
        m_env.CloseModel(file);
    }

    if (allow_register)
        m_models.push_back({name, V, 0});
    return V;
}

NullVisual* NullModelPool::InstanceFind(pcstr name)
{
    for (const ModelDef& def : m_models)
    {
        if (def.name.size() && 0 == xr_strcmp(def.name.c_str(), name))
            return def.model;
    }
    return nullptr;
}

namespace
{
void low_name(string_path& out, pcstr name)
{
    VERIFY(xr_strlen(name) < sizeof(out));
    xr_strcpy(out, name);
    xr_strlwr(out);
    if (strext(out))
        *strext(out) = 0;
}
} // namespace

IRenderVisual* NullModelPool::Create(pcstr name, IReader* data)
{
    string_path low;
    low_name(low, name);

    // 0. свободный экземпляр
    const auto it = m_free.find(low);
    if (it != m_free.end())
    {
        NullVisual* model = it->second;
        model->Spawn();
        m_free.erase(it);
        return model;
    }

    // 1. базовая модель; нет - загрузить (дети базовой модели - её собственные, не копии)
    NullVisual* base = InstanceFind(low);
    if (!base)
    {
        m_allow_children_duplicate = false;
        base = InstanceLoad(low, data, true);
        m_allow_children_duplicate = true;
    }

    // 2. экземпляр - копия базовой
    NullVisual* model = DuplicateVisual(base);
    m_registry.emplace(model, low);
    return model;
}

IRenderVisual* NullModelPool::CreateChild(pcstr name, IReader* data)
{
    string_path low;
    low_name(low, name);
    NullVisual* base = InstanceFind(low);
    if (!base)
        base = InstanceLoad(low, data, false);
    return m_allow_children_duplicate ? DuplicateVisual(base) : base;
}

void NullModelPool::DeleteVisual(NullVisual*& V, bool discard)
{
    if (!V)
        return;
    V->Depart();
    if (discard || m_force_discard)
        Discard(V, true);
    else
    {
        const auto it = m_registry.find(V);
        if (it != m_registry.end())
            m_free.emplace(it->second, V); // в свободные - до следующего Create
        else
            xr_delete(V); // ребёнок или копия вне реестра
    }
    V = nullptr;
}

void NullModelPool::Delete(IRenderVisual*& V, bool discard)
{
    NullVisual* N = static_cast<NullVisual*>(V);
    DeleteVisual(N, discard);
    V = nullptr;
}

void NullModelPool::Discard(NullVisual*& V, bool complete)
{
    const auto it = m_registry.find(V);
    if (it != m_registry.end())
    {
        const shared_str name = it->second;
        for (auto I = m_models.begin(); I != m_models.end(); ++I)
        {
            if (I->name != name)
                continue;
            if (complete || strchr(name.c_str(), '#'))
            {
                VERIFY(I->refs > 0);
                if (--I->refs == 0)
                {
                    m_force_discard = true;
                    I->model->Release();
                    xr_delete(I->model);
                    m_models.erase(I);
                    m_force_discard = false;
                }
            }
            else if (I->refs > 0)
                I->refs--;
            break;
        }
        m_registry.erase(it);
    }
    xr_delete(V);
    V = nullptr;
}

void NullModelPool::ClearPool(bool complete)
{
    for (auto& [name, V] : m_free)
        Discard(V, complete);
    m_free.clear();
}

void NullModelPool::Destroy()
{
    m_free.clear();
    while (!m_registry.empty())
    {
        NullVisual* V = m_registry.begin()->first;
        DeleteVisual(V, true);
    }
    for (ModelDef& def : m_models)
    {
        def.model->Release();
        xr_delete(def.model);
    }
    m_models.clear();
    if (g_pMotionsContainer)
        g_pMotionsContainer->clean(false);
}

NullModelPool::Stats NullModelPool::stats() const { return {m_models.size(), m_registry.size(), m_free.size()}; }
} // namespace xray::render::render_null
