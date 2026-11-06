#include "StdAfx.h"
#include "objects/physics/PhysicsShellHolder.h"
#include "telekinetic_object.h"
#include "Engine/Physics/xrPhysics/PhysicsShell.h"
#include "Engine/Physics/xrPhysics/MathUtils.h"
#include "level/Level.h"
#include "objects/base/GameObject.h"

#define KEEP_IMPULSE_UPDATE 200

// net299 (P5): замер телекинеза на Jolt (предметы - тела Jolt): поднят ли, как брошен, долетел ли.
// Первые строки за процесс
static u32 tele_logged = 0;
static bool tele_log() { return tele_logged < 48 && ++tele_logged; }
#define FIRE_TIME 3000
#define RAISE_MAX_TIME 5000

CTelekineticObject::CTelekineticObject()
{
    state = TS_None;
    object = 0;
    telekinesis = 0;
    m_rotate = false;
}

CTelekineticObject::~CTelekineticObject() {}
bool CTelekineticObject::init(CTelekinesis* tele, CPhysicsShellHolder* obj, float s, float h, u32 ttk, bool rot)
{
    if (!can_activate(obj))
        return false;

    // state				= TS_Raise;
    switch_state(TS_Raise);
    object = obj;

    target_height = obj->Position().y + h;

    time_keep_started = 0;
    time_keep_updated = 0;
    time_to_keep = ttk;

    strength = s;

    time_fire_started = 0;
    // time_raise_started	= Device.dwTimeGlobal;

    m_rotate = rot;

    if (object->m_pPhysicsShell)
        object->m_pPhysicsShell->set_ApplyByGravity(FALSE);

    m_raise_from = obj->Position();
    // net317: оболочки может не быть - живой персонаж в «мясорубке» (CMincer) (net299 падал здесь)
    if (tele_log())
        DiagMsg("~ [ph] tele raise [%s] mass %.1f, elements %u, strength %.2f, height +%.1f", obj->cName().c_str(),
            obj->m_pPhysicsShell ? obj->m_pPhysicsShell->getMass() : 0.f,
            obj->m_pPhysicsShell ? obj->m_pPhysicsShell->get_ElementsNumber() : 0u, s, h);
    return true;
}

void CTelekineticObject::set_sound(const ref_sound& snd_hold, const ref_sound& snd_throw)
{
    sound_hold.clone(snd_hold, st_Effect, sg_SourceType);
    sound_throw.clone(snd_throw, st_Effect, sg_SourceType);
}

void CTelekineticObject::raise_update()
{
    if (check_height() || check_raise_time_out())
        prepare_keep(); // начать удержание предмета
    // else if (check_raise_time_out()) release();
    else
    {
        if (m_rotate)
            rotate();
    }
}
void CTelekineticObject::keep_update()
{
    if (time_keep_elapsed())
        release();
}
void CTelekineticObject::fire_update()
{
    if (time_fire_elapsed())
    {
        if (object && tele_log())
            DiagMsg("~ [ph] tele fire end [%s] flew %.1f m, %.1f m from target", object->cName().c_str(),
                object->Position().distance_to(m_fire_from), object->Position().distance_to(m_fire_target));
        release();
    }
}
void CTelekineticObject::update_state()
{
    switch (get_state())
    {
    case TS_Raise: raise_update(); break;
    case TS_Keep: keep_update(); break;
    case TS_Fire: fire_update(); break;
    case TS_None: break;
    }
}

void CTelekineticObject::switch_state(ETelekineticState new_state)
{
    u32 time = Device.dwTimeGlobal;

    switch (new_state)
    {
    case TS_Raise: time_raise_started = time; break;
    case TS_Keep: time_keep_started = time; break;
    case TS_Fire: time_fire_started = time; break;
    case TS_None: break;
    }
    state = new_state;
}
void CTelekineticObject::raise(float step)
{
    if (!object || !object->m_pPhysicsShell || !object->m_pPhysicsShell->isActive())
        return;

    step *= strength;

    Fvector dir;
    dir.set(0.f, 1.0f, 0.f);

    float elem_size = float(object->m_pPhysicsShell->Elements().size());
    dir.mul(elem_size * elem_size * strength);

    if (OnServer())
        (object->m_pPhysicsShell->get_ElementByStoreOrder(0))->applyGravityAccel(dir);

    update_hold_sound();
}

void CTelekineticObject::prepare_keep()
{
    // time_keep_started	= Device.dwTimeGlobal;
    // state				= TS_Keep;
    switch_state(TS_Keep);
    time_keep_updated = 0;
    if (object && tele_log())
        DiagMsg("~ [ph] tele keep [%s] rose %.2f m in %u ms", object->cName().c_str(), object->Position().y - m_raise_from.y,
            Device.dwTimeGlobal - time_raise_started);
}

bool CTelekineticObject::time_keep_elapsed()
{
    if (time_keep_started + time_to_keep < Device.dwTimeGlobal)
        return true;
    return false;
}

bool CTelekineticObject::time_fire_elapsed()
{
    if (time_fire_started + FIRE_TIME < Device.dwTimeGlobal)
        return true;
    return false;
}

