//////////////////////////////////////////////////////////////////////
// ShootingObject.cpp:  интерфейс для семейства стреляющих объектов
//						(оружие и осколочные гранаты)
//////////////////////////////////////////////////////////////////////

#include "StdAfx.h"

#include "ShootingObject.h"

#include "effects/ParticlesObject.h"
#include "WeaponAmmo.h"

#include "actor/Actor.h"
#include "game/game_cl_base.h"
#include "level/Level.h"
#include "items/weapons/ballistics/Level_Bullet_Manager.h"
#include "game/game_cl_single.h"

#define HIT_POWER_EPSILON 0.05f
#define WALLMARK_SIZE 0.04f

CShootingObject::CShootingObject()
{
    // fHitPower						= 0.0f;
    m_fire->bullet_speed = 1000.f;

    reinit();
}
CShootingObject::~CShootingObject(void) {}
void CShootingObject::reinit() { m_pFlameParticles = NULL; }
void CShootingObject::Load(LPCSTR section)
{
    if (pSettings->line_exist(section, "light_disabled"))
    {
        m_bLightShotEnabled = !pSettings->r_bool(section, "light_disabled");
    }
    else
        m_bLightShotEnabled = true;

    //время затрачиваемое на выстрел
    m_fire->one_shot_time = pSettings->r_float(section, "rpm");

    //Alundaio: Two-shot burst rpm; used for Abakan/AN-94
    m_fire->mode_shot_time = READ_IF_EXISTS(pSettings, r_float, section, "rpm_mode_2", m_fire->one_shot_time);

    VERIFY(m_fire->one_shot_time > 0.f);
    m_fire->one_shot_time = 60.f / m_fire->one_shot_time;
    m_fire->mode_shot_time = 60.f / m_fire->mode_shot_time;

    //Cycle down RPM after first 2 shots; used for Abakan/AN-94
    if (pSettings->line_exist(section, "cycle_down"))
        bCycleDown = pSettings->r_bool(section, "cycle_down") ? true : false;
    else
        bCycleDown = false;
    //Alundaio: END

    LoadFireParams(section);
    LoadLights(section, "");
    LoadShellParticles(section, "");
    LoadFlameParticles(section, "");

    m_fire->air_resistance_factor = READ_IF_EXISTS(pSettings, r_float, section, "air_resistance_factor", 1.f);
}

void CShootingObject::Light_Create()
{
    // lights
    light_render = GEnv.Render->light_create();
    if (GEnv.Render->GenerationIsR2OrHigher())
        light_render->set_shadow(true);
    else
        light_render->set_shadow(false);
}

void CShootingObject::Light_Destroy() { light_render.destroy(); }
void CShootingObject::LoadFireParams(LPCSTR section)
{
    string32 buffer;
    shared_str s_sHitPower;
    shared_str s_sHitPowerCritical;

    //базовая дисперсия оружия
    m_fire->dispersion_base = deg2rad(pSettings->r_float(section, "fire_dispersion_base"));

    //сила выстрела и его мощьность
    s_sHitPower = pSettings->r_string_wb(section, "hit_power"); //читаем строку силы хита пули оружия
    s_sHitPowerCritical = READ_IF_EXISTS(pSettings, r_string_wb, section, "hit_power_critical", s_sHitPower);
    m_fire->hit_power[egdMaster] =
        (float)atof(_GetItem(s_sHitPower.c_str(), 0, buffer)); //первый параметр - это хит для уровня игры мастер
    m_fire->hit_power_critical[egdMaster] =
        (float)atof(_GetItem(s_sHitPowerCritical.c_str(), 0, buffer)); //первый параметр - это хит для уровня игры мастер

    m_fire->hit_power[egdNovice] = m_fire->hit_power[egdStalker] = m_fire->hit_power[egdVeteran] =
        m_fire->hit_power[egdMaster]; //изначально параметры для других уровней сложности такие же
    m_fire->hit_power_critical[egdNovice] = m_fire->hit_power_critical[egdStalker] = m_fire->hit_power_critical[egdVeteran] =
        m_fire->hit_power_critical[egdMaster]; //изначально параметры для других уровней сложности такие же

    int num_game_diff_param = _GetItemCount(s_sHitPower.c_str()); //узнаём колличество параметров для хитов
    if (num_game_diff_param > 1) //если задан второй параметр хита
    {
        m_fire->hit_power[egdVeteran] = (float)atof(_GetItem(s_sHitPower.c_str(), 1, buffer)); //то вычитываем его для уровня ветерана
    }
    if (num_game_diff_param > 2) //если задан третий параметр хита
    {
        m_fire->hit_power[egdStalker] = (float)atof(_GetItem(s_sHitPower.c_str(), 2, buffer)); //то вычитываем его для уровня сталкера
    }
    if (num_game_diff_param > 3) //если задан четвёртый параметр хита
    {
        m_fire->hit_power[egdNovice] = (float)atof(_GetItem(s_sHitPower.c_str(), 3, buffer)); //то вычитываем его для уровня новичка
    }

    num_game_diff_param = _GetItemCount(s_sHitPowerCritical.c_str()); //узнаём колличество параметров
    if (num_game_diff_param > 1) //если задан второй параметр хита
    {
        m_fire->hit_power_critical[egdVeteran] =
            (float)atof(_GetItem(s_sHitPowerCritical.c_str(), 1, buffer)); //то вычитываем его для уровня ветерана
    }
    if (num_game_diff_param > 2) //если задан третий параметр хита
    {
        m_fire->hit_power_critical[egdStalker] =
            (float)atof(_GetItem(s_sHitPowerCritical.c_str(), 2, buffer)); //то вычитываем его для уровня сталкера
    }
    if (num_game_diff_param > 3) //если задан четвёртый параметр хита
    {
        m_fire->hit_power_critical[egdNovice] =
            (float)atof(_GetItem(s_sHitPowerCritical.c_str(), 3, buffer)); //то вычитываем его для уровня новичка
    }

    m_fire->hit_impulse = pSettings->r_float(section, "hit_impulse");
    //максимальное расстояние полета пули
    m_fire->fire_distance = pSettings->r_float(section, "fire_distance");
    //начальная скорость пули
    m_fire->bullet_speed = pSettings->r_float(section, "bullet_speed");
    m_bUseAimBullet = pSettings->r_bool(section, "use_aim_bullet");
    if (m_bUseAimBullet)
    {
        m_fTimeToAim = pSettings->r_float(section, "time_to_aim");
    }
}

