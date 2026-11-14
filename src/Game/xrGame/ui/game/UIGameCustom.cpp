#include "pch_script.h"
#include "Game/xrGame/objects/base/gameplay_api.h" // net1256: XRGAMEPLAY_DATA
#include "UIGameCustom.h"
#include "level/Level.h"
#include "Engine/UI/xrUI/Static/UIStatic.h"
#include "Core/xrCore/common/object_broker.h"
#include "game/game_cl_base.h"
// net1213: окна игрового UI (меню актёра, ПДА, главное окно, сообщения) - в UIGameCustom_windows.cpp (домен)

EGameIDs ParseStringToGameType(const char* str);

void CUIGameCustom::SetClGame(game_cl_GameState* gameState) { gameState->SetGameUI(this); }

StaticDrawableWrapper::StaticDrawableWrapper()
{
    m_static = nullptr;
    m_endTime = -1.0f;
}

void StaticDrawableWrapper::destroy() { delete_data(m_static); }
bool StaticDrawableWrapper::IsActual() const
{
    if (m_endTime < 0)
        return true;
    return Device.fTimeGlobal < m_endTime;
}

void StaticDrawableWrapper::SetText(const char* text)
{
    m_static->Show(text != nullptr);
    if (text)
    {
        m_static->TextItemControl()->SetTextST(text);
        m_static->ResetColorAnimation();
    }
}

void StaticDrawableWrapper::Draw()
{
    if (m_static->IsShown())
        m_static->Draw();
}

void StaticDrawableWrapper::Update()
{
    if (IsActual() && m_static->IsShown())
        m_static->Update();
}

CMapListHelper gMapListHelper;

void CMapListHelper::LoadMapInfo(const char* cfgName, const xr_string& levelName, const char* levelVer /*= "1.0"*/)
{
    CInifile levelCfg(cfgName);
    if (levelCfg.section_exist("map_usage"))
    {
        shared_str shLevelName = levelName.substr(0, levelName.find(_DELIMITER)).c_str();
        shared_str shLevelVer = levelVer;
        if (levelCfg.line_exist("map_usage", "ver") && !levelVer)
            shLevelVer = levelCfg.r_string("map_usage", "ver");
        for (CInifile::Item& kv : levelCfg.r_section("map_usage").Data)
        {
            const shared_str& gameType = kv.first;
            if (gameType == "ver")
                continue;
            SGameTypeMaps* suitableLevels = GetMapListInt(gameType);
            if (!suitableLevels)
            {
                Msg("--unknown game type-%s", gameType.c_str());
                m_storage.resize(m_storage.size() + 1);
                SGameTypeMaps& lastItem = m_storage.back();
                lastItem.m_game_type_name = gameType;
                lastItem.m_game_type_id = ParseStringToGameType(gameType.c_str());
                suitableLevels = &m_storage.back();
            }
            MPLevelDesc levelDesc;
            levelDesc.map_name = shLevelName;
            levelDesc.map_ver = shLevelVer;
            auto& levelNames = suitableLevels->m_map_names;
            if (std::find(levelNames.begin(), levelNames.end(), levelDesc) != levelNames.end())
            {
                Msg("! duplicate map found [%s] [%s]", shLevelName.c_str(), shLevelVer.c_str());
            }
            else
            {
#ifndef MASTER_GOLD
                Msg("added map [%s] [%s]", shLevelName.c_str(), shLevelVer.c_str());
#endif
                levelNames.push_back(levelDesc);
            }
        }
    }
}

