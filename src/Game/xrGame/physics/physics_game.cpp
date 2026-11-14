#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "effects/ParticlesObject.h"
#include "Engine/xrEngine/materials/GameMtlLib.h"
#include "level/Level.h"
#include "Engine/Physics/xrPhysics/PhysicsGeomData.h" // net238: было ExtendedGeom.h (ODE)
#include "PhysicsGamePars.h"

#include "Engine/Physics/xrPhysics/PhysicsExternalCommon.h"
#include "PHSoundPlayer.h"
#include "objects/physics/PhysicsShellHolder.h"
#include "Engine/Physics/xrPhysics/PHCommander.h"
#include "Engine/Physics/xrPhysics/MathUtils.h"
#include "Engine/Physics/xrPhysics/IPHWorld.h"

#include "Engine/Physics/xrPhysics/PHReqComparer.h"
#include "physics_game.h" // net252
#include "objects/base/entity_alive.h"
#include "physics/character/CharacterPhysicsSupport.h"
#include "physics/character/PHMovementControl.h"
#include "Engine/Physics/xrPhysics/DamageSource.h"
#include "Hit.h"
#include "Engine/Physics/xrPhysics/IColisiondamageInfo.h" // net299

#include "Engine/xrEngine/api/render/FactoryPtr.h"
#include "Engine/xrEngine/api/render/WallMarkArray.h"
//#ifdef	DEBUG

//#endif
///////////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////////
static const float PARTICLE_EFFECT_DIST = 70.f;
static const float SOUND_EFFECT_DIST = 70.f;
const float mass_limit =
    10000.f; // some conventional value used as evaluative param (there is no code restriction on mass)
//////////////////////////////////////////////////////////////////////////////////
static const float SQUARE_PARTICLE_EFFECT_DIST = PARTICLE_EFFECT_DIST * PARTICLE_EFFECT_DIST;
static const float SQUARE_SOUND_EFFECT_DIST = SOUND_EFFECT_DIST * SOUND_EFFECT_DIST;
class CPHParticlesPlayCall : public CPHAction
{
    LPCSTR ps_name;

protected:
    // net238: точка и нормаль контакта (было - копия dContactGeom)
    Fvector c_pos;
    Fvector c_normal;

public:
    CPHParticlesPlayCall(const ph::ContactGeom& contact, bool invert_n, LPCSTR psn)
    {
        ps_name = psn;
        c_pos = contact.position();
        c_normal = contact.normal();
        if (invert_n)
            c_normal.invert();
    }
    virtual void run()
    {
        CParticlesObject* ps = CParticlesObject::Create(ps_name, TRUE);

        Fmatrix pos;
        Fvector zero_vel = {0.f, 0.f, 0.f};
        pos.k.set(c_normal);
        Fvector::generate_orthonormal_basis(pos.k, pos.j, pos.i);
        pos.c.set(c_pos);

        ps->UpdateParent(pos, zero_vel);
        g_pGamePersistent->ps_needtoplay.push_back(ps);
    };
    virtual bool obsolete() const { return false; }
};
static const float minimal_plane_distance_between_liquid_particles = 0.2f;
class CPHLiquidParticlesPlayCall : public CPHParticlesPlayCall, public CPHReqComparerV
{
    u32 remove_time;
    bool b_called;

public:
    CPHLiquidParticlesPlayCall(const ph::ContactGeom& contact, bool invert_n, LPCSTR psn)
        : CPHParticlesPlayCall(contact, invert_n, psn), b_called(false)
    {
        static const u32 time_to_call_remove = 3000;
        remove_time = Device.dwTimeGlobal + time_to_call_remove;
    }
    const Fvector& position() const { return c_pos; }
private:
    virtual bool compare(const CPHReqComparerV* v) const { return v->compare(this); }
    virtual void run()
    {
        if (b_called)
            return;
        b_called = true;
        CPHParticlesPlayCall::run();
    }
    virtual bool obsolete() const { return Device.dwTimeGlobal > remove_time; }
};

