#include "pch_script.h"
#include "game_cl_base.h"
#include "Level.h"
#include "GamePersistent.h"
#include "UIGameCustom.h"
#include "xrScriptEngine/script_engine.hpp"
#include "xrEngine/xr_level_controller.h"
#include "ui/UIMainIngameWnd.h"
#include "ui/UIGameTutorial.h"
#include "ui/UIMessagesWindow.h"
#include "ui/UIDialogWnd.h"
#include "game_cl_base_weapon_usage_statistic.h"
#include "game_sv_mp_vote_flags.h"
#include "xrNetServer/NET_Messages.h"

EGameIDs ParseStringToGameType(LPCSTR str);
LPCSTR GameTypeToString(EGameIDs gt, bool bShort);

game_cl_GameState::game_cl_GameState()
{
    local_player = createPlayerState(NULL); // initializing account info
    m_WeaponUsageStatistic = NULL;

    shedule.t_min = 5;
    shedule.t_max = 20;
    m_game_ui_custom = NULL;
    shedule_register();

    m_u16VotingEnabled = 0;
    m_bServerControlHits = true;

    m_WeaponUsageStatistic = xr_new<WeaponUsageStatistic>();
}

game_cl_GameState::~game_cl_GameState()
{
    PLAYERS_MAP_IT I = players.begin();
    for (; I != players.end(); ++I)
        xr_delete(I->second);
    players.clear();

    shedule_unregister();
    xr_delete(m_WeaponUsageStatistic);
    xr_delete(local_player);
}

// Часы с сервера приходят с каждым обновлением (30 раз в секунду), а задержка
// доставки плавает. Переставлять клиентские часы на каждое - значит дёргать
// игровое время на миллисекунды туда-сюда, помноженные на множитель времени:
// в одиночной игре с ускоренными сутками от этого мерцают солнце и тени.
// Часы клиента идут сами; сервер их подправляет, только когда расхождение
// вышло за порог или сменился множитель.
static bool clock_needs_reset(pcstr what, u64 local, u64 remote, float local_factor, float remote_factor)
{
    const u64 tolerance = u64(500.f * _max(1.f, remote_factor)); // мс игрового времени
    const u64 drift = (local > remote) ? (local - remote) : (remote - local);
    const bool reset = !fsimilar(local_factor, remote_factor) || drift > tolerance;
    // Каждая переустановка - рывок часов; если их много, мерцание солнца и
    // теней объясняется ими, если нет - искать в другом месте. Печатаются оба
    // значения и знак: замер 10 сентября показал дрейф ~5 с при каждом пакете
    // сразу после переустановки, то есть либо переустановка не действует, либо
    // часы хоста и клиента идут с разной скоростью.
    if (reset)
        Msg("~ clock reset [%s]: local=%llu remote=%llu drift=%s%llu ms (tolerance %llu), factor %.2f -> %.2f, "
            "tserver=%u tasync=%u",
            what, u64(local), u64(remote), (local > remote) ? "+" : "-", u64(drift), u64(tolerance), local_factor,
            remote_factor, Level().timeServer(), Level().timeServer_Async());
    return reset;
}