void CShootingObject::LoadLights(LPCSTR section, LPCSTR prefix)
{
    string256 full_name;
    // light
    if (m_bLightShotEnabled)
    {
        Fvector clr = pSettings->r_fvector3(section, strconcat(sizeof(full_name), full_name, prefix, "light_color"));
        light_base_color.set(clr.x, clr.y, clr.z, 1);
        light_base_range = pSettings->r_float(section, strconcat(sizeof(full_name), full_name, prefix, "light_range"));
        light_var_color =
            pSettings->r_float(section, strconcat(sizeof(full_name), full_name, prefix, "light_var_color"));
        light_var_range =
            pSettings->r_float(section, strconcat(sizeof(full_name), full_name, prefix, "light_var_range"));
        light_lifetime = pSettings->r_float(section, strconcat(sizeof(full_name), full_name, prefix, "light_time"));
        light_time = -1.f;
    }
}

void CShootingObject::Light_Start()
{
    if (!light_render)
        Light_Create();

    if (Device.dwFrame != light_frame)
    {
        light_frame = Device.dwFrame;
        light_time = light_lifetime;

        light_build_color.set(Random.randFs(light_var_color, light_base_color.r),
            Random.randFs(light_var_color, light_base_color.g), Random.randFs(light_var_color, light_base_color.b), 1);
        light_build_range = Random.randFs(light_var_range, light_base_range);
    }
}

void CShootingObject::Light_Render(const Fvector& P)
{
    ScopeLock lock{ &render_lock };
    float light_scale = light_time / light_lifetime;
    R_ASSERT(light_render);

    light_render->set_position(P);
    light_render->set_color(
        light_build_color.r * light_scale, light_build_color.g * light_scale, light_build_color.b * light_scale);
    light_render->set_range(light_build_range * light_scale);

    if (!light_render->get_active())
    {
        light_render->set_active(true);
    }
}

//////////////////////////////////////////////////////////////////////////
// Particles
//////////////////////////////////////////////////////////////////////////

void CShootingObject::StartParticles(
    CParticlesObject*& pParticles, LPCSTR particles_name, const Fvector& pos, const Fvector& vel, bool auto_remove_flag)
{
    if (!particles_name)
        return;

    if (pParticles != NULL)
    {
        UpdateParticles(pParticles, pos, vel);
        return;
    }

    pParticles = CParticlesObject::Create(particles_name, (BOOL)auto_remove_flag);

    UpdateParticles(pParticles, pos, vel);
    bool in_hud_mode = IsHudModeNow();
    // XXX: Particle positions in Shoc configs were made for disabled hud mode
    // Need to add checks here to use ShadowOfChernobylMode + CoP hud weapon
    if (ShadowOfChernobylMode)
    {
        in_hud_mode = false;
    }

    pParticles->Play(in_hud_mode);
}
void CShootingObject::StopParticles(CParticlesObject*& pParticles)
{
    if (pParticles == NULL)
        return;

    pParticles->Stop();
    CParticlesObject::Destroy(pParticles);
}

