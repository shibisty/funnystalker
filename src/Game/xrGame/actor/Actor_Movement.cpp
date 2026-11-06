#include "StdAfx.h"
#include "xrGame.h" // Fun Mod: снятые ограничения на бег, прыжок и вес
#include <algorithm> // std::min/std::max в разгоне по воздуху

#include "Actor.h"
#include "inventory/Inventory.h"
#include "items/weapons/Weapon.h"
#include "Engine/xrEngine/CameraBase.h"
#include "xrMessages.h"
#include "items/outfit/ActorBackpack.h"

#include "level/Level.h"
#include "ui/game/UIGameCustom.h"
#include "ActorCondition.h"
#include "game/game_cl_base.h"
#include "items/weapons/WeaponMagazined.h"
#include "physics/character/CharacterPhysicsSupport.h"
#include "effects/ActorEffector.h"
#include "utils/static_cast_checked.hpp"
#include "items/hud/player_hud.h"

#ifdef DEBUG
#include "debug/PHDebug.h"
#endif
static const float s_fLandingTime1 = 0.1f; // через сколько снять флаг Landing1 (т.е. включить следующую анимацию)
static const float s_fLandingTime2 = 0.3f; // через сколько снять флаг Landing2 (т.е. включить следующую анимацию)
static const float s_fJumpTime = 0.3f;
static const float s_fJumpGroundTime = 0.1f; // для снятия флажка Jump если на земле
const float s_fFallTime = 0.2f;

// net374: окно нажатия прыжка до приземления, мс (консоль g_jump_buffer).
int g_jump_buffer_ms = 100;
// net375: присед в воздухе - верх капсулы на месте, ноги вверх (прыжок с приседом, как в CS2;
// консоль g_air_crouch, 0 - как было: в воздухе не приседает).
int g_air_crouch = 1;

IC static void generate_orthonormal_basis1(const Fvector& dir, Fvector& updir, Fvector& right)
{
    right.crossproduct(dir, updir); //. <->
    right.normalize();
    updir.crossproduct(right, dir);
}

// Разгон в воздухе. SDK_AIR_CAP - тот самый потолок проекции: чем он меньше,
// тем труднее набирать и тем ближе к Quake; чем больше - тем «щедрее».
// SDK_AIR_ACCEL - насколько быстро добирается разрешённая добавка.
constexpr float SDK_AIR_CAP = 0.6f;    // метров в секунду
constexpr float SDK_AIR_ACCEL = 12.f;  // безразмерный коэффициент

// Потолок накопленной скорости. Без него разгон складывался сам с собой:
// «лучшее за полёт» росло от прыжка к прыжку, следующий прыжок начинал с этого
// числа, разгон добавлял ещё - и через несколько проходов персонаж улетал на
// полкарты, а прыжок при этом выглядел подавленным, потому что на такой
// скорости контроллер упирается в геометрию раньше, чем успевает подняться.
// Три обычные скорости бега - это уже быстро, но с этим ещё можно воевать.
constexpr float SDK_AIR_MAX = 12.f;    // метров в секунду

// net248: Fun Mod - прыжок дольше: скорость вверх ×1.25 (высота ×1.56, полёт ×1.25)
constexpr float SDK_FUN_JUMP = 1.25f;

