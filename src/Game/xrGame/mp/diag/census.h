#pragma once
#include "Game/xrGame/objects/base/gameplay_api.h" // net1257: XRGAMEPLAY_DATA
// net194 (R6): перепись событий M_EVENT (net153) - канал events (diag.h).
//
// Клиент: сколько и каких событий он ОТПРАВИЛ серверу (CLevel::Send) и
// ПОЛУЧИЛ (cl_Process_Event), события на неизвестный объект, рядом - инвентарь
// и ПДА актёра (дошли ли подбор, выброс, покупка до предметов, а не только до
// пакетов). Сервер: события от чужих клиентов (не от SV_Client) по типам и
// судьба запросов владения (Process_event_ownership выходит молча по многим
// причинам - считается каждая). Строки - раз в секунду и только при
// изменении: "~ diag.events: client ..." и "~ diag.events: server ...".
//
// При выключенном канале функции ничего не считают.
#include "Core/xrCore/xr_diag.h" // net750
#include "Core/xrCore/xr_types.h"

class NET_Packet;

namespace mp::diag::census
{
// Имя игрового события для логов; nullptr - неизвестное.
[[nodiscard]] pcstr event_name(u16 type);

// Чем кончился запрос владения (GE_OWNERSHIP_TAKE).
enum class Ownership : u8
{
    take, // пришёл запрос (считается всегда, затем - один из исходов)
    ok,
    no_parent,
    no_entity,
    parent_invalid,
    entity_invalid,
    has_parent,
    untrusted,
    dead,
    touch_reject,
};

inline constexpr u8 ownership_count = 10;

#if XR_DIAG
// ---- клиент
void client_sent(const NET_Packet& packet); // пакет u_EventGen (прочие игнорируются)
void client_received(u16 type);
void client_unknown_dest();

// ---- сервер
// Событие от чужого клиента; has_receiver - нашёлся ли объект-получатель.
void server_event(u16 type, bool has_receiver);

void ownership(Ownership what);

// Отчёт сервера (после обработки события: счётчики владения обновились).
void server_report();

// net1249 (G1b.16): тела - домен (census.cpp: карта, ПДА); механизм (уровень, сервер) зовёт через таблицу
// (экземпляр - objects/base/domain_hooks.cpp, заполняет census.cpp при загрузке модуля)
struct hooks_t
{
    void (*client_sent)(const NET_Packet& packet){};
    void (*client_received)(u16 type){};
    void (*client_unknown_dest)(){};
    void (*server_event)(u16 type, bool has_receiver){};
    void (*ownership)(Ownership what){};
    void (*server_report)(){};
};

extern XRGAMEPLAY_DATA hooks_t hooks; // net1257

inline void client_sent(const NET_Packet& packet)
{
    hooks.client_sent(packet);
}

inline void client_received(u16 type)
{
    hooks.client_received(type);
}

inline void client_unknown_dest()
{
    hooks.client_unknown_dest();
}

inline void server_event(u16 type, bool has_receiver)
{
    hooks.server_event(type, has_receiver);
}

inline void ownership(Ownership what)
{
    hooks.ownership(what);
}

inline void server_report()
{
    hooks.server_report();
}
#else  // net750: Release и Master Gold - перепись не компилируется
inline void client_sent(const NET_Packet&) {}

inline void client_received(u16) {}

inline void client_unknown_dest() {}

inline void server_event(u16, bool) {}

inline void ownership(Ownership) {}

inline void server_report() {}
#endif // XR_DIAG
} // namespace mp::diag::census