void CShootingObject::UpdateParticles(CParticlesObject*& pParticles, const Fvector& pos, const Fvector& vel)
{
    if (!pParticles)
        return;

    Fmatrix particles_pos;
    particles_pos.set(get_ParticlesXFORM());
    particles_pos.c.set(pos);

    pParticles->SetXFORM(particles_pos);

    if (!pParticles->IsAutoRemove() && !pParticles->IsLooped() && !pParticles->PSI_alive())
    {
        pParticles->Stop();
        CParticlesObject::Destroy(pParticles);
    }
}

void CShootingObject::LoadShellParticles(LPCSTR section, LPCSTR prefix)
{
    string256 full_name;
    strconcat(sizeof(full_name), full_name, prefix, "shell_particles");

    if (pSettings->line_exist(section, full_name))
    {
        m_sShellParticles = pSettings->r_string(section, full_name);
        vLoadedShellPoint =
            pSettings->r_fvector3(section, strconcat(sizeof(full_name), full_name, prefix, "shell_point"));
    }
}

void CShootingObject::LoadFlameParticles(LPCSTR section, LPCSTR prefix)
{
    string256 full_name;

    // flames
    strconcat(sizeof(full_name), full_name, prefix, "flame_particles");
    if (pSettings->line_exist(section, full_name))
        m_sFlameParticles = pSettings->r_string(section, full_name);

    strconcat(sizeof(full_name), full_name, prefix, "smoke_particles");
    if (pSettings->line_exist(section, full_name))
        m_sSmokeParticles = pSettings->r_string(section, full_name);

    strconcat(sizeof(full_name), full_name, prefix, "shot_particles");
    if (pSettings->line_exist(section, full_name))
        m_sShotParticles = pSettings->r_string(section, full_name);

    //текущие партиклы
    m_sFlameParticlesCurrent = m_sFlameParticles;
    m_sSmokeParticlesCurrent = m_sSmokeParticles;
}

void CShootingObject::OnShellDrop(const Fvector& play_pos, const Fvector& parent_vel)
{
    if (!m_sShellParticles)
        return;
    if (Device.vCameraPosition.distance_to_sqr(play_pos) > 2 * 2)
        return;

    CParticlesObject* pShellParticles = CParticlesObject::Create(m_sShellParticles.c_str(), TRUE);

    Fmatrix particles_pos;
    particles_pos.set(get_ParticlesXFORM());
    particles_pos.c.set(play_pos);

    pShellParticles->UpdateParent(particles_pos, parent_vel);
    bool in_hud_mode = IsHudModeNow();
    // XXX: Particle positions in Shoc configs were made for disabled hud mode
    // Need to add checks here to use ShadowOfChernobylMode + CoP hud weapon
    if (ShadowOfChernobylMode)
    {
        in_hud_mode = false;
    }
    pShellParticles->Play(in_hud_mode);
}

//партиклы дыма
void CShootingObject::StartSmokeParticles(const Fvector& play_pos, const Fvector& parent_vel)
{
    CParticlesObject* pSmokeParticles = NULL;
    StartParticles(pSmokeParticles, m_sSmokeParticlesCurrent.c_str(), play_pos, parent_vel, true);
}

void CShootingObject::StartFlameParticles()
{
    if (0 == m_sFlameParticlesCurrent.size())
        return;

    //если партиклы циклические
    if (m_pFlameParticles && m_pFlameParticles->IsLooped() && m_pFlameParticles->IsPlaying())
    {
        UpdateFlameParticles();
        return;
    }

    StopFlameParticles();
    m_pFlameParticles = CParticlesObject::Create(m_sFlameParticlesCurrent.c_str(), FALSE);
    UpdateFlameParticles();

    bool in_hud_mode = IsHudModeNow();
    // XXX: Particle positions in Shoc configs were made for disabled hud mode
    // Need to add checks here to use ShadowOfChernobylMode + CoP hud weapon
    if (ShadowOfChernobylMode)
    {
        in_hud_mode = false;
    }
    m_pFlameParticles->Play(in_hud_mode);
}
void CShootingObject::StopFlameParticles()
{
    if (0 == m_sFlameParticlesCurrent.size())
        return;
    if (m_pFlameParticles == NULL)
        return;

    m_pFlameParticles->SetAutoRemove(true);
    m_pFlameParticles->Stop();
    m_pFlameParticles = NULL;
}

void CShootingObject::UpdateFlameParticles()
{
    if (0 == m_sFlameParticlesCurrent.size())
        return;
    if (!m_pFlameParticles)
        return;

    Fmatrix pos;
    pos.set(get_ParticlesXFORM());
    pos.c.set(get_CurrentFirePoint());

    VERIFY(_valid(pos));

    m_pFlameParticles->SetXFORM(pos);

    if (!m_pFlameParticles->IsLooped() && !m_pFlameParticles->IsPlaying() && !m_pFlameParticles->PSI_alive())
    {
        m_pFlameParticles->Stop();
        CParticlesObject::Destroy(m_pFlameParticles);
    }
}

