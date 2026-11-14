#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "step_manager.h"
#include "objects/base/entity_alive.h"
#include "Engine/xrEngine/api/render/Kinematics.h"
#include "level/Level.h"
#include "ai/components/material_manager.h"
#include "Engine/xrEngine/profiler.h"
#include "ik/IKLimbsController.h"

#ifdef DEBUG
XRGAMEPLAY_DATA BOOL debug_step_info = FALSE;
XRGAMEPLAY_DATA BOOL debug_step_info_load = FALSE;
#endif

extern float psHUDStepSoundVolume;

CStepManager::CStepManager() {}
CStepManager::~CStepManager() {}
IFactoryObject* CStepManager::_construct()
{
    m_object = smart_cast<CEntityAlive*>(this);
    VERIFY(m_object);
    return (m_object);
}

void CStepManager::reload(LPCSTR section)
{
    m_legs_count = pSettings->r_u8(section, "LegsCount");
    LPCSTR anim_section = pSettings->r_string(section, "step_params");

    if (!pSettings->section_exist(anim_section))
    {
#ifdef DEBUG
        Msg("! no step_params section for :%s section :s", m_object->cName().c_str(), section);
#endif
        return;
    }
    VERIFY((m_legs_count >= MIN_LEGS_COUNT) && (m_legs_count <= MAX_LEGS_COUNT));

    SStepParam param;
    param.step[0].time = 0.1f; // avoid warning

    LPCSTR anim_name, val;
    string16 cur_elem;

    IKinematicsAnimated* skeleton_animated = smart_cast<IKinematicsAnimated*>(m_object->Visual());

    VERIFY3(skeleton_animated, "object is not animated", m_object->cNameVisual().c_str());
#ifdef DEBUG
    if (debug_step_info_load)
        Msg("loading step_params for object :%s, visual: %s, section: %s, step_params section: %s  ",
            m_object->cName().c_str(), m_object->cNameVisual().c_str(), section, anim_section);
#endif

    for (u32 i = 0; pSettings->r_line(anim_section, i, &anim_name, &val); ++i)
    {
        _GetItem(val, 0, cur_elem);

        param.cycles = u8(atoi(cur_elem));
        R_ASSERT(param.cycles >= 1);

        for (u32 j = 0; j < m_legs_count; j++)
        {
            _GetItem(val, 1 + j * 2, cur_elem);
            param.step[j].time = float(atof(cur_elem));
            _GetItem(val, 1 + j * 2 + 1, cur_elem);
            param.step[j].power = float(atof(cur_elem));
            VERIFY(_valid(param.step[j].power));
        }

        MotionID motion_id = skeleton_animated->ID_Cycle_Safe(anim_name);
        if (!motion_id)
        {
#ifdef DEBUG

            IKinematicsAnimated* KA = smart_cast<IKinematicsAnimated*>(m_object->Visual());
            VERIFY(KA);

            Msg("! (CStepManager::reload) no anim :%s object:%s, visual: %s, step_params section: %s ", anim_name,
                m_object->cName().c_str(), m_object->cNameVisual().c_str(), anim_section);

#endif
            continue;
        }
#ifdef DEBUG
        if (debug_step_info_load)
        {
            IKinematicsAnimated* KA = smart_cast<IKinematicsAnimated*>(m_object->Visual());
            VERIFY(KA);
            std::pair<LPCSTR, LPCSTR> anim_name = KA->LL_MotionDefName_dbg(motion_id);
            Msg("step_params loaded for object :%s, visual: %s, motion: %s, anim set: %s  ", m_object->cName().c_str(),
                m_object->cNameVisual().c_str(), anim_name.first, anim_name.second);
        }
#endif
        m_steps_map.emplace(motion_id, param);
    }

#ifdef DEBUG
    if (m_steps_map.empty())
        Msg("! no steps info loaded for :%s, section :s, step_params section: %s ", m_object->cName().c_str(), section,
            anim_section);
#endif
    // reload foot bones
    for (u32 i = 0; i < MAX_LEGS_COUNT; i++)
        m_foot_bones[i] = BI_NONE;
    reload_foot_bones();

    m_time_anim_started = 0;
    m_blend = 0;
}