void CActor::g_cl_ValidateMState(float dt, u32 mstate_wf)
{
    // Lookout
    if ((mstate_wf & mcLLookout) && (mstate_wf & mcRLookout))
    {
        // It's impossible to perform right and left lookouts in the same time
        mstate_real &= ~mcLookout;
    }
    else if (mstate_wf & mcLookout)
    {
        // Activate one of lookouts
        mstate_real |= mstate_wf & mcLookout;
    }
    else
    {
        // No lookouts needed
        mstate_real &= ~mcLookout;
    }

    if (mstate_real & (mcJump | mcFall | mcLanding | mcLanding2))
        mstate_real &= ~mcLookout;

    // Автоматический наклон. После снятия ручного, а не до: сначала игра
    // решает, где выглядывание запрещено, и только потом мы предлагаем своё.
    if (const u32 lean = SdkAutoLookout())
        mstate_wishful |= lean;
    else if (SdkMode)
        mstate_wishful &= ~mcLookout;

    // Fun Mod: банихоп как техника, а не как флаг.
    //
    // Помним ЧИСЛО, а не вектор. Вектор был ошибкой: он сохранял и направление
    // тоже, поэтому развернувшись на месте ты всё равно улетал туда, куда бежал
    // раньше. Скорость - это модуль; куда её направить, решает уже разгон в
    // воздухе, а он идёт по текущему взгляду.
    // net248: на физике Jolt разгон в воздухе считает физика (правила Source) во всех
    // режимах - игровой разгон Fun Mod не нужен
    const bool jolt_move = character_physics_support()->movement()->JoltMove();
    if (xrGameFunMode() && !jolt_move)
    {
        if (mstate_real & (mcJump | mcFall))
        {
            const Fvector velocity = character_physics_support()->movement()->GetVelocity();
            const float speed = _sqrt(velocity.x * velocity.x + velocity.z * velocity.z);

            // Берём ТЕКУЩУЮ скорость, а не лучшую за всё время. «Лучшая» и была
            // тем, что раскручивало персонажа до полкарты: она никогда не
            // падала, а разгон каждый раз добавлял к ней сверху.
            m_sdk_air_speed = std::min(speed, SDK_AIR_MAX);
            SdkAirAccelerate(mstate_wf, dt);
        }
        else if (!(mstate_wf & mcAnyMove))
        {
            // Стоим - разгон забыт. Пока бежим или прыгаем, он живёт: в этом
            // вся суть банихопа, скорость переносится из прыжка в прыжок.
            m_sdk_air_speed = 0.f;
        }
    }
    else
    {
        m_sdk_air_speed = 0.f;
    }

    // закончить приземление
    if (mstate_real & (mcLanding | mcLanding2))
    {
        // Fun Mod: приземления нет. Это и есть та «потеря скорости», из-за
        // которой второй прыжок выходил короче первого, а третий - как второй:
        // на время mcLanding actor теряет спринт (см. блок ниже, где mcSprint
        // снимается, как только isActorAccelerated даёт false), и разогнаться
        // заново он успевает не всегда. Банихоп без этого не банихоп.
        // net248: на физике Jolt мягкое приземление тоже без задержки (банни-хоп во всех
        // режимах); ушибся (mcLanding2) - задержка остаётся
        if (xrGameFunMode() || (jolt_move && !(mstate_real & mcLanding2)))
            m_fLandingTime = 0.f;

        m_fLandingTime -= dt;
        if (m_fLandingTime <= 0.f)
        {
            mstate_real &= ~(mcLanding | mcLanding2);
            mstate_real &= ~(mcFall | mcJump);
        }
    }
    // закончить падение
    if (character_physics_support()->movement()->gcontact_Was)
    {
        if (mstate_real & mcFall)
        {
            if (character_physics_support()->movement()->GetContactSpeed() > 4.f)
            {
                if (fis_zero(character_physics_support()->movement()->gcontact_HealthLost))
                {
                    m_fLandingTime = s_fLandingTime1;
                    mstate_real |= mcLanding;
                }
                else
                {
                    m_fLandingTime = s_fLandingTime2;
                    mstate_real |= mcLanding2;
                }
            }
        }
        m_bJumpKeyPressed = TRUE;
        m_fJumpTime = s_fJumpTime;
        mstate_real &= ~(mcFall | mcJump);
    }
    if ((mstate_wf & mcJump) == 0)
        m_bJumpKeyPressed = FALSE;

    // Зажало-ли меня/уперся - не двигаюсь
    if (((character_physics_support()->movement()->GetVelocityActual() < 0.2f) &&
            (!(mstate_real & (mcFall | mcJump)))) ||
        character_physics_support()->movement()->bSleep)
    {
        mstate_real &= ~mcAnyMove;
    }
    if (character_physics_support()->movement()->Environment() == CPHMovementControl::peOnGround ||
        character_physics_support()->movement()->Environment() == CPHMovementControl::peAtWall)
    {
        // если на земле гарантированно снимать флажок Jump
        if (((s_fJumpTime - m_fJumpTime) > s_fJumpGroundTime) && (mstate_real & mcJump))
        {
            mstate_real &= ~mcJump;
            m_fJumpTime = s_fJumpTime;
        }
    }
    if (character_physics_support()->movement()->Environment() == CPHMovementControl::peAtWall)
    {
        if (!(mstate_real & mcClimb))
        {
            mstate_real |= mcClimb;
            mstate_real &= ~mcSprint;
            cam_SetLadder();
        }
    }
    else
    {
        if (mstate_real & mcClimb)
        {
            cam_UnsetLadder();
        }
        mstate_real &= ~mcClimb;
    };

    if (mstate_wf != mstate_real)
    {
        if ((mstate_real & mcCrouch) && ((0 == (mstate_wf & mcCrouch)) || mstate_real & mcClimb))
        {
            // net375: в воздухе - сначала ноги вниз (голова на месте); под ногами уступ - как на земле
            CPHMovementControl* movement = character_physics_support()->movement();
            const bool air = g_air_crouch && movement->Environment() == CPHMovementControl::peInAir;
            if ((air && movement->ActivateBoxAir(0)) || movement->ActivateBoxDynamic(0))
            {
                mstate_real &= ~mcCrouch;
            }
        }
    }

    if (!CanAccelerate() && isActorAccelerated(mstate_real, IsZoomAimingMode()))
    {
        mstate_real ^= mcAccel;
    };

    if (this == Level().CurrentControlEntity())
    {
        bool bOnClimbNow = !!(mstate_real & mcClimb);
        bool bOnClimbOld = !!(mstate_old & mcClimb);

        if (bOnClimbNow != bOnClimbOld)
        {
            SetWeaponHideState(INV_STATE_LADDER, bOnClimbNow);
        };
    };
};

