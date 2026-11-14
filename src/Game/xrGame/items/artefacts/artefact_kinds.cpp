#include "StdAfx.h"
// net1322-1323 (G4.34-35): активные поведения артефакта (CArtefact::m_af_kind) - тела бывших CBlackGraviArtefact
// (gravi_strike) и CBastArtefact (bast) почти без изменений; Feel::Touch - у объекта поведения, а не у класса
#include "Artefact.h"
#include "Engine/xrEngine/Feel_Touch.h"
#include "Engine/Physics/xrPhysics/PhysicsShell.h"
#include "Engine/Physics/xrPhysics/PhysicsGeomData.h"
#include "Engine/Physics/xrPhysics/IPHWorld.h"
#include "Core/xrCore/cdb/xr_collide_defs.h"
#include "objects/base/entity_alive.h"
#include "objects/physics/PhysicsShellHolder.h"
#include "effects/ParticlesObject.h"
#include "physics/character/PHMovementControl.h"
#include "physics/character/CharacterPhysicsSupport.h"
#include "items/explosives/Explosive.h"
#include "entities/clsid_game.h"
#include "xrMessages.h"

class af_active final : public Feel::Touch
{
public:
    explicit af_active(CArtefact& owner) : af(owner) {}

    CArtefact& af;
    float impulse_threshold{10.f};
    float radius{10.f};
    float strike_impulse{50.f};
    bool strike{};
    shared_str particle;

    // gravi_strike
    xr_vector<CPhysicsShellHolder*> objects;
    collide::rq_results rq_storage;

    // bast
    float energy{};
    float energy_max{};
    float energy_decrease{1.1f};
    xr_vector<CEntityAlive*> alive;
    CEntityAlive* hited{};
    CEntityAlive* attacking{};

    bool feel_touch_contact(IGameObject* O) override
    {
        if (af.m_af_kind == CArtefact::af_kind::bast)
        {
            CEntityAlive* EA = smart_cast<CEntityAlive*>(O);
            return EA && EA->g_Alive();
        }
        return smart_cast<CGameObject*>(O) != nullptr;
    }
    void feel_touch_new(IGameObject* O) override
    {
        if (af.m_af_kind == CArtefact::af_kind::bast)
        {
            CEntityAlive* EA = smart_cast<CEntityAlive*>(O);
            if (EA && EA->g_Alive())
                alive.push_back(EA);
            return;
        }
        CPhysicsShellHolder* obj = smart_cast<CPhysicsShellHolder*>(O);
        if (obj && !smart_cast<CArtefact*>(O))
            objects.push_back(obj);
    }
    void feel_touch_delete(IGameObject* O) override
    {
        if (af.m_af_kind == CArtefact::af_kind::bast)
        {
            if (CEntityAlive* EA = smart_cast<CEntityAlive*>(O))
            {
                auto it = std::find(alive.begin(), alive.end(), EA);
                if (it != alive.end())
                    alive.erase(it);
            }
            return;
        }
        CPhysicsShellHolder* obj = smart_cast<CPhysicsShellHolder*>(O);
        if (obj && !smart_cast<CArtefact*>(O))
        {
            auto it = std::find(objects.begin(), objects.end(), obj);
            if (it != objects.end())
                objects.erase(it);
        }
    }
    void relcase(IGameObject* O)
    {
        objects.erase(std::remove(objects.begin(), objects.end(), smart_cast<CPhysicsShellHolder*>(O)), objects.end());
        CEntityAlive* EA = smart_cast<CEntityAlive*>(O);
        if (!EA)
            return;
        alive.erase(std::remove(alive.begin(), alive.end(), EA), alive.end());
        if (hited == EA)
            hited = nullptr;
        if (attacking == EA)
            attacking = nullptr;
    }
    void reset_bast()
    {
        strike = false;
        attacking = nullptr;
        hited = nullptr;
        alive.clear();
    }
    void play_particle(const Fmatrix& xform)
    {
        CParticlesObject* pg = CParticlesObject::Create(particle.c_str(), TRUE);
        Fvector vel;
        vel.set(0, 0, 0);
        pg->UpdateParent(xform, vel);
        pg->Play(false);
    }
};

