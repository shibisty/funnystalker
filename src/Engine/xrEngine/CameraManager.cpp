// CameraManager.cpp: implementation of the CCameraManager class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"
#include "IGame_Level.h"
#include "IGame_Persistent.h"

#include "Environment.h"
#include "CameraBase.h"
#include "CameraManager.h"
#include "Effector.h"
#include "EffectorPP.h"

#include "GameFont.h"
#include "Render.h"

#include <filesystem> // net779: cam_lock

// net498: диагностика поля зрения (см. Update, UpdateCamEffectors)
static float g_dg_fov_dest_last = -1.f;
static u32 g_dg_fov_dest_changes = 0;

float psCamInert = 0.f;
float psCamSlideInert = 0.25f;

SPPInfo pp_identity;
SPPInfo pp_zero;

CCameraManager::CCameraManager(bool bApplyOnUpdate)
{
#ifdef DEBUG
    dbg_upd_frame = 0;
#endif

    m_bAutoApply = bApplyOnUpdate;

    pp_identity.blur = 0;
    pp_identity.gray = 0;
    pp_identity.duality.h = 0;
    pp_identity.duality.v = 0;
    pp_identity.noise.intensity = 0;
    pp_identity.noise.grain = 1.0f;
    pp_identity.noise.fps = 30;
    pp_identity.color_base.set(.5f, .5f, .5f);
    pp_identity.color_gray.set(.333f, .333f, .333f);
    pp_identity.color_add.set(0, 0, 0);

    pp_zero.blur = pp_zero.gray = pp_zero.duality.h = pp_zero.duality.v = 0.0f;
    pp_zero.noise.intensity = 0;
    pp_zero.noise.grain = 0.0f;
    pp_zero.noise.fps = 0.0f;
    pp_zero.color_base.set(0, 0, 0);
    pp_zero.color_gray.set(0, 0, 0);
    pp_zero.color_add.set(0, 0, 0);

    pp_affected = pp_identity;
}

CCameraManager::~CCameraManager()
{
    for (auto it = m_EffectorsCam.begin(); it != m_EffectorsCam.end(); ++it)
        xr_delete(*it);

    // net1435: было - добавленные, но ещё не принятые эффекторы не удалялись (утечка)
    for (auto it = m_EffectorsCam_added_deffered.begin(); it != m_EffectorsCam_added_deffered.end(); ++it)
        xr_delete(*it);

    for (auto it = m_EffectorsPP.begin(); it != m_EffectorsPP.end(); ++it)
        xr_delete(*it);
}

CEffectorCam* CCameraManager::GetCamEffector(ECamEffectorType type)
{
    for (auto it = m_EffectorsCam.begin(); it != m_EffectorsCam.end(); ++it)
        if ((*it)->eType == type)
        {
            return *it;
        }
    return 0;
}

CEffectorCam* CCameraManager::AddCamEffector(CEffectorCam* ef)
{
    m_EffectorsCam_added_deffered.push_back(ef);
    return m_EffectorsCam_added_deffered.back();
}

void CCameraManager::UpdateDeffered()
{
    // net1435: список ожидающих сначала забирается целиком - RemoveCamEffector теперь чистит и его (см. ниже)
    EffectorCamVec added;
    added.swap(m_EffectorsCam_added_deffered);

    for (auto& effector : added)
    {
        RemoveCamEffector(effector->eType);

        if (effector->AbsolutePositioning())
            m_EffectorsCam.push_front(effector);
        else
            m_EffectorsCam.push_back(effector);
    }
}

void CCameraManager::RemoveCamEffector(ECamEffectorType type)
{
    // net1435: было - просматривался только список действующих. Эффектор, добавленный и снятый до обновления
    // камеры, оставался среди ожидающих и включался на следующем обновлении (test_engine_runtime.cpp).
    for (auto it = m_EffectorsCam_added_deffered.begin(); it != m_EffectorsCam_added_deffered.end();)
    {
        if ((*it)->eType == type)
        {
            OnEffectorReleased(*it);
            it = m_EffectorsCam_added_deffered.erase(it);
        }
        else
            ++it;
    }

    for (auto it = m_EffectorsCam.begin(); it != m_EffectorsCam.end(); ++it)
        if ((*it)->eType == type)
        {
            OnEffectorReleased(*it);
            m_EffectorsCam.erase(it);
            return;
        }
}

