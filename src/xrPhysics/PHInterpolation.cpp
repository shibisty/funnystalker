#include "StdAfx.h"
#include "PHInterpolation.h"
#include "PHDynamicData.h"
#include "Physics.h"
#include "MathUtils.h"
#include "ph_valid_ode.h"

extern CPHWorld* ph_world;

CPHInterpolation::CPHInterpolation()
{
    m_body = NULL;

    //	fTimeDelta=0.f;
}

void CPHInterpolation::SetBody(dBodyID body)
{
    if (!body)
        return;
    m_body = body;
    qPositions.fill_in(*((Fvector*)dBodyGetPosition(m_body)));
    const dReal* dQ = dBodyGetQuaternion(m_body);
    Fquaternion fQ;
    fQ.set(-dQ[0], dQ[1], dQ[2], dQ[3]);
    qRotations.fill_in(fQ);
}

void CPHInterpolation::SetPositionSource(const Fvector* pos)
{
    m_body = NULL;
    m_pos_src = pos;
    if (!pos)
        return;
    qPositions.fill_in(*pos);
    Fquaternion fQ;
    fQ.identity();
    qRotations.fill_in(fQ);
}

const Fvector& CPHInterpolation::SourcePosition() const
{
    if (m_pos_src)
        return *m_pos_src;
    return *((const Fvector*)dBodyGetPosition(m_body));
}

void CPHInterpolation::UpdatePositions()
{
    VERIFY(m_body || m_pos_src);
    /// VERIFY2(dV_valid(dBodyGetPosition(m_body)),"invalid body position in update interpolation");
    Fvector p = SourcePosition();
    qPositions.push_back(p);
}

void CPHInterpolation::UpdateRotations()
{
    if (!m_body) // net324: no rotation without an ODE body
        return;
    // VERIFY2(dM_valid(dBodyGetRotation(m_body)),"invalid body rotation in update interpolation");
    const dReal* dQ = dBodyGetQuaternion(m_body);
    Fquaternion fQ;
    fQ.set(-dQ[0], dQ[1], dQ[2], dQ[3]);
    qRotations.push_back(fQ);
}

void CPHInterpolation::InterpolatePosition(Fvector& pos)
{
    // if(!b_udating_positions)
    pos.lerp(qPositions[0], qPositions[1], ph_world->m_frame_time / fixed_step);
    // else
    // pos.lerp(*bkp_pos,bk_pos,ph_world->FrameTime(b_frame_mark)/fixed_step);
}

void CPHInterpolation::InterpolateRotation(Fmatrix& rot)
{
    Fquaternion q;
    float t = ph_world->m_frame_time / fixed_step;
    VERIFY(t >= 0.f && t <= 1.f);
    // if(!b_udating_rotations)
    q.slerp(qRotations[0], qRotations[1], t);
    //	else
    // q.slerp(*bkp_quat,bk_quat,t);
    rot.rotation(q);
}

void CPHInterpolation::ResetPositions()
{
    if (!m_body && !m_pos_src)
        return;
    VERIFY2(m_pos_src || dBodyStateValide(m_body), "Invalid body state");
    Fvector p = SourcePosition();
    qPositions.fill_in(p);
}

void CPHInterpolation::ResetRotations()
{
    if (!m_body) // net324
        return;
    VERIFY2(dBodyStateValide(m_body), "Invalid body state");
    const dReal* dQ = dBodyGetQuaternion(m_body);
    Fquaternion fQ;
    fQ.set(-dQ[0], dQ[1], dQ[2], dQ[3]);
    qRotations.fill_in(fQ);
}

void CPHInterpolation::GetRotation(Fquaternion& q, u16 num)
{
    if (!m_body)
        return;
    q.set(qRotations[num]);
}

void CPHInterpolation::GetPosition(Fvector& p, u16 num)
{
    // net678: и без тела ODE (актёр на Jolt, m_pos_src): раньше выходило сразу - сдвиг точек в TryBoxJolt (net675)
    // не делался, глаз в прыжке с приседом на кадр уходил на 0,6 м вниз (лог 07.10 16:05, кадр 995)
    if (!m_body && !m_pos_src)
        return;
    p.set(qPositions[num]);
}
void CPHInterpolation::SetPosition(const Fvector& p, u16 num)
{
    if (!m_body && !m_pos_src) // net678
        return;
    qPositions[num].set(p);
}

void CPHInterpolation::SetRotation(const Fquaternion& q, u16 num)
{
    if (!m_body)
        return;
    qRotations[num] = q;
}
