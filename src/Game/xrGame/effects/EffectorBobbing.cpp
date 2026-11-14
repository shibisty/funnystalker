#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "EffectorBobbing.h"

#include "objects/base/player.h" // net1211: игрок без CActor
#include "ai/movement/step_manager.h"
#include "actor/actor_defs.h"

#define BOBBING_SECT "bobbing_effector"

#define CROUCH_FACTOR 0.75f
#define SPEED_REMINDER 5.f

// net461: покачивание по шагам
ActorStepBob g_actor_step_bob;
XRGAMEPLAY_DATA int g_cam_bob = 1;
XRGAMEPLAY_DATA float g_cam_bob_height = 0.03f; // м, ходьба (бег x1,6, присед x0,6)
XRGAMEPLAY_DATA float g_cam_bob_roll = 0.6f; // град, крен на опорную ногу
XRGAMEPLAY_DATA float g_cam_bob_kick = 0.3f; // град, кивок вниз в момент шага (net463: было 0,5)
XRGAMEPLAY_DATA float g_cam_bob_smooth = 0.04f; // net463: сглаживание, с
XRGAMEPLAY_DATA float g_hud_bob = 1.f; // худ: доля встречного качания оружия

//////////////////////////////////////////////////////////////////////
// Construction/Destruction
//////////////////////////////////////////////////////////////////////

CEffectorBobbing::CEffectorBobbing()
    : CEffectorCam(eCEBobbing, 10000.f), fYAmplitude(0),
      fSpeed(0), dwMState(0), m_bZoomMode(false)
{
    fTime = 0;
    fReminderFactor = 0;
    is_limping = false;

    m_fAmplitudeRun = pSettings->r_float(BOBBING_SECT, "run_amplitude");
    m_fAmplitudeWalk = pSettings->r_float(BOBBING_SECT, "walk_amplitude");
    m_fAmplitudeLimp = pSettings->r_float(BOBBING_SECT, "limp_amplitude");

    m_fSpeedRun = pSettings->r_float(BOBBING_SECT, "run_speed");
    m_fSpeedWalk = pSettings->r_float(BOBBING_SECT, "walk_speed");
    m_fSpeedLimp = pSettings->r_float(BOBBING_SECT, "limp_speed");
}

CEffectorBobbing::~CEffectorBobbing() {}
void CEffectorBobbing::SetState(u32 mstate, bool limping, bool ZoomMode)
{
    dwMState = mstate;
    is_limping = limping;
    m_bZoomMode = ZoomMode;
}

