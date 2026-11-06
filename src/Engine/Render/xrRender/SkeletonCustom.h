#pragma once

#include "FHierrarhyVisual.h"
#include "Core/xrCore/Animation/Bone.hpp"
#include "Engine/xrEngine/api/render/Kinematics.h"
#include "Engine/xrEngine/animation/SkeletonPose.h" // net232: поза скелета - в xrAnimation
#include <atomic> // net763
#include <mutex>

class CInifile;
class CBoneData;
struct SEnumVerticesCallback;

namespace xray::render::RENDER_NAMESPACE
{
// refs
class CKinematics;
class CSkeletonX;

#pragma warning(push)
#pragma warning(disable : 4275)
class CSkeletonWallmark : public intrusive_base // 4+4+4+12+4+16+16 = 60 + 4 = 64
{
#pragma warning(pop)
    CKinematics* m_Parent; // 4
    const Fmatrix* m_XForm; // 4
    ref_shader m_Shader; // 4
    Fvector3 m_ContactPoint; // 12      model space
    float m_fTimeStart; // 4
public:
#ifdef DEBUG
    u32 used_in_render;
#endif
    Fsphere m_LocalBounds; // 16        model space
    struct WMFace
    {
        Fvector3 vert[3];
        Fvector2 uv[3];
        u16 bone_id[3][4];
        float weight[3][3];
    };
    using WMFacesVec = xr_vector<WMFace>;
    WMFacesVec m_Faces; // 16
public:
    Fsphere m_Bounds; // 16     world space
public:
    CSkeletonWallmark(CKinematics* p, const Fmatrix* m, ref_shader s, const Fvector& cp, float ts)
        : m_Parent(p), m_XForm(m), m_Shader(s), m_ContactPoint(cp), m_fTimeStart(ts)
    {
#ifdef DEBUG
        used_in_render = u32(-1);
#endif
    }
    ~CSkeletonWallmark()
#ifdef DEBUG
    ;
#else
    {
    }
#endif

    CKinematics* Parent() { return m_Parent; }
    u32 VCount() { return m_Faces.size() * 3; }

    bool Similar(ref_shader& sh, const Fvector& cp, float eps)
    {
        return (m_Shader == sh) && m_ContactPoint.similar(cp, eps);
    }

    float TimeStart() { return m_fTimeStart; }
    const Fmatrix* XFORM() { return m_XForm; }
    const Fvector3& ContactPoint() { return m_ContactPoint; }
    ref_shader Shader() { return m_Shader; }
};
using SkeletonWMVec = xr_vector<intrusive_ptr<CSkeletonWallmark>>;


//////////////////////////////////////////////////////////////////
// net232 (M1b.3): визуал скелета - фасад. Поза (кости, расчёт, маска видимости,
// колбэки, скелетные чанки .ogf) живёт в xray::anim::SkeletonPose (xrAnimation);
// визуал отдаёт игре IKinematics, как раньше (smart_cast от визуала), и переадресует
// вызовы в позу. Своё у визуала: меши-дети CSkeletonX, LOD, следы на теле, пик по
// треугольникам, отладочная отрисовка, бокс видимости.

class CKinematics : public FHierrarhyVisual, public IKinematics, public xray::anim::ISkeletonHost
{
    typedef FHierrarhyVisual inherited;
    friend class CBoneData;
    friend class CSkeletonX;

protected:
    xray::anim::SkeletonPose* m_pose;
    explicit CKinematics(xray::anim::SkeletonPose* pose); // CKinematicsAnimated подставляет свою позу

public:
    xray::anim::SkeletonPose& pose() { return *m_pose; }
    const xray::anim::SkeletonPose& pose() const { return *m_pose; }
    CBoneInstance* LL_BoneInstances() { return m_pose->bone_instances; } // скиннинг

    void Bone_Calculate(CBoneData* bd, Fmatrix* parent) override { m_pose->Bone_Calculate(bd, parent); }
    void Bone_GetAnimPos(Fmatrix& pos, u16 id, u8 channel_mask, bool ignore_callbacks) override
    {
        m_pose->Bone_GetAnimPos(pos, id, channel_mask, ignore_callbacks);
    }

    virtual void LL_AddTransformToBone(KinematicsABT::additional_bone_transform& offset)
    {
        m_pose->LL_AddTransformToBone(offset);
    } //--#SM+#--
    virtual void LL_ClearAdditionalTransform(u16 bone_id = BI_NONE)
    {
        m_pose->LL_ClearAdditionalTransform(bone_id);
    } //--#SM+#--

public:
    dxRender_Visual* m_lod;

    // net440 (DG): кости прошлого кадра - векторы движения скиннинга (sbones_prev_array, CSkeletonX::_Render).
    // dg_bones_frame - раз в кадр, с первым рендером, где нужна константа (может быть любой поток - net763, под замком): прошлые - снимок прошлого кадра;
    // в прошлом кадре не рисовалась - прошлые = текущим (вектор 0)
    void dg_bones_frame();
    const Fmatrix& dg_prev_transform(u16 id) { return id < m_dg_prev.size() ? m_dg_prev[id] : LL_GetTransform_R(id); }