CEffectorPP* CCameraManager::GetPPEffector(EEffectorPPType type)
{
    for (auto& effector : m_EffectorsPP)
        if (effector->Type() == type)
            return effector;
    return nullptr;
}

ECamEffectorType CCameraManager::RequestCamEffectorId()
{
    ECamEffectorType index = (ECamEffectorType)effCustomEffectorStartID;
    for (; GetCamEffector(index); index = (ECamEffectorType)(index + 1))
    {
        ;
    }
    return index;
}

EEffectorPPType CCameraManager::RequestPPEffectorId()
{
    EEffectorPPType index = (EEffectorPPType)effCustomEffectorStartID;
    for (; GetPPEffector(index); index = (EEffectorPPType)(index + 1))
    {
        ;
    }
    return index;
}

CEffectorPP* CCameraManager::AddPPEffector(CEffectorPP* ef)
{
    RemovePPEffector(ef->Type());
    m_EffectorsPP.push_back(ef);
    return m_EffectorsPP.back();
}

void CCameraManager::RemovePPEffector(EEffectorPPType type)
{
    for (auto it = m_EffectorsPP.begin(); it != m_EffectorsPP.end(); ++it)
        if ((*it)->Type() == type)
        {
            if ((*it)->FreeOnRemove())
            {
                OnEffectorReleased(*it);
                // xr_delete (*it);
            }
            m_EffectorsPP.erase(it);
            return;
        }
}

void CCameraManager::OnEffectorReleased(SBaseEffector* e)
{
    if (!e->m_on_b_remove_callback.empty())
        e->m_on_b_remove_callback();

    xr_delete(e);
}

void CCameraManager::UpdateFromCamera(const CCameraBase* C)
{
    Update(C->vPosition, C->vDirection, C->vNormal, C->f_fov, C->f_aspect,
        std::max(g_pGamePersistent->Environment().CurrentEnv.far_plane, psFarMin), C->m_Flags.flags);
}

// net1411: кадр последнего обновления камеры уровня. На уровне без актёра (карта без симуляции из SDK) её никто не
// обновляет, и эффекторы - в том числе свободная камера SDK - не отрабатывают; по метке IGame_Level::OnFrame видит,
// что кадр остался без хозяина, и ведёт камеру сам (LevelCameraIdleUpdate).
static u32 s_level_camera_frame = u32(-1);

bool LevelCameraIdleUpdate(const Fvector& P, const Fvector& D, const Fvector& N, float fov)
{
    if (!g_pGameLevel || s_level_camera_frame == Device.dwFrame)
        return false;
    g_pGameLevel->Cameras().Update(P, D, N, fov, 1.f,
        std::max(g_pGamePersistent->Environment().CurrentEnv.far_plane, psFarMin),
        CCameraBase::flPositionRigid | CCameraBase::flDirectionRigid);
    return true;
}

