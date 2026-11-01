#pragma once
// net1074 (RL1): права клиента на сессии. Чистая политика без зависимостей от
// сокетов - чтобы проверять в xrTests. Решение принимает сервер, клиент только
// просит (флаг в HELLO) и получает итог в MSYS_RIGHTS.
#include <cstring>

namespace netrights
{
enum : unsigned
{
    right_none = 0,
    right_sdk = 1u << 0, // SDK-клиент: привилегированные команды/инструменты
    right_all = right_sdk,
};

enum class SdkGrant
{
    granted_password, // пароль сервера (sdkpsw=) совпал
    granted_loopback, // пароль не задан, клиент на этой же машине
    granted_by_host, // хост/локальный клиент
    denied_not_requested,
    denied_bad_password,
    denied_remote_no_password, // пароль не задан, а клиент не локальный
};

inline bool granted(SdkGrant g)
{
    return g == SdkGrant::granted_password || g == SdkGrant::granted_loopback || g == SdkGrant::granted_by_host;
}

inline const char* reason(SdkGrant g)
{
    switch (g)
    {
    case SdkGrant::granted_password: return "password";
    case SdkGrant::granted_loopback: return "loopback, no sdkpsw";
    case SdkGrant::granted_by_host: return "host";
    case SdkGrant::denied_not_requested: return "not requested";
    case SdkGrant::denied_bad_password: return "bad sdkpsw";
    case SdkGrant::denied_remote_no_password: return "remote peer and no sdkpsw configured";
    }
    return "?";
}

// requested - SDK-флаг в HELLO; server_pw - sdkpsw= сервера (пусто = не задан);
// client_pw - что прислал клиент; loopback - адрес 127.x; is_host - локальный клиент хоста.
inline SdkGrant decide_sdk_grant(
    bool requested, const char* server_pw, const char* client_pw, bool loopback, bool is_host)
{
    if (is_host)
        return SdkGrant::granted_by_host;
    if (!requested)
        return SdkGrant::denied_not_requested;
    if (server_pw && server_pw[0])
        return client_pw && std::strcmp(server_pw, client_pw) == 0 ? SdkGrant::granted_password :
                                                                      SdkGrant::denied_bad_password;
    return loopback ? SdkGrant::granted_loopback : SdkGrant::denied_remote_no_password;
}
} // namespace netrights