void CStepManager::on_animation_start(MotionID motion_id, CBlend* blend)
{
    m_blend = blend;
    if (!m_blend)
        return;

    if (m_object->character_ik_controller())
        m_object->character_ik_controller()->PlayLegs(blend);

    // net215: перезапуск той же анимации до конца её цикла (клиент мультиплеера
    // переставляет анимацию каждое обновление) - фаза шагов та же. Прогон
    // 26.09: шаги по рабице ~220 в секунду, все 128 голосов заняты.
    if (motion_id == m_motion && !m_step_info.disable &&
        Device.dwTimeGlobal - m_time_anim_started < u32(get_blend_time() * 1000))
    {
        ++m_restarts;
        return;
    }
    m_motion = motion_id;

    m_time_anim_started = Device.dwTimeGlobal;

    // искать текущую анимацию в STEPS_MAP
    STEPS_MAP_IT it = m_steps_map.find(motion_id);
    if (it == m_steps_map.end())
    {
#ifdef DEBUG
        if (debug_step_info)
        {
            IKinematicsAnimated* KA = smart_cast<IKinematicsAnimated*>(m_object->Visual());
            VERIFY(KA);
            std::pair<LPCSTR, LPCSTR> anim_name = KA->LL_MotionDefName_dbg(motion_id);
            Msg("! no step_params found for object :%s, visual: %s, motion: %s, anim set: %s  ",
                m_object->cName().c_str(), m_object->cNameVisual().c_str(), anim_name.first, anim_name.second);
        }
#endif
        m_step_info.disable = true;
        return;
    }

    m_step_info.disable = false;
    m_step_info.params = it->second;
    m_step_info.cur_cycle = 1; // all cycles are 1-based

    for (u32 i = 0; i < m_legs_count; i++)
    {
        m_step_info.activity[i].handled = false;
        m_step_info.activity[i].cycle = m_step_info.cur_cycle;
    }

    VERIFY(m_blend);
}

// net215: -snd_diag - кто шагает чаще всего (раз в 5 с, если шагов за окно
// больше 100): имя, id, шагов, перезапусков анимации, цикл, расстояние.
namespace
{
struct StepCount
{
    shared_str name;
    u32 steps{}, restarts{};
    float cycle{}, distance{};
};
xr_map<u16, StepCount> s_step_counts;
u32 s_step_total{};
u32 s_step_report{};
} // namespace

void step_census(CEntityAlive* object, u32 restarts, float cycle)
{
    if (!sound_census_enabled())
        return;
    StepCount& c = s_step_counts[object->ID()];
    c.name = object->cName();
    ++c.steps;
    c.restarts = restarts;
    c.cycle = cycle;
    c.distance = object->Position().distance_to(Device.vCameraPosition);
    ++s_step_total;
    if (Device.dwTimeGlobal - s_step_report < 5000)
        return;
    s_step_report = Device.dwTimeGlobal;
    if (s_step_total > 100)
    {
        xr_vector<std::pair<u16, StepCount>> top(s_step_counts.begin(), s_step_counts.end());
        std::sort(top.begin(), top.end(), [](const auto& a, const auto& b) { return a.second.steps > b.second.steps; });
        string512 line = "";
        for (size_t i = 0; i < top.size() && i < 4; ++i)
        {
            string128 one;
            xr_sprintf(one, " [%s]#%u=%u(restarts %u, cycle %.2fs, %.0fm)", top[i].second.name.c_str(),
                u32(top[i].first), top[i].second.steps, top[i].second.restarts, top[i].second.cycle,
                top[i].second.distance);
            xr_strcat(line, one);
        }
        DiagMsg("~ net215 steps/5s=%u objects=%u:%s", s_step_total, u32(s_step_counts.size()), line);
    }
    s_step_counts.clear();
    s_step_total = 0;
}