bool CEffectorBobbing::ProcessCam(SCamEffectorInfo& info)
{
    fTime += Device.fTimeDelta;
    g_actor_step_bob = {};

    // net461: по шагам - фаза из анимации ног актёра (звук шагов - по ней же). Шаг: камера ниже всего в момент
    // постановки ноги, выше всего посередине; крен - на опорную ногу (знак чередуется); короткий кивок вниз
    // сразу после шага. Не идём / фазы нет - затухание прежним fReminderFactor
    if (g_cam_bob)
    {
        const bool moving = (dwMState & ACTOR_DEFS::mcAnyMove) != 0;
        fReminderFactor = std::clamp(fReminderFactor + (moving ? 1.f : -1.f) * SPEED_REMINDER * Device.fTimeDelta, 0.f, 1.f);
        float u = 0.f, period = 0.f;
        u32 leg = 0;
        CStepManager* actor = Player() ? dynamic_cast<CStepManager*>(Player()) : nullptr; // net1211
        static float s_u = 0.f; // фаза держится, пока затухаем
        static u32 s_leg = 0;
        if (actor && moving && actor->step_phase(u, leg, period))
        {
            s_u = u;
            s_leg = leg;
        }
        if (fReminderFactor > 0.f)
        {
            float k = (dwMState & ACTOR_DEFS::mcCrouch) ? 0.6f : 1.f;
            if (isActorAccelerated(dwMState, m_bZoomMode))
                k *= 1.6f;
            if (is_limping)
                k *= 1.3f;
            if (m_bZoomMode)
                k *= 0.25f;
            // net463: смена ходьба/бег/присед - множитель плавно, а не скачком
            static float s_k = 0.f;
            s_k += (k - s_k) * std::min(1.f, Device.fTimeDelta * 6.f);
            k = s_k * fReminderFactor;
            // net463: плавные формы (без излома внизу): подъём - косинус за шаг (внизу в момент шага, производная 0),
            // крен и сдвиг - синус за полный цикл из двух шагов (меняет сторону без рывка), кивок - с нулевым наклоном
            // в начале. Было sin(pi*u) - острый угол в нижней точке
            const float lift = 0.5f * (1.f - _cos(PI_MUL_2 * s_u)); // 0 в момент шага, 1 посередине
            const float stride = 0.5f * (s_u + float(s_leg & 1)); // 0..1 за два шага
            const float sway = _sin(PI_MUL_2 * stride);
            const float q = s_u / 0.15f; // пик кивка - на 15 % шага
            const float kick_shape = q * q * std::exp(2.f * (1.f - q));
            ActorStepBob t;
            t.y = g_cam_bob_height * k * (lift - 1.f);
            t.x = 0.25f * g_cam_bob_height * k * sway;
            t.roll = deg2rad(g_cam_bob_roll) * k * sway;
            t.kick = deg2rad(g_cam_bob_kick) * k * kick_shape;
            // net463: лёгкое сглаживание (скачки фазы при смене анимации ног); cam_bob_smooth - постоянная, с
            static ActorStepBob s_b;
            const float a = g_cam_bob_smooth > 0.f ? std::min(1.f, Device.fTimeDelta / g_cam_bob_smooth) : 1.f;
            s_b.y += (t.y - s_b.y) * a;
            s_b.x += (t.x - s_b.x) * a;
            s_b.roll += (t.roll - s_b.roll) * a;
            s_b.kick += (t.kick - s_b.kick) * a;
            ActorStepBob& b = g_actor_step_bob;
            b = s_b;

            Fvector right;
            right.crossproduct(info.n, info.d);
            info.p.mad(info.n, b.y);
            info.p.mad(right, b.x);
            Fmatrix M;
            M.identity();
            M.j.set(info.n);
            M.k.set(info.d);
            M.i.set(right);
            Fmatrix R, mR;
            R.setHPB(0.f, -b.kick, b.roll);
            mR.mul(M, R);
            info.d.set(mR.k);
            info.n.set(mR.j);
        }
        return TRUE;
    }
    if (dwMState & ACTOR_DEFS::mcAnyMove)
    {
        if (fReminderFactor < 1.f)
            fReminderFactor += SPEED_REMINDER * Device.fTimeDelta;
        else
            fReminderFactor = 1.f;
    }
    else
    {
        if (fReminderFactor > 0.f)
            fReminderFactor -= SPEED_REMINDER * Device.fTimeDelta;
        else
            fReminderFactor = 0.f;
    }
    if (!fsimilar(fReminderFactor, 0))
    {
        Fmatrix M;
        M.identity();
        M.j.set(info.n);
        M.k.set(info.d);
        M.i.crossproduct(info.n, info.d);
        M.c.set(info.p);

        // apply footstep bobbing effect
        Fvector dangle;
        float k = ((dwMState & ACTOR_DEFS::mcCrouch) ? CROUCH_FACTOR : 1.f);

        float A, ST;

        if (isActorAccelerated(dwMState, m_bZoomMode))
        {
            A = m_fAmplitudeRun * k;
            ST = m_fSpeedRun * fTime * k;
        }
        else if (is_limping)
        {
            A = m_fAmplitudeLimp * k;
            ST = m_fSpeedLimp * fTime * k;
        }
        else
        {
            A = m_fAmplitudeWalk * k;
            ST = m_fSpeedWalk * fTime * k;
        }

        float _sinA = _abs(_sin(ST) * A) * fReminderFactor;
        float _cosA = _cos(ST) * A * fReminderFactor;

        info.p.y += _sinA;
        dangle.x = _cosA;
        dangle.z = _cosA;
        dangle.y = _sinA;

        Fmatrix R;
        R.setHPB(dangle.x, dangle.y, dangle.z);

        Fmatrix mR;
        mR.mul(M, R);

        info.d.set(mR.k);
        info.n.set(mR.j);
    }
    //	else{
    //		fTime		= 0;
    //	}
    return TRUE;
}