void CTelekineticObject::keep()
{
    // проверить время последнего обновления
    // if (time_keep_updated + KEEP_IMPULSE_UPDATE > Device.dwTimeGlobal) return;

    if (!object || !object->m_pPhysicsShell || !object->m_pPhysicsShell->isActive())
        return;

    // проверить высоту
    float cur_h = object->Position().y;

    // установить dir в соответствие с текущей высотой
    Fvector dir;
    if (cur_h > target_height + 0.6f)
        dir.set(0.f, -1.0f, 0.f);
    else if (cur_h < target_height + 0.6f)
        dir.set(0.f, 1.0f, 0.f);
    else
    {
        dir.set(Random.randF(-1.0f, 1.0f), Random.randF(-1.0f, 1.0f), Random.randF(-1.0f, 1.0f));
        dir.normalize_safe();
    }

    // float elem_size = float(object->m_pPhysicsShell->Elements().size());
    dir.mul(5.0f);

    if (OnServer())
        (object->m_pPhysicsShell->get_ElementByStoreOrder(0))->applyGravityAccel(dir);

    // установить время последнего обновления
    time_keep_updated = Device.dwTimeGlobal;

    update_hold_sound();
}

void CTelekineticObject::release()
{
    if (!object || !object->m_pPhysicsShell || !object->m_pPhysicsShell->isActive())
        return;

    Fvector dir_inv;
    dir_inv.set(0.f, -1.0f, 0.f);

    // включить гравитацию
    object->m_pPhysicsShell->set_ApplyByGravity(TRUE);
    if (OnServer())
    {
        // приложить небольшую силу для того, чтобы объект начал падать
        object->m_pPhysicsShell->applyImpulse(dir_inv, 0.5f * object->m_pPhysicsShell->getMass());
    }
    // state = TS_None;
    switch_state(TS_None);
}

void CTelekineticObject::fire_t(const Fvector& target, float time)
{
    switch_state(TS_Fire);
    // time_fire_started	= Device.dwTimeGlobal;

    if (!object || !object->m_pPhysicsShell || !object->m_pPhysicsShell->isActive())
        return;

    // включить гравитацию
    object->m_pPhysicsShell->set_ApplyByGravity(TRUE);

    Fvector transference;
    transference.sub(target, object->Position());
    TransferenceToThrowVel(transference, time, object->EffectiveGravity());
    object->m_pPhysicsShell->set_LinearVel(transference);
    m_fire_from = object->Position();
    m_fire_target = target;
    if (tele_log())
    {
        Fvector v;
        object->m_pPhysicsShell->get_LinearVel(v);
        DiagMsg("~ [ph] tele fire [%s] %.1f m in %.2f s: speed %.1f (asked %.1f)", object->cName().c_str(),
            m_fire_from.distance_to(target), time, v.magnitude(), transference.magnitude());
    }

    if (sound_throw._handle())
        sound_throw.play_at_pos(object, object->Position());

    if (sound_hold._handle() && sound_hold._feedback())
        sound_hold.stop();
}
void CTelekineticObject::fire(const Fvector& target, float power)
{
    // state				= TS_Fire;
    switch_state(TS_Fire);
    // time_fire_started	= Device.dwTimeGlobal;

    if (!object || !object->m_pPhysicsShell || !object->m_pPhysicsShell->isActive())
        return;

    // вычислить направление
    Fvector dir;
    dir.sub(target, object->Position());
    dir.normalize();
    m_fire_from = object->Position();
    m_fire_target = target;
    if (tele_log())
        DiagMsg("~ [ph] tele fire [%s] %.1f m, power %.2f", object->cName().c_str(), m_fire_from.distance_to(target), power);

    // включить гравитацию
    object->m_pPhysicsShell->set_ApplyByGravity(TRUE);

    if (OnServer())
    {
        // выполнить бросок
        for (u32 i = 0; i < object->m_pPhysicsShell->get_ElementsNumber(); i++)
            object->m_pPhysicsShell->get_ElementByStoreOrder(u16(i))->applyImpulse(
                dir, power * 20.f * object->m_pPhysicsShell->getMass() / object->m_pPhysicsShell->Elements().size());
    };
};

bool CTelekineticObject::check_height()
{
    if (!object)
        return true;

    return (object->Position().y > target_height);
}
bool CTelekineticObject::check_raise_time_out()
{
    if (time_raise_started + RAISE_MAX_TIME < Device.dwTimeGlobal)
        return true;

    return false;
}

void CTelekineticObject::enable()
{
    if (object->m_pPhysicsShell)
        object->m_pPhysicsShell->Enable();
}

void CTelekineticObject::rotate()
{
    if (!object || !object->m_pPhysicsShell || !object->m_pPhysicsShell->isActive())
        return;

    // вычислить направление
    Fvector dir;
    dir.random_dir();
    dir.normalize();

    if (OnServer())
        object->m_pPhysicsShell->applyImpulse(dir, 2.5f * object->m_pPhysicsShell->getMass());
}

bool CTelekineticObject::can_activate(CPhysicsShellHolder* obj) { return (obj && obj->m_pPhysicsShell); }
void CTelekineticObject::update_hold_sound()
{
    if (!sound_hold._handle())
        return;

    if (sound_hold._feedback())
        sound_hold.set_position(object->Position());
    else
        sound_hold.play_at_pos(object, object->Position());
}