void CStepManager::update(bool b_hud_view)
{
    START_PROFILE("Step Manager")

    if (m_step_info.disable)
        return;
    if (!m_blend)
        return;

    float dist_sqr = m_object->Position().distance_to_sqr(Device.vCameraPosition);
    bool b_play = dist_sqr < 400.0f; // 20m

    // получить параметры шага
    SStepParam& step = m_step_info.params;
    u32 cur_time = Device.dwTimeGlobal;

    // время одного цикла анимации
    float cycle_anim_time = get_blend_time() / step.cycles;
    // net214: анимация короче 50 мс на цикл - шаги по ней не считаем
    if (cycle_anim_time < 0.05f)
        return;

    // пройти по всем ногам и проверить время
    SGameMtlPair* mtl_pair = 0;
    // net1031: пара для частиц шага - поверхности под ногой. Лужа рендера (net625) меняет только звук: круги воды
    // из пары «вода» были в разы больше лужи и шли по воздуху за краем доски. Водоём (материал воды) - как раньше
    SGameMtlPair* ps_pair = 0;
    bool material_picked = false;

    for (u32 i = 0; i < m_legs_count; i++)
    {
        // если событие уже обработано для этой ноги, то skip
        if (m_step_info.activity[i].handled && (m_step_info.activity[i].cycle == m_step_info.cur_cycle))
            continue;

        // вычислить смещённое время шага в соответствии с параметрами анимации ходьбы
        u32 offset_time = m_time_anim_started +
            u32(1000 * (cycle_anim_time * (m_step_info.cur_cycle - 1) + cycle_anim_time * step.step[i].time));
        if (offset_time <= cur_time)
        {
            if (!material_picked)
            {
                mtl_pair = m_object->material().get_current_pair();
                ps_pair = mtl_pair; // net1031
                // net625: ГГ - в глубокой луже (DG: рисунок луж рендера, без крыши над ногой) - шаг по воде
                if (mtl_pair && GEnv.Render && m_object->cast_actor())
                {
                    const Fvector& p = m_object->Position();
                    if (GEnv.Render->PuddleAt(p) > 0.5f)
                    {
                        collide::rq_result RQ;
                        float range = 40.f;
                        const Fvector start = { p.x, p.y + 0.3f, p.z };
                        const Fvector up = { 0.f, 1.f, 0.f };
                        if (!Level().ObjectSpace.RayPick(start, up, range, collide::rqtStatic, RQ, m_object))
                        {
                            static const u16 water =
                                GMLib.GetMaterial("materials\\water") ? GMLib.GetMaterialIdx("materials\\water") : GAMEMTL_NONE_IDX;
                            if (water != GAMEMTL_NONE_IDX)
                            {
                                SGameMtlPair* wp =
                                    GMLib.GetMaterialPairByIndices(m_object->material().self_material_idx(), water);
                                if (wp && !wp->StepSounds.empty())
                                    mtl_pair = wp;
                            }
                        }
                    }
                }

                material_picked = true;
            }

            if (!mtl_pair)
                break;

            // Играть звук
            // net214: не чаще шага в 60 мс. Прогон 26.09: material\human\step\test_rabica*
            // ~220 запусков в секунду - все 128 голосов, звуки «как зациклены», выстрелы
            // НПС пропадали.
            if (b_play && is_on_ground())
            {
                if (cur_time - m_last_step_time >= 60)
                {
                    m_last_step_time = cur_time;
                    m_step_sound.play_next(mtl_pair, m_object, m_step_info.params.step[i].power, b_hud_view);
                    step_census(m_object, m_restarts, cycle_anim_time);
                }
                else if (++m_steps_skipped == 50 && !m_storm_reported)
                {
                    m_storm_reported = true;
                    Msg("! net214: step sounds too often on [%s] #%u: cycle %.3f s x %u, anim start %u ms ago - "
                        "extra steps dropped", m_object->cName().c_str(), u32(m_object->ID()), cycle_anim_time,
                        u32(step.cycles), cur_time - m_time_anim_started);
                }
            }

            // Играть партиклы
            if (b_play && ps_pair && !ps_pair->CollideParticles.empty()) // net1031: частицы - по поверхности, не по луже
            {
                LPCSTR ps_name = ps_pair->CollideParticles[::Random.randI(0, ps_pair->CollideParticles.size())].c_str();

                //отыграть партиклы столкновения материалов
                CParticlesObject* ps = CParticlesObject::Create(ps_name, TRUE);

                // вычислить позицию и направленность партикла
                Fmatrix pos;

                // установить направление
                pos.k.set(Fvector().set(0.0f, 1.0f, 0.0f));
                Fvector::generate_orthonormal_basis(pos.k, pos.j, pos.i);

                // установить позицию
                pos.c.set(get_foot_position(ELegType(i)));

                ps->UpdateParent(pos, Fvector().set(0.f, 0.f, 0.f));
                g_pGamePersistent->ps_needtoplay.push_back(ps);
            }

            // Play Camera FXs
            event_on_step();

            // обновить поле handle
            m_step_info.activity[i].handled = true;
            m_step_info.activity[i].cycle = m_step_info.cur_cycle;
        }
    }

    // определить текущий цикл
    if (m_step_info.cur_cycle < step.cycles)
        m_step_info.cur_cycle = 1 + u8(float(cur_time - m_time_anim_started) / (1000.f * cycle_anim_time));

    // если анимация циклическая...
    u32 time_anim_end = m_time_anim_started + u32(get_blend_time() * 1000); // время завершения работы анимации
    if (!m_blend->stop_at_end && (time_anim_end < cur_time))
    {
        // net214: пропущенные циклы (объект не обновлялся) не отыгрываются
        // по одному за кадр - сразу к текущему циклу.
        const u32 blend_ms = u32(get_blend_time() * 1000);
        if (blend_ms && cur_time - time_anim_end >= blend_ms)
            time_anim_end += ((cur_time - time_anim_end) / blend_ms) * blend_ms;
        m_time_anim_started = time_anim_end;
        m_step_info.cur_cycle = 1;

        for (u32 i = 0; i < m_legs_count; i++)
        {
            m_step_info.activity[i].handled = false;
            m_step_info.activity[i].cycle = m_step_info.cur_cycle;
        }
    }
    STOP_PROFILE
}