void CArtefact::load_af_kind(LPCSTR section)
{
    if (pSettings->line_exist(section, "af_kind"))
    {
        pcstr k = pSettings->r_string(section, "af_kind");
        m_af_kind = !xr_strcmp(k, "gravi_strike") ? af_kind::gravi_strike : !xr_strcmp(k, "bast") ? af_kind::bast :
                                                                                                     af_kind::plain;
    }
    else if (CLS_ID == CLSID_AF_BLACK_GRAVI || CLS_ID == CLSID_AF_NEEDLES)
        m_af_kind = af_kind::gravi_strike;
    else if (CLS_ID == CLSID_AF_BAST)
        m_af_kind = af_kind::bast;
    else
        m_af_kind = af_kind::plain;
    if (m_af_kind == af_kind::plain)
        return;
    if (!m_active)
        m_active = xr_new<af_active>(*this);
    af_active& A = *m_active;
    A.impulse_threshold = pSettings->r_float(section, "impulse_threshold");
    A.radius = pSettings->r_float(section, "radius");
    A.strike_impulse = pSettings->r_float(section, "strike_impulse");
    A.particle = pSettings->r_string(section, "particle");
    if (m_af_kind == af_kind::bast)
    {
        A.energy_max = pSettings->r_float(section, "energy_max");
        A.energy_decrease = pSettings->r_float(section, "energy_decrease_speed");
    }
}

void CArtefact::destroy_af_kind() { xr_delete(m_active); }

// бывшие CBlackGraviArtefact::net_Spawn (частицы «галантина» на месте) и CBastArtefact::net_Spawn (сброс)
void CArtefact::af_kind_spawn()
{
    if (!m_active)
        return;
    if (m_af_kind == af_kind::bast)
    {
        m_active->reset_bast();
        return;
    }
    CParticlesObject* pg = CParticlesObject::Create("anomaly" DELIMITER "galantine", FALSE);
    Fmatrix pos;
    pos.scale(0.7f, 0.7f, 0.7f);
    pos.translate_over(XFORM().c);
    Fvector vel;
    vel.set(0, 0, 0);
    pg->UpdateParent(pos, vel);
    pg->Play(false);
}

void CArtefact::af_kind_destroy()
{
    if (m_active && m_af_kind == af_kind::bast)
        m_active->reset_bast();
}

void CArtefact::af_kind_shedule()
{
    if (!m_active || m_af_kind != af_kind::bast)
        return;
    Fvector P;
    P.set(Position());
    m_active->feel_touch_update(P, m_active->radius);
}

void CArtefact::net_Relcase(IGameObject* O)
{
    inherited::net_Relcase(O);
    if (m_active)
        m_active->relcase(O);
}

void CArtefact::Hit(SHit* pHDS)
{
    if (!m_active)
    {
        inherited::Hit(pHDS);
        return;
    }
    af_active& A = *m_active;
    SHit HDS = *pHDS;
    if (m_af_kind == af_kind::gravi_strike && HDS.impulse > A.impulse_threshold)
    {
        A.strike = true;
        HDS.impulse = 0; // чтоб выстрел не повлиял на траекторию полёта артефакта
    }
    else if (m_af_kind == af_kind::bast && HDS.impulse > A.impulse_threshold && !A.alive.empty())
    {
        A.strike = true;
        A.attacking = A.hited = nullptr;
        A.energy = std::min(A.energy + A.strike_impulse * HDS.impulse, A.energy_max);
        HDS.impulse = 0;
    }
    inherited::Hit(&HDS);
}

// бывший CBastArtefact::Useful - поднять можно только в спокойном состоянии
bool CArtefact::Useful() const
{
    if (m_active && m_af_kind == af_kind::bast && m_active->energy > 0)
        return false;
    return inherited::Useful();
}

bool CArtefact::af_attacking() const { return m_active && m_active->attacking; }

void CArtefact::af_bast_collision(CEntityAlive* pEntityAlive)
{
    if (!m_active || !pEntityAlive || !pEntityAlive->g_Alive())
        return;
    m_active->attacking = nullptr;
    m_active->hited = pEntityAlive;
    m_active->strike = true;
}