void CMapListHelper::Load()
{
    string_path cfgFileName;
    FS.update_path(cfgFileName, "$game_config$", "mp" DELIMITER "map_list.ltx");
    CInifile maplistCfg(cfgFileName);
    // read weathers set
    CInifile::Sect weatherCfg = maplistCfg.r_section("weather");
    m_weathers.reserve(weatherCfg.Data.size());
    for (CInifile::Item& weatherDesc : weatherCfg.Data)
    {
        MPWeatherDesc gw;
        gw.Name = weatherDesc.first;
        gw.StartTime = weatherDesc.second;
        m_weathers.push_back(gw);
    }
    // scan for additional maps
    FS_FileSet levelCfgs;
    FS.file_list(levelCfgs, "$game_levels$", FS_ListFiles, "*level.ltx");
    for (const FS_File& cfg : levelCfgs)
    {
        FS.update_path(cfgFileName, "$game_levels$", cfg.name.c_str());
        LoadMapInfo(cfgFileName, cfg.name);
    }
    // scan all not loaded archieves
    LPCSTR tempRoot = "temporary_gamedata" DELIMITER;
    FS_Path* levelsPath = FS.get_path("$game_levels$");
    xr_string prevRoot = levelsPath->m_Root;
    levelsPath->_set_root(tempRoot);
    for (CLocatorAPI::archive& arch : FS.m_archives)
    {
        if (arch.hSrcFile)
            continue; // skip if loaded
        const char* levelName = arch.header->r_string("header", "level_name");
        const char* levelVersion = arch.header->r_string("header", "level_ver");
        FS.LoadArchive(arch, tempRoot);
        FS.update_path(cfgFileName, "$game_levels$", levelName);
        xr_strcat(cfgFileName, "" DELIMITER "level.ltx");
        LoadMapInfo(cfgFileName, levelName, levelVersion);
        FS.unload_archive(arch);
    }
    levelsPath->_set_root(prevRoot.c_str());
    // XXX nitrocaster: is that really fatal?
    R_ASSERT2(m_storage.size() > 0, "unable to fill map list");
    R_ASSERT2(m_weathers.size() > 0, "unable to fill weathers list");
}

const SGameTypeMaps& CMapListHelper::GetMapListFor(const shared_str& gameType)
{
    if (m_storage.size() == 0)
        Load();
    // XXX nitrocaster: always use enum for game type representation
    return *GetMapListInt(gameType);
}

SGameTypeMaps* CMapListHelper::GetMapListInt(const shared_str& gameType)
{
    for (SGameTypeMaps& maps : m_storage)
    {
        if (maps.m_game_type_name == gameType)
            return &maps;
    }
    return nullptr;
}

const SGameTypeMaps& CMapListHelper::GetMapListFor(const EGameIDs gameId)
{
    if (m_storage.size() == 0)
    {
        Load();
        // XXX nitrocaster: is that really fatal?
        R_ASSERT2(m_storage.size() > 0, "unable to fill map list");
    }
    for (SGameTypeMaps& maps : m_storage)
    {
        if (maps.m_game_type_id == gameId)
            return maps;
    }
    return m_storage[0];
}

const xr_vector<MPWeatherDesc>& CMapListHelper::GetGameWeathers()
{
    if (m_weathers.size() == 0)
        Load();
    return m_weathers;
}

XRGAMEPLAY_DATA bool g_b_ClearGameCaptions = false; // net1244 (G1b.8): флаг сети уровня (Level_network) - очистить подписи; из UIGameCustom_windows.cpp
XRGAMEPLAY_DATA bool g_block_pause = false; // net1246 (G1b.11): блок паузы (читает ввод уровня) - из UIGameSP.cpp

// net1249 (G1b.17): методы CUIGameCustom с телами в домене - через ui_game_custom_hooks
StaticDrawableWrapper* CUIGameCustom::AddCustomStatic(const char* id, bool singleInstance, float ttlDefault) { return (this->*ui_game_custom_hooks.AddCustomStatic)(id, singleInstance, ttlDefault); }
void CUIGameCustom::CommonMessageOut(const char* text) { (this->*ui_game_custom_hooks.CommonMessageOut)(text); }
void CUIGameCustom::OnConnected() { (this->*ui_game_custom_hooks.OnConnected)(); }

// net1249 (G1b.17): верхний получатель ввода держателя диалогов - из ui/UIDialogHolder.cpp (без домена)
CUIDialogWnd* CDialogHolder::TopInputReceiver()
{
    if (!m_input_receivers.empty())
        return m_input_receivers.back().m_item;
    return NULL;
};
XRGAMEPLAY_DATA ui_game_custom_hooks_t ui_game_custom_hooks{}; // net1249 (G1b.17): экземпляр таблицы
