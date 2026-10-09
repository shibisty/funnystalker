// Математика в раскладке движка.
//
// Здесь намеренно повторены Fmatrix/Fquaternion из xrCore, а не взяты готовые:
// библиотека не должна зависеть от xrCore.dll, иначе просмотрщик не откроется
// раньше игры. Но раскладка и порядок умножения скопированы дословно - любое
// "улучшение" здесь разъедется со скелетом, который писал движок.
//
// Матрица - строчная: строки 0..2 это базисные векторы i/j/k, строка 3 - перенос.
// Точка умножается слева: p' = p * M (см. transform_tiny, копия Fmatrix::transform_tiny).

#pragma once

#include <cmath>

namespace xrp
{

struct vec2
{
    float x, y;
};

struct vec3
{
    float x, y, z;

    void set(float _x, float _y, float _z) { x = _x; y = _y; z = _z; }
    void add(const vec3& v) { x += v.x; y += v.y; z += v.z; }
    void mul(float s) { x *= s; y *= s; z *= s; }
    void lerp(const vec3& a, const vec3& b, float t)
    {
        x = a.x + (b.x - a.x) * t;
        y = a.y + (b.y - a.y) * t;
        z = a.z + (b.z - a.z) * t;
    }
    float magnitude() const { return std::sqrt(x * x + y * y + z * z); }
    void normalize_safe()
    {
        const float m = magnitude();
        if (m > 1e-8f)
        {
            const float im = 1.f / m;
            x *= im; y *= im; z *= im;
        }
    }
};

struct quat
{
    float x, y, z, w;

    // Копия Fquaternion::slerp: тот же выбор короткой дуги и тот же порог
    // вырождения. Отличие дало бы другой поворот на стыке кадров.
    void slerp(const quat& q0, const quat& q1, float t)
    {
        float scale0, scale1, sign;
        float cosom = q0.w * q1.w + q0.x * q1.x + q0.y * q1.y + q0.z * q1.z;

        if (cosom < 0.f)
        {
            cosom = -cosom;
            sign = -1.f;
        }
        else
            sign = 1.f;

        if ((1.f - cosom) > 1.192092896e-07f)
        {
            if (cosom > 1.f)
                cosom = 1.f;
            const float omega = std::acos(cosom);
            const float i_sinom = 1.f / std::sin(omega);
            const float t_omega = t * omega;
            scale0 = std::sin(omega - t_omega) * i_sinom;
            scale1 = std::sin(t_omega) * i_sinom;
        }
        else
        {
            scale0 = 1.f - t;
            scale1 = t;
        }
        scale1 *= sign;

        x = scale0 * q0.x + scale1 * q1.x;
        y = scale0 * q0.y + scale1 * q1.y;
        z = scale0 * q0.z + scale1 * q1.z;
        w = scale0 * q0.w + scale1 * q1.w;
    }
};

struct mat
{
    union
    {
        float m[4][4];
        struct
        {
            float _11, _12, _13, _14;
            float _21, _22, _23, _24;
            float _31, _32, _33, _34;
            float _41, _42, _43, _44;
        };
    };

    void identity()
    {
        _11 = 1; _12 = 0; _13 = 0; _14 = 0;
        _21 = 0; _22 = 1; _23 = 0; _24 = 0;
        _31 = 0; _32 = 0; _33 = 1; _34 = 0;
        _41 = 0; _42 = 0; _43 = 0; _44 = 1;
    }

    // Fmatrix::mk_xform
    void mk_xform(const quat& q, const vec3& v)
    {
        const float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
        const float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
        const float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;

        _11 = 1 - 2 * (yy + zz); _12 = 2 * (xy - wz);     _13 = 2 * (xz + wy);     _14 = 0;
        _21 = 2 * (xy + wz);     _22 = 1 - 2 * (xx + zz); _23 = 2 * (yz - wx);     _24 = 0;
        _31 = 2 * (xz - wy);     _32 = 2 * (yz + wx);     _33 = 1 - 2 * (xx + yy); _34 = 0;
        _41 = v.x; _42 = v.y; _43 = v.z; _44 = 1;
    }

    // Fmatrix::setHPB
    void setHPB(float h, float p, float b)
    {
        const float sh = std::sin(h), ch = std::cos(h);
        const float sp = std::sin(p), cp = std::cos(p);
        const float sb = std::sin(b), cb = std::cos(b);
        const float cc = ch * cb, cs = ch * sb, sc = sh * cb, ss = sh * sb;

        _11 = cc - sp * ss; _12 = -cp * sb; _13 = sp * cs + sc; _14 = 0;
        _21 = sp * sc + cs; _22 = cp * cb;  _23 = ss - sp * cc; _24 = 0;
        _31 = -cp * sh;     _32 = sp;       _33 = cp * ch;      _34 = 0;
        _41 = 0; _42 = 0; _43 = 0; _44 = 1;
    }

