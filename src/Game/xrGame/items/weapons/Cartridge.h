#pragma once
// net1222 (G3.1c-14): патрон (параметры баллистики) - данные механизма баллистики (bullet manager, состояние режима);
// вынесен из WeaponAmmo.h без изменений, тела - WeaponAmmo.cpp.

#pragma pack(push, 1)
struct SCartridgeParam
{
    float kDist     = 1.0f;
    float kDisp     = 1.0f;
    float kHit      = 1.0f;
    float kImpulse  = 1.0f;
    float kPierce   = 1.0f;
    float kAP{};
    float kAirRes{};
    int   buckShot  = 1;
    float impair    = 1.0f;
    float fWallmarkSize{};
    u8    u8ColorID{};
};
#pragma pack(pop)

class CCartridge
{
public:
    void Load(LPCSTR section, u8 LocalAmmoType);

    [[nodiscard]] float Weight() const;

    shared_str m_ammoSect;
    enum : u8
    {
        cfTracer         = 1 << 0,
        cfRicochet       = 1 << 1,
        cfCanBeUnlimited = 1 << 2,
        cfExplosive      = 1 << 3,
        cfMagneticBeam   = 1 << 4,
        cf4to1Tracer     = 1 << 5,
    };
    SCartridgeParam param_s;

    u8 m_LocalAmmoType;

    u16 bullet_material_idx{ u16(-1) };
    Flags8 m_flags{ cfTracer | cfRicochet };

};