class CPHLiquidParticlesCondition : public CPHCondition, public CPHReqComparerV
{
private:
    virtual bool compare(const CPHReqComparerV* v) const { return v->compare(this); }
    virtual bool is_true() { return true; }
    virtual bool obsolete() const { return false; }
};
class CPHFindLiquidParticlesComparer : public CPHReqComparerV
{
    Fvector m_position;

public:
    CPHFindLiquidParticlesComparer(const Fvector& position) : m_position(position) {}
private:
    virtual bool compare(const CPHReqComparerV* v) const { return v->compare(this); }
    virtual bool compare(const CPHLiquidParticlesCondition* v) const { return true; }
    virtual bool compare(const CPHLiquidParticlesPlayCall* v) const
    {
        VERIFY(v);

        Fvector disp = Fvector().sub(m_position, v->position());
        return disp.x * disp.x + disp.z * disp.z <
            (minimal_plane_distance_between_liquid_particles * minimal_plane_distance_between_liquid_particles);
    }
};

// class CPHLiquidParticlesComparer :
//	public CPHReqComparerV
//{
//	virtual bool			compare							(const	CPHReqComparerV* v)					const	{return
// v->compare(this);}
//	virtual bool			compare							(const	CPHOnesConditionSelfCmpTrue* v)		const	{return
// true;}
//
//};

class CPHWallMarksCall : public CPHAction
{
    // ref_shader pWallmarkShader;
    wm_shader pWallmarkShader;
    Fvector pos;
    CDB::TRI* T;

public:
    // CPHWallMarksCall(const Fvector &p,CDB::TRI* Tri,ref_shader s)
    CPHWallMarksCall(const Fvector& p, CDB::TRI* Tri, const wm_shader& s)
    {
        pWallmarkShader = s;
        pos.set(p);
        T = Tri;
    }
    virtual void run()
    {
        //добавить отметку на материале
        GEnv.Render->add_StaticWallmark(pWallmarkShader, pos, 0.09f, T, Level().ObjectSpace.GetStaticVerts());
    };
    virtual bool obsolete() const { return false; }
};

static void play_object(ph::GeomData* data, SGameMtlPair* mtl_pair, const ph::ContactGeom* c)
{
    VERIFY(data);
    VERIFY(mtl_pair);
    VERIFY(c);

    auto* phShell = static_cast<CPhysicsShellHolder*>(data->ph_ref_object);
    if (!phShell->m_pPhysicsShell && !phShell->character_physics_support() || phShell->getDestroy())
        return;

    if (CPHSoundPlayer* sp = phShell->ph_sound_player())
        sp->Play(mtl_pair, c->position());
}

template <class Pars>
IC bool play_liquid_particle_criteria(ph::GeomData& data, float vel_cret)
{
    if (vel_cret > Pars::vel_cret_particles)
        return true;

    bool controller = data.is_character(); // net238

    return !controller && vel_cret > Pars::vel_cret_particles / 4.f;

    // return false;
    // if( !data.ph_ref_object || !data.ph_ref_object->ObjectPPhysicsShell() )
    //	return false;
    // if( data.ph_ref_object->ObjectPPhysicsShell()->HasTracedGeoms() )
    //	return false;
}

template <class Pars>
void play_particles(float vel_cret, ph::GeomData* data, const ph::ContactGeom* c, bool b_invert_normal,
    const SGameMtl* static_mtl, LPCSTR ps_name)
{
    VERIFY(c);
    VERIFY(static_mtl);
    bool liquid = !!static_mtl->Flags.test(SGameMtl::flLiquid);

    bool play_liquid = liquid && play_liquid_particle_criteria<Pars>(*data, vel_cret);
    bool play_not_liquid = !liquid && vel_cret > Pars::vel_cret_particles;

    if (play_not_liquid)
        Level().ph_commander().add_call(xr_new<CPHOnesCondition>(), xr_new<CPHParticlesPlayCall>(*c, b_invert_normal, ps_name));
    else if (play_liquid)
    {
        CPHFindLiquidParticlesComparer find(c->position());
        if (!Level().ph_commander().has_call(&find, &find))
            Level().ph_commander().add_call(
                xr_new<CPHLiquidParticlesCondition>(), xr_new<CPHLiquidParticlesPlayCall>(*c, b_invert_normal, ps_name));
    }
}