//////////////////////////////////////////////////////////////////////////
// Function for foot processing
//////////////////////////////////////////////////////////////////////////
Fvector CStepManager::get_foot_position(ELegType leg_type)
{
    R_ASSERT2(m_foot_bones[leg_type] != BI_NONE, "foot bone had not been set");

    IKinematics* pK = smart_cast<IKinematics*>(m_object->Visual());
    const Fmatrix& bone_transform = pK->LL_GetBoneInstance(m_foot_bones[leg_type]).mTransform;

    Fmatrix global_transform;
    global_transform.mul_43(m_object->XFORM(), bone_transform);

    return global_transform.c;
}

void CStepManager::load_foot_bones(CInifile::Sect& data)
{
    for (auto I = data.Data.cbegin(); I != data.Data.cend(); ++I)
    {
        const CInifile::Item& item = *I;

        u16 index = smart_cast<IKinematics*>(m_object->Visual())->LL_BoneID(item.second.c_str());
        VERIFY3(index != BI_NONE, "foot bone not found", item.second.c_str());

        if (xr_strcmp(item.first.c_str(), "front_left") == 0)
            m_foot_bones[eFrontLeft] = index;
        else if (xr_strcmp(item.first.c_str(), "front_right") == 0)
            m_foot_bones[eFrontRight] = index;
        else if (xr_strcmp(item.first.c_str(), "back_right") == 0)
            m_foot_bones[eBackRight] = index;
        else if (xr_strcmp(item.first.c_str(), "back_left") == 0)
            m_foot_bones[eBackLeft] = index;
    }
}