void CCameraManager::Update(const Fvector& P, const Fvector& D, const Fvector& N, float fFOV_Dest, float fASPECT_Dest,
    float fFAR_Dest, u32 flags)
{
    ZoneScoped;
    if (g_pGameLevel && this == &g_pGameLevel->Cameras())
        s_level_camera_frame = Device.dwFrame; // net1411
#ifdef DEBUG
    if (!Device.Paused())
    {
        VERIFY(dbg_upd_frame != Device.dwFrame); // already updated !!!
        dbg_upd_frame = Device.dwFrame;
    }
#endif // DEBUG
    // camera
    if (flags & CCameraBase::flPositionRigid)
        m_cam_info.p.set(P);
    else
        m_cam_info.p.inertion(P, psCamInert);
    if (flags & CCameraBase::flDirectionRigid)
    {
        m_cam_info.d.set(D);
        m_cam_info.n.set(N);
    }
    else
    {
        m_cam_info.d.inertion(D, psCamInert);
        m_cam_info.n.inertion(N, psCamInert);
    }

    // Normalize
    m_cam_info.d.normalize();
    m_cam_info.n.normalize();
    m_cam_info.r.crossproduct(m_cam_info.n, m_cam_info.d);
    m_cam_info.n.crossproduct(m_cam_info.d, m_cam_info.r);

    float aspect = Device.fHeight_2 / Device.fWidth_2;
    float src = 10 * Device.fTimeDelta;
    clamp(src, 0.f, 1.f);
    float dst = 1 - src;
    // net498: диагностика «дыхания» поля зрения (TAA: стоя на месте 41..52°, ~11 смен > 0,5° в секунду) - раз в
    // секунду: цель (fFOV_Dest) и какие эффекторы меняли поле зрения
    {
        if (g_dg_fov_dest_last >= 0.f && _abs(fFOV_Dest - g_dg_fov_dest_last) > 0.05f)
            ++g_dg_fov_dest_changes;
        g_dg_fov_dest_last = fFOV_Dest;
    }
    // net700: поле зрения - сразу к цели (плавность даёт источник: прицел - по доле подъёма оружия), без доводки
    m_cam_info.fFov = fFOV_Dest;
    m_cam_info.fNear = VIEWPORT_NEAR;
    m_cam_info.fFar = m_cam_info.fFar * dst + fFAR_Dest * src;
    m_cam_info.fAspect = m_cam_info.fAspect * dst + (fASPECT_Dest * aspect) * src;
    m_cam_info.dont_apply = false;

    UpdateCamEffectors();

    UpdatePPEffectors();

    if (!m_cam_info.dont_apply && m_bAutoApply)
        ApplyDevice();

    UpdateDeffered();
}

bool CCameraManager::ProcessCameraEffector(CEffectorCam* eff)
{
    // Do NOT delete effector here! It's unsafe because:
    // 1. Leads to failed iterators in UpdateCamEffectors
    // 2. Child classes with overrided ProcessCameraEffector would be surprised if eff becames invalid pointer
    // The best way - return 'false' when the effector should be deleted, and delete it in ProcessCameraEffector

    bool res = false;
    if (eff->Valid() && eff->ProcessCam(m_cam_info))
    {
        res = true;
    }
    else if (eff->AllowProcessingIfInvalid())
    {
        eff->ProcessIfInvalid(m_cam_info);
    }
    return res;
}

void CCameraManager::UpdateCamEffectors()
{
    // net498: без раннего выхода при пустом списке - строка диагностики поля зрения раз в секунду пишется и так

    // net498: какие эффекторы меняют поле зрения (тип, сумма |изменения|) - раз в секунду в лог
    static u32 s_fov_time = 0;
    static float s_fov_by_type[64]{};
    static u32 s_fov_calls[64]{};
    auto r_it = m_EffectorsCam.rbegin();
    while (r_it != m_EffectorsCam.rend())
    {
        const float fov_before = m_cam_info.fFov;
        const u32 eff_type = u32((*r_it)->GetType()) & 63u;
        const bool alive = ProcessCameraEffector(*r_it);
        if (_abs(m_cam_info.fFov - fov_before) > 0.01f)
        {
            s_fov_by_type[eff_type] += _abs(m_cam_info.fFov - fov_before);
            ++s_fov_calls[eff_type];
        }
        if (alive)
            ++r_it;
        else
        {
            // Dereferencing reverse iterator returns previous element of the list, r_it.base() returns current element
            // So, we should use base()-1 iterator to delete just processed element. 'Previous' element would be
            // automatically changed after deletion, so r_it would dereferencing to another value, no need to change it
            OnEffectorReleased(*r_it);
            auto r_to_del = r_it.base();
            m_EffectorsCam.erase(--r_to_del);
        }
    }
    if (Device.dwTimeGlobal - s_fov_time >= 1000)
    {
        string512 line{};
        for (u32 t = 0; t < 64; ++t)
            if (s_fov_calls[t])
            {
                string64 one;
                xr_sprintf(one, " type %u: %u calls, sum %.2f deg;", t, s_fov_calls[t], s_fov_by_type[t]);
                xr_strcat(line, one);
            }
        if (line[0] || g_dg_fov_dest_changes)
            DiagMsg("~ cam fov: %.2f (dest %.2f, dest changes %u) effectors:%s", m_cam_info.fFov, g_dg_fov_dest_last,
                g_dg_fov_dest_changes, line[0] ? line : " none");
        s_fov_time = Device.dwTimeGlobal;
        g_dg_fov_dest_changes = 0;
        for (u32 t = 0; t < 64; ++t)
        {
            s_fov_calls[t] = 0;
            s_fov_by_type[t] = 0.f;
        }
    }

    m_cam_info.d.normalize();
    m_cam_info.n.normalize();
    m_cam_info.r.crossproduct(m_cam_info.n, m_cam_info.d);
    m_cam_info.n.crossproduct(m_cam_info.d, m_cam_info.r);
}

