// net187 (R2): роль процесса - см. role.h
#include "StdAfx.h"
#include "mp/core/role.h"

namespace mp
{
Role current_role() noexcept
{
    if (!g_pGameLevel)
        return Role::none;
    // После I3 (net181) других режимов нет: уровень без сервера - клиент
    // модели 17a (то, что CLevel::IsPuppetClient называл марионеткой).
    return Level().IsServer() ? Role::server : Role::client;
}

std::optional<ServerAuthority> as_server() noexcept
{
    if (current_role() != Role::server)
        return std::nullopt;
    return ServerAuthority{};
}

std::optional<ClientView> as_client() noexcept
{
    if (current_role() != Role::client)
        return std::nullopt;
    return ClientView{};
}
} // namespace mp