void CActor::g_cl_CheckControls(u32 mstate_wf, Fvector& vControlAccel, float& Jump, float dt)
{
    float cam_eff_factor = 0.0f;
    mstate_old = mstate_real;
    vControlAccel.set(0, 0, 0);

    if (!(mstate_real & mcFall) &&
        (character_physics_support()->movement()->Environment() == CPHMovementControl::peInAir))
    {
        m_fFallTime -= dt;
        if (m_fFallTime <= 0.f)
        {
            m_fFallTime = s_fFallTime;
            mstate_real |= mcFall;
            mstate_real &= ~mcJump;
        }
    }

    if (!CanMove())
    {
        if (mstate_wf & mcAnyMove)
        {
            StopAnyMove();
            mstate_wf &= ~mcAnyMove;
            mstate_wf &= ~mcJump;
        }
    }
    // update player accel
    if (mstate_wf & mcFwd)
        vControlAccel.z += 1;
    if (mstate_wf & mcBack)
        vControlAccel.z += -1;
    if (mstate_wf & mcLStrafe)
        vControlAccel.x += -1;
    if (mstate_wf & mcRStrafe)
        vControlAccel.x += 1;

    CPHMovementControl::EEnvironment curr_env = character_physics_support()->movement()->Environment();
    if (curr_env == CPHMovementControl::peOnGround || curr_env == CPHMovementControl::peAtWall)
    {
        // crouch
        // net375: прыжок с приседом - нажали вместе: сначала прыжок, присед - уже в воздухе
        // (ноги вверх); на земле, пока прыжок в силе (mcJump), не приседает
        const bool jumping = g_air_crouch && ((mstate_wf | mstate_real) & mcJump) &&
            character_physics_support()->movement()->JoltMove();
        if ((0 == (mstate_real & mcCrouch)) && (mstate_wf & mcCrouch) && !jumping)
        {
            if (mstate_real & mcClimb)
            {
                mstate_wf &= ~mcCrouch;
            }
            else
            {
                character_physics_support()->movement()->EnableCharacter();
                // net45: было два уровня приседа - box(1) (лёгкий, обычный
                // Crouch) и box(2) (глубокий, когда вместе с Crouch держали
                // ещё и Accel/Ctrl). Пользователь попросил один присед -
                // самый низкий (как было на Crouch+Ctrl). Берём box(2) всегда,
                // без оглядки на isActorAccelerated.
                bool Crouched = character_physics_support()->movement()->ActivateBoxDynamic(2);

                if (Crouched)
                    mstate_real |= mcCrouch;
            }
        }
        // jump
        m_fJumpTime -= dt;

        // net374: одно нажатие - один прыжок. Держат клавишу - после приземления больше не прыгает
        // (банни-хоп - техника: нажать в момент приземления). Нажатие старше g_jump_buffer_ms к
        // касанию земли сгорает.
        if ((mstate_wf & mcJump) && Device.dwTimeGlobal - m_jump_press_time > u32(g_jump_buffer_ms))
        {
            mstate_wishful &= ~mcJump;
            mstate_wf &= ~mcJump;
        }

        if (CanJump() && (mstate_wf & mcJump))
        {
            mstate_wishful &= ~mcJump; // net374: нажатие израсходовано
            CBackpack* backpack = GetBackpack();
            if (backpack)
                m_fJumpSpeed *= backpack->m_fJumpSpeed;

            // Fun Mod: банихоп. Снять задержку прыжка было мало - скорость
            // теряется не в игровой логике, а в физике: касание земли гасит
            // горизонтальную составляющую, и следующий прыжок стартует с того,
            // что осталось. Обычному игроку это незаметно (за десяток кадров на
            // земле разгон возвращается), а тому, кто прыгает сразу же, - нет.
            //
            // Поэтому запоминаем горизонтальную скорость в полёте и возвращаем
            // её прыжку. Вертикальную не трогаем: её задаёт сам прыжок.
            // Скорость переносится, но НЕ прибавляется: прыжок сам по себе не
            // разгоняет. Прибавить можно только в воздухе, довернув мышью, -
            // это и есть техника, а не кнопка.
            if (xrGameFunMode() && m_sdk_air_speed > EPS_S && !character_physics_support()->movement()->JoltMove())
            {
                Fvector velocity = character_physics_support()->movement()->GetVelocity();
                const float speed = _sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
                const float want = std::min(m_sdk_air_speed, SDK_AIR_MAX);
                if (speed > EPS_S && want > speed)
                {
                    const float gain = want / speed;
                    velocity.x *= gain;
                    velocity.z *= gain;

                    // Вертикальную не трогаем и не обнуляем: её задаёт сам
                    // прыжок, и переписать её здесь значило бы отнять высоту -
                    // ровно то ощущение «надо мной стена», о котором речь.
                    character_physics_support()->movement()->SetVelocity(velocity);
                }
            }

            // net248: Fun Mod - прыжок дольше и выше (скорость вверх ×SDK_FUN_JUMP)
            character_physics_support()->movement()->SetJumpUpVelocity(
                pSettings->r_float(cNameSect(), "jump_speed") * (xrGameFunMode() ? SDK_FUN_JUMP : 1.f));

            mstate_real |= mcJump;
            m_bJumpKeyPressed = TRUE;
            Jump = m_fJumpSpeed;
            m_fJumpTime = s_fJumpTime;

            //уменьшить силу игрока из-за выполненого прыжка
            if (!GodMode())
                conditions().ConditionJump(inventory().TotalWeight() / MaxCarryWeight());
        }

        // mask input into "real" state
        u32 move = mcAnyMove | mcAccel;

        // net45: раньше при смене Accel на ходу (уже в приседе) код переключал
        // box между 1 и 2 - это и был второй уровень приседа. Теперь crouch
        // всегда box(2) (см. выше), переключать нечего - блок убран.

        // Fun Mod: спринт включён сам, пока идём вперёд и не держим Shift.
        // Shift здесь остаётся тем же, чем был в игре, - переходом на шаг.
        if (xrGameFunMode() && (mstate_wf & mcFwd) && !(mstate_wf & (mcCrouch | mcClimb))
            && isActorAccelerated(mstate_wf, IsZoomAimingMode()))
            mstate_wf |= mcSprint;

        if ((mstate_wf & mcSprint) && !CanSprint())
            mstate_wf &= ~mcSprint;

        mstate_real &= (~move);
        mstate_real |= (mstate_wf & move);

        if (mstate_wf & mcSprint)
            mstate_real |= mcSprint;
        else
            mstate_real &= ~mcSprint;
        const bool keep_sprint = (xrGameFunMode() || character_physics_support()->movement()->JoltMove())
            && (mstate_real & (mcJump | mcFall)) && (mstate_wf & mcFwd);
        if (!keep_sprint
            && (!(mstate_real & (mcFwd | mcLStrafe | mcRStrafe)) || mstate_real & (mcCrouch | mcClimb)
                || !isActorAccelerated(mstate_wf, IsZoomAimingMode())))
        {
            mstate_real &= ~mcSprint;
            mstate_wishful &= ~mcSprint;
        }

        // check player move state
        if (mstate_real & mcAnyMove)
        {
            BOOL bAccelerated = isActorAccelerated(mstate_real, IsZoomAimingMode()) && CanAccelerate();

            // correct "mstate_real" if opposite keys pressed
            if (_abs(vControlAccel.z) < EPS)
                mstate_real &= ~(mcFwd + mcBack + mcSprint);
            if (_abs(vControlAccel.x) < EPS)
                mstate_real &= ~(mcLStrafe + mcRStrafe);

            // normalize and analyze crouch and run
            float scale = vControlAccel.magnitude();
            if (scale > EPS)
            {
                scale = m_fWalkAccel / scale;
                // net249: в приседе - скорость шага, бег её не меняет (было ×crouch_coef 0.3
                // от бега: 1.1 м/с против 1.9 шагом)
                if (mstate_real & mcCrouch)
                {
                    if (mstate_real & mcBack)
                        scale *= m_fWalkBackFactor;
                }
                else if (bAccelerated)
                    if (mstate_real & mcBack)
                        scale *= m_fRunBackFactor;
                    else
                        scale *= m_fRunFactor;
                else if (mstate_real & mcBack)
                    scale *= m_fWalkBackFactor;

                if (mstate_real & mcClimb)
                    scale *= m_fClimbFactor;
                if (mstate_real & mcSprint)
                    scale *= m_fSprintFactor;

                if (mstate_real & (mcLStrafe | mcRStrafe) && !(mstate_real & mcCrouch))
                {
                    if (bAccelerated)
                        scale *= m_fRun_StrafeFactor;
                    else
                        scale *= m_fWalk_StrafeFactor;
                }

                CBackpack* backpack = GetBackpack();
                if (backpack)
                {
                    scale *= backpack->m_fWalkAccel;
                    if (inventory().TotalWeight() > MaxCarryWeight())
                        scale *= backpack->m_fOverweightWalkK;
                }

                vControlAccel.mul(scale);
                cam_eff_factor = scale;
            } // scale>EPS
        } //(mstate_real&mcAnyMove)
    } // peOnGround || peAtWall
    // net375: присед в воздухе (прыжок с приседом, как в CS2): капсула Jolt сжимается к голове -
    // ноги поднимаются на ~0.6 м, так запрыгивают на уступ выше обычного прыжка
    else if (g_air_crouch && curr_env == CPHMovementControl::peInAir && !(mstate_real & (mcCrouch | mcClimb)) &&
        (mstate_wf & mcCrouch) && character_physics_support()->movement()->ActivateBoxAir(2))
    {
        mstate_real |= mcCrouch;
    }

    if (IsGameTypeSingle() && cam_eff_factor > EPS)
    {
        LPCSTR state_anm = NULL;

        if (mstate_real & mcSprint && !(mstate_old & mcSprint))
            state_anm = "sprint";
        else if (mstate_real & mcLStrafe && !(mstate_old & mcLStrafe))
            state_anm = "strafe_left";
        else if (mstate_real & mcRStrafe && !(mstate_old & mcRStrafe))
            state_anm = "strafe_right";
        else if (mstate_real & mcFwd && !(mstate_old & mcFwd))
            state_anm = "move_fwd";
        else if (mstate_real & mcBack && !(mstate_old & mcBack))
            state_anm = "move_back";

        if (state_anm)
        { // play moving cam effect
            CActor* control_entity = smart_cast<CActor*>(Level().CurrentControlEntity());
            R_ASSERT2(control_entity, "current control entity is NULL");
            CEffectorCam* ec = control_entity->Cameras().GetCamEffector(eCEActorMoving);
            if (NULL == ec)
            {
                string_path eff_name;
                xr_sprintf(eff_name, sizeof(eff_name), "%s.anm", state_anm);
                string_path ce_path;
                string_path anm_name;
                strconcat(sizeof(anm_name), anm_name, "camera_effects" DELIMITER "actor_move" DELIMITER, eff_name);
                if (FS.exist(ce_path, "$game_anims$", anm_name))
                {
                    CAnimatorCamLerpEffectorConst* e = xr_new<CAnimatorCamLerpEffectorConst>();
                    float max_scale = 70.0f;
                    float factor = cam_eff_factor / max_scale;
                    e->SetFactor(factor);
                    e->SetType(eCEActorMoving);
                    e->SetHudAffect(false);
                    e->SetCyclic(false);
                    e->Start(anm_name);
                    control_entity->Cameras().AddCamEffector(e);
                }
            }
        }
    }
    // transform local dir to world dir
    Fmatrix mOrient;
    mOrient.rotateY(-r_model_yaw);
    mOrient.transform_dir(vControlAccel);
}