void CCameraManager::UpdatePPEffectors()
{
    pp_affected.validate("before applying pp");

    int _count = 0;
    if (m_EffectorsPP.size())
    {
        bool b = false;
        pp_affected = pp_identity;
        for (int i = m_EffectorsPP.size() - 1; i >= 0; --i)
        {
            CEffectorPP* eff = m_EffectorsPP[i];
            SPPInfo l_PPInf = pp_zero;
            if (eff->Valid() && eff->Process(l_PPInf))
            {
                ++_count;
                if (!b)
                {
                    pp_affected.add(l_PPInf);
                    pp_affected.sub(pp_identity);
                    pp_affected.validate("in cycle");
                }
                if (!eff->bOverlap)
                {
                    b = true;
                    pp_affected = l_PPInf;
                }
            }
            else
                RemovePPEffector(eff->Type());
        }
        if (0 == _count)
            pp_affected = pp_identity;
        else
            pp_affected.normalize();
    }
    else
    {
        pp_affected = pp_identity;
    }

    if (!positive(pp_affected.noise.grain))
        pp_affected.noise.grain = pp_identity.noise.grain;

    pp_affected.validate("after applying pp");
}

// net779 (A3.2a, RT3): cam_lock save|load|off - одна и та же камера в разных запусках (R4 против DG «классики»:
// конвейер выбирается при запуске, и r__step_compare сравнивал кадры с разных точек - 89% пикселей position).
// save - текущая камера в $app_data_root$/captures/cam_lock.txt; load - камера из файла подменяет игровую (положение,
// направление, FOV) до cam_lock off. Время суток и погода - не камера: печатаются, совпадение - на игроке
namespace cam_lock
{
bool s_on = false;
Fvector s_p{}, s_d{}, s_n{};
float s_fov = 0;

void path(string_path& out) { FS.update_path(out, "$app_data_root$", "captures" DELIMITER "cam_lock.txt", false); }

pcstr env_time()
{
    static string64 buf;
    u32 h = 0, m = 0, sec = 0;
    if (g_pGamePersistent)
        g_pGamePersistent->Environment().GetGameTime(h, m, sec);
    xr_sprintf(buf, "%02u:%02u:%02u", h, m, sec);
    return buf;
}
} // namespace cam_lock

