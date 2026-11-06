#pragma once
// net187 (R2, doc/refactor_mp.md §5.3): роль процесса и жетоны полномочий.
//
// Семейство дефектов №1: код спрашивал режим игры (IsGameTypeSingle,
// IsPuppetClient) вместо роли и исполнял серверную логику на клиенте или
// клиентскую на сервере. В модели 17a роль процесса одна из трёх: уровня нет;
// сервер (мир, A-Life, скрипты); клиент (вид мира сервера).
//
// Серверная логика принимает const ServerAuthority&, клиентская -
// const ClientView&. Жетон получают только в точке входа (приём сообщения,
// кадр уровня, вызов скрипта) через as_server()/as_client(), и только в своей
// роли: в чужой роли optional пуст. Вызвать серверную функцию там, где жетона
// нет, нельзя - не скомпилируется.
#include "Core/xrCore/xr_types.h"

#include <optional>

namespace mp
{
enum class Role : u8
{
    none,   // уровня нет (меню)
    server, // мир этого процесса - настоящий
    client, // вид мира сервера
};

[[nodiscard]] Role current_role() noexcept;

class ServerAuthority;
class ClientView;

// Жетон стороны, если процесс сейчас в этой роли.
[[nodiscard]] std::optional<ServerAuthority> as_server() noexcept;
[[nodiscard]] std::optional<ClientView> as_client() noexcept;

struct TestTokens; // только src/xrTests

class ServerAuthority final
{
    ServerAuthority() noexcept = default;
    friend std::optional<ServerAuthority> as_server() noexcept;
    friend struct TestTokens;
};

class ClientView final
{
    ClientView() noexcept = default;
    friend std::optional<ClientView> as_client() noexcept;
    friend struct TestTokens;
};
} // namespace mp
