#include "StdAfx.h"
#include "PHActorCharacter.h"
#include "ExtendedGeom.h"
#include "PhysicsCommon.h"
#include "console_vars.h" // net247

#include "IPhysicsShellHolder.h"
#include "PHJoltWorld.h" // net248
#include "IPHCapture.h" // net282
#include "PHWorld.h"
#include "xrCDB/xr_area.h" // net664: луч по статике под пандусом
#include "jolt/SourceMove.h"
#include "xrEngine/device.h"
#include "PHContactBodyEffector.h" // net249

#include <chrono>
#include <cmath>
#include <ode/rotation.h>

extern int dTriListClass; // tri-colliderknoopc: геометрия статики уровня у ODE

// net248 (P4.1): состояние движения на Jolt CharacterVirtual
struct SActorJoltMove
{
    std::unique_ptr<ph::ICharacter> cv;
    ph::MoveState st;
    ph::MoveOutcome out;
    ph::CharacterResult r;
    bool active{}; // шаг идёт по Jolt (иначе - персонаж ODE)
    bool failed{}; // капсулу создать не удалось - больше не пытаемся
    bool jump{}; // прыжок просили, ждёт земли
    u32 jump_age{};
    float ground_wish{4.f}; // желаемая скорость с земли - для разгона в воздухе
    u32 object_support{}; // шагов опоры на тело ODE (ящик, машина): его поправка держит снизу
    Fvector body_target{}; // где тело ODE должно оказаться после шага
    bool target_valid{};
    float smooth{}; // сглаживание камеры: ступенька видна плавно (м, гаснет)
    // net273: рост цилиндра как у персонажа ODE (шапка-сфера, на склоне - колесо), под
    // перекрытием убавляется (ph::CharacterHeight); half_now - текущая половина цилиндра
    ph::CharacterHeight height;
    float half_now{};
    float radius_now{}; // net656: радиус капсулы (ph_mv_radius)
    float head_cut{}; // net657: капсула ниже обычной от касания головой, м (для камеры)
    float stuck_t{}; // net659: сколько жмёт вперёд и не идёт, с (замер)
    float coyote{-1.f}; // net673: с какого времени без земли не прыжком, с (-1 - на земле или в прыжке)
    float smooth_box{}; // net674: сдвиг камеры от смены роста в воздухе (присед в прыжке), м - гаснет как высота камеры игры
    float slow_s{}; // net674: замедление в воде/грязи - сглаженное
    u16 slow_mtl{u16(-1)}; // net674: материал последнего замедления (замер)
    float unstick_t{}; // net673: с прошлого выталкивания из «зацепа», с
    float stair_t{10.f}; // net672: с прошлой ступеньки, с - на лестнице камера сглаживается дольше
    float stair_streak{}; // net672: доля «идём по лестнице» 0..1
    // net656: выход с лестницы наверх - подъём, пока вперёд не пускает (кромка люка, поручни), потом вперёд
    bool mantle{};
    bool mantle_blocked{};
    float mantle_y0{}, mantle_t{};
    float air_time{};
    float last_air{}; // net250: сколько был в воздухе до последнего приземления
    // замер
    u64 steps{}, ns{}, max_ns{};
    u32 stepups{}, snaps{}, landings{}, corrections{}, teleports{}, jumps{}, supports{}, enters{};
    float max_speed{}, max_impact{};
    u32 diag_time{};
    u64 diag_steps{}, diag_ns{};
    u32 diag_stepups{}, diag_snaps{}, diag_air{}, diag_corrections{};
    float diag_speed{};
    // net268: с кем был последний контакт ODE (не статика) - кто толкает актёра, когда
    // коррекций ODE много (прогон 27.09: в проёме двери 100 коррекций в секунду, стоит)
    string128 diag_partner{};
    u32 diag_partner_contacts{};
};


// net656: радиус капсулы Jolt актёра - ph_mv_radius (0 - из ph_box*_size, 0,35 м). Капсула Jolt жёсткая, у ODE
// контакт мягкий - проёмы и люки уже 0,74 м актёр ODE проходил, Jolt - нет
static float jolt_radius(float r)
{
    const float c = ph_console::ph_mv_radius;
    return c > 0.f ? std::clamp(c, 0.15f, r) : r;
}

// const float JUMP_HIGHT=0.5;
const float JUMP_UP_VELOCITY = 6.0f; // 5.6f;
const float JUMP_INCREASE_VELOCITY_RATE = 1.2f;
//#ifdef DEBUG
// XRPHYSICS_API BOOL use_controllers_separation = TRUE;
//#endif
CPHActorCharacter::CPHActorCharacter(bool single_game) : b_single_game(single_game)
{
    SetRestrictionType(rtActor);

    // std::fill(m_restrictors_index,m_restrictors_index+CPHCharacter::rtNone,end(m_restrictors));
    // m_restrictors_index[CPHCharacter::rtStalker]		=begin(m_restrictors)+0;
    // m_restrictors_index[CPHCharacter::rtMonsterMedium]	=begin(m_restrictors)+1;

    {
        m_restrictors.resize(3);
        m_restrictors[0] = (xr_new<stalker_restrictor>());
        m_restrictors[1] = xr_new<stalker_small_restrictor>();
        m_restrictors[2] = (xr_new<medium_monster_restrictor>());
    }
}

CPHActorCharacter::~CPHActorCharacter(void)
{
    ClearRestrictors();
    if (m_jolt && m_jolt->steps)
        Msg("* [ph] actor jolt move: %llu steps, %.1f us per step (max %.0f), enters %u, step-ups %u, snaps down %u, "
            "jumps %u, landings %u (max impact %.1f m/s), ODE corrections %u (supports %u), teleports %u, max speed %.1f m/s",
            (unsigned long long)m_jolt->steps, double(m_jolt->ns) / double(m_jolt->steps) / 1000.0,
            double(m_jolt->max_ns) / 1000.0, m_jolt->enters, m_jolt->stepups, m_jolt->snaps, m_jolt->jumps,
            m_jolt->landings, m_jolt->max_impact, m_jolt->corrections, m_jolt->supports, m_jolt->teleports,
            m_jolt->max_speed);
}
static u16 slide_material_index = GAMEMTL_NONE_IDX;
void CPHActorCharacter::Create(dVector3 sizes)
{
    if (b_exist)
        return;
    inherited::Create(sizes);
    if (!b_single_game)
    {
        ClearRestrictors();
    }
    RESTRICTOR_I i = begin(m_restrictors), e = end(m_restrictors);
    for (; e != i && !m_no_ode; ++i) // net324: рестрикторы - геометрии ODE; без тела ODE их нет
    {
        (*i)->Create(this, sizes);
    }

    if (m_phys_ref_object)
    {
        SetPhysicsRefObject(m_phys_ref_object);
    }
    if (slide_material_index == GAMEMTL_NONE_IDX)
    {
        const auto mi = GMLib.GetMaterialIt("materials" DELIMITER "earth_slide");
        if (mi != GMLib.LastMaterial())
            slide_material_index = u16(mi - GMLib.FirstMaterial());
        // slide_material_index = GMLib.GetMaterialIdx("earth_slide");
    }
}
void CPHActorCharacter::ValidateWalkOn()
{
    if (LastMaterialIDX() == slide_material_index)
        b_clamb_jump = false;
    else
        inherited::ValidateWalkOn();
}
void SPHCharacterRestrictor::Create(CPHCharacter* ch, dVector3 sizes)
{
    VERIFY(ch);
    if (m_character)
        return;
    m_character = ch;
    m_restrictor = dCreateCylinder(0, m_restrictor_radius, sizes[1]);
    dGeomSetPosition(m_restrictor, 0.f, sizes[1] / 2.f, 0.f);
    m_restrictor_transform = dCreateGeomTransform(0);
    dGeomTransformSetCleanup(m_restrictor_transform, 0);
    dGeomTransformSetInfo(m_restrictor_transform, 1);
    dGeomTransformSetGeom(m_restrictor_transform, m_restrictor);
    dGeomCreateUserData(m_restrictor);
    dGeomGetUserData(m_restrictor)->b_static_colide = false;

    dGeomSetBody(m_restrictor_transform, m_character->get_body());
    dSpaceAdd(m_character->dSpace(), m_restrictor_transform);
    dGeomUserDataSetPhObject(m_restrictor, (CPHObject*)m_character);
    switch (m_type)
    {
    case rtStalker: static_cast<CPHActorCharacter::stalker_restrictor*>(this)->Create(ch, sizes); break;
    case rtStalkerSmall: static_cast<CPHActorCharacter::stalker_small_restrictor*>(this)->Create(ch, sizes); break;
    case rtMonsterMedium: static_cast<CPHActorCharacter::medium_monster_restrictor*>(this)->Create(ch, sizes); break;
    default: NODEFAULT;
    }
}

RESTRICTOR_I CPHActorCharacter::Restrictor(ERestrictionType rtype)
{
    R_ASSERT2(rtype < rtActor, "not valide restrictor");
    return begin(m_restrictors) + rtype;
}
void CPHActorCharacter::SetRestrictorRadius(ERestrictionType rtype, float r)
{
    if (m_restrictors.size() > 0)
        (*Restrictor(rtype))->SetRadius(r);
}