namespace
{
// бывший CBastArtefact::ObjectContactCallback - столкновение «мочалки» с живым
void bast_contact_callback(bool&, bool, ph::Contact& c, SGameMtl*, SGameMtl*)
{
    ph::GeomData* d1 = c.data1();
    ph::GeomData* d2 = c.data2();
    if (!d1 || !d2)
        return;
    CArtefact* af = smart_cast<CArtefact*>(d1->ph_ref_object);
    if (!af || af->m_af_kind != CArtefact::af_kind::bast)
        af = smart_cast<CArtefact*>(d2->ph_ref_object);
    if (!af || af->m_af_kind != CArtefact::af_kind::bast || !af->af_attacking())
        return;
    CEntityAlive* EA = smart_cast<CEntityAlive*>(d1->ph_ref_object);
    if (!EA)
        EA = smart_cast<CEntityAlive*>(d2->ph_ref_object);
    af->af_bast_collision(EA);
}
} // namespace

void CArtefact::setup_physic_shell()
{
    inherited::setup_physic_shell();
    if (m_af_kind != af_kind::bast || !m_pPhysicsShell)
        return;
    m_pPhysicsShell->set_PhysicsRefObject(this);
    ph_contact_callback_after_step(bast_contact_callback); // net402 (T2): после шага Jolt
    m_pPhysicsShell->set_ObjectContactCallback(bast_contact_callback);
    m_pPhysicsShell->set_ContactCallback(nullptr);
}

void CArtefact::af_kind_update_cl()
{
    if (!m_active)
        return;
    af_active& A = *m_active;
    if (m_af_kind == af_kind::gravi_strike)
    {
        // бывший CBlackGraviArtefact::UpdateCLChild + GraviStrike: удар считается, но хиты не уходят - список
        // костей в оригинале не заполнялся никогда (оставлено как было: видимый эффект - только частицы)
        if (getVisible() && m_pPhysicsShell && A.strike)
        {
            Fvector P;
            P.set(Position());
            A.feel_touch_update(P, A.radius);
            A.rq_storage.r_clear();
            for (CPhysicsShellHolder* obj : A.objects)
            {
                Fvector object_pos;
                if (obj->Visual())
                    obj->Center(object_pos);
                else
                    object_pos.set(obj->Position());
                Fvector strike_dir;
                strike_dir.sub(object_pos, Position());
                const float distance = strike_dir.magnitude();
                float impulse = 100.f * A.strike_impulse * (1.f - (distance / A.radius) * (distance / A.radius));
                if (impulse > .001f)
                    impulse *= CExplosive::ExplosionEffect(A.rq_storage, nullptr, obj, Position(), A.radius);
            }
            A.play_particle(XFORM());
            A.strike = false;
        }
        return;
    }
    // bast - бывший CBastArtefact::UpdateCLChild
    if (A.energy > 0)
        A.energy -= A.energy_decrease * Device.fTimeDelta;
    if (!getVisible() || !m_pPhysicsShell)
        return;
    if (A.strike && !A.alive.empty() && !A.attacking)
    {
        CEntityAlive* target = A.alive.front();
        if (A.alive.size() > 1)
        {
            do
                target = A.alive[::Random.randI(A.alive.size())];
            while (target == A.hited);
        }
        A.attacking = target;
    }
    if (A.attacking)
    {
        if (A.attacking->g_Alive() && A.energy > A.strike_impulse)
        {
            A.energy -= A.strike_impulse;
            Fvector dir;
            A.attacking->Center(dir);
            dir.sub(Position());
            dir.y += ::Random.randF(-0.05f, 0.5f);
            m_pPhysicsShell->applyImpulse(dir, A.strike_impulse * Device.fTimeDelta * m_pPhysicsShell->getMass());
        }
        else
        {
            A.attacking = nullptr;
            A.strike = false;
        }
    }
    if (A.energy > 0 && ::Random.randF(0.f, 1.0f) < (A.energy / (A.strike_impulse * 100.f)))
        A.play_particle(XFORM());
}