// net217: звук удара о статику - не чаще раза в 100 мс на геометрию.
// Прогон 26.09: у клиента мультиплеера два НПС на рабице толкались
// (`ph chars: collided` - сетевые позиции марионеток наезжают друг на друга),
// контакт с полом давал звук удара (у пары human x рабица в библиотеке
// материалов это файлы material\human\step\test_rabica*) на каждом шаге
// физики за каждый контакт - до ~2800 запусков в секунду, все 128 голосов.
static bool collide_sound_allowed(const void* geom)
{
    static xr_unordered_map<const void*, u32> last;
    const u32 now = Device.dwTimeGlobal;
    if (last.size() > 4096)
        last.clear();
    u32& t = last[geom];
    if (t && now - t < 100)
        return false;
    t = now;
    return true;
}

template <class Pars>
void TContactShotMark(CDB::TRI* T, ph::ContactGeom& contact)
{
    const ph::ContactGeom* c = &contact; // net238: было dContactGeom*
    Fvector c_pos = contact.position(); // не const: play_no_feedback берёт Fvector*
    ph::GeomData* data = 0;
    float vel_cret = 0;
    bool b_invert_normal = false;
    if (!ContactShotMarkGetEffectPars(contact, data, vel_cret, b_invert_normal))
        return;
    Fvector to_camera;
    to_camera.sub(c_pos, Device.vCameraPosition);
    float square_cam_dist = to_camera.square_magnitude();
    if (data)
    {
        SGameMtlPair* mtl_pair = GMLib.GetMaterialPairByIndices(T->material, data->material);
        if (mtl_pair)
        {
            if (vel_cret > Pars::vel_cret_wallmark && !mtl_pair->CollideMarks->empty())
            {
                wm_shader WallmarkShader = mtl_pair->CollideMarks->GenerateWallmark();
                Level().ph_commander().add_call(
                    xr_new<CPHOnesCondition>(), xr_new<CPHWallMarksCall>(c_pos, T, WallmarkShader));
            }
            if (square_cam_dist < SQUARE_SOUND_EFFECT_DIST)
            {
                SGameMtl* static_mtl = GMLib.GetMaterialByIdx(T->material);
                VERIFY(static_mtl);
                if (!static_mtl->Flags.test(SGameMtl::flPassable))
                {
                    if (vel_cret > Pars::vel_cret_sound)
                    {
                        if (!mtl_pair->CollideSounds.empty() && collide_sound_allowed(data))
                        {
                            float volume = collide_volume_min +
                                vel_cret * (collide_volume_max - collide_volume_min) /
                                    (_sqrt(mass_limit) * default_l_limit - Pars::vel_cret_sound);
                            ref_sound& randSound =
                                mtl_pair->CollideSounds[Random.randI(mtl_pair->CollideSounds.size())];
                            randSound.play_no_feedback(0, 0, 0, &c_pos, &volume);
                        }
                    }
                }
                else
                {
                    if (data->ph_ref_object && !mtl_pair->CollideSounds.empty())
                    {
                        play_object(data, mtl_pair, c);
                    }
                }
            }
            if (square_cam_dist < SQUARE_PARTICLE_EFFECT_DIST && !mtl_pair->CollideParticles.empty())
            {
                SGameMtl* static_mtl = GMLib.GetMaterialByIdx(T->material);
                VERIFY(static_mtl);
                LPCSTR ps_name = mtl_pair->CollideParticles[::Random.randI(0, mtl_pair->CollideParticles.size())].c_str();
                play_particles<Pars>(vel_cret, data, c, b_invert_normal, static_mtl, ps_name);
            }
        }
    }
}