    // Fmatrix::setXYZi - именно этот порядок читает bind_transform в OGF_S_IKDATA.
    void setXYZi(const vec3& xyz) { setHPB(-xyz.y, -xyz.x, -xyz.z); }

    void translate_over(const vec3& v) { _41 = v.x; _42 = v.y; _43 = v.z; }

    // Fmatrix::mul_43: this = A * B, B применяется первой.
    void mul_43(const mat& A, const mat& B)
    {
        m[0][0] = A.m[0][0] * B.m[0][0] + A.m[1][0] * B.m[0][1] + A.m[2][0] * B.m[0][2];
        m[0][1] = A.m[0][1] * B.m[0][0] + A.m[1][1] * B.m[0][1] + A.m[2][1] * B.m[0][2];
        m[0][2] = A.m[0][2] * B.m[0][0] + A.m[1][2] * B.m[0][1] + A.m[2][2] * B.m[0][2];
        m[0][3] = 0;

        m[1][0] = A.m[0][0] * B.m[1][0] + A.m[1][0] * B.m[1][1] + A.m[2][0] * B.m[1][2];
        m[1][1] = A.m[0][1] * B.m[1][0] + A.m[1][1] * B.m[1][1] + A.m[2][1] * B.m[1][2];
        m[1][2] = A.m[0][2] * B.m[1][0] + A.m[1][2] * B.m[1][1] + A.m[2][2] * B.m[1][2];
        m[1][3] = 0;

        m[2][0] = A.m[0][0] * B.m[2][0] + A.m[1][0] * B.m[2][1] + A.m[2][0] * B.m[2][2];
        m[2][1] = A.m[0][1] * B.m[2][0] + A.m[1][1] * B.m[2][1] + A.m[2][1] * B.m[2][2];
        m[2][2] = A.m[0][2] * B.m[2][0] + A.m[1][2] * B.m[2][1] + A.m[2][2] * B.m[2][2];
        m[2][3] = 0;

        m[3][0] = A.m[0][0] * B.m[3][0] + A.m[1][0] * B.m[3][1] + A.m[2][0] * B.m[3][2] + A.m[3][0];
        m[3][1] = A.m[0][1] * B.m[3][0] + A.m[1][1] * B.m[3][1] + A.m[2][1] * B.m[3][2] + A.m[3][1];
        m[3][2] = A.m[0][2] * B.m[3][0] + A.m[1][2] * B.m[3][1] + A.m[2][2] * B.m[3][2] + A.m[3][2];
        m[3][3] = 1;
    }

    // Fmatrix::invert - обращение 4x3, а не 4x4. Вырожденную матрицу заменяем
    // единичной вместо падения: в просмотрщике кривая кость не повод убивать окно.
    bool invert(const mat& a)
    {
        float det = a._11 * (a._22 * a._33 - a._23 * a._32) -
                    a._12 * (a._21 * a._33 - a._23 * a._31) +
                    a._13 * (a._21 * a._32 - a._22 * a._31);
        if (std::fabs(det) < 1e-12f)
        {
            identity();
            return false;
        }
        det = 1.f / det;

        _11 =  det * (a._22 * a._33 - a._23 * a._32);
        _12 = -det * (a._12 * a._33 - a._13 * a._32);
        _13 =  det * (a._12 * a._23 - a._13 * a._22);
        _14 = 0.f;

        _21 = -det * (a._21 * a._33 - a._23 * a._31);
        _22 =  det * (a._11 * a._33 - a._13 * a._31);
        _23 = -det * (a._11 * a._23 - a._13 * a._21);
        _24 = 0.f;

        _31 =  det * (a._21 * a._32 - a._22 * a._31);
        _32 = -det * (a._11 * a._32 - a._12 * a._31);
        _33 =  det * (a._11 * a._22 - a._12 * a._21);
        _34 = 0.f;

        _41 = -(a._41 * _11 + a._42 * _21 + a._43 * _31);
        _42 = -(a._41 * _12 + a._42 * _22 + a._43 * _32);
        _43 = -(a._41 * _13 + a._42 * _23 + a._43 * _33);
        _44 = 1.f;
        return true;
    }

    void transform_tiny(vec3& dst, const vec3& v) const
    {
        dst.x = v.x * _11 + v.y * _21 + v.z * _31 + _41;
        dst.y = v.x * _12 + v.y * _22 + v.z * _32 + _42;
        dst.z = v.x * _13 + v.y * _23 + v.z * _33 + _43;
    }

    void transform_dir(vec3& dst, const vec3& v) const
    {
        dst.x = v.x * _11 + v.y * _21 + v.z * _31;
        dst.y = v.x * _12 + v.y * _22 + v.z * _32;
        dst.z = v.x * _13 + v.y * _23 + v.z * _33;
    }
};

} // namespace xrp