#define ACTOR_ANIM_SECT "actor_animation"

#define ACTOR_LLOOKOUT_ANGLE PI_DIV_4
#define ACTOR_RLOOKOUT_ANGLE PI_DIV_4

void CActor::g_Orientate(u32 mstate_rl, float dt)
{
    static float fwd_l_strafe_yaw = deg2rad(pSettings->r_float(ACTOR_ANIM_SECT, "fwd_l_strafe_yaw"));
    static float back_l_strafe_yaw = deg2rad(pSettings->r_float(ACTOR_ANIM_SECT, "back_l_strafe_yaw"));
    static float fwd_r_strafe_yaw = deg2rad(pSettings->r_float(ACTOR_ANIM_SECT, "fwd_r_strafe_yaw"));
    static float back_r_strafe_yaw = deg2rad(pSettings->r_float(ACTOR_ANIM_SECT, "back_r_strafe_yaw"));
    static float l_strafe_yaw = deg2rad(pSettings->r_float(ACTOR_ANIM_SECT, "l_strafe_yaw"));
    static float r_strafe_yaw = deg2rad(pSettings->r_float(ACTOR_ANIM_SECT, "r_strafe_yaw"));

    if (!g_Alive())
        return;
    // visual effect of "fwd+strafe" like motion
    float calc_yaw = 0;
    if (mstate_real & mcClimb)
    {
        if (g_LadderOrient())
            return;
    }
    switch (mstate_rl & mcAnyMove)
    {
    case mcFwd + mcLStrafe:
        calc_yaw = +fwd_l_strafe_yaw; //+PI_DIV_4;
        break;
    case mcBack + mcRStrafe:
        calc_yaw = +back_r_strafe_yaw; //+PI_DIV_4;
        break;
    case mcFwd + mcRStrafe:
        calc_yaw = -fwd_r_strafe_yaw; //-PI_DIV_4;
        break;
    case mcBack + mcLStrafe:
        calc_yaw = -back_l_strafe_yaw; //-PI_DIV_4;
        break;
    case mcLStrafe:
        calc_yaw = +l_strafe_yaw; //+PI_DIV_3-EPS_L;
        break;
    case mcRStrafe:
        calc_yaw = -r_strafe_yaw; //-PI_DIV_4+EPS_L;
        break;
    }

    // lerp angle for "effect" and capture torso data from camera
    angle_lerp(r_model_yaw_delta, calc_yaw, PI_MUL_4, dt);

    // build matrix
    Fmatrix mXFORM;
    mXFORM.rotateY(-(r_model_yaw + r_model_yaw_delta));
    mXFORM.c.set(Position());
    XFORM().set(mXFORM);
    VERIFY(_valid(XFORM()));

    //-------------------------------------------------

    float tgt_roll = 0.f;
    if (mstate_rl & mcLookout)
    {
        tgt_roll = (mstate_rl & mcLLookout) ? -ACTOR_LLOOKOUT_ANGLE : ACTOR_RLOOKOUT_ANGLE;

        if ((mstate_rl & mcLLookout) && (mstate_rl & mcRLookout))
            tgt_roll = 0.0f;
    }
    if (!fsimilar(tgt_roll, r_torso_tgt_roll, EPS))
    {
        angle_lerp(r_torso_tgt_roll, tgt_roll, PI_MUL_2, dt);
        r_torso_tgt_roll = angle_normalize_signed(r_torso_tgt_roll);
    }
}
bool CActor::g_LadderOrient()
{
    Fvector leader_norm;
    character_physics_support()->movement()->GroundNormal(leader_norm);
    if (_abs(leader_norm.y) > M_SQRT1_2)
        return false;
    // leader_norm.y=0.f;
    float mag = leader_norm.magnitude();
    if (mag < EPS_L)
        return false;
    leader_norm.div(mag);
    leader_norm.invert();
    Fmatrix M;
    M.set(Fidentity);
    M.k.set(leader_norm);
    M.j.set(0.f, 1.f, 0.f);
    generate_orthonormal_basis1(M.k, M.j, M.i);
    M.i.invert();
    // M.j.invert();

    // Fquaternion q1,q2,q3;
    // q1.set(XFORM());
    // q2.set(M);
    // q3.slerp(q1,q2,dt);
    // Fvector angles1,angles2,angles3;
    // XFORM().getHPB(angles1.x,angles1.y,angles1.z);
    // M.getHPB(angles2.x,angles2.y,angles2.z);
    ////angle_lerp(angles3.x,angles1.x,angles2.x,dt);
    ////angle_lerp(angles3.y,angles1.y,angles2.y,dt);
    ////angle_lerp(angles3.z,angles1.z,angles2.z,dt);

    // angles3.lerp(angles1,angles2,dt);
    ////angle_lerp(angles3.y,angles1.y,angles2.y,dt);
    ////angle_lerp(angles3.z,angles1.z,angles2.z,dt);
    // angle_lerp(angles3.x,angles1.x,angles2.x,dt);
    // XFORM().setHPB(angles3.x,angles3.y,angles3.z);
    Fvector position;
    position.set(Position());
    // XFORM().rotation(q3);
    VERIFY2(_valid(M), "Invalide matrix in g_LadderOrient");
    XFORM().set(M);
    VERIFY2(_valid(position), "Invalide position in g_LadderOrient");
    Position().set(position);
    VERIFY(_valid(XFORM()));
    return true;
}
// ****************************** Update actor orientation according to camera orientation
void CActor::g_cl_Orientate(u32 mstate_rl, float dt)
{
    // capture camera into torso (only for FirstEye & LookAt cameras)
    if (eacFreeLook != cam_active)
    {
        r_torso.yaw = cam_Active()->GetWorldYaw();
        r_torso.pitch = cam_Active()->GetWorldPitch();
    }
    else
    {
        r_torso.yaw = cam_FirstEye()->GetWorldYaw();
        r_torso.pitch = cam_FirstEye()->GetWorldPitch();
    }

    unaffected_r_torso.yaw = r_torso.yaw;
    unaffected_r_torso.pitch = r_torso.pitch;
    unaffected_r_torso.roll = r_torso.roll;

    CWeaponMagazined* pWM = smart_cast<CWeaponMagazined*>(
        inventory().GetActiveSlot() != NO_ACTIVE_SLOT ? inventory().ItemFromSlot(inventory().GetActiveSlot()) : NULL);
    if (pWM && pWM->GetCurrentFireMode() == 1 && eacFirstEye != cam_active)
    {
        Fvector dangle = weapon_recoil_last_delta();
        r_torso.yaw = unaffected_r_torso.yaw + dangle.y;
        r_torso.pitch = unaffected_r_torso.pitch + dangle.x;
    }

    // если есть движение - выровнять модель по камере
    // net464: тело от первого лица - модель всегда по взгляду (иначе ноги догоняют поворот камеры с задержкой)
    if ((mstate_rl & mcAnyMove) || renderable.first_person_body)
    {
        r_model_yaw = angle_normalize(r_torso.yaw);
        mstate_real &= ~mcTurn;
    }
    else
    {
        // if camera rotated more than 45 degrees - align model with it
        float ty = angle_normalize(r_torso.yaw);
        if (_abs(r_model_yaw - ty) > PI_DIV_4)
        {
            r_model_yaw_dest = ty;
            //
            mstate_real |= mcTurn;
        }
        if (_abs(r_model_yaw - r_model_yaw_dest) < EPS_L)
        {
            mstate_real &= ~mcTurn;
        }
        if (mstate_rl & mcTurn)
        {
            angle_lerp(r_model_yaw, r_model_yaw_dest, PI_MUL_2, dt);
        }
    }
}

