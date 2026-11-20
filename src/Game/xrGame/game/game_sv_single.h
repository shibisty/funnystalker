#pragma once

#include "game_sv_base.h"

class xrServer;
class CALifeSimulator;

class game_sv_Single : public game_sv_GameState
{
private:
    typedef game_sv_GameState inherited;

protected:
    CALifeSimulator* m_alife_simulator;

public:
    game_sv_Single();
    virtual ~game_sv_Single();

    virtual LPCSTR type_name() const { return "single"; };
    virtual void Create(shared_str& options);
    //	virtual		CSE_Abstract*		get_entity_from_eid		(u16 id);

    virtual void OnCreate(u16 id_who);
    virtual void OnPlayerDisconnect(ClientID id_who, pstr Name, u16 GameID) override;

    // net128: респавн второго игрока после смерти. Его актёр живёт вне A-Life,
    // поэтому ни один штатный механизм одиночной игры его не воскрешает и не
    // убирает - раньше смерть клиента не заканчивалась ничем, сессию закрывали
    // руками. Возрождаем как в мультиплеере: сносим труп и заводим нового
    // актёра тем же кодом, что и при подключении (spawn_player_actor).
    struct SPendingRespawn
    {
        ClientID client;
        u16 dead_id;
        u32 at_time;
    };
    xr_vector<SPendingRespawn> m_pending_respawn;

    // Пауза перед респавном: камера смерти отыгрывает несколько секунд.
    static constexpr u32 s_respawn_delay_ms = 5000;

    // net1431: entering - игрок входит в мир (подключение), а не возрождается после смерти: только тогда его
    // место и вещи берутся из профиля игрока
    CSE_Abstract* spawn_player_actor(ClientID id_who, bool at_start, bool entering = true);

    // net1414: уровень без симуляции (server(<уровень>/single) без /alife). Актёра хоста обычно поднимает
    // A-Life из all.spawn; без него на уровне не было никого - ни тела, ни камеры. Хост получает актёра
    // в точке возрождения уровня (level.game), один раз после готовности уровня - см. Update().
    // net1415: отдельной функции больше нет - хоста создаёт spawn_player_actor, как любого игрока.
    bool m_free_actor_done{false};

    // net156 (шаг 1b): на бесголовом сервере A-Life-актёр #0 - тот, кого
    // скрипты хоста знают как db.actor, - отдаётся первому живому клиенту.
    // Вызывается из xrServer::OnCL_Connected ДО SendConnectionData, чтобы
    // клиент получил #0 и его инвентарь локальными (Perform_connect_spawn,
    // ветка owner == CL). true - актёр отдан этому клиенту, свой ему не нужен.
    bool hand_alife_actor(xrClientData* CL) override; // net1184: хук game_sv_GameState
    // Клиент, которому отдан #0; пустой ID - актёр у сервера.
    ClientID m_alife_actor_client{};
    // net170: когда поднять эпоху пересылки физики (0 - не надо); см.
    // g_physics_resync_epoch в PhysicObject.cpp. Два раза: через 5 и 15 с
    // после подключения - на случай, если клиент ещё не принимал обновления.
    u32 m_physics_resync_at[2]{};
    void schedule_client_respawn(CSE_Abstract* e_dest);
    void respawn_client(ClientID id_who, u16 dead_id);

    virtual BOOL OnTouch(u16 eid_who, u16 eid_what, BOOL bForced = FALSE);
    virtual void OnDetach(u16 eid_who, u16 eid_what);

    // Main
    virtual void Update();
    virtual ALife::_TIME_ID GetStartGameTime();
    virtual ALife::_TIME_ID GetGameTime();
    virtual float GetGameTimeFactor();
    virtual void SetGameTimeFactor(const float fTimeFactor);
    virtual void SetGameTimeFactor(ALife::_TIME_ID GameTime, const float fTimeFactor) override;

    virtual ALife::_TIME_ID GetEnvironmentGameTime();
    virtual float GetEnvironmentGameTimeFactor();
    virtual void SetEnvironmentGameTimeFactor(const float fTimeFactor);

    virtual bool change_level(NET_Packet& net_packet, ClientID sender);
    virtual void save_game(NET_Packet& net_packet, ClientID sender);
    virtual bool load_game(NET_Packet& net_packet, ClientID sender);
    virtual void reload_game(NET_Packet& net_packet, ClientID sender);
    virtual void switch_distance(NET_Packet& net_packet, ClientID sender);
    virtual BOOL CanHaveFriendlyFire() { return FALSE; }
    virtual void teleport_object(NET_Packet& packet, u16 id);
    virtual void add_restriction(NET_Packet& packet, u16 id);
    virtual void remove_restriction(NET_Packet& packet, u16 id);
    virtual void remove_all_restrictions(NET_Packet& packet, u16 id);
    virtual bool custom_sls_default() { return !!m_alife_simulator; };
    virtual void sls_default();
    virtual shared_str level_name(const shared_str& server_options) const;
    virtual void on_death(CSE_Abstract* e_dest, CSE_Abstract* e_src);
    void restart_simulator(LPCSTR saved_game_name);

    IC xrServer& server() const
    {
        VERIFY(m_server);
        return (*m_server);
    }

    // Шаг 7/10: второму клиенту одиночной игры (listen-сервер) мир уезжает
    // марионетками, но своего объекта у него нет - ни актора, ни камеры.
    // Здесь ему спавнится наблюдатель, как это делает game_sv_mp::SpawnPlayer
    // для мультиплеера.
    virtual void OnPlayerConnect(ClientID id_who) override;

    IC CALifeSimulator& alife() const
    {
        VERIFY(m_alife_simulator);
        return (*m_alife_simulator);
    }

    // Стартовая позиция игры - положение актёра хоста в момент его создания
    // (новая игра: точка из all.spawn; загрузка: сохранённая). Сюда встают
    // подключающиеся игроки. Заполняется в OnCreate.
    bool m_start_known{false};
    Fvector m_start_position{};
    Fvector m_start_angle{};
    u32 m_start_node{u32(-1)};
    u16 m_start_graph{u16(-1)};

    // net44 (bylo net42, no OnCreate ne vyzyvaetsya dlya aktera hosta): vydan
    // li hostu startovyy nabor (PM + 60 patronov) - sm. Update().
    bool m_host_kit_given{false};
};
