#pragma once
#include "MosquitoBald.h"

class CZoneCampfire : public CMosquitoBald, public ICampfire // net1217
{
    typedef CMosquitoBald inherited;

protected:
    CParticlesObject* m_pEnablingParticles{};
    CParticlesObject* m_pDisabledParticles{};
    ref_sound m_disabled_sound;
    bool m_turned_on{ true };
    u32 m_turn_time{};

    virtual void PlayIdleParticles(bool bIdleLight = true);
    virtual void StopIdleParticles(bool bIdleLight = true);
    virtual bool AlwaysTheCrow();
    virtual void UpdateWorkload(u32 dt);

public:
    CGameObject& campfire_object() override { return *this; } // net1217
    bool campfire_on() override { return is_on(); }
    void campfire_turn_on() override { turn_on_script(); }
    void campfire_turn_off() override { turn_off_script(); }
    void campfire_gpu_emit() override { gpu_emit(); }
    CZoneCampfire();
    virtual ~CZoneCampfire();
    virtual void Load(LPCSTR section);
    virtual void GoEnabledState();
    virtual void GoDisabledState();

    void turn_on_script();
    void turn_off_script();
    bool is_on();
    virtual void shedule_Update(u32 dt);
    void gpu_emit(); // net731 (B1): огонь, дым, искры и пар - GPU-частицы DG (fx::update_campfires_gpu)
    u32 m_steam_until{}; // net731: погас в дождь - пар до этого времени
};