void CActor::g_sv_Orientate(u32 /**mstate_rl**/, float /**dt**/)
{
    r_model_yaw = NET_Last.o_model;

    r_torso.yaw = unaffected_r_torso.yaw;
    r_torso.pitch = unaffected_r_torso.pitch;
    r_torso.roll = unaffected_r_torso.roll;

    CWeaponMagazined* pWM = smart_cast<CWeaponMagazined*>(
        inventory().GetActiveSlot() != NO_ACTIVE_SLOT ? inventory().ItemFromSlot(inventory().GetActiveSlot()) : NULL);
    if (pWM && pWM->GetCurrentFireMode() == 1 /* && eacFirstEye != cam_active*/)
    {
        Fvector dangle = weapon_recoil_last_delta();
        r_torso.yaw += dangle.y;
        r_torso.pitch += dangle.x;
        r_torso.roll += dangle.z;
    }
}

namespace
{
// --- автоматическое выглядывание из-за угла ---------------------------------
//
// Q и E освободились под «использовать» и «задания», а выглядывание стало
// само решать, когда оно уместно. Условия ровно те, при которых человек и сам
// бы выглянул, и ни одним больше:
//
//   1. стена прямо по направлению взгляда, ближе SDK_LEAN_REACH;
//   2. она в рост игрока или выше - иначе это парапет, из-за него не выглядывают,
//      через него смотрят;
//   3. она шире игрока вдвое - это и отсекает дверные проёмы и узкие столбы,
//      где «выглядывание» превратилось бы в дёрганье на каждом шагу;
//   4. с одной из сторон край игрока приходится на угол стены. В эту сторону и
//      наклоняемся. Если так вышло с обеих - вправо, как договорились.
//
// Всё это - лучи, а не геометрия уровня: спрашивать у CDB форму стены дороже и
// ненадёжнее, чем пустить полтора десятка лучей, которые всё равно посчитаются
// за доли миллисекунды.
constexpr float SDK_LEAN_REACH = 0.85f;   // насколько близко надо подойти, метры
constexpr float SDK_LEAN_EDGE = 0.25f;    // «край примерно на углу» - допуск, метры
constexpr float SDK_LEAN_STEP = 0.10f;    // шаг вееров вбок при поиске угла
constexpr int SDK_LEAN_STEPS = 20;        // насколько далеко вбок ищем угол, 2 метра

// Полуширина модели. Радиус объекта для этого не годится: Radius() - это радиус
// охватывающей СФЕРЫ, а она накрывает человека целиком, вместе с ростом.
// В логе он выходил 1.24 м, из чего требуемая ширина стены получалась 4.95 м -
// столько не бывает в дверном проёме, но и в коридоре тоже, и наклон не
// срабатывал нигде. Человек в плечах - сорок сантиметров, вот и вся полуширина.
constexpr float SDK_LEAN_HALF = 0.20f;

// Есть ли стена по лучу из точки on со сдвигом вбок на offset.
bool SdkWallAt(const Fvector& at, const Fvector& forward, const Fvector& right, float offset,
    IGameObject* ignore)
{
    Fvector from = at;
    from.mad(right, offset);

    collide::rq_result hit;
    return !!Level().ObjectSpace.RayPick(
        from, forward, SDK_LEAN_REACH, collide::rqtStatic, hit, ignore);
}

// Насколько далеко вбок стена продолжается. Возвращает расстояние до первого
// промаха; SDK_LEAN_STEPS * SDK_LEAN_STEP означает «дальше, чем мы смотрели».
float SdkWallExtent(const Fvector& at, const Fvector& forward, const Fvector& right,
    float sign, IGameObject* ignore)
{
    for (int step = 1; step <= SDK_LEAN_STEPS; ++step)
    {
        const float offset = sign * step * SDK_LEAN_STEP;
        if (!SdkWallAt(at, forward, right, offset, ignore))
            return (step - 1) * SDK_LEAN_STEP;
    }
    return SDK_LEAN_STEPS * SDK_LEAN_STEP;
}
} // namespace

