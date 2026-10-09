#include "StdAfx.h"
#include "PHInterpolation.h"
#include "Physics.h"
#include "MathUtils.h"

extern CPHWorld* ph_world;

// net743 (P9.4d): источник положения - только поле (тела ODE нет); поворотов у источника нет
CPHInterpolation::CPHInterpolation() {}

void CPHInterpolation::SetPositionSource(const Fvector* pos)
{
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
    VERIFY(m_pos_src);
    return *m_pos_src;
}

void CPHInterpolation::UpdatePositions()
{
    VERIFY(m_pos_src);
    /// VERIFY2(dV_valid(dBodyGetPosition(m_body)),"invalid body position in update interpolation");
    Fvector p = SourcePosition();
    qPositions.push_back(p);
}

void CPHInterpolation::UpdateRotations()
{
    // net324: no rotation without an ODE body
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
    if (!m_pos_src)
        return;
    Fvector p = SourcePosition();
    qPositions.fill_in(p);
}

void CPHInterpolation::ResetRotations()
{
    // net324: поворотов без тела ODE нет
}

void CPHInterpolation::GetRotation(Fquaternion& q, u16 num)
{
    (void)q;
    (void)num; // net324: поворотов без тела ODE нет
}

void CPHInterpolation::GetPosition(Fvector& p, u16 num)
{
    // net678: и без тела ODE (актёр на Jolt, m_pos_src): раньше выходило сразу - сдвиг точек в TryBoxJolt (net675)
    // не делался, глаз в прыжке с приседом на кадр уходил на 0,6 м вниз (лог 07.10 16:05, кадр 995)
    if (!m_pos_src)
        return;
    p.set(qPositions[num]);
}
void CPHInterpolation::SetPosition(const Fvector& p, u16 num)
{
    if (!m_pos_src) // net678
        return;
    qPositions[num].set(p);
}

void CPHInterpolation::SetRotation(const Fquaternion& q, u16 num)
{
    (void)q;
    (void)num; // net324
}