    // net451, net462: тело от первого лица - скрытые кости; level = 1 + % видимого снизу вверх (g_actor_body_show).
    // Высота кости - по позе привязки (от нижней до верхней кости = 0..100 %); выше среза - скрыта; в верхней
    // части (поддерево bip01_spine: корпус, руки, голова) скрыто и всё ниже скрытой кости (кисти не висят в воздухе),
    // ноги - только по высоте. Маска и корень скрытого куска у каждой; считается при смене уровня (основной проход).
    // ok = false - костей больше 64 или ничего не скрыто - тело рисуется целиком
    struct BodyHide
    {
        u64 mask{};
        u16 root[64]{};
        u8 level{};
        bool ok{};
    };
    const BodyHide& body_hide(u8 level);

private:
    BodyHide m_body_hide;
    xr_vector<Fmatrix> m_dg_cur;
    xr_vector<Fmatrix> m_dg_prev;
    // net763: dg_bones_frame зовут параллельно (каскады солнца, куски одной модели) - снимок под замком;
    // кадр - атомарно: после обновления снимок до следующего кадра только читается.
    std::atomic<u32> m_dg_frame{ u32(-1) };
    std::mutex m_dg_lock;

public:

protected:
    SkeletonWMVec wallmarks;
    u32 wm_frame;

    xr_vector<dxRender_Visual*> children_invisible;

    BOOL Update_Visibility;

    CSkeletonX* LL_GetChild(u32 idx);

    // internal functions
    void Visibility_Invalidate() { Update_Visibility = TRUE; }
    void Visibility_Update();

    void LL_Validate();

    // ISkeletonHost: что нужно позе от визуала
    IKinematics* HostKinematics() override { return this; }
    IKinematicsAnimated* HostAnimated() override { return nullptr; }
    u32 HostTimeGlobal() override;
    u32 HostFrame() override;
    pcstr HostHudSection() override;
    shared_str HostDebugName() override;
    void OnPoseCalculateBegin() override;
    void OnPoseCalculateEnd() override;
    void OnPoseBounds(const Fbox& box) override;
    void OnPoseVisibilityChanged() override { Visibility_Invalidate(); }

public:
    // wallmarks
    void AddWallmark(const Fmatrix* parent, const Fvector3& start, const Fvector3& dir, ref_shader shader, float size);
    void CalculateWallmarks(bool hud);
    void RenderWallmark(intrusive_ptr<CSkeletonWallmark> wm, FVF::LIT*& verts);
    void ClearWallmarks();

public:
    bool PickBone(const Fmatrix& parent_xform, IKinematics::pick_result& r, float dist, const Fvector& start,
        const Fvector& dir, u16 bone_id) override;
    void EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id) override;

public:
    CKinematics();
    virtual ~CKinematics();

    // Low level interface
    u16 LL_BoneID(LPCSTR B) override { return m_pose->LL_BoneID(B); }
    u16 LL_BoneID(const shared_str& B) override { return m_pose->LL_BoneID(B); }
    LPCSTR LL_BoneName_dbg(u16 ID) override { return m_pose->LL_BoneName_dbg(ID); }

    CInifile* LL_UserData() override { return m_pose->pUserData; }
    accel* LL_Bones() override { return m_pose->bone_map_N; }
    ICF CBoneInstance& LL_GetBoneInstance(u16 bone_id) override { return m_pose->LL_GetBoneInstance(bone_id); }
    ICF const CBoneInstance& LL_GetBoneInstance(u16 bone_id) const { return m_pose->LL_GetBoneInstance(bone_id); }
    CBoneData& LL_GetData(u16 bone_id) override { return m_pose->LL_GetData(bone_id); }

    const IBoneData& GetBoneData(u16 bone_id) const override { return m_pose->LL_GetData(bone_id); }
    u16 LL_BoneCount() const override { return m_pose->LL_BoneCount(); }
    u16 LL_VisibleBoneCount() override { return m_pose->LL_VisibleBoneCount(); }
    ICF Fmatrix& LL_GetTransform(u16 bone_id) override { return m_pose->LL_GetTransform(bone_id); }
    ICF const Fmatrix& LL_GetTransform(u16 bone_id) const override { return m_pose->LL_GetTransform(bone_id); }
    ICF Fmatrix& LL_GetTransform_R(u16 bone_id) override { return m_pose->LL_GetTransform_R(bone_id); } // rendering only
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

    // Main functionality
    void CalculateBones(BOOL bForceExact = FALSE) override { m_pose->CalculateBones(bForceExact); } // Recalculate skeleton
    void CalculateBones_Invalidate() override { m_pose->CalculateBones_Invalidate(); }
    void Callback(UpdateCallback C, void* Param) override
    {
        m_pose->Update_Callback = C;
        m_pose->Update_Callback_Param = Param;
    }

    // Callback: data manipulation
    void SetUpdateCallback(UpdateCallback pCallback) override { m_pose->Update_Callback = pCallback; }
    void SetUpdateCallbackParam(void* pCallbackParam) override { m_pose->Update_Callback_Param = pCallbackParam; }
    UpdateCallback GetUpdateCallback() override { return m_pose->Update_Callback; }
    void* GetUpdateCallbackParam() override { return m_pose->Update_Callback_Param; }
// debug
#ifdef DEBUG
    void DebugRender(Fmatrix& XFORM) override;

protected:
    shared_str getDebugName() override { return dbg_name; }

public:
#endif

    // General "Visual" stuff
    void Copy(dxRender_Visual* pFrom) override;
    void Load(const char* N, IReader* data, u32 dwFlags) override;
    void Spawn() override;
    void Depart() override;
    void Release() override;

    IKinematicsAnimated* dcast_PKinematicsAnimated() override { return nullptr; }
    IRenderVisual* dcast_RenderVisual() override { return this; }
    IKinematics* dcast_PKinematics() override { return this; }

    virtual u32 mem_usage(bool bInstance) { return sizeof(*this) + m_pose->mem_usage(bInstance); }

private:
    bool m_is_original_lod;
};

IC CKinematics* PCKinematics(dxRender_Visual* V) { return V ? (CKinematics*)V->dcast_PKinematics() : 0; }
} // namespace xray::render::RENDER_NAMESPACE