// Разгон в воздухе - тот самый, из-за которого банихоп в Quake и CS является
// техникой, а не кнопкой. Формула классическая и в ней всё дело:
//
//   current = проекция текущей скорости на желаемое направление
//   add     = min(желаемая скорость, потолок) - current
//   если add > 0, добавляем вдоль желаемого направления, но не больше add
//
// Потолок (SDK_AIR_CAP) - ключ ко всему. Пока смотришь прямо вперёд, проекция
// уже больше потолка, и добавить нечего. Но стоит довернуть мышь вбок, держа
// строфы, - желаемое направление уходит в сторону от вектора движения, проекция
// падает ниже потолка, и появляется место для добавки. Она идёт почти
// перпендикулярно движению, поэтому модуль скорости растёт, а направление
// поворачивает следом. Отсюда и «пара юнитов за поворот камеры».
//
// Ограничения по высоте здесь нет и быть не может: вертикальную составляющую
// не трогаем вовсе.
void CActor::SdkAirAccelerate(u32 mstate_wf, float dt)
{
    // Куда игрок хочет. Строфы важнее «вперёд»: именно ими и разгоняются.
    Fvector wish{};
    if (mstate_wf & mcFwd)
        wish.z += 1.f;
    if (mstate_wf & mcBack)
        wish.z -= 1.f;
    if (mstate_wf & mcLStrafe)
        wish.x -= 1.f;
    if (mstate_wf & mcRStrafe)
        wish.x += 1.f;
    if (wish.magnitude() < EPS_S)
        return;

    // Из системы координат ввода в мировую - по текущему взгляду. Именно
    // «текущему»: повернул мышь - повернулось и желаемое направление, и в этом
    // весь смысл.
    Fvector forward = Device.vCameraDirection;
    forward.y = 0.f;
    if (forward.magnitude() < EPS_S)
        return;
    forward.normalize();

    Fvector right;
    right.crossproduct(Fvector().set(0.f, 1.f, 0.f), forward).normalize();

    Fvector direction;
    direction.mul(forward, wish.z);
    direction.mad(right, wish.x);
    if (direction.magnitude() < EPS_S)
        return;
    direction.normalize();

    Fvector velocity = character_physics_support()->movement()->GetVelocity();
    const float current = velocity.x * direction.x + velocity.z * direction.z;

    const float wish_speed = std::max(m_sdk_air_speed, m_fWalkAccel);
    const float add = std::min(wish_speed, SDK_AIR_CAP) - current;
    if (m_sdk_air_speed >= SDK_AIR_MAX)
        return; // потолок набран, дальше только держим
    if (add <= 0.f)
        return;

    const float step = std::min(SDK_AIR_ACCEL * wish_speed * dt, add);
    velocity.x += direction.x * step;
    velocity.z += direction.z * step;
    character_physics_support()->movement()->SetVelocity(velocity);
}

