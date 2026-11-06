#pragma once
#include "Core/xrCore/xrCore_api.h" // net1166: XRCORE_API

// normalize angle (0..2PI)
XRCORE_API float angle_normalize_always(float a);

// normalize angle (0..2PI)
XRCORE_API float angle_normalize(float a);

// -PI .. +PI
XRCORE_API float angle_normalize_signed(float a);

// -PI..PI
XRCORE_API float angle_difference_signed(float a, float b);

// 0..PI
XRCORE_API float angle_difference(float a, float b);

XRCORE_API bool are_ordered(const float value0, const float value1, const float value2);

XRCORE_API bool is_between(const float value, const float left, const float right);

// c=current, t=target, s=speed, dt=dt
XRCORE_API bool angle_lerp(float& c, float t, float s, float dt);

// Just lerp :) expects normalized angles in range [0..2PI)
XRCORE_API float angle_lerp(float A, float B, float f);

XRCORE_API float angle_inertion(float src, float tgt, float speed, float clmp, float dt);

XRCORE_API float angle_inertion_var(float src, float tgt, float min_speed, float max_speed, float clmp, float dt);