void cam_lock_command(pcstr args)
{
    using namespace cam_lock;
    string_path file;
    path(file);
    if (args && 0 == xr_strcmp(args, "save"))
    {
        FS.update_path(file, "$app_data_root$", "captures", false);
        std::error_code ec;
        std::filesystem::create_directories(file, ec);
        path(file);
        FILE* f = fopen(file, "wt");
        if (!f)
        {
            Msg("! cam_lock: can't write %s", file);
            return;
        }
        const Fvector& p = Device.vCameraPosition;
        const Fvector& d = Device.vCameraDirection;
        const Fvector& n = Device.vCameraTop;
        fprintf(f, "%.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f\n", p.x, p.y, p.z, d.x, d.y, d.z, n.x, n.y, n.z,
            Device.fFOV);
        fprintf(f, "time %s\n", env_time());
        fclose(f);
        Msg("* cam_lock: saved (%.2f %.2f %.2f) dir (%.3f %.3f %.3f) fov %.1f, game time %s -> %s", p.x, p.y, p.z, d.x, d.y,
            d.z, Device.fFOV, env_time(), file);
    }
    else if (args && 0 == xr_strcmp(args, "load"))
    {
        FILE* f = fopen(file, "rt");
        string64 saved_time{};
        const int got = f ? fscanf(f, "%f %f %f %f %f %f %f %f %f %f time %63s", &s_p.x, &s_p.y, &s_p.z, &s_d.x, &s_d.y,
                                &s_d.z, &s_n.x, &s_n.y, &s_n.z, &s_fov, saved_time) :
                            0;
        if (f)
            fclose(f);
        if (got < 10)
        {
            Msg("! cam_lock: no camera in %s (cam_lock save first)", file);
            return;
        }
        s_d.normalize_safe();
        s_n.normalize_safe();
        s_on = true;
        Msg("* cam_lock: on (%.2f %.2f %.2f) fov %.1f; game time saved %s, now %s", s_p.x, s_p.y, s_p.z, s_fov,
            got > 10 ? saved_time : "?", env_time());
    }
    else if (args && 0 == xr_strcmp(args, "off"))
    {
        s_on = false;
        Msg("* cam_lock: off");
    }
    else
        Msg("~ cam_lock save|load|off - fixed camera for r__step comparisons across launches (%s, now %s)",
            s_on ? "on" : "off", file);
}

void CCameraManager::ApplyDevice()
{
    ZoneScoped;
    // net779: cam_lock load - камера из файла вместо игровой
    if (cam_lock::s_on && g_pGameLevel)
    {
        m_cam_info.p = cam_lock::s_p;
        m_cam_info.d = cam_lock::s_d;
        m_cam_info.n = cam_lock::s_n;
        m_cam_info.r.crossproduct(m_cam_info.n, m_cam_info.d).normalize_safe();
        m_cam_info.n.crossproduct(m_cam_info.d, m_cam_info.r).normalize_safe();
        m_cam_info.fFov = cam_lock::s_fov;
    }
    // Device params
    Device.mView.build_camera_dir(m_cam_info.p, m_cam_info.d, m_cam_info.n);

    Device.vCameraPosition.set(m_cam_info.p);
    Device.vCameraDirection.set(m_cam_info.d);
    Device.vCameraTop.set(m_cam_info.n);
    Device.vCameraRight.set(m_cam_info.r);

    // projection
    Device.fFOV = m_cam_info.fFov;
    Device.fASPECT = m_cam_info.fAspect;
    Device.mProject.build_projection(deg2rad(m_cam_info.fFov), m_cam_info.fAspect, m_cam_info.fNear, m_cam_info.fFar);

    // Apply offset required for Nvidia Ansel
    Device.mProject._31 = -m_cam_info.offsetX;
    Device.mProject._32 = -m_cam_info.offsetY;

    if (g_pGamePersistent && g_pGamePersistent->m_pMainMenu->IsActive())
        ResetPP();
    else
    {
        pp_affected.validate("apply device");
        // postprocess
        clamp(pp_affected.noise.grain, EPS_L, 1000.0f);
        GEnv.Render->SetPostProcessParams(pp_affected);
    }
}

void CCameraManager::ResetPP()
{
    SPPInfo params = pp_identity;
    params.cm_influence = 0.0f;
    params.cm_interpolate = 1.0f;
    params.cm_tex1 = "";
    params.cm_tex2 = "";
    GEnv.Render->SetPostProcessParams(params);
}

void CCameraManager::Dump()
{
    Fmatrix mInvCamera;
    mInvCamera.invert(Device.mView);

    const Fvector right{ mInvCamera._11, mInvCamera._12, mInvCamera._13 };
    const Fvector normal{ mInvCamera._21, mInvCamera._22, mInvCamera._23 };
    const Fvector direction{ mInvCamera._31, mInvCamera._32, mInvCamera._33 };
    const Fvector position{ mInvCamera._41, mInvCamera._42, mInvCamera._43 };

    Log("CCameraManager::Dump::vPosition = ", position);
    Log("CCameraManager::Dump::vDirection = ", direction);
    Log("CCameraManager::Dump::vNormal = ", normal);
    Log("CCameraManager::Dump::vRight = ", right);
}
