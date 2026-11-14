#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1255: экспорт механизмов (xrGameplay)

#include "Engine/xrEngine/PS_instance.h"

extern XRGAMEPLAY_DATA const Fvector zero_vel;

class XRGAMEPLAY_API CParticlesObject : public CPS_Instance
{
    using inherited = CPS_Instance;

    Lock render_lock{};
    u32 dwLastTime;
    void Init(LPCSTR p_name, IRender_Sector::sector_id_t sector_id, BOOL bAutoRemove);
    void UpdateSpatial();

protected:
    bool m_bLooped; //флаг, что система зациклена
    bool m_bStopping; //вызвана функция Stop()

protected:
    u32 mt_dt;

protected:
    virtual ~CParticlesObject();

public:
    CParticlesObject(LPCSTR p_name, BOOL bAutoRemove, bool destroy_on_game_load);

    virtual bool shedule_Needed() { return true; };
    virtual float shedule_Scale() const;
    virtual void shedule_Update(u32 dt);
    void renderable_Render(u32 context_id, IRenderable* root) override;
    void PerformAllTheWork(u32 dt);
    void PerformAllTheWork_mt();

    Fvector& Position() const;
    void SetXFORM(const Fmatrix& m);
    IC Fmatrix& XFORM() { return renderable.xform; }
    void UpdateParent(const Fmatrix& m, const Fvector& vel);

    void play_at_pos(const Fvector& pos, BOOL xform = FALSE);
    virtual void Play(bool bHudMode);
    void Stop(BOOL bDefferedStop = TRUE);
    virtual bool Locked() { return mt_dt; }
    bool IsLooped() { return m_bLooped; }
    bool IsAutoRemove();
    bool IsPlaying();
    void SetAutoRemove(bool auto_remove);

    // net408 (F1 = T3b, doc/fx_plan.md): стадия `particles` - симуляция частиц, которые рисовали (в том числе в
    // тенях) в прошлом кадре, до рендера на главном потоке. renderable_Render только просит и рисует: код частиц
    // больше не идёт из отрисовки и с воркеров теней. Возвращает число систем.
    static u32 UpdateWanted();

private:
    u32 m_wanted_frame{u32(-1)}; // net408: кадр, в котором систему рисовали
    void NoteWanted(); // net408
    void UnregisterWanted(); // net408

public:

    const shared_str Name();

public:
    static CParticlesObject* Create(LPCSTR p_name, BOOL bAutoRemove = TRUE, bool remove_on_game_load = true)
    {
        return xr_new<CParticlesObject>(p_name, bAutoRemove, remove_on_game_load);
    }
    static void Destroy(CParticlesObject*& p)
    {
        if (p)
        {
            p->PSI_destroy();
            p = 0;
        }
    }
};