void CStepManager::reload_foot_bones()
{
    CInifile* ini = smart_cast<IKinematics*>(m_object->Visual())->LL_UserData();
    if (ini && ini->section_exist("foot_bones"))
    {
        load_foot_bones(ini->r_section("foot_bones"));
    }
    else
    {
        if (!pSettings->line_exist(m_object->cNameSect().c_str(), "foot_bones"))
            R_ASSERT2(false, "section [foot_bones] not found in monster user_data");
        load_foot_bones(pSettings->r_section(pSettings->r_string(m_object->cNameSect().c_str(), "foot_bones")));
    }

    // проверка на соответсвие
    int count = 0;
    for (u32 i = 0; i < MAX_LEGS_COUNT; i++)
        if (m_foot_bones[i] != BI_NONE)
            count++;

    VERIFY(count == m_legs_count);
}

float CStepManager::get_blend_time() { return (m_blend->timeTotal / m_blend->speed); }
void CStepManager::material_sound::play_next(
    SGameMtlPair* mtl_pair, CEntityAlive* object, float volume, bool b_hud_mode)
{
    if (mtl_pair->StepSounds.empty())
        return;

    Fvector sound_pos = object->Position();
    sound_pos.y += 0.5;

    if (last_mtl_pair != mtl_pair || m_last_step_sound_played == u8(-1))
    {
        m_last_step_sound_played = u8(Random.randI(mtl_pair->StepSounds.size()));
        last_mtl_pair = mtl_pair;
    }
    else
    {
        u8 new_played = u8((m_last_step_sound_played + 1 + Random.randI(mtl_pair->StepSounds.size() - 1)) %
            mtl_pair->StepSounds.size());

        m_last_step_sound_played = new_played;
    }

    float vol = (b_hud_mode) ? volume * psHUDStepSoundVolume : volume;
    if (b_hud_mode)
        sound_pos.set(0, 0, 0);

    mtl_pair->StepSounds[m_last_step_sound_played].play_no_feedback(
        object, b_hud_mode ? sm_2D : 0, 0, &sound_pos, &vol);
}

// net461: фаза шага (покачивание камеры и худа в ритм звука шагов)
bool CStepManager::step_phase(float& u, u32& leg, float& period)
{
    if (m_step_info.disable || !m_blend || m_legs_count < 1)
        return false;
    const SStepParam& step = m_step_info.params;
    if (step.cycles < 1)
        return false;
    const float cycle = get_blend_time() / step.cycles;
    if (cycle < 0.05f)
        return false;
    const float t = float(Device.dwTimeGlobal - m_time_anim_started) / 1000.f;
    const float tc = std::fmod(std::max(t, 0.f), cycle) / cycle; // 0..1 в цикле

    float prev = -1.f, next = 2.f, smin = 2.f, smax = -1.f;
    u32 prev_leg = 0, max_leg = 0;
    for (u32 i = 0; i < m_legs_count; ++i)
    {
        const float s = step.step[i].time;
        if (s <= tc && s > prev)
        {
            prev = s;
            prev_leg = i;
        }
        if (s > tc && s < next)
            next = s;
        if (s < smin)
            smin = s;
        if (s > smax)
        {
            smax = s;
            max_leg = i;
        }
    }
    if (prev < 0.f) // до первого шага цикла - прошлый шаг в прошлом цикле
    {
        prev = smax - 1.f;
        prev_leg = max_leg;
    }
    if (next > 1.5f) // после последнего - следующий в следующем цикле
        next = smin + 1.f;
    const float span = next - prev;
    if (span <= 1e-4f)
        return false;
    u = std::clamp((tc - prev) / span, 0.f, 1.f);
    leg = prev_leg;
    period = span * cycle;
    return true;
}