void game_cl_GameState::net_import_GameTime(NET_Packet& P)
{
    u64 GameTime;
    P.r_u64(GameTime);
    float TimeFactor;
    P.r_float(TimeFactor);

    if (clock_needs_reset("game", Level().GetGameTime(), GameTime, Level().GetGameTimeFactor(), TimeFactor))
        Level().SetGameTimeFactor(GameTime, TimeFactor);

    u64 GameEnvironmentTime;
    P.r_u64(GameEnvironmentTime);
    float EnvironmentTimeFactor;
    P.r_float(EnvironmentTimeFactor);

    u64 OldTime = Level().GetEnvironmentGameTime();
    if (clock_needs_reset("environment", OldTime, GameEnvironmentTime, Level().GetEnvironmentTimeFactor(),
            EnvironmentTimeFactor))
    {
        Level().SetEnvironmentGameTimeFactor(GameEnvironmentTime, EnvironmentTimeFactor);
        if (OldTime > GameEnvironmentTime)
            GamePersistent().Environment().Invalidate();
    }

    // net82: погода (пишется в game_sv_base.cpp, net_Export_GameTime). Цикл
    // ставим без forced - переход идёт обычной интерполяцией, как на хосте;
    // эффект (выброс) запускаем, если он идёт на сервере, а у нас ещё нет.
    u32 revision;
    P.r_u32(revision);
    const bool forced = !!P.r_u8();
    string256 cycle, wfx;
    P.r_stringZ_s(cycle);
    P.r_stringZ_s(wfx);
    CEnvironment& env = GamePersistent().Environment();
    const shared_str current = env.GetWeatherCycle();

    // net86: применяем, когда сервер сообщил о НОВОЙ смене (своя ревизия) или
    // когда имя цикла всё-таки разошлось - второе спасает того, кто подключился
    // в середине. Флаг forced приезжает от того, кто менял погоду (в SDK это
    // галочка): резко - сразу пересобрать окружение, плавно - как обычно.
    // net143: у listen-хоста его собственный клиент делит CEnvironment с
    // сервером - это один объект g_pGamePersistent->Environment(). Применять
    // к нему присланную погоду нельзя: SetWeather поднимает m_weather_revision,
    // сервер в следующем же пакете шлёт новую ревизию, клиент видит "новую
    // смену" и применяет снова - петля на частоте кадра. С forced=1 она к тому
    // же гонит Invalidate() всем сетевым клиентам 22 раза в секунду (лог
    // клиента 22.09 16:55: 1189 строк "weather ... forced" за минуту) и
    // спамит Msg на хосте. Без SDK хост первым же set_weather из
    // level_weathers.script в неё и въезжал. Хозяин окружения на хосте - сам
    // сервер, читать пакет надо, применять - нет.
    static u32 s_applied_revision = u32(-1);
    const bool name_differs = cycle[0] && (!current.size() || 0 != xr_strcmp(current.c_str(), cycle));
    if (Level().Server)
        s_applied_revision = revision;
    else if (cycle[0] && (revision != s_applied_revision || name_differs))
    {
        s_applied_revision = revision;
        if (name_differs || forced)
        {
            Msg("* weather: %s -> %s (from server, %s)", current.size() ? current.c_str() : "-", cycle,
                forced ? "forced" : "smooth");
            env.SetWeather(cycle, forced);
        }
    }
    if (wfx[0] && !env.IsWFXPlaying() && !Level().Server) // net143: та же петля через SetWeatherFX
    {
        Msg("* weather fx: %s (from server)", wfx);
        env.SetWeatherFX(wfx);
    }

    // net112: перепись сняла свой вопрос и уходит. Она показала, что имя цикла и
    // время совпадали всегда, а расходилась выборка описателей среды - это
    // закрыто в CEnvironment::SetGameTime (net111), и краски сошлись до третьего
    // знака. Печатать их каждую секунду больше незачем.
    //
    // Остаётся сторож на то, что может заклинить молча: имя цикла приехало, а
    // применить его не вышло - SetWeather отвергает незнакомое имя и просто
    // возвращается, ничего не сказав наружу. Сравниваем ПОСЛЕ всех попыток выше,
    // поэтому берём имя заново, а не то, что читали до них. Пока сходится -
    // молчит.
    {
        const shared_str settled = env.GetWeatherCycle();
        const bool stuck = cycle[0] && (!settled.size() || 0 != xr_strcmp(settled.c_str(), cycle));
        static u32 s_stuck_report = 0;
        if (stuck && Device.dwTimeGlobal - s_stuck_report >= 5000)
        {
            s_stuck_report = Device.dwTimeGlobal;
            u32 hh = 0, mm = 0, ss = 0;
            env.GetGameTime(hh, mm, ss);
            Msg("! weather stuck: server=[%s] ours=[%s] rev=%u applied=%u forced=%d at %02u:%02u:%02u", cycle,
                settled.size() ? settled.c_str() : "-", revision, s_applied_revision, int(forced), hh, mm, ss);
        }
    }
}

struct not_exsiting_clients_deleter
{
    typedef buffer_vector<ClientID> existing_clients_vector_t;
    existing_clients_vector_t* exist_clients;
    game_PlayerState** local_player;
    ClientID* client_id;
    not_exsiting_clients_deleter(existing_clients_vector_t* exist, game_PlayerState** local_player, ClientID* client_id)
        : exist_clients(exist), local_player(local_player), client_id(client_id)
    {
    }
    // default copy constructor is right
    bool operator()(game_cl_GameState::PLAYERS_MAP::value_type& value)
    {
        VERIFY(exist_clients);
        existing_clients_vector_t::iterator tmp_iter = std::find(exist_clients->begin(), exist_clients->end(),
            value.first // key
            );

        if (tmp_iter != exist_clients->end())
            return false;

        if (*local_player == value.second)
            return false;
        // 			*local_player	=	NULL;
        // 			*client_id		=	0;
        // 		}

        xr_delete(value.second);
        return true;
    }
}; // not_present_clients_deleter