// net252 (doc/physics_plan.md §2.8): удар предметом Jolt по персонажу. У ODE его считал
// персонаж в контакте (UpdateDynamicDamage) и отдавал игре через CollisionDamageInfo - только
// когда кадр ИИ звал Calculate; здесь - сразу после шага физики. Урон - на сервере, толчок -
// у того, кто ведёт персонажа. Дальше отсюда же - падение и подъём (рэгдолл, P3).
namespace
{
// net299 (P5): данные удара для колбэка броска (ICollisionHitCallback полтергейста): у ODE их даёт
// персонаж (CPHSimpleCharacter::SCollisionDamageInfo), у удара предметом Jolt - этот вид
class ImpactDamageInfo final : public ICollisionDamageInfo
{
public:
    ImpactDamageInfo(IGameObject* who, float speed, const Fvector& dir, const Fvector& pos)
        : m_who(who), m_speed(speed), m_dir(dir), m_pos(pos) {}
    float ContactVelocity() const override { return m_speed; }
    void HitDir(Fvector& dir) const override { dir = m_dir; }
    const Fvector& HitPos() const override { return m_pos; }
    u16 DamageInitiatorID() const override { return m_who ? m_who->ID() : u16(-1); }
    IGameObject* DamageInitiator() const override { return m_who; }
    ALife::EHitType HitType() const override { return ALife::eHitTypeStrike; }
    ICollisionHitCallback* HitCallback() const override { return nullptr; }
    void Reinit() override { m_initiated = false; }
    void SetInitiated() override { m_initiated = true; }
    bool IsInitiated() const override { return m_initiated; }
    bool GetAndResetInitiated() override
    {
        const bool r = m_initiated;
        m_initiated = false;
        return r;
    }

private:
    IGameObject* m_who;
    float m_speed;
    Fvector m_dir, m_pos;
    bool m_initiated{};
};
} // namespace

void CharacterObjectImpact(IPhysicsShellHolder* character, IPhysicsShellHolder* object, float contact_speed,
    const Fvector& position, const Fvector& dir, float impulse)
{
    auto* holder = static_cast<CPhysicsShellHolder*>(character);
    CEntityAlive* ea = smart_cast<CEntityAlive*>(holder);
    if (!ea || !ea->g_Alive() || ea->getDestroy())
        return;
    CCharacterPhysicsSupport* support = ea->character_physics_support();
    CPHMovementControl* mc = support ? support->movement() : nullptr;
    if (!mc || !mc->CharacterExist())
        return;
    auto* thing = static_cast<CPhysicsShellHolder*>(object);
    support->knock_measure("object", ALife::eHitTypePhysicStrike, impulse, thing); // net290
    const bool server = OnServer();
    if ((server || ea->Local()) && impulse > 0.f)
        mc->ApplyImpulse(dir, impulse);
    float lost = mc->CrashHealthLost(contact_speed);
    IGameObject* who = thing;
    if (IDamageSource* ds = thing->cast_IDamageSource())
        if (IGameObject* initiator = Level().Objects.net_Find(ds->Initiator()))
            who = initiator;
    // net299 (P5): брошенное телекинезом (полтергейст: SCollisionHitCallback) - урон решает колбэк броска, как у
    // ODE в CPHMovementControl::Calculate: m_pmt_object_collision_damage при скорости выше половины порога; колбэк
    // снимает себя сам. Без этого удар шёл по общей формуле скорости - бросок в 10 м/с ниже порога 12 не ранил
    bool initiated = false;
    const bool thrown = thing->get_collision_hit_callback() != nullptr;
    if (thrown && server)
    {
        ImpactDamageInfo di(who, contact_speed, dir, position);
        float cs = contact_speed;
        thing->get_collision_hit_callback()->call(ea, mc->MinCrashSpeed(), mc->MaxCrashSpeed(), cs, lost, &di);
        initiated = di.IsInitiated();
    }
    static u32 logged = 0;
    if (logged < 16 || (thrown && logged < 48))
    {
        ++logged;
        DiagMsg("~ [ph] jolt impact%s: [%s] -> [%s] speed %.1f m/s, health %.3f, impulse %.1f", thrown ? " (thrown)" : "",
            thing->cName().c_str(), ea->cName().c_str(), contact_speed, lost, impulse);
    }
    if (!server || lost <= 0.f)
        return;
    Fvector hit_dir = dir;
    SHit hit(lost, hit_dir, who, mc->ContactBone(), position, 0.f, ALife::eHitTypeStrike, 0.f, initiated);
    ea->Hit(&hit);
}

XRGAMEPLAY_DATA ContactCallbackFun* ContactShotMark = &TContactShotMark<EffectPars>;
ContactCallbackFun* CharacterContactShotMark = &TContactShotMark<CharacterEffectPars>;
