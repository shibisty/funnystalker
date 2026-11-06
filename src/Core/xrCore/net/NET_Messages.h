#pragma once
#pragma pack(push, 1)

// Флаги отправки. Имена остались от DirectPlay, потому что их знают вызывающие
// в xrGame (net_flags, DPNSEND_GUARANTEED); значения теперь наши. Транспорт
// (GNS через transport/, бывший xrNet2) читает из них ровно два бита: GUARANTEED выбирает
// надёжный канал, IMMEDIATELLY сбрасывает буфер склейки. Остальные приняты
// ради совместимости и ничего не делают: у GNS нет приоритетов на сообщение,
// а порядок внутри надёжного канала он держит сам.
#define DPNSEND_NOCOMPLETE 0x0001
#define DPNSEND_GUARANTEED 0x0008
#define DPNSEND_NONSEQUENTIAL 0x0020
#define DPNSEND_PRIORITY_HIGH 0x0040
#define DPNSEND_IMMEDIATELLY 0x0100

IC u32 net_flags(
    bool bReliable = false, bool bSequental = true, bool bHighPriority = false, bool bSendImmediatelly = false)
{
    return (bReliable ? DPNSEND_GUARANTEED : DPNSEND_NOCOMPLETE) | (bSequental ? 0 : DPNSEND_NONSEQUENTIAL) |
        (bHighPriority ? DPNSEND_PRIORITY_HIGH : 0) | (bSendImmediatelly ? DPNSEND_IMMEDIATELLY : 0);
}

// Системные сообщения транспорта. Все начинаются с двух подписей; дальше их
// различает размер (старые MSYS_CONFIG и MSYS_PING - так было всегда) или
// поле kind (новые, появившиеся вместе с GNS: рукопожатие вместо
// DirectPlay-перечисления хостов и данных игрока в DPN_PLAYER_INFO).
#define NET_SYS_SIGN1 0x12071980
#define NET_SYS_SIGN2 0x26111975

enum : u32
{
    NET_SYS_HELLO = 1, // клиент -> сервер, сразу после соединения: кто я
    NET_SYS_DESCR = 2, // сервер -> клиент: описание игры (карта, версия, url)
    NET_SYS_REJECT = 3, // сервер -> клиент: отказ, причина внутри
    NET_SYS_RIGHTS = 4, // сервер -> клиент: права на сессии (net1074, RL1)
};

enum : u32
{
    NET_REJECT_BANNED = 1,
    NET_REJECT_PASSWORD = 2,
    NET_REJECT_FULL = 3,
    NET_REJECT_SUBNET = 4,
    NET_REJECT_OTHER = 5,
};

struct MSYS_CONFIG
{
    u32 sign1; // 0x12071980;
    u32 sign2; // 0x26111975;
};

struct MSYS_PING
{
    u32 sign1; // 0x12071980;
    u32 sign2; // 0x26111975;
    u32 dwTime_ClientSend;
    u32 dwTime_Server;
    u32 dwTime_ClientReceive;
};

struct MSYS_HELLO
{
    u32 sign1;
    u32 sign2;
    u32 kind; // NET_SYS_HELLO
    char name[64];
    char pass[64]; // пароль игрока (pass=), не сессии
    char session_password[64]; // пароль сессии (psw=)
    u32 process_id;
    u32 flags; // NET_HELLO_WANT_SDK ... (net1074)
    char sdk_password[64]; // sdkpsw= клиента; сервер сверяет со своим
};

enum : u32
{
    NET_HELLO_WANT_SDK = 1, // процесс запущен с -sdk и просит право SDK
};

struct MSYS_RIGHTS
{
    u32 sign1;
    u32 sign2;
    u32 kind; // NET_SYS_RIGHTS
    u32 rights; // маска netrights::right_*
};

struct MSYS_DESCR
{
    u32 sign1;
    u32 sign2;
    u32 kind; // NET_SYS_DESCR
    char map_name[128];
    char map_version[128];
    char download_url[512];
    char game_type[64]; // "single", "deathmatch", ...; пусто у старого сервера
    char spawn_name[128]; // имя спавна (all) - откуда клиенту брать game graph
};

struct MSYS_REJECT
{
    u32 sign1;
    u32 sign2;
    u32 kind; // NET_SYS_REJECT
    u32 code;
    char reason[128];
};

#pragma pack(pop)