void game_cl_GameState::net_import_state(NET_Packet& P)
{
    // Generic
    P.r_clientID(local_svdpnid);
    P.r_u32((u32&)m_type);

    u16 ph;
    P.r_u16(ph);

    if (Phase() != ph)
        switch_Phase(ph);

    P.r_s32(m_round);
    P.r_u32(m_start_time);
    m_u16VotingEnabled = u16(P.r_u8());
    m_bServerControlHits = !!P.r_u8();
    m_WeaponUsageStatistic->SetCollectData(!!P.r_u8());

    // Players
    u16 p_count;
    P.r_u16(p_count);
    R_ASSERT(p_count <= MAX_PLAYERS_COUNT);

    buffer_vector<ClientID> valid_players(xr_alloca(sizeof(ClientID) * (p_count + 1)), (p_count + 1));

    for (u16 p_it = 0; p_it < p_count; ++p_it)
    {
        ClientID ID;
        P.r_clientID(ID);

        game_PlayerState* IP;
        PLAYERS_MAP_IT I = players.find(ID);
        if (I != players.end())
        {
            IP = I->second;
            //***********************************************
            u16 OldFlags = IP->flags__;
            u8 OldVote = IP->m_bCurrentVoteAgreed;
            //-----------------------------------------------
            IP->net_Import(P);
            //-----------------------------------------------
            if (OldFlags != IP->flags__)
                if (Type() != eGameIDSingle)
                    OnPlayerFlagsChanged(IP);
            if (OldVote != IP->m_bCurrentVoteAgreed)
                OnPlayerVoted(IP);
            //***********************************************
            valid_players.push_back(ID);
        }
        else
        {
            if (ID == local_svdpnid) // Level().GetClientID())
            {
                game_PlayerState::skip_Import(P); // this mean that local_player not created yet ..
                continue;
            }

            IP = createPlayerState(&P);

            if (Type() != eGameIDSingle)
                OnPlayerFlagsChanged(IP);

            players.emplace(ID, IP);
            valid_players.push_back(ID);
        }
    }
    not_exsiting_clients_deleter tmp_deleter(&valid_players, &local_player, &local_svdpnid);

    players.erase(std::remove_if(players.begin(), players.end(), tmp_deleter), players.end());

    net_import_GameTime(P);
}

void game_cl_GameState::net_import_update(NET_Packet& P)
{
    // Read
    ClientID ID;
    P.r_clientID(ID);

    // Update
    PLAYERS_MAP_IT I = players.find(ID);
    /*VERIFY2(I != players.end(),
        make_string("Player ClientID = %d not found in players map", ID.value()).c_str());*/
    if (players.end() != I)
    {
        game_PlayerState* IP = I->second;
        //		CopyMemory	(&IP,&PS,sizeof(PS));
        //***********************************************
        u16 OldFlags = IP->flags__;
        u8 OldVote = IP->m_bCurrentVoteAgreed;
        //-----------------------------------------------
        IP->net_Import(P);
        //-----------------------------------------------
        if (OldFlags != IP->flags__)
            if (Type() != eGameIDSingle)
                OnPlayerFlagsChanged(IP);
        if (OldVote != IP->m_bCurrentVoteAgreed)
            OnPlayerVoted(IP);
        //***********************************************
    }
    else
    {
        // updates can be delivered faster than guarantee packets
        // that store GAME_EVENT_PLAYER_CONNECTED
        game_PlayerState::skip_Import(P);
    };

    // Syncronize GameTime
    net_import_GameTime(P);
}

void game_cl_GameState::net_signal(NET_Packet& P) {}
void game_cl_GameState::TranslateGameMessage(u32 msg, NET_Packet& P)
{
    string512 Text;
    constexpr char Color_Main[] = "%c[255,192,192,192]";
    constexpr pcstr Color_Teams[3] = {"%c[255,255,240,190]", "%c[255,64,255,64]", "%c[255,64,64,255]"};

    switch (msg)
    {
    case GAME_EVENT_PLAYER_CONNECTED:
    {
        ClientID newClientId;
        P.r_clientID(newClientId);
        game_PlayerState* PS = nullptr;
        if (newClientId == local_svdpnid)
        {
            PS = local_player;
        }
        else
        {
            PS = createPlayerState(&P);
        }
        VERIFY2(PS, "failed to create player state");

        if (Type() != eGameIDSingle)
        {
            players.emplace(newClientId, PS);
            OnNewPlayerConnected(newClientId);
        }
        xr_sprintf(Text, "%s%s %s%s", Color_Teams[0], PS->getName(), Color_Main, StringTable().translate("mp_connected").c_str());
        if (CurrentGameUI())
            CurrentGameUI()->CommonMessageOut(Text);
        //---------------------------------------
        Msg("%s connected", PS->getName());
    }
    break;
    case GAME_EVENT_PLAYER_DISCONNECTED:
    {
        string64 PlayerName;
        P.r_stringZ(PlayerName);

        xr_sprintf(Text, "%s%s %s%s", Color_Teams[0], PlayerName, Color_Main, StringTable().translate("mp_disconnected").c_str());
        if (CurrentGameUI())
            CurrentGameUI()->CommonMessageOut(Text);
        //---------------------------------------
        Msg("%s disconnected", PlayerName);
    }
    break;
    case GAME_EVENT_PLAYER_ENTERED_GAME:
    {
        string64 PlayerName;
        P.r_stringZ(PlayerName);

        xr_sprintf(Text, "%s%s %s%s", Color_Teams[0], PlayerName, Color_Main, StringTable().translate("mp_entered_game").c_str());
        if (CurrentGameUI())
            CurrentGameUI()->CommonMessageOut(Text);
    }
    break;
    default: { R_ASSERT2(0, "Unknown Game Message");
    }
    break;
    };
}