//подсветка от выстрела
void CShootingObject::UpdateLight()
{
    if (light_render && light_time > 0)
    {
        light_time -= Device.fTimeDelta;
        if (light_time <= 0)
            StopLight();
    }
}

void CShootingObject::StopLight()
{
    if (light_render)
    {
        light_render->set_active(false);
    }
}

void CShootingObject::RenderLight()
{
    if (light_render && light_time > 0)
    {
        Light_Render(get_CurrentFirePoint());
    }
}

bool CShootingObject::SendHitAllowed(IGameObject* pUser)
{
    if (Game().IsServerControlHits())
    {
        if (OnServer())
            return true;

        // net119: кукла обязана ДОЛОЖИТЬ о своём попадании. Иначе игрок за
        // клиента стреляет в пустоту: пуля рисуется, а мир о ней не знает -
        // сталкеры неуязвимы и не отвечают. Перепись отправок это и показала:
        // за весь прогон от клиента ушло 66 событий, и все до одного
        // GE_INV_ACTION; ни одного GE_HIT.
        //
        // Власть при этом не переезжает. Флаг называется allow_sendhit и
        // означает ровно "сгенерировать событие": в
        // Level_bullet_manager_firetrace.cpp попадание собирается в SHit и
        // уходит через u_EventSend как GE_HIT. У хоста это уходит в его
        // собственный сервер, у куклы - по проводу хосту. Урон, смерть и
        // killer_id считает хост, как и раньше. Клиент только сообщает, куда
        // попал, - так и устроено сетевое попадание в этом движке.
        //
        // Только своё оружие: НПС у клиента - марионетки, их стрельбу считает
        // хост, и попадание от нас было бы вторым экземпляром того же события.
        if (Level().IsPuppetClient() && pUser && Level().CurrentControlEntity() == pUser)
            return true;

        return false;
    }

    if (OnServer())
    {
        if (smart_cast<CActor*>(pUser))
        {
            if (Level().CurrentControlEntity() != pUser)
            {
                return false;
            }
        }
        return true;
    }
    else
    {
        if (smart_cast<CActor*>(pUser))
        {
            if (Level().CurrentControlEntity() == pUser)
            {
                return true;
            }
        }
        return false;
    }
};

extern void random_dir(Fvector& tgt_dir, const Fvector& src_dir, float dispersion);

void CShootingObject::FireBullet(const Fvector& pos, const Fvector& shot_dir, float fire_disp,
    const CCartridge& cartridge, u16 parent_id, u16 weapon_id, bool send_hit, int iShotNum /*= 0*/)
{
    Fvector dir;
    random_dir(dir, shot_dir, fire_disp);

    m_vCurrentShootDir = dir;
    m_vCurrentShootPos = pos;
    m_iCurrentParentID = parent_id;

    bool aim_bullet;
    if (m_bUseAimBullet)
    {
        if (ParentMayHaveAimBullet())
        {
            if (m_fPredBulletTime == 0.0)
            {
                aim_bullet = true;
            }
            else
            {
                if ((Device.fTimeGlobal - m_fPredBulletTime) >= m_fTimeToAim)
                {
                    aim_bullet = true;
                }
                else
                {
                    aim_bullet = false;
                }
            }
        }
        else
        {
            aim_bullet = false;
        }
    }
    else
    {
        aim_bullet = false;
    }
    m_fPredBulletTime = Device.fTimeGlobal;

    float l_fHitPower = 0.0f;
    if (ParentIsActor()) //если из оружия стреляет актёр(игрок)
    {
        if (GameID() == eGameIDSingle)
        {
            l_fHitPower = m_fire->hit_power[g_SingleGameDifficulty];
        }
        else
        {
            l_fHitPower = m_fire->hit_power[egdMaster];
        }
    }
    else
    {
        l_fHitPower = m_fire->hit_power[egdMaster];
    }

    Level().BulletManager().AddBullet(pos, dir, m_fire->bullet_speed * cur_silencer_koef.bullet_speed,
        l_fHitPower * cur_silencer_koef.hit_power, m_fire->hit_impulse * cur_silencer_koef.hit_impulse, parent_id, weapon_id,
        ALife::eHitTypeFireWound, m_fire->fire_distance, cartridge, m_fire->air_resistance_factor, send_hit, aim_bullet, iShotNum);
}
void CShootingObject::FireStart() { bWorking = true; }
void CShootingObject::FireEnd() { bWorking = false; }
void CShootingObject::StartShotParticles()
{
    CParticlesObject* pSmokeParticles = NULL;
    StartParticles(pSmokeParticles, m_sShotParticles.c_str(), m_vCurrentShootPos, m_vCurrentShootDir, true);
}