u32 CActor::SdkAutoLookout()
{
    if (!SdkMode || !character_physics_support())
        return 0;

    // Не в прыжке, не на лестнице, не в прицеле: там наклон либо невозможен,
    // либо мешает. Пригнувшись - тоже нет: из-за угла выглядывают стоя.
    if (mstate_real & (mcJump | mcFall | mcLanding | mcLanding2 | mcClimb | mcCrouch))
        return 0;
    if (IsZoomAimingMode())
        return 0;

    const float half_width = SDK_LEAN_HALF;
    const float need_width = half_width * 4.f;  // ширина игрока (2 * половина), удвоенная

    Fvector forward = Device.vCameraDirection;
    forward.y = 0.f;
    if (forward.magnitude() < EPS_S)
        return 0;
    forward.normalize();

    Fvector right;
    right.crossproduct(Fvector().set(0.f, 1.f, 0.f), forward).normalize();

    // Высоты берём от камеры, а не от Position(). Начало координат актёра в
    // разных частях серии стоит по-разному - где-то в ногах, где-то в центре, -
    // и постоянные +1.0 / +1.7 в Зове Припяти уходили выше головы: там оба луча
    // не попадали ни во что, и в лог не писалось вообще ничего. Камера же по
    // определению на уровне глаз, какой бы ни была модель.
    const float eye = cam_Active() ? cam_Active()->vPosition.y : Position().y + 1.6f;

    Fvector head = Position();
    head.y = eye - 0.10f;   // чуть ниже глаз: у самых глаз стена уже за кадром

    Fvector chest = Position();
    chest.y = eye - 0.60f;

    IGameObject* self = this;

    static u32 s_lean_report = 0;
    const bool report = Device.dwTimeGlobal - s_lean_report > 500;

    if (!SdkWallAt(chest, forward, right, 0.f, self))
    {
        if (report)
        {
            s_lean_report = Device.dwTimeGlobal;
            SdkTrace("~ sdk lean: no wall at chest (y=%.2f, eye=%.2f, reach=%.2f)",
                chest.y, eye, SDK_LEAN_REACH);
        }
        return 0;
    }

    // В рост или выше: если у головы пусто, а у груди стена есть, это парапет -
    // через него смотрят, а не выглядывают из-за него.
    if (!SdkWallAt(head, forward, right, 0.f, self))
    {
        if (report)
        {
            s_lean_report = Device.dwTimeGlobal;
            SdkTrace("~ sdk lean: wall is below head (chest y=%.2f, head y=%.2f)", chest.y, head.y);
        }
        return 0;
    }

    const float to_right = SdkWallExtent(chest, forward, right, +1.f, self);
    const float to_left = SdkWallExtent(chest, forward, right, -1.f, self);

    if (report)
    {
        s_lean_report = Device.dwTimeGlobal;
        SdkTrace("~ sdk lean: R=%.2f L=%.2f width=%.2f need=%.2f half=%.2f tol=%.2f",
            to_right, to_left, to_right + to_left, need_width, half_width, SDK_LEAN_EDGE);
    }

    // Условие ширины. Оно же и отсекает проёмы: в дверном проёме стена по обе
    // стороны кончается в нескольких сантиметрах, и сумма до нужной не дотянет.
    if (to_right + to_left < need_width)
        return 0;

    // «Край модели примерно на углу»: угол стены с этой стороны приходится на
    // край игрока, плюс-минус допуск.
    const bool at_right = _abs(to_right - half_width) <= SDK_LEAN_EDGE
        && to_right < SDK_LEAN_STEPS * SDK_LEAN_STEP;
    const bool at_left = _abs(to_left - half_width) <= SDK_LEAN_EDGE
        && to_left < SDK_LEAN_STEPS * SDK_LEAN_STEP;

    // Совпало с обеих - вправо. Такое возможно только у столба шириной ровно в
    // игрока, а условие ширины выше его уже отсеяло; правило нужно лишь затем,
    // чтобы наклон не мигал между сторонами на границе допуска.
    if (at_right)
        return mcRLookout;
    if (at_left)
        return mcLLookout;
    return 0;
}