void game_cl_GameState::OnGameMessage(NET_Packet& P)
{
    VERIFY(this && &P);
    u32 msg;
    P.r_u32(msg);

    TranslateGameMessage(msg, P);
};

game_PlayerState* game_cl_GameState::lookat_player()
{
    IGameObject* current_entity = Level().CurrentEntity();
    if (current_entity)
    {
        return GetPlayerByGameID(current_entity->ID());
    }
    return NULL;
}

game_PlayerState* game_cl_GameState::GetPlayerByGameID(u32 GameID)
{
    PLAYERS_MAP_IT I = players.begin();
    PLAYERS_MAP_IT E = players.end();

    for (; I != E; ++I)
    {
        game_PlayerState* P = I->second;
        if (P->GameID == GameID)
            return P;
    };
    return NULL;
};

game_PlayerState* game_cl_GameState::GetPlayerByOrderID(u32 idx)
{
    PLAYERS_MAP_IT I = players.begin();
    std::advance(I, idx);
    game_PlayerState* ps = I->second;
    return ps;
}

ClientID game_cl_GameState::GetClientIDByOrderID(u32 idx)
{
    PLAYERS_MAP_IT I = players.begin();
    std::advance(I, idx);
    return I->first;
}

void game_cl_GameState::StartStopMenu(CUIDialogWnd* pDialog, bool bDoHideIndicators)
{
    CurrentGameUI()->StartStopMenu(pDialog, bDoHideIndicators);
}

void game_cl_GameState::shedule_Update(u32 dt)
{
    ScheduledBase::shedule_Update(dt);

    if (!m_game_ui_custom)
    {
        if (CurrentGameUI())
            m_game_ui_custom = CurrentGameUI();
    }
    //---------------------------------------
    switch (Phase())
    {
    case GAME_PHASE_INPROGRESS:
    {
        if (!IsGameTypeSingle())
            m_WeaponUsageStatistic->Update();
    }
    break;
    };
};

void game_cl_GameState::sv_GameEventGen(NET_Packet& P)
{
    P.w_begin(M_EVENT);
    P.w_u32(Level().timeServer());
    P.w_u16(u16(GE_GAME_EVENT & 0xffff));
    P.w_u16(0); // dest==0
}

void game_cl_GameState::sv_EventSend(NET_Packet& P) { Level().Send(P, net_flags(TRUE, TRUE)); }
bool game_cl_GameState::OnKeyboardPress(int dik)
{
    if (!local_player || local_player->IsSkip())
        return true;
    else
        return false;
}

bool game_cl_GameState::OnKeyboardRelease(int dik)
{
    if (!local_player || local_player->IsSkip())
        return true;
    else
        return false;
}

void game_cl_GameState::u_EventGen(NET_Packet& P, u16 type, u16 dest)
{
    P.w_begin(M_EVENT);
    P.w_u32(Level().timeServer());
    P.w_u16(type);
    P.w_u16(dest);
}

void game_cl_GameState::u_EventSend(NET_Packet& P) { Level().Send(P, net_flags(TRUE, TRUE)); }
void game_cl_GameState::OnSwitchPhase(u32 old_phase, u32 new_phase)
{
    if (new_phase == GAME_PHASE_INPROGRESS)
    {
        m_WeaponUsageStatistic->Clear();
    }
}

void game_cl_GameState::SendPickUpEvent(u16 ID_who, u16 ID_what)
{
    IGameObject* O = Level().Objects.net_Find(ID_what);
    Level().m_feel_deny.feel_touch_deny(O, 1000);

    NET_Packet P;
    u_EventGen(P, GE_OWNERSHIP_TAKE, ID_who);
    P.w_u16(ID_what);
    u_EventSend(P);
};

void game_cl_GameState::set_type_name(LPCSTR s)
{
    EGameIDs gid = ParseStringToGameType(s);
    m_game_type_name = GameTypeToString(gid, false);
    if (OnClient())
    {
        xr_strcpy(g_pGamePersistent->m_game_params.m_game_type, m_game_type_name.c_str());
        g_pGamePersistent->OnGameStart();
    }
};

void game_cl_GameState::OnConnected() { m_game_ui_custom = CurrentGameUI(); }