void SPHCharacterRestrictor::SetRadius(float r)
{
    m_restrictor_radius = r;
    if (m_character)
    {
        float h;
        dGeomCylinderGetParams(m_restrictor, &r, &h);
        dGeomCylinderSetParams(m_restrictor, m_restrictor_radius, h);
    }
}
void CPHActorCharacter::Destroy()
{
    if (!b_exist)
        return;
    if (m_jolt) // net248
    {
        m_jolt->cv.reset();
        m_jolt->active = false;
        m_jolt->target_valid = false;
    }
    RESTRICTOR_I i = begin(m_restrictors), e = end(m_restrictors);
    for (; e != i; ++i)
    {
        (*i)->Destroy();
    }
    inherited::Destroy();
}
void CPHActorCharacter::ClearRestrictors()
{
    RESTRICTOR_I i = begin(m_restrictors), e = end(m_restrictors);
    for (; e != i; ++i)
    {
        (*i)->Destroy();
        xr_delete(*i);
    }
    m_restrictors.clear();
}
void SPHCharacterRestrictor::Destroy()
{
    if (m_restrictor)
    {
        dGeomDestroyUserData(m_restrictor);
        dGeomDestroy(m_restrictor);
        m_restrictor = NULL;
    }

    if (m_restrictor_transform)
    {
        dGeomDestroyUserData(m_restrictor_transform);
        m_restrictor_transform = NULL;
    }
    m_character = NULL;
}
void CPHActorCharacter::SetPhysicsRefObject(IPhysicsShellHolder* ref_object)
{
    inherited::SetPhysicsRefObject(ref_object);
    RESTRICTOR_I i = begin(m_restrictors), e = end(m_restrictors);
    for (; e != i; ++i)
    {
        (*i)->SetPhysicsRefObject(ref_object);
    }
}
void SPHCharacterRestrictor::SetPhysicsRefObject(IPhysicsShellHolder* ref_object)
{
    if (m_character)
        dGeomUserDataSetPhysicsRefObject(m_restrictor, ref_object);
}
void CPHActorCharacter::SetMaterial(u16 material)
{
    inherited::SetMaterial(material);
    if (!b_exist)
        return;
    RESTRICTOR_I i = begin(m_restrictors), e = end(m_restrictors);
    for (; e != i; ++i)
    {
        (*i)->SetMaterial(material);
    }
}
void SPHCharacterRestrictor::SetMaterial(u16 material)
{
    if (m_restrictor) // net324: у персонажа без ODE рестрикторов нет
        dGeomGetUserData(m_restrictor)->material = material;
}
void CPHActorCharacter::SetAcceleration(Fvector accel)
{
    Fvector cur_a, input_a;
    float cur_mug, input_mug;
    cur_a.set(m_acceleration);
    cur_mug = m_acceleration.magnitude();
    if (!fis_zero(cur_mug))
        cur_a.mul(1.f / cur_mug);
    input_a.set(accel);
    input_mug = accel.magnitude();
    if (!fis_zero(input_mug))
        input_a.mul(1.f / input_mug);
    if (!cur_a.similar(input_a, 0.05f) || !fis_zero(input_mug - cur_mug, 0.5f))
        inherited::SetAcceleration(accel);
}
bool CPHActorCharacter::CanJump()
{
    return !b_lose_control && LastMaterialIDX() != slide_material_index &&
        (m_ground_contact_normal[1] > 0.5f || m_elevator_state.ClimbingState());
}
void CPHActorCharacter::Jump(const Fvector& accel)
{
    if (!b_exist)
        return;
    if (m_jolt && m_jolt->active) // net248: прыжок - в шаг, когда капсула на земле
    {
        if (m_elevator_state.ClimbingState()) // net249: с лестницы - толчок от неё, как у ODE
        {
            Fvector dir;
            m_elevator_state.GetJumpDir(m_acceleration, dir);
            m_jolt->st.velocity.mul(dir, JUMP_UP_VELOCITY / 2.f);
            m_jolt->st.on_ground = false;
            m_jolt->object_support = 0;
            m_elevator_state.Depart();
            b_jumping = true;
            ++m_jolt->jumps;
            Enable();
            return;
        }
        if (LastMaterialIDX() == slide_material_index)
            return;
        m_jolt->jump = true;
        m_jolt->jump_age = 0;
        b_jump = true;
        Enable();
        return;
    }
    if (CanJump())
    {
        b_jump = true;
        const Fvector& body_vel = BodyVel(); // net324
        const float vel[3] = {body_vel.x, body_vel.y, body_vel.z};
        dReal amag = m_acceleration.magnitude();
        if (amag < 1.f)
            amag = 1.f;
        if (m_elevator_state.ClimbingState())
        {
            m_elevator_state.GetJumpDir(m_acceleration, m_jump_accel);
            m_jump_accel.mul(JUMP_UP_VELOCITY / 2.f);
            // if(accel.square_magnitude()>EPS_L)m_jump_accel.mul(4.f);
        }
        else
        {
            // net284: net247 (ph_actor_smooth) убран - прыжок ODE как в оригинале
            const float rate = JUMP_INCREASE_VELOCITY_RATE;
            m_jump_accel.set(vel[0] * rate + m_acceleration.x / amag * 0.2f, jump_up_velocity,
                vel[2] * rate + m_acceleration.z / amag * 0.2f);
        }
        Enable();
    }
}
void CPHActorCharacter::SetObjectContactCallback(ObjectContactCallbackFun* callback)
{
    inherited::SetObjectContactCallback(callback);
}

void CPHActorCharacter::Disable() { inherited::Disable(); }
struct SFindPredicate
{
    SFindPredicate(const dContact* ac, bool* b)
    {
        c = ac;
        b1 = b;
    }
    bool* b1;
    const dContact* c;
    bool operator()(SPHCharacterRestrictor* o)
    {
        *b1 = c->geom.g1 == o->m_restrictor_transform;
        return *b1 || c->geom.g2 == o->m_restrictor_transform;
    }
};

static void BigVelSeparate(dContact* c, bool& do_collide)
{
    VERIFY(c);
#ifdef DEBUG
// if( !use_controllers_separation )
// return;
#endif
    if (!do_collide)
        return;
    dxGeomUserData* dat1 = retrieveGeomUserData(c->geom.g1);
    dxGeomUserData* dat2 = retrieveGeomUserData(c->geom.g2);

    if (!dat1 || !dat2 || !dat1->ph_object || !dat2->ph_object ||
        dat1->ph_object->CastType() != CPHObject::tpCharacter || dat2->ph_object->CastType() != CPHObject::tpCharacter)
        return;

    // float spr	= Spring( c->surface.soft_cfm,c->surface.soft_erp);
    // float dmp	= Damping( c->surface.soft_cfm,c->surface.soft_erp);
    // spr *=0.001f;
    // dmp *=10.f;
    // float cfm	= Cfm( spr, dmp );
    // float e		= Erp( spr, dmp );
    c->surface.soft_cfm *= 100.f;
    c->surface.soft_erp *= 0.1f;
    // MulSprDmp(c->surface.soft_cfm,c->surface.soft_erp ,0.1f,10);

    CPHCharacter* ch1 = static_cast<CPHCharacter*>(dat1->ph_object);
    CPHCharacter* ch2 = static_cast<CPHCharacter*>(dat2->ph_object);
    Fvector v1, v2;
    ch1->GetVelocity(v1);
    ch2->GetVelocity(v2);
    if (v1.square_magnitude() < 4.f && v2.square_magnitude() < 4.f)
        return;
    c->surface.mu = 1.00f;

    dJointID contact_joint1 = dJointCreateContactSpecial(0, ContactGroup, c);
    dJointID contact_joint2 = dJointCreateContactSpecial(0, ContactGroup, c);

    ch1->Enable();
    ch2->Enable();

    dat1->ph_object->Island().DActiveIsland()->ConnectJoint(contact_joint1);
    dat2->ph_object->Island().DActiveIsland()->ConnectJoint(contact_joint2);

    dJointAttach(contact_joint1, dGeomGetBody(c->geom.g1), 0);

    dJointAttach(contact_joint2, 0, dGeomGetBody(c->geom.g2));

    do_collide = false;
}

void CPHActorCharacter::InitContact(dContact* c, bool& do_collide, u16 material_idx_1, u16 material_idx_2)
{
    // net248: актёра на Jolt держит капсула Jolt - контакт ODE со статикой уровня без отклика.
    // Вода и прочее проходимое - только материал под ногами (звук шагов по луже); брызги
    // и звук идут колбэком треугольника у коллайдера ODE, он от отклика не зависит.
    if (m_jolt && m_jolt->active)
    {
        const bool tri1 = dGeomGetClass(c->geom.g1) == dTriListClass;
        const bool tri2 = dGeomGetClass(c->geom.g2) == dTriListClass;
        if (tri1 || tri2)
        {
            const u16 idx = tri1 ? material_idx_1 : material_idx_2;
            const SGameMtl* m = GMLib.GetMaterialByIdx(idx);
            if (m && m->Flags.test(SGameMtl::flPassable))
            {
                if (m->Flags.test(SGameMtl::flInjurious))
                    injuriousMaterialIDX = idx;
                else if (p_lastMaterialIDX)
                    *p_lastMaterialIDX = idx;
            }
            do_collide = false;
            return;
        }
    }
    if (m_jolt)
    {
        // замер net268: второе тело контакта - объект, его класс и материал
        dxGeomUserData* d1 = retrieveGeomUserData(c->geom.g1);
        dxGeomUserData* d2 = retrieveGeomUserData(c->geom.g2);
        dxGeomUserData* other = d1 && d1->ph_ref_object == PhysicsRefObject() ? d2 : d1;
        if (other == d1 && d2 && d2->ph_ref_object != PhysicsRefObject() && (!d1 || !d1->ph_ref_object))
            other = d2;
        const u16 mtl = other == d1 ? material_idx_1 : material_idx_2;
        const SGameMtl* m = GMLib.GetMaterialByIdx(mtl);
        xr_sprintf(m_jolt->diag_partner, "%s, ph %d, mtl %s",
            other && other->ph_ref_object ? other->ph_ref_object->ObjectName() : "no object",
            other && other->ph_object ? int(other->ph_object->CastType()) : -1, m ? m->m_Name.c_str() : "?");
        ++m_jolt->diag_partner_contacts;
    }
    bool b1 = false;
    SFindPredicate fp(c, &b1);
    RESTRICTOR_I r = std::find_if(begin(m_restrictors), end(m_restrictors), fp);
    bool b_restrictor = (r != end(m_restrictors));
    SGameMtl* material_1 = GMLib.GetMaterialByIdx(material_idx_1);
    SGameMtl* material_2 = GMLib.GetMaterialByIdx(material_idx_2);
    if ((material_1 && material_1->Flags.test(SGameMtl::flActorObstacle)) ||
        (material_2 && material_2->Flags.test(SGameMtl::flActorObstacle)))
        do_collide = true;
    if (b_single_game)
    {
        if (b_restrictor)
        {
            b_side_contact = true;
            // MulSprDmp(c->surface.soft_cfm,c->surface.soft_erp,def_spring_rate,def_dumping_rate);
            c->surface.mu = 0.00f;
        }
        else
            inherited::InitContact(c, do_collide, material_idx_1, material_idx_2);
        if (b_restrictor && do_collide &&
            !(b1 ? static_cast<CPHCharacter*>(retrieveGeomUserData(c->geom.g2)->ph_object)->ActorMovable() :
                   static_cast<CPHCharacter*>(retrieveGeomUserData(c->geom.g1)->ph_object)->ActorMovable()))
        {
            dJointID contact_joint = dJointCreateContactSpecial(0, ContactGroup, c);
            Enable();
            CPHObject::Island().DActiveIsland()->ConnectJoint(contact_joint);
            if (b1)
                dJointAttach(contact_joint, dGeomGetBody(c->geom.g1), 0);
            else
                dJointAttach(contact_joint, 0, dGeomGetBody(c->geom.g2));
            do_collide = false;
            m_friction_factor *= 0.1f;
        }
        // BigVelSeparate( c, do_collide );
    }
    else
    {
        dxGeomUserData* D1 = retrieveGeomUserData(c->geom.g1);
        dxGeomUserData* D2 = retrieveGeomUserData(c->geom.g2);
        if (D1 && D2)
        {
            IPhysicsShellHolder* A1 = (D1->ph_ref_object);
            IPhysicsShellHolder* A2 = (D2->ph_ref_object);
            if (A1 && A2 && A1->IsActor() && A2->IsActor())
            {
                do_collide =
                    do_collide && !b_restrictor && (A1->ObjectPPhysicsShell() == 0) == (A2->ObjectPPhysicsShell() == 0);
                c->surface.mu = 1.f;
            }
        }

        if (do_collide)
            inherited::InitContact(c, do_collide, material_idx_1, material_idx_2);
        BigVelSeparate(c, do_collide);
    }
}