bool isActorAccelerated(u32 mstate, bool ZoomMode)
{
    bool res = false;
    if (mstate & mcAccel)
        res = false;
    else
        res = true;

    if (mstate & (mcCrouch | mcClimb | mcJump | mcLanding | mcLanding2))
        return res;
    if (mstate & mcLookout || ZoomMode)
        return false;
    return res;
}

bool CActor::CanAccelerate()
{
    bool can_accel = !conditions().IsLimping() && !character_physics_support()->movement()->PHCapture() &&
        (m_time_lock_accel < Device.dwTimeGlobal);

    return can_accel;
}

bool CActor::CanRun()
{
    bool can_run = !IsZoomAimingMode() && !(mstate_real & mcLookout);
    return can_run;
}

bool CActor::CanSprint()
{
    // Fun Mod: бежать можно в любом костюме и с любым оружием. InventoryAllowSprint
    // и IsCantSprint - это балансные запреты экзоскелета и перегруза, для съёмки
    // они означают только «персонаж внезапно перестал слушаться».
    if (xrGameFunMode())
        return CanRun() && !character_physics_support()->movement()->PHCapture();

    bool can_Sprint = CanAccelerate() && !conditions().IsCantSprint() && Game().PlayerCanSprint(this) && CanRun() &&
        !(mstate_real & mcLStrafe || mstate_real & mcRStrafe) && InventoryAllowSprint();

    return can_Sprint && (m_block_sprint_counter <= 0);
}

bool CActor::CanJump()
{
    // Fun Mod: банихоп. Убраны задержка m_fJumpTime и требование отпустить
    // клавишу - именно они и превращают серию прыжков в шаг с остановками.
    // net248: на физике Jolt - банни-хоп во всех режимах (прыжок держится клавишей)
    if (xrGameFunMode() || character_physics_support()->movement()->JoltMove())
        return !character_physics_support()->movement()->PHCapture() && !IsZoomAimingMode();

    bool can_Jump = !character_physics_support()->movement()->PHCapture() && ((mstate_real & mcJump) == 0) &&
        (m_fJumpTime <= 0.f) && !m_bJumpKeyPressed && !IsZoomAimingMode();

    return can_Jump;
}

bool CActor::CanMove()
{
    if (conditions().IsCantWalk())
    {
        if (mstate_wishful & mcAnyMove)
        {
            CurrentGameUI()->AddCustomStatic("cant_walk", true);
        }
        return false;
    }
    else if (conditions().IsCantWalkWeight())
    {
        if (mstate_wishful & mcAnyMove)
        {
            CurrentGameUI()->AddCustomStatic("cant_walk_weight", true);
        }
        return false;
    }

    if (IsTalking())
        return false;
    else
        return true;
}

void CActor::StopAnyMove()
{
    mstate_wishful &= ~mcAnyMove;
    mstate_real &= ~mcAnyMove;

    if (this == Level().CurrentViewEntity())
    {
        g_player_hud->OnMovementChanged((EMoveCommand)0);
    }
}

bool CActor::is_jump() { return ((mstate_real & (mcJump | mcFall | mcLanding | mcLanding2)) != 0); }
//максимальный переносимы вес
#include "items/outfit/CustomOutfit.h"
// Fun Mod: вес не ограничен. Не бесконечность и не ноль: на это число делят
// (доля веса идёт в расход выносливости и в скорость), поэтому оно должно
// остаться конечным и заметно большим любого реального груза.
static constexpr float SDK_FUN_WEIGHT = 100000.f;

float CActor::MaxCarryWeight() const
{
    if (xrGameFunMode())
        return SDK_FUN_WEIGHT;

    float res = inventory().GetMaxWeight();
    res += get_additional_weight();
    return res;
}

float CActor::MaxWalkWeight() const
{
    if (xrGameFunMode())
        return SDK_FUN_WEIGHT;

    float max_w = CActor::conditions().MaxWalkWeight();
    max_w += get_additional_weight();
    return max_w;
}
#include "items/artefacts/Artefact.h"

float CActor::get_additional_weight() const
{
    float res = 0.0f;
    CCustomOutfit* outfit = GetOutfit();
    if (outfit)
    {
        res += outfit->m_additional_weight;
    }

    CBackpack* pBackpack = GetBackpack();
    if (pBackpack)
        res += pBackpack->m_additional_weight;

    for (TIItemContainer::const_iterator it = inventory().m_belt.begin(); inventory().m_belt.end() != it; ++it)
    {
        CArtefact* artefact = smart_cast<CArtefact*>(*it);
        if (artefact)
            res += artefact->AdditionalInventoryWeight() * artefact->GetCondition();
    }

    return res;
}
