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