void CPHActorCharacter::ChooseRestrictionType(ERestrictionType my_type, float my_depth, CPHCharacter* ch)
{
    if (my_type != rtStalker || (ch->RestrictionType() != rtStalker && ch->RestrictionType() != rtStalkerSmall))
        return;
    float checkR = m_restrictors[rtStalkerSmall]
                       ->m_restrictor_radius; // 1.5f;//+m_restrictors[rtStalker]->m_restrictor_radius)/2.f;

    switch (ch->RestrictionType())
    {
    case rtStalkerSmall:
        if (ch->ObjectRadius() > checkR)
        {
            // if(my_depth>0.05f)
            ch->SetNewRestrictionType(rtStalker);
            Enable();
// else ch->SetRestrictionType(rtStalker);
#ifdef DEBUG
            if (debug_output().ph_dbg_draw_mask1().test(ph_m1_DbgActorRestriction))
                Msg("restriction ready to change small -> large");
#endif
        }
        break;
    case rtStalker:
        if (ch->ObjectRadius() < checkR)
        {
#ifdef DEBUG
            if (debug_output().ph_dbg_draw_mask1().test(ph_m1_DbgActorRestriction))
                Msg("restriction  change large ->  small");
#endif
            ch->SetRestrictionType(rtStalkerSmall);
            Enable();
        }
        break;
    default: NODEFAULT;
    }
}

void CPHActorCharacter::update_last_material()
{
    if (ignore_material(*p_lastMaterialIDX))
        inherited::update_last_material();
}

float free_fly_up_force_limit = 4000.f;
void CPHActorCharacter::PhTune(dReal step)
{
    // net248: шаг на Jolt, если можно (иначе - прежний персонаж ODE)
    if (JoltWanted() && JoltEnsure())
    {
        if (!m_jolt->active)
            JoltEnter();
        JoltTune(step);
        return;
    }
    if (m_jolt && m_jolt->active)
        JoltLeave();
    if (m_no_ode) // net324: без тела ODE шага ODE нет (капсула Jolt не создалась - стоит)
        return;
    inherited::PhTune(step);
    if (b_lose_control && !b_external_impulse) //
    {
        const float* force = dBodyGetForce(m_body);
        float fy = force[1];
        if (fy > free_fly_up_force_limit)
            fy = free_fly_up_force_limit;
        dBodySetForce(m_body, force[0], fy, force[2]);
    }
}

// ============================================================================
// net248 (P4.1, doc/physics_plan.md §2.7): актёр на Jolt CharacterVirtual.
//
// Шаг физики (0.01 с): PhTune - правила Source (ph::move_begin), капсула Jolt двигается
// (скольжение, ступенька, прижатие), ph::move_end срезает скорость упорами; телу ODE
// задаётся скорость, которая за шаг приводит его туда же. Шаг ODE: статика уровня его
// не толкает (InitContact), тела ODE (ящик, машина, НПС) - толкают. PhDataUpdate: если
// тело ODE оказалось не там, где капсула, - это толчок ODE: на следующем шаге капсула
// переносится туда, скорость навстречу толчку гасится, толчок снизу - опора.
// ============================================================================

namespace
{
// net274: невидимый пандус актёра над крутой лестницей - материал «fake» (Passable + ActorObstacle)
float g_jolt_fake_face = 0.f; // net662: сторона последнего касания пандуса (замер)
u32 g_jolt_fake_contacts = 0;
u32 g_jolt_fake_void = 0; // net664: касаний пандуса без пола под ним (отброшено)

// net664: под точкой пандуса в 0,7 м - настоящая геометрия (не Passable): пандус лежит на ступенях лестницы (кран
// Затона, трапы баржи) - упор; под ним пусто (баржа: плоскость над дырой в полу коридора рубки) - сквозь, как у ODE
static bool fake_over_floor_ray(const Fvector& p)
{
    Fvector pos{p.x, p.y - 0.02f, p.z};
    const Fvector dir{0.f, -1.f, 0.f};
    float range = 1.2f; // net674: было 0,7 - у решётчатых лестниц под пандусом пусто между ступенями
    collide::rq_result R;
    for (int i = 0; i < 4 && range > EPS_L; ++i)
    {
        if (!inl_ph_world().ObjectSpace().RayPick(pos, dir, range, collide::rqtStatic, R, nullptr))
            return false;
        const CDB::TRI* tri = inl_ph_world().ObjectSpace().GetStaticTris() + R.element;
        const SGameMtl* m = tri->material < GMLib.CountMaterial() ? GMLib.GetMaterialByIdx(tri->material) : nullptr;
        if (m && !m->Flags.test(SGameMtl::flPassable))
            return true;
        const float d = R.range + EPS_L;
        pos.y -= d;
        range -= d;
    }
    return false;
}

// net674: пять лучей (точка и вокруг на 0,2 м): решётчатые ступени (открытые подступёнки) - один луч проходил между
// ступенями, пандус над лестницей считался «над пустотой» и сходил - спуск ступеньками, вылет вперёд
static bool fake_over_floor(const Fvector& p)
{
    static const float o[5][2] = {{0.f, 0.f}, {0.2f, 0.f}, {-0.2f, 0.f}, {0.f, 0.2f}, {0.f, -0.2f}};
    for (const auto& d : o)
        if (fake_over_floor_ray(Fvector().set(p.x + d[0], p.y, p.z + d[1])))
            return true;
    return false;
}

bool jolt_actor_ramp(u16 material, void*)
{
    const SGameMtl* m = GMLib.GetMaterialByIdx(material);
    return m && m->Flags.test(SGameMtl::flPassable) && m->Flags.test(SGameMtl::flActorObstacle);
}

bool jolt_actor_filter(ph::CharacterContactInfo& contact, void* ctx)
{
    const u16 material = contact.material;
    const u64 user = contact.user;
    if (user) // тело (предмет Jolt, капсула НПС) - упор
    {
        // net282: то, что актёр держит захватом, - не упор (у ODE - колбэк контакта захвата)
        if (ph_captured_by(static_cast<CPHActorCharacter*>(ctx)->PhysicsRefObject(),
                reinterpret_cast<ph::GeomData*>(uintptr_t(user))->ph_ref_object))
            return false;
        // net397: труп и сбитый с ног (рэгдолл) низко - не упор: проходим насквозь, пиная руки-ноги.
        // Было: упор, ступенька ставила на голову или руку, а на круглой кости опора Jolt
        // мигает - актёр стоял у трупа (замер xrTests: 1.8-2.4 с из 3).
        if (reinterpret_cast<ph::GeomData*>(uintptr_t(user))->ragdoll && contact.height < ph::walk_through_height)
        {
            contact.walk_through = true;
            return false;
        }
        // net251: брошенное (граната, болт) до вылета из рук держит колбэк «не сталкиваться с
        // бросившим» (CMissile::ExitContactCallback, данные колбэка - бросивший). У ODE его
        // звал контакт с телом актёра, у капсулы Jolt - здесь: иначе своя граната у лица
        // упирается в капсулу и толкает актёра. Колбэки зовём только у таких предметов
        // (данные колбэка есть только у брошенного) - у них нет других последствий.
        auto* data = reinterpret_cast<ph::GeomData*>(uintptr_t(user));
        if (data->object_callbacks && data->callback_data && !data->ph_object)
        {
            auto* self = static_cast<CPHActorCharacter*>(ctx);
            dxGeomUserData* me = self->jolt_geom_data();
            if (!me)
                return true;
            ph::JoltContact jc;
            jc.data1 = data;
            jc.data2 = me;
            jc.normal.set(0.f, 1.f, 0.f);
            jc.friction = 1.f;
            ph::Contact contact(&jc);
            bool do_collide = true;
            SGameMtl* m1 = GMLib.GetMaterialByIdx(data->material < GMLib.CountMaterial() ? data->material : 0);
            SGameMtl* m2 = GMLib.GetMaterialByIdx(me->material < GMLib.CountMaterial() ? me->material : 0);
            data->object_callbacks->Call(do_collide, true, contact, m1, m2);
            return do_collide;
        }
        return true;
    }
    if (material >= GMLib.CountMaterial())
        return true;
    const SGameMtl* m = GMLib.GetMaterialByIdx(material);
    // net662: невидимый пандус (Passable + ActorObstacle, materials\fake) - ph_mv_fake: 0 - сквозь, 1 - упор с обеих
    // сторон, 2 - только лицевая сторона треугольника, 3 - только изнанка, 4 - упор, только если под ним пол (net664,
    // по умолчанию). Баржа (07.10 07:43): над дырой в полу коридора рубки пандус - вниз не пускал, ставил «в воздух»;
    // прогон 08:03: прошёл только с 0, лицевая сторона (face +1) - не причина
    if (m->Flags.test(SGameMtl::flPassable) && m->Flags.test(SGameMtl::flActorObstacle))
    {
        g_jolt_fake_face = contact.face;
        ++g_jolt_fake_contacts;
        switch (ph_console::ph_mv_fake)
        {
        case 0: return false;
        case 2: return contact.face >= 0.f;
        case 3: return contact.face <= 0.f;
        case 4: // net664
            if (fake_over_floor(contact.position))
                return true;
            ++g_jolt_fake_void;
            return false;
        default: return true;
        }
    }
    // кусты, вода, fake - сквозь; препятствие только для актёра - упор
    return !m->Flags.test(SGameMtl::flPassable) || m->Flags.test(SGameMtl::flActorObstacle);
}

ph::MoveParams jolt_move_params()
{
    ph::MoveParams p;
    p.accelerate = ph_console::ph_mv_accel;
    p.friction = ph_console::ph_mv_friction;
    p.stop_speed = ph_console::ph_mv_stopspeed;
    p.air_accelerate = ph_console::ph_mv_airaccel;
    p.air_cap = ph_console::ph_mv_aircap;
    p.step_up = ph_console::ph_mv_step;
    p.stick_down = ph_console::ph_mv_stick;
    p.max_speed = ph_console::ph_mv_maxspeed;
    // net283: предел наклона земли. 45° (как в Source) не пускал в подъём катакомб Затона
    // (бугристый пол 42-55°, замер xrTests); у ODE актёр такое брал (шар колеса и «залезание»
    // ValidateWalkOnMesh - почти любой наклон, если над ним есть место)
    p.max_slope_cos = std::cos(std::clamp(ph_console::ph_mv_slope, 30.f, 75.f) * PI / 180.f);
    p.landing_grace = unsigned(std::max(ph_console::ph_mv_grace, 0));
    p.gravity = ph_world ? ph_world->Gravity() : 19.62f;
    return p;
}

bool actor_diag_enabled()
{
    static const bool enabled = !!strstr(Core.Params, "-ph_actor_diag");
    return enabled;
}
} // namespace

