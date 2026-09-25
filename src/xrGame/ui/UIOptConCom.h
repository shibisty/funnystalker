#pragma once

// net181: от опций сетевой игры (режим, слоты, фильтры списка серверов GameSpy) осталось
// только имя игрока - mm_net_player_name, оно же уходит серверу в /name=.
class CUIOptConCom
{
public:
    CUIOptConCom() = default;

    void Init();

protected:
    string64 m_playerName{};

    void ReadPlayerNameFromRegistry();
    void WritePlayerNameToRegistry();
};
