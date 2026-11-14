// net918 (RS2): опережающий прогрев ресурсов объектов, подходящих к онлайну - см. alife_online_prefetch.h
#include "StdAfx.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA

#include "alife_online_prefetch.h"
#include "ai/sound/sound_player.h"
#include "ai/monsters/monster_sound_defs.h" // DEFAULT_SAMPLE_COUNT
#include "Core/xrCore/resources/Resources.h"
#include "items/hud/player_hud.h" // net922: худ-предметы оружия заранее

#include <mutex>
#include <unordered_set>

XRGAMEPLAY_DATA float g_res_prefetch_ahead = 1.5f;

namespace alife_online_prefetch
{
namespace
{
struct Request
{
    std::string section;
    std::string visual; // модель объекта (у сталкера - из профиля, не из секции)
    std::vector<std::string> children;
    bool monster{};
};

std::mutex s_lock;
std::vector<Request> s_pending;
std::unordered_set<unsigned short> s_ids; // запрошенные объекты уровня
std::unordered_set<std::string> s_sections; // разобранные секции (главный поток)
std::unordered_set<std::string> s_sound_sections; // секции, чьи звуки прогреты (главный поток)

namespace res = xray::resources;

void prefetch_visual(pcstr visual)
{
    if (visual && visual[0])
    {
        res::prefetch(res::Kind::model, visual, ".ogf");
        // net934 (RS4.1): и базовую модель - на фоне (к выходу в онлайн спавн только скопирует её)
        if (GEnv.Render && !res::loading())
            (void)GEnv.Render->model_AsyncReady(visual);
    }
}

// модель предмета и его худа (худ-модели грузятся при появлении оружия в онлайне)
void prefetch_section_visuals(pcstr section)
{
    if (!section || !section[0] || !pSettings->section_exist(section))
        return;
    if (!s_sections.insert(section).second)
        return;
    // line_exist + r_string: read_if_exists<pcstr>(pcstr, ..., nullptr) неоднозначен у MSVC (перегрузки pcstr/shared_str)
    if (pSettings->line_exist(section, "visual"))
        prefetch_visual(pSettings->r_string(section, "visual"));
    if (pSettings->line_exist(section, "hud"))
    {
        pcstr hud = pSettings->r_string(section, "hud");
        if (hud && hud[0] && pSettings->section_exist(hud) && pSettings->line_exist(hud, "item_visual"))
        {
            prefetch_visual(pSettings->r_string(hud, "item_visual"));
            hud_precache_request(hud); // net922: оружие НПС считает анимации по худ-модели - создать заранее
        }
    }
}

// звуки монстра: строки "sound_*" секции - коллекции без префикса игрока, как LOAD_SOUND (CBaseMonster::reload)
void prefetch_monster_sounds(pcstr section)
{
    if (!section || !section[0] || !pSettings->section_exist(section))
        return;
    if (!s_sound_sections.insert(section).second)
        return;
    const CInifile::Sect& sect = pSettings->r_section(section);
    for (const auto& item : sect.Data)
    {
        if (strncmp(item.first.c_str(), "sound_", 6) != 0 || !item.second.c_str() || !item.second.c_str()[0])
            continue;
        CSoundPlayer::CSoundCollectionParams params;
        params.m_sound_prefix = item.second;
        params.m_max_count = DEFAULT_SAMPLE_COUNT;
        params.m_type = SOUND_TYPE_MONSTER_TALKING; // в кэш источников не входит
        CSoundPlayer::CSoundCollection::prefetch_async(params);
    }
}
} // namespace

void request(unsigned short id, const char* section, const char* visual, const std::vector<std::string>& children,
    bool monster)
{
    if (g_res_prefetch_ahead <= 0.f || !section)
        return;
    std::lock_guard l(s_lock);
    if (!s_ids.insert(id).second)
        return;
    s_pending.push_back({section, visual ? visual : "", children, monster});
}

void update()
{
    std::vector<Request> work;
    {
        std::lock_guard l(s_lock);
        work.swap(s_pending);
    }
    for (const Request& r : work)
    {
        prefetch_visual(r.visual.c_str());
        prefetch_section_visuals(r.section.c_str());
        for (const std::string& c : r.children)
            prefetch_section_visuals(c.c_str());
        if (r.monster)
            prefetch_monster_sounds(r.section.c_str());
    }
}

void reset()
{
    {
        std::lock_guard l(s_lock);
        s_pending.clear();
        s_ids.clear();
    }
    s_sections.clear();
    s_sound_sections.clear();
    res::prefetch_reset();
}
} // namespace alife_online_prefetch