bool CPHActorCharacter::JoltMove() { return m_jolt && m_jolt->active; }

bool CPHActorCharacter::JoltWanted()
{
    // net249: лестница, зона без гравитации, «не двигаться» - тоже на Jolt
    // net324: без тела ODE - только Jolt (ph_actor_move 0 некуда переключать)
    if (!b_exist || (!ph_console::ph_actor_move && !m_no_ode))
        return false;
    if (m_jolt && m_jolt->failed)
        return false;
    return ph_jolt_world() != nullptr;
}

bool CPHActorCharacter::JoltEnsure()
{
    if (!m_jolt)
        m_jolt = std::make_unique<SActorJoltMove>();
    if (m_jolt->cv)
        return true;
    CPHJoltWorld* world = ph_jolt_world();
    ph::CharacterDesc d;
    d.radius = jolt_radius(m_radius);
    d.half_height = std::max((m_cyl_hight - ph::character_top_cut(m_radius)) * 0.5f, 0.01f) + (m_radius - d.radius); // net273, net656
    d.recovery = 0.35f; // net656: выталкивание из проникновения - за несколько шагов, не рывком в 0,2-0,6 м
    m_jolt->half_now = d.half_height;
    m_jolt->radius_now = d.radius;
    const Fvector body = BodyPosition();
    d.position.set(body.x, body.y - m_radius, body.z);
    d.mass = m_mass;
    d.ignore = world->ProxyBody(this);
    d.max_slope_cos = jolt_move_params().max_slope_cos; // net283
    m_jolt->cv = world->World().create_character(d);
    if (!m_jolt->cv)
    {
        m_jolt->failed = true;
        Msg("! [ph] actor jolt move: CharacterVirtual not created - actor stays on ODE");
        return false;
    }
    m_jolt->cv->set_filter(&jolt_actor_filter, this);
    m_jolt->cv->set_ramp_filter(&jolt_actor_ramp, this, ph::MoveParams{}.ramp_slope_cos); // net274
    Msg("* [ph] actor jolt move: CharacterVirtual %.2f x %.2f m (cylinder), step %.2f m, stick %.2f m", m_radius,
        2.f * (m_radius + d.half_height), ph_console::ph_mv_step, ph_console::ph_mv_stick);
    return true;
}

void CPHActorCharacter::JoltEnter()
{
    SActorJoltMove& j = *m_jolt;
    const Fvector body = BodyPosition();
    j.cv->set_position(Fvector().set(body.x, body.y - m_radius, body.z));
    j.st = ph::MoveState{};
    j.st.velocity.set(BodyVel()); // net324
    j.st.on_ground = !b_lose_control && b_valide_ground_contact;
    if (j.st.on_ground)
    {
        j.st.velocity.y = 0.f;
        j.st.ground_normal.set(cast_fv(m_ground_contact_normal));
    }
    j.target_valid = false;
    j.object_support = 0;
    j.jump = false;
    j.smooth = 0.f;
    j.smooth_box = 0.f; // net674
    j.active = true;
    ++j.enters;
    b_jump = false;
    b_external_impulse = false;
    m_ext_impuls_stop_step = u64(-1);
    SetBodyGravity(false); // net324
    // net306: статика уровня в ODE для персонажа на Jolt - не нужна (вода, материалы, брызги - Sense);
    // net308: и всё остальное в ODE - тела, персонажи, рестрикторы (толкают друг друга прокси Jolt)
    OdeCollisionOff();
}

void CPHActorCharacter::JoltLeave()
{
    SActorJoltMove& j = *m_jolt;
    j.active = false;
    j.target_valid = false;
    j.smooth = 0.f;
    SetBodyGravity(m_apply_gravity); // net324
    SetBodyVel(j.st.velocity);
    b_lose_control = !j.st.on_ground;
    b_jump = false;
    OdeCollisionOn(); // net306, net308
}

