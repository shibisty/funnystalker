#pragma once

// net181: учётная запись игрока. Раньше - профиль GameSpy (profile id, клан, онлайн,
// награды, load_account из login_manager); теперь только имя. Без логина GameSpy оно
// и раньше было пустым у клиента: сервер берёт имя из /name= опций подключения и
// уникализирует его (game_sv_GameState::CheckPlayerName), дальше оно расходится
// в player state.
class player_account
{
public:
    player_account() = default;

    shared_str const& name() const { return m_player_name; }
    void net_Import(NET_Packet& P);
    void net_Export(NET_Packet& P);
    static void skip_Import(NET_Packet& P);
    void set_player_name(char const* new_name);

protected:
    shared_str m_player_name{ "" };
}; // class player_account