void CPHActorCharacter::JoltTune(float step)
{
    SActorJoltMove& j = *m_jolt;
    CPHJoltWorld* world = ph_jolt_world();
    m_last_move.set(BodyPos()); // net324
    // net306: лестница - из списка лестниц Jolt (у ODE - near_callback её оболочки)
    {
        const Fvector b = BodyPosition();
        Fbox aabb;
        aabb.set(b.x - m_radius, b.y - m_radius, b.z - m_radius, b.x + m_radius, b.y + m_cyl_hight + m_radius,
            b.z + m_radius);
        world->LadderTouch(this, aabb);
    }
    m_elevator_state.PhTune(step);
    b_air_contact_state = !is_contact;
    dVectorSetZero(m_control_force);

    // net249: вода, болото - замедление. net306: не из эффектора контакта ODE (статику ODE персонаж на
    // Jolt больше не касается), а из чувств Jolt: капсула на 5 см ниже, обе стороны треугольников
    float water_slow = 0.f;
    if (!m_no_ode && dBodyGetData(m_body)) // эффектор ODE (не должен появиться) - отцепить: пул чистится после шага
        dBodySetData(m_body, nullptr);
    {
        const Fvector b = BodyPosition();
        CPHJoltWorld::CharacterSense s;
        world->Sense(Fvector().set(b.x, b.y + 0.5f * m_cyl_hight - 0.05f, b.z), m_radius, 0.5f * m_cyl_hight + 0.05f,
            j.st.velocity, m_mass, WheelData(), s); // net324
        if (s.passable != GAMEMTL_NONE_IDX)
        {
            // как InitContact (net248): вредное - в injurious, остальное - материал под ногами (звук шагов)
            if (s.injurious != GAMEMTL_NONE_IDX)
                injuriousMaterialIDX = s.injurious;
            else if (p_lastMaterialIDX)
                *p_lastMaterialIDX = s.passable;
        }
        if (s.slow)
        {
            float depth = 1.f; // твёрдое замедляющее (грязь) - целиком
            if (s.slow_passable) // вода: по глубине над ступнями
                depth = std::clamp((s.level - (b.y - m_radius) - 0.15f) / 0.45f, 0.f, 1.f);
            water_slow = std::clamp(s.recip_flotation, 0.f, 1.f) * depth;
        }
    }

    if (b_non_interactive) // net249: «не двигаться» (как PhDataUpdate ODE: стоит, где стоял)
    {
        j.st.velocity.set(0.f, 0.f, 0.f);
        j.target_valid = false;
        SetBodyVel(Fvector().set(0.f, 0.f, 0.f)); // net324
        SetBodyForce(Fvector().set(0.f, 0.f, 0.f));
        return;
    }

    if (!BodyEnabled())
    {
        if (m_acceleration.magnitude() > 0.1f || j.jump)
            Enable();
        else
        {
            j.target_valid = false;
            return;
        }
    }
    const auto t0 = std::chrono::steady_clock::now();
    j.cv->set_ignore(world->ProxyBody(this));

    // 1. тело ODE там, где его оставил прошлый шаг? Нет - толчок ODE или телепорт.
    // net250: итог прошлого шага сбросить здесь - иначе его «приземление» переходило в
    // следующий шаг как приземление на тело ODE, и так каждый шаг (прогон 26.09: 34 тыс.
    // строк landing подряд, ContactWas и тряска камеры каждый кадр)
    j.out = ph::MoveOutcome{};
    const Fvector body = BodyPosition();
    const Fvector feet{body.x, body.y - m_radius, body.z};
    ph::MoveParams p = jolt_move_params();
    if (!m_apply_gravity) // net249: зона без гравитации
        p.gravity = 0.f;
    j.cv->set_max_slope(p.max_slope_cos); // net283: ph_mv_slope на ходу
    if (!j.target_valid)
        j.cv->set_position(feet);
    else
    {
        Fvector delta;
        delta.sub(body, j.body_target);
        const float d = delta.magnitude();
        if (d > 1.f)
        {
            j.cv->set_position(feet);
            ++j.teleports;
        }
        else if (d > 1.0e-4f)
        {
            j.cv->set_position(feet);
            const Fvector n = Fvector().mul(delta, 1.f / d);
            const float into = -j.st.velocity.dotproduct(n);
            ph::move_correct(j.st, delta);
            ++j.corrections;
            ++j.diag_corrections;
            if (n.y > p.max_slope_cos) // снизу: стоит на теле ODE
            {
                if (!j.st.on_ground && !j.object_support && into > 0.f)
                {
                    j.out.landed = true; // приземление на тело ODE - как на землю
                    j.out.impact = into;
                }
                j.object_support = 8;
                j.st.ground_normal = n;
                ++j.supports;
            }
        }
    }

    // 2. правила Source
    is_control = m_acceleration.magnitude() > 0.1f;
    Fvector wish{m_acceleration.x, 0.f, m_acceleration.z};
    const float wl = wish.magnitude();
    ph::MoveInput in;
    if (wl > 1.0e-3f)
        in.wish_dir.mul(wish, 1.f / wl);
    const bool ground_before = j.st.on_ground || j.object_support > 0;
    const float gn_before_y = j.st.ground_normal.y; // net672
    if (ground_before)
    {
        in.wish_speed = m_max_velocity / phTimefactor;
        if (wl > 1.0e-3f && in.wish_speed > 0.3f)
            j.ground_wish = in.wish_speed;
        // net249: вода по колено и глубже, болото, грязь - желаемая скорость меньше (как
        // WaterMove в Source); лужа мельче 15 см - не замедляет
        if (j.r.ground_material < GMLib.CountMaterial())
        {
            const SGameMtl* gm = GMLib.GetMaterialByIdx(j.r.ground_material);
            if (gm->Flags.test(SGameMtl::flSlowDown) && !gm->Flags.test(SGameMtl::flPassable))
                water_slow = std::max(water_slow, std::clamp(1.f - gm->fFlotationFactor, 0.f, 1.f));
        }
        // net674: «споткнулся и бежит на месте» в луже (07.10): грязь под лужей (flSlowDown, твёрдая) - замедление
        // сразу целиком: спринт 9,5 -> 4,8 м/с за шаг при той же анимации. Теперь доля замедления догоняет за ~0,35 с
        if (water_slow > j.slow_s + 0.3f && j.r.ground_material != j.slow_mtl)
        {
            j.slow_mtl = j.r.ground_material;
            static u32 s_logged = 0;
            if (s_logged++ < 20)
            {
                const SGameMtl* gm = j.r.ground_material < GMLib.CountMaterial() ? GMLib.GetMaterialByIdx(j.r.ground_material) : nullptr;
                Msg("~ [ph] actor slow: %.2f on %s (flotation %.2f) at [%.2f,%.2f,%.2f]", water_slow,
                    gm ? gm->m_Name.c_str() : "?", gm ? gm->fFlotationFactor : -1.f, j.r.position.x, j.r.position.y,
                    j.r.position.z);
            }
        }
        j.slow_s += (water_slow - j.slow_s) * (1.f - std::exp(-step / 0.35f));
        in.wish_speed *= 1.f - std::clamp(ph_console::ph_mv_water, 0.f, 1.f) * j.slow_s;
    }
    else
        in.wish_speed = j.ground_wish;
    in.wish_speed = std::min(in.wish_speed, p.max_speed);
    in.jump = j.jump;
    in.jump_speed = jump_up_velocity;

    // net249: лестница. На ней - ход вдоль оси со скоростью лазания (игра уже умножила на
    // climb_coef), без силы тяжести; без клавиш - висит. У верхнего и нижнего конца
    // (NearUp/NearDown) - к точке схода, если она выше или ниже (выбраться на площадку).
    bool ladder_move = false;
    Fvector fwd{0.f, 0.f, 0.f}; // net656: выход наверх
    float below = 0.f;
    bool mantle = false;
    Fvector ladder_v{0.f, 0.f, 0.f};
    const bool climbing = m_elevator_state.ClimbingState();
    if (m_elevator_state.Active())
    {
        const float speed = std::min(m_max_velocity / phTimefactor, p.max_speed);
        const float amag = m_acceleration.magnitude();
        if (climbing)
        {
            ladder_move = true;
            Fvector dir = Fvector().mul(m_acceleration, amag > 1.0e-3f ? 1.f / amag : 0.f);
            if (is_control && amag > 1.0e-3f && m_elevator_state.GetControlDir(dir) && dir.square_magnitude() > 1.0e-6f)
                ladder_v.mul(dir.normalize(), speed);
            // net654: спуск сверху, стоим на площадке (лог 07.10 06:24: ClimbingDown 4 с на месте, y -3,15) - вниз не
            // пускает пол; сперва к лестнице по горизонтали - вдоль нормали (сторона, где лезут), за край, потом вниз
            if (m_elevator_state.State() == clbClimbingDown && j.r.ground == ph::GroundState::on_ground &&
                ladder_v.square_magnitude() > 1.0e-6f)
            {
                Fvector n{0.f, 0.f, 0.f};
                m_elevator_state.GetLeaderNormal(n);
                n.y = 0.f;
                if (n.square_magnitude() > 1.0e-6f)
                {
                    n.normalize();
                    ladder_v.set(n.x * speed * 0.7f, -0.3f * speed, n.z * speed * 0.7f);
                }
            }
        }
        // net656: верх лестницы (лог 07.10 06:36: 3 -> 1 на y -3,14, дальше ни вверх, ни вперёд; видео 06:25 - 3 с у
        // поручней баржи). Капсула - цилиндр: в воздухе на кромку не наезжает, а точка схода (верх оси) - со
        // стороны лестницы, не над площадкой. Управление к лестнице - вперёд на площадку; пока вперёд не пускает
        // (кромка люка, поручни) - вверх, не выше 1,3 м над верхом лестницы
        if (is_control && amag > 1.0e-3f && m_elevator_state.TopExit(fwd, below) &&
            (m_elevator_state.State() == clbNearUp || below < 0.4f) &&
            fwd.x * m_acceleration.x + fwd.z * m_acceleration.z > 0.5f * amag &&
            !(j.r.ground == ph::GroundState::on_ground && !j.mantle_blocked)) // на полу и пускает - обычный шаг
        {
            mantle = ladder_move = true;
            ladder_v.mul(fwd, speed * 0.8f);
            if (j.mantle_blocked && below > -1.3f)
                ladder_v.y = speed * 0.8f;
            if (!j.mantle)
            {
                j.mantle_y0 = j.r.position.y;
                j.mantle_t = 0.f;
            }
            j.mantle_t += step;
        }
        if (mantle)
            ;
        else if (m_elevator_state.NearState() && is_control && amag > 1.0e-3f)
        {
            Fvector dir = Fvector().mul(m_acceleration, 1.f / amag);
            const Fvector before = dir;
            m_elevator_state.GetControlDir(dir);
            if (!dir.similar(before, 1.0e-4f) && dir.square_magnitude() > 1.0e-6f)
            {
                dir.normalize();
                if (_abs(dir.y) > 0.3f)
                {
                    ladder_move = true;
                    ladder_v.mul(dir, speed);
                }
            }
        }
    }

    if (j.mantle != mantle) // net656
    {
        static u32 logged = 0;
        if (logged++ < 64)
            Msg("~ [ph] actor ladder top: mantle %s at [%.2f,%.2f,%.2f], below top %.2f, rose %.2f m in %.2f s",
                mantle ? "start" : "end", j.r.position.x, j.r.position.y, j.r.position.z, below,
                j.r.position.y - j.mantle_y0, j.mantle_t);
        j.mantle = mantle;
        if (!mantle)
            j.mantle_blocked = false;
    }

    // net273: рост по склону и касанию головой (лестницы-пандусы под перекрытием, Скадовск)
    {
        // net656: радиус капсулы - ph_mv_radius (уже - и цилиндр выше на разницу, рост тот же)
        const float rr = jolt_radius(m_radius);
        const float hh = std::max(0.5f * (m_cyl_hight - j.height.cut(j.st, j.r, m_radius)), 0.01f) + (m_radius - rr);
        if ((std::abs(hh - j.half_now) > 0.005f || std::abs(rr - j.radius_now) > 0.001f) &&
            j.cv->set_capsule(rr, hh, false))
            j.half_now = hh, j.radius_now = rr;
        // net657: капсулу срезают уклон под ногами и касание головой (net273), камеру - нет: под низкой перемычкой
        // (крутой трап на барже, видео 07.10 06:56) глаз уходил на 0,3-0,5 м выше капсулы - в перемычку. Камере - срез
        // сверх обычного, пока есть касание головой (без касания на склоне камера как была)
        // net658: и когда касания уже нет, а капсула не выросла (вырасти не пускает перемычка) - по факту капсулы.
        // net673: от роста «без касания головой» этого шага (уклон и присед уже в нём), а не от полного роста стоя:
        // в прыжке с приседом (space + ctrl) капсула приседа давала срез 0,6 м сверх приседа игры - камера ныряла на
        // несколько кадров («мерцание»)
        const float hh_free = hh + 0.5f * j.height.extra;
        j.head_cut = std::max(2.f * (hh_free - j.half_now), 0.f);
        if (j.head_cut < 0.02f)
            j.head_cut = 0.f;
        // замер: касание головой - начало и конец, наибольший срез
        static float s_max = 0.f;
        static bool s_on = false;
        static u32 s_logged = 0;
        if (j.head_cut > 0.f)
            s_max = std::max(s_max, j.head_cut);
        if ((j.head_cut > 0.f) != s_on && s_logged < 64)
        {
            ++s_logged;
            const Fvector f = j.cv->position();
            Msg("~ [ph] actor head: %s at [%.2f,%.2f,%.2f], ground n.y %.2f%s, max cut %.2f m | fake: contacts %u, face %.2f, "
                "over void %u",
                j.head_cut > 0.f ? "touch" : "free", f.x, f.y, f.z, j.st.on_ground ? j.st.ground_normal.y : -1.f,
                j.r.on_ramp ? " (ramp)" : "", s_max, g_jolt_fake_contacts, g_jolt_fake_face, g_jolt_fake_void);
        }
        if ((j.head_cut > 0.f) != s_on)
        {
            s_on = j.head_cut > 0.f;
            if (!s_on)
                s_max = 0.f;
        }
    }
    const Fvector feet_before = j.cv->position();
    ph::CharacterMove mv;
    mv.dt = step;
    if (ladder_move)
    {
        j.jump = false;
        b_jump = false;
        j.object_support = 0;
        j.out = ph::MoveOutcome{};
        j.st.velocity = ladder_v;
        mv.velocity = ladder_v;
        j.cv->update(mv, j.r);
        if (j.mantle) // net656: вперёд прошли меньше трети желаемого - упор, следующий шаг вверх
        {
            Fvector h = Fvector().sub(j.r.position, feet_before);
            const float want = Fvector().set(ladder_v.x, 0.f, ladder_v.z).magnitude() * step;
            const float adv = h.x * ladder_v.x + h.z * ladder_v.z;
            j.mantle_blocked = want > 1.0e-5f && adv < 0.33f * want * want / step;
            j.st.velocity.y = std::min(j.st.velocity.y, 0.f); // после выхода - не подпрыгивать
        }
        j.st.on_ground = !climbing && j.r.ground == ph::GroundState::on_ground && ladder_v.y <= 0.1f;
        if (j.st.on_ground)
            j.st.ground_normal = j.r.ground_normal;
        b_jumping = false;
    }
    else
    {
        if (j.object_support > 0)
            j.st.on_ground = true;
        const bool landed_on_object = j.out.landed;
        const float object_impact = j.out.impact;
        Fvector move = ph::move_begin(j.st, in, p, step, j.out);
        if (j.object_support > 0 && !j.out.jumped)
        {
            move.y -= 0.5f; // жать на тело ODE, чтобы его опора не пропадала
            --j.object_support;
        }
        if (j.out.jumped)
        {
            j.jump = false;
            j.object_support = 0;
            b_jump = false;
            b_jumping = true;
            m_elevator_state.Depart();
            ++j.jumps;
        }
        else if (j.jump && ++j.jump_age > 10) // 0.1 с без земли - не прыгнул
        {
            j.jump = false;
            b_jump = false;
        }

        // 3. капсула Jolt
        mv.velocity = move;
        mv.step_up = p.step_up;
        // net662: ступенька 0,8 м с пандуса (net661) убрана - подкидывала (лог 07.10 07:42: 0,80 м за шаг), а
        // упор у x 410 - не трап, а пандус над дырой в полу (ph_mv_fake)
        // net673: прижатие и первые 0,2 с после схода с земли без прыжка (лог 07.10 14:57: на верхней ступени
        // «left ground ... stick 0.35, jolt ground 3» - край ступени дал крутую опору, со следующего шага прижатия уже не
        // было, и персонаж летел вперёд над лестницей). После прыжка - нет: банни-хоп не прижимает
        const bool coyote = j.coyote >= 0.f && j.coyote < 0.2f && j.st.velocity.y < 0.5f;
        mv.stick_down = ((j.st.on_ground || coyote) && !j.out.jumped) ? p.stick_down : 0.f;
        j.cv->update(mv, j.r);
        // net659: замер упора - клавиши жмут, по горизонтали прошли меньше 10% желаемого 0,4 с подряд: что держит
        // (касания: нормаль, высота над ступнями, материал), рост и радиус капсулы
        {
            // net682: и по желанию игрока (клавиши): упор в стену/перемычку срезает скорость (move_end), разгон за шаг
            // даёт ~0,38 м/с - want ~0,004 < 0,005, и счёт упора не шёл никогда (лог 07.10 16:55: «упираюсь и стою»,
            // а ни одной строки actor stuck; пригибание под перемычкой net678 тоже не включалось)
            const bool wish = in.wish_dir.square_magnitude() > 1.0e-6f;
            const float want = std::max(std::sqrt(move.x * move.x + move.z * move.z), wish ? in.wish_speed : 0.f) * step;
            const Fvector d = Fvector().sub(j.r.position, feet_before);
            const float done = std::sqrt(d.x * d.x + d.z * d.z);
            // net661: и дёргается на месте - за 0,4 с ушёл от точки отсчёта меньше 0,15 м (раньше: шаг < 10%)
            static Fvector s_anchor{};
            if (is_control && want > 0.005f && (done < 0.1f * want || j.r.position.distance_to(s_anchor) < 0.15f))
                j.stuck_t += step;
            else
                j.stuck_t = 0.f;
            if (j.stuck_t == 0.f || !is_control)
                s_anchor = j.r.position;
            // net669: жмёт вперёд, почти не идёт, упор - вертикальная кромка ниже ступеньки (лог 07.10 14:21:
            // стоит у порога 0,15-0,17 м в проёме, ступенька не сработала) - пригнуться, как при касании головой
            // net673: «бег на месте» в луже (лог 07.10 14:57, [81.8,-7.4,128.6]): жмёт, скорость 9,5, касание - одна
            // земля под ногами, упора нет, а не идёт - зацеп за рёбра сетки земли. Без упора с боков 0,25 с - приподнять
            // на 3 см (раз в 0,25 с)
            j.unstick_t += step;
            // net684: раньше - 0,08 с (было 0,25: «стак на микроскопических порогах» палубы - стоял четверть секунды)
            if (is_control && j.stuck_t > 0.08f && j.unstick_t > 0.1f && j.st.on_ground)
            {
                bool side = false;
                // net678: упор - наклонная кромка (фаска листа палубы, край ступени; нормаль вверх-вбок) ниже ступеньки:
                // ступенька Jolt её не берёт (не стена), подъём 3 см мал - поднять на её верх (лог 07.10 16:05: «спотыкается»
                // на палубе, [29.4,-0.54,37.9]). Стена (нормаль почти горизонтальна) - не поднимать: иначе лезет по стенам
                // net682: по всем касаниям (и упреждающим - Jolt ограничивает ход и ими), кромка - и вертикальная, если
                // низкая (до 0,1 м: «на полу преграда в несколько сантиметров», палуба). Стена выше - не поднимать
                float lip = 0.f;
                bool lip_hit = false, tall = false;
                for (u32 k = 0; k < j.r.all_count; ++k)
                {
                    const ph::CharacterResult::Contact& h = j.r.all[k];
                    if (h.discarded || h.distance > 0.05f)
                        continue;
                    const float dy = h.position.y - j.r.position.y;
                    side |= std::abs(h.normal.y) < 0.7f;
                    tall |= std::abs(h.normal.y) < 0.3f && dy >= 0.1f;
                    const bool low = (h.normal.y > 0.3f && dy < p.step_up) || (std::abs(h.normal.y) <= 0.3f && dy < 0.1f);
                    if (low && dy > 0.005f && dy > lip)
                    {
                        lip = dy;
                        lip_hit = true;
                    }
                }
                lip_hit = lip_hit && !tall;
                if (!side || lip_hit)
                {
                    j.unstick_t = 0.f;
                    const float lift = lip_hit ? lip + 0.01f : 0.03f;
                    j.cv->set_position(Fvector().set(j.r.position.x, j.r.position.y + lift, j.r.position.z));
                    j.smooth -= lift; // глаз - без скачка, догонит сглаживанием ступеньки
                    static u32 s_logged = 0;
                    if (s_logged++ < 30)
                        Msg("~ [ph] actor unstick: at [%.2f,%.2f,%.2f] lift %.3f, contacts %u (collided %u, discarded %u), hits %u%s",
                            j.r.position.x, j.r.position.y, j.r.position.z, lift, j.r.contacts, j.r.contacts_hit,
                            j.r.contacts_discarded, j.r.hit_count, lip_hit ? " (lip)" : "");
                    if (s_logged <= 30)
                    {
                        Msg("~ [ph]   wish [%.2f,%.2f] v [%.2f,%.2f], ground %d n.y %.2f, stair %u edge %.2f", move.x, move.z,
                            j.st.velocity.x, j.st.velocity.z, int(j.r.ground), j.r.ground_normal.y, u32(j.r.stair),
                            j.r.stair_edge);
                        for (u32 k = 0; k < j.r.all_count; ++k) // net679: все касания, и упреждающие
                        {
                            const ph::CharacterResult::Contact& c = j.r.all[k];
                            const SGameMtl* m = c.material < GMLib.CountMaterial() ? GMLib.GetMaterialByIdx(c.material) : nullptr;
                            Msg("~ [ph]   contact %u: n [%.2f,%.2f,%.2f] dy %.3f dxz %.2f dist %+.3f %s%s%s%s %s", k, c.normal.x, c.normal.y,
                                c.normal.z, c.position.y - j.r.position.y,
                                std::sqrt(_sqr(c.position.x - j.r.position.x) + _sqr(c.position.z - j.r.position.z)), c.distance,
                                c.hit ? "hit" : "predict", c.discarded ? " discarded" : "", c.back ? " back" : "", c.is_static ? "" : " body",
                                m ? m->m_Name.c_str() : "?");
                        }
                    }
                }
            }
            if (is_control && want > 0.005f && done < 0.3f * want && j.st.on_ground)
                for (u32 k = 0; k < j.r.all_count; ++k) // net682: и упреждающие касания
                {
                    const ph::CharacterResult::Contact& h = j.r.all[k];
                    if (h.discarded || h.distance > 0.05f)
                        continue;
                    const float dy = h.position.y - j.r.position.y;
                    // net678: и упор верхом (перемычка над спуском: лоб в торец, нормаль не вниз - касанием головы не
                    // считалось; лог 07.10 16:05, [1.83,-2.27,29.4] - бег на месте на ступенях, head cut 0,03)
                    const float top = 2.f * (j.half_now + j.radius_now);
                    if ((std::abs(h.normal.y) < 0.3f && dy > 0.02f && dy < p.step_up) ||
                        (h.normal.y < 0.3f && dy > top - 0.6f))
                    {
                        j.height.squeeze = true;
                        break;
                    }
                }
            static u32 s_logged = 0;
            // net660: и дальше раз в секунду, пока стоит (видно, растёт ли срез и меняются ли касания)
            if (j.stuck_t >= 0.4f && std::fmod(j.stuck_t - 0.4f, 1.f) < step && s_logged < 40)
            {
                ++s_logged;
                const Fvector f = j.r.position;
                string1024 hits{};
                for (u32 k = 0; k < j.r.hit_count && k < 8; ++k)
                {
                    const ph::CharacterHit& h = j.r.hits[k];
                    const SGameMtl* m = h.material < GMLib.CountMaterial() ? GMLib.GetMaterialByIdx(h.material) : nullptr;
                    string128 one;
                    xr_sprintf(one, " | n [%.2f,%.2f,%.2f] dy %.2f dxz %.2f %s%s", h.normal.x, h.normal.y, h.normal.z,
                        h.position.y - f.y, std::sqrt(_sqr(h.position.x - f.x) + _sqr(h.position.z - f.z)),
                        m ? m->m_Name.c_str() : "?", h.is_static ? "" : " (body)");
                    xr_strcat(hits, one);
                }
                Msg("~ [ph] actor stuck: at [%.2f,%.2f,%.2f] wish [%.2f,%.2f], ground %d n.y %.2f, stair %u edge %.2f, "
                    "height %.2f r %.2f, cut %.2f, fake face %.2f (%u), hits %u%s",
                    f.x, f.y, f.z, move.x, move.z, int(j.r.ground), j.r.ground_normal.y, u32(j.r.stair), j.r.stair_edge,
                    2.f * j.half_now + 2.f * j.radius_now, j.radius_now, j.head_cut, g_jolt_fake_face,
                    g_jolt_fake_contacts, j.r.hit_count, hits);
                for (u32 k = 0; k < j.r.all_count; ++k) // net679: все касания, и упреждающие
                {
                    const ph::CharacterResult::Contact& c = j.r.all[k];
                    const SGameMtl* m = c.material < GMLib.CountMaterial() ? GMLib.GetMaterialByIdx(c.material) : nullptr;
                    Msg("~ [ph]   contact %u: n [%.2f,%.2f,%.2f] dy %.3f dxz %.2f dist %+.3f %s%s%s%s %s", k, c.normal.x, c.normal.y,
                        c.normal.z, c.position.y - j.r.position.y,
                        std::sqrt(_sqr(c.position.x - j.r.position.x) + _sqr(c.position.z - j.r.position.z)), c.distance,
                        c.hit ? "hit" : "predict", c.discarded ? " discarded" : "", c.back ? " back" : "", c.is_static ? "" : " body",
                        m ? m->m_Name.c_str() : "?");
                }
            }
        }
        ph::move_end(j.st, j.r, p, j.out);
        // net673: счёт «без земли не прыжком»
        if (j.out.jumped)
            j.coyote = -1.f; // прыжок - до приземления не прижимаем
        else if (j.st.on_ground || j.object_support > 0)
            j.coyote = 0.f;
        else if (j.coyote >= 0.f)
            j.coyote += step;
        // net672: замер - сошли с земли без прыжка (бег вниз по лестнице: «влетает в перемычку»): где, скорость,
        // наклон земли до, удалось ли прижать (stepped < 0), что под ногами
        if (ground_before && !j.st.on_ground && j.object_support == 0 && !j.out.jumped)
        {
            static u32 s_logged = 0;
            if (s_logged++ < 40)
                Msg("~ [ph] actor left ground: at [%.2f,%.2f,%.2f] v [%.2f,%.2f,%.2f], ground n.y before %.2f, stepped %.2f, "
                    "stick %.2f, jolt ground %d, ramp %d",
                    j.r.position.x, j.r.position.y, j.r.position.z, j.st.velocity.x, j.st.velocity.y, j.st.velocity.z,
                    gn_before_y, j.r.stepped, mv.stick_down, int(j.r.ground), int(j.r.on_ramp));
        }
        if (landed_on_object && !j.out.landed)
        {
            j.out.landed = true;
            j.out.impact = std::max(j.out.impact, object_impact);
        }
    }
    const bool ground = j.st.on_ground || j.object_support > 0;

    // 4. ступенька: камера догоняет плавно
    if (_abs(j.r.stepped) > 0.02f)
    {
        j.smooth = std::clamp(j.smooth - j.r.stepped, -0.6f, 0.6f);
        if (j.r.stepped > 0.f)
            ++j.stepups, ++j.diag_stepups;
        else
            ++j.snaps, ++j.diag_snaps;
    }
    // net672: на лестнице (ступеньки чаще раза в 0,5 с) - сглаживание втрое дольше: каждая ступенька не ощущается,
    // камера идёт ровной линией по средней высоте; одиночный порог - как было
    j.stair_t = _abs(j.r.stepped) > 0.02f ? 0.f : j.stair_t + step;
    j.stair_streak = j.stair_t < 0.5f ? std::min(j.stair_streak + step * 4.f, 1.f) : std::max(j.stair_streak - step * 2.f, 0.f);
    {
        const float tau = ph_console::ph_mv_smooth * (1.f + 2.f * j.stair_streak);
        j.smooth = tau > 0.f ? j.smooth * std::exp(-step / tau) : 0.f;
        j.smooth_box *= std::exp(-step * 4.f); // net674: как CurrentHeight в ActorCameras (dti = 4·dt)
    }

    // 5. состояние для игры: земля, прыжок, приземление, материал, удар
    if (j.out.landed)
    {
        b_jumping = false;
        if (j.air_time > 0.08f || j.out.impact > 2.f)
            b_meet_control = true; // ContactWas: приземление (анимация, тряска камеры)
        ++j.landings;
        j.max_impact = std::max(j.max_impact, j.out.impact);
    }
    j.last_air = j.out.landed ? j.air_time : j.last_air; // для лога - до сброса
    j.air_time = ground ? 0.f : j.air_time + step;
    if (!ground)
        ++j.diag_air;
    b_lose_control = !ground && !climbing;
    b_lose_ground = !ground && !climbing;
    is_contact = ground || climbing;
    b_valide_ground_contact = ground;
    if (ground)
        dVectorSet(m_ground_contact_normal, cast_fp(j.st.ground_normal));
    if (p_lastMaterialIDX && m_elevator_state.UpdateMaterial(*p_lastMaterialIDX))
    {
        // на лестнице - её материал (звук шагов по ступеням)
    }
    else if (j.st.on_ground && j.r.ground == ph::GroundState::on_ground && p_lastMaterialIDX &&
        j.r.ground_material < GMLib.CountMaterial() &&
        !GMLib.GetMaterialByIdx(j.r.ground_material)->Flags.test(SGameMtl::flPassable))
        *p_lastMaterialIDX = j.r.ground_material;

    if (j.out.impact > 0.f && j.out.impact_triangle != u32(-1))
    {
        // удар о статику: урон падения (как UpdateStaticDamage), след и звук (колбэк треугольника)
        const SGameMtl* m = GMLib.GetMaterialByIdx(j.out.impact_material);
        const float mag = j.out.impact * (m ? m->fBounceDamageFactor : 1.f);
        if (mag > m_collision_damage_info.m_contact_velocity)
        {
            SCollisionDamageInfo& di = m_collision_damage_info;
            di.m_contact_velocity = mag;
            di.m_dmc_signum = 1.f;
            di.m_dmc_type = SCollisionDamageInfo::ctStatic;
            std::memset(&di.m_damege_contact, 0, sizeof(di.m_damege_contact));
            dVectorSet(di.m_damege_contact.geom.pos, cast_fp(j.out.impact_position));
            dVectorSet(di.m_damege_contact.geom.normal, cast_fp(j.out.impact_normal));
            di.m_damege_contact.geom.g1 = m_wheel;
            di.m_obj_id = u16(-1);
            di.m_hit_callback = nullptr;
        }
        dxGeomUserData* ud = WheelData(); // net324
        CDB::TRI* tri = world->StaticTri(j.out.impact_triangle);
        if (j.out.landed && j.out.impact > 1.f && ud && ud->callback && tri)
        {
            ph::JoltContact jc;
            jc.data1 = ud;
            jc.position = j.out.impact_position;
            jc.normal = j.out.impact_normal;
            jc.friction = 1.f;
            jc.vel_cret = j.out.impact * _sqrt(m_mass);
            ph::ContactGeom geom(&jc);
            ud->callback(tri, geom);
        }
    }

    // net593: разбор лестниц и проёмов (06.10: лестница не подхватывает/не отпускает, в проёме бросает вверх или в
    // сторону) - смена состояния лестницы и скачок положения за шаг больше ожидаемого - в лог (до 200 строк)
    {
        static const void* s_owner = nullptr;
        static int s_state = -1;
        static Fvector s_pos{};
        static u32 s_logged = 0;
        const Fvector pos = j.r.position;
        const int state = int(m_elevator_state.State());
        if (s_owner == this && s_logged < 200)
        {
            if (state != s_state)
            {
                ++s_logged;
                // net653: и почему - управление (m_acceleration), нормаль лестницы, взгляд: ClimbingDown -> Depart, если
                // |управление . нормаль| < 0,707 (наверху лестницы - петля 1 -> 4 -> 5 -> 1, лог 06.10 16:57)
                Fvector ln{0.f, 0.f, 0.f};
                m_elevator_state.GetLeaderNormal(ln);
                const Fvector cd = CamDir();
                Msg("~ [ph] actor ladder: state %d -> %d at [%.2f,%.2f,%.2f], move %d v %.2f, ground %d, control %d | "
                    "accel [%.2f,%.2f,%.2f] norm [%.2f,%.2f,%.2f] cam [%.2f,%.2f,%.2f]",
                    s_state, state, pos.x, pos.y, pos.z, int(ladder_move), ladder_v.magnitude(), int(ground),
                    int(is_control), m_acceleration.x, m_acceleration.y, m_acceleration.z, ln.x, ln.y, ln.z, cd.x, cd.y,
                    cd.z);
            }
            const float moved = pos.distance_to(s_pos);
            const float expected = j.st.velocity.magnitude() * step;
            if (moved > std::max(expected * 2.f + 0.03f, 0.12f))
            {
                ++s_logged;
                // net656: и чем толкнуло - касания шага (первое: нормаль, статика ли), радиус капсулы
                const ph::CharacterHit* h0 = j.r.hit_count ? &j.r.hits[0] : nullptr;
                Msg("~ [ph] actor jump: %.2f m in a step (expected %.2f) [%.2f,%.2f,%.2f] -> [%.2f,%.2f,%.2f], stepped %.2f, "
                    "height %.2f, r %.2f, ladder %d (state %d), ground %d | hits %u, first n [%.2f,%.2f,%.2f] static %d",
                    moved, expected, s_pos.x, s_pos.y, s_pos.z, pos.x, pos.y, pos.z, j.r.stepped, 2.f * j.half_now,
                    j.radius_now, int(ladder_move), state, int(ground), j.r.hit_count, h0 ? h0->normal.x : 0.f,
                    h0 ? h0->normal.y : 0.f, h0 ? h0->normal.z : 0.f, h0 ? int(h0->is_static) : -1);
            }
        }
        s_owner = this;
        s_state = state;
        s_pos = pos;
    }

    // 6. тело ODE - туда же за шаг; сила тяжести у него выключена
    const Fvector target{j.r.position.x, j.r.position.y + m_radius, j.r.position.z};
    j.body_target = target;
    j.target_valid = true;
    if (m_no_ode)
    {
        // net324: тела ODE нет - положение пишет сам шаг (раньше его доводил шаг ODE)
        SetBodyPos(target);
        SetBodyVel(j.st.velocity);
        SetBodyForce(Fvector().set(0.f, 0.f, 0.f));
    }
    else
    {
        Fvector vel;
        vel.sub(target, body).mul(1.f / step);
        dBodySetGravityMode(m_body, 0);
        dBodySetForce(m_body, 0.f, 0.f, 0.f);
        dBodySetTorque(m_body, 0.f, 0.f, 0.f);
        dBodySetAngularVel(m_body, 0.f, 0.f, 0.f);
        dBodySetLinearVel(m_body, vel.x, vel.y, vel.z);
    }

    const u64 ns = u64(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
    ++j.steps;
    j.ns += ns;
    j.max_ns = std::max(j.max_ns, ns);
    const float speed = _sqrt(j.st.velocity.x * j.st.velocity.x + j.st.velocity.z * j.st.velocity.z);
    j.max_speed = std::max(j.max_speed, speed);
    j.diag_speed = std::max(j.diag_speed, speed);
    JoltDiag(float(ns));
}

// -ph_actor_diag: раз в секунду - сводка шага (сколько шагов в воздухе, ступенек, поправок
// ODE, скорость), плюс каждое приземление с ударом больше 4 м/с
void CPHActorCharacter::JoltDiag(float step_ns)
{
    if (!actor_diag_enabled())
        return;
    SActorJoltMove& j = *m_jolt;
    ++j.diag_steps;
    j.diag_ns += u64(step_ns);
    if (j.out.landed && j.out.impact > 4.f)
        Msg("~ [ph] actor jolt landing: impact %.1f m/s, air %.2f s, speed %.1f m/s, material %u", j.out.impact,
            j.last_air, _sqrt(j.st.velocity.x * j.st.velocity.x + j.st.velocity.z * j.st.velocity.z),
            u32(j.out.impact_material));
    const u32 now = Device.dwTimeGlobal;
    if (now - j.diag_time < 1000)
        return;
    const Fvector p = BodyPosition();
    Msg("~ [ph] actor jolt: %llu steps, %.1f us, air %u, step-ups %u, snaps %u, ODE corrections %u, max speed %.1f "
        "(wish %.1f), ground %d, at [%.1f,%.1f,%.1f]",
        (unsigned long long)j.diag_steps, j.diag_steps ? double(j.diag_ns) / double(j.diag_steps) / 1000.0 : 0.0,
        j.diag_air, j.diag_stepups, j.diag_snaps, j.diag_corrections, j.diag_speed, j.ground_wish,
        int(j.r.ground), p.x, p.y, p.z);
    if (j.diag_corrections > 30 && j.diag_partner_contacts) // net268: кто толкает
        Msg("~ [ph] actor jolt: ODE pushes - last contact [%s] (%u contacts)", j.diag_partner, j.diag_partner_contacts);
    j.diag_partner_contacts = 0;
    j.diag_time = now;
    j.diag_steps = j.diag_ns = 0;
    j.diag_air = j.diag_stepups = j.diag_snaps = j.diag_corrections = 0;
    j.diag_speed = 0.f;
}

void CPHActorCharacter::JoltDataUpdate()
{
    SActorJoltMove& j = *m_jolt;
    if (!BodyEnabled()) // net324
        return;
    was_contact = is_contact;
    was_control = is_control;
    b_was_side_contact = b_side_contact;
    b_side_contact = false;
    b_any_contacts = false;
    b_valide_wall_contact = false;
    b_was_on_object = b_on_object;
    b_on_object = false;
    b_death_pos = false;
    m_contact_count = 0;
    m_friction_factor = 1.f;
    b_collision_restrictor_touch = false;
    b_foot_mtl_check = true;
    b_depart_control = false;
    BodyResetRotation(); // net324
    // для читающих скорость тела (сеть, анимация) - скорость движения, а не шаг к цели
    SetBodyVel(j.st.velocity);
    const Fvector pos = BodyPos();
    m_last_move.sub(pos, m_last_move);
    m_last_move.mul(1.f / fixed_step);
    dVectorSet(m_safe_position, cast_fp(pos));
    dVectorSet(m_safe_velocity, cast_fp(j.st.velocity));
    if (PhOutOfBoundaries(pos))
        Disable();
    m_body_interpolation.UpdatePositions();
}

void CPHActorCharacter::PhDataUpdate(dReal step)
{
    if (m_jolt && m_jolt->active)
    {
        JoltDataUpdate();
        return;
    }
    inherited::PhDataUpdate(step);
}

EEnvironment CPHActorCharacter::CheckInvironment()
{
    if (m_jolt && m_jolt->active)
    {
        if (m_elevator_state.ClimbingState())
            return peAtWall; // net249: лестница
        return b_lose_control ? peInAir : peOnGround;
    }
    return inherited::CheckInvironment();
}

void CPHActorCharacter::SetVelocity(Fvector vel)
{
    inherited::SetVelocity(vel);
    if (m_jolt && m_jolt->active)
    {
        const float mag = vel.magnitude();
        if (mag > default_l_limit)
            vel.mul(default_l_limit / mag);
        m_jolt->st.velocity = vel;
        if (vel.y > 0.5f)
        {
            m_jolt->st.on_ground = false;
            m_jolt->object_support = 0;
        }
    }
}

void CPHActorCharacter::SetPosition(const Fvector& pos)
{
    inherited::SetPosition(pos);
    if (m_jolt && m_jolt->cv && b_exist)
    {
        m_jolt->cv->set_position(pos);
        m_jolt->target_valid = false;
        m_jolt->smooth = 0.f;
        m_jolt->smooth_box = 0.f; // net674
    }
}

void CPHActorCharacter::IPosition(Fvector& pos)
{
    inherited::IPosition(pos);
    if (m_jolt && m_jolt->active)
        pos.y += m_jolt->smooth + m_jolt->smooth_box; // net674
}

void CPHActorCharacter::ApplyImpulse(const Fvector& dir, const dReal P)
{
    if (!(m_jolt && m_jolt->active))
    {
        inherited::ApplyImpulse(dir, P);
        return;
    }
    if (!b_exist)
        return;
    Fvector dv = Fvector().mul(dir, P / std::max(m_mass, 1.f));
    const float mag = dv.magnitude();
    if (mag > 15.f)
        dv.mul(15.f / mag);
    m_jolt->st.velocity.add(dv);
    if (dv.y > 0.5f)
    {
        m_jolt->st.on_ground = false;
        m_jolt->object_support = 0;
    }
    Enable();
}

void CPHActorCharacter::ApplyForce(float x, float y, float z)
{
    if (!(m_jolt && m_jolt->active))
    {
        inherited::ApplyForce(x, y, z);
        return;
    }
    if (!b_exist)
        return;
    const float k = fixed_step / std::max(m_mass, 1.f);
    m_jolt->st.velocity.add(Fvector().set(x * k, y * k, z * k));
    Enable();
}

float CPHActorCharacter::CamSmooth() const { return m_jolt && m_jolt->active ? m_jolt->smooth + m_jolt->smooth_box : 0.f; } // net676
float CPHActorCharacter::HeadCut() const { return m_jolt && m_jolt->active ? m_jolt->head_cut : 0.f; } // net657

void CPHActorCharacter::SetBox(const dVector3& sizes)
{
    inherited::SetBox(sizes);
    if (m_jolt && m_jolt->cv) // присел, встал: игра уже проверила место (ActivateBoxDynamic)
    {
        const float rr = jolt_radius(m_radius); // net656
        m_jolt->half_now = std::max((m_cyl_hight - ph::character_top_cut(m_radius)) * 0.5f, 0.01f) + (m_radius - rr); // net273
        m_jolt->radius_now = rr;
        m_jolt->height.extra = 0.f;
        m_jolt->cv->set_capsule(rr, m_jolt->half_now, true);
    }
}

// net303 (P4.2): встать из приседа (и присесть) - место проверяет сама капсула Jolt: SetShape без
// права на проникновение (статика уровня, предметы, трупы, машины, персонажи). Раньше - ODE
// (ActivateBoxDynamic): предметы и трупы Jolt в ODE не видны - вставал под ящиком или машиной.
// Размер капсулы - как в SetBox (радиус и высота цилиндра - как у CPHSimpleCharacter::SetBox)
int CPHActorCharacter::TryBoxJolt(const Fvector& sizes, bool keep_top)
{
    if (!m_jolt || !m_jolt->cv || !m_jolt->active)
        return -1;
    SActorJoltMove& j = *m_jolt;
    const float radius = std::min(sizes.x, sizes.z) / 2.f;
    float cyl = sizes.y - 2.f * radius;
    if (cyl < 0.f)
        cyl = 0.01f;
    const float rr = jolt_radius(radius); // net656: капсула уже, цилиндр выше на разницу - рост тот же
    const float half = std::max((cyl - ph::character_top_cut(radius)) * 0.5f, 0.01f) + (radius - rr);
    static u32 logged = 0;
    // net375: в воздухе - верх капсулы на месте. Сдвиг ног - разница высот капсул (ноги - начало
    // капсулы Jolt): присел - ноги вверх на ~0.6 м (новая капсула внутри прежней - место есть
    // всегда), встал - вниз (проверка: под ногами может быть уступ - тогда не встаёт так).
    float shift = 0.f;
    Fvector feet{};
    if (keep_top)
    {
        const float top_old = 2.f * j.half_now + 2.f * j.radius_now + ph::character_top_cut(m_radius);
        const float top_new = 2.f * half + 2.f * rr + ph::character_top_cut(radius);
        shift = top_old - top_new;
        feet = j.cv->position();
        j.cv->set_position(Fvector().set(feet.x, feet.y + shift, feet.z));
    }
    const bool fits = j.cv->set_capsule(rr, half, keep_top && shift > 0.f);
    if (fits)
        j.radius_now = rr;
    if (keep_top)
    {
        if (!fits)
            j.cv->set_position(feet);
        else if (_abs(shift) > EPS_L)
        {
            // тело ODE - за капсулой, иначе следующий шаг примет сдвиг за толчок (коррекцию)
            const Fvector body = BodyPosition();
            SetBodyPos(Fvector().set(body.x, body.y + shift, body.z));
            j.body_target.y += shift;
            // net675: и точки сглаживания положения (IPosition - между двумя шагами физики): без сдвига они до
            // следующего шага давали прежнюю высоту, а сдвиг камеры (smooth_box) уже стоял - глаз на кадр-два уходил
            // на 0,6 м («камера дёргается» в прыжке с приседом, net673-674 не помогли)
            for (u16 i = 0; i < CPHInterpolation::PH_INTERPOLATION_POINTS; ++i)
            {
                Fvector ip;
                m_body_interpolation.GetPosition(ip, i);
                ip.y += shift;
                m_body_interpolation.SetPosition(ip, i);
            }
            // камера (IPosition) - на прежней высоте, догоняет за ph_mv_smooth
            // net674: свой сдвиг, гаснет как высота камеры игры (ik_cam_shift_interpolation 4/с): глаз на месте. Было -
            // в общий сдвиг ступеньки (0,06 с): ноги +0,6 м, сдвиг гас за доли секунды, а камера приседа опускалась
            // за 0,25 с - глаз подскакивал и опускался («мерцание» в прыжке с приседом)
            j.smooth_box = std::clamp(j.smooth_box - shift, -0.8f, 0.8f);
        }
    }
    if (logged < 16)
    {
        ++logged;
        Msg("~ [ph] actor box jolt: height %.2f m%s -> %s (feet %+.2f m)", sizes.y, keep_top ? " in air" : "",
            fits ? "fits" : "blocked", fits ? shift : 0.f);
    }
    return fits ? 1 : 0;
}

void CPHActorCharacter::SetApplyGravity(BOOL flag)
{
    m_apply_gravity = !!flag;
    inherited::SetApplyGravity(flag);
    if (m_jolt && m_jolt->active) // тело ведёт Jolt; гравитация вернётся при выходе
        SetBodyGravity(false); // net324
}

void CPHActorCharacter::OnJoltWorldDestroy()
{
    if (!m_jolt)
        return;
    if (m_jolt->active && b_exist)
        JoltLeave();
    m_jolt->cv.reset();
    m_jolt->active = false;
}
