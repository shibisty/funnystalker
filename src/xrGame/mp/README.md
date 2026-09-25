# xrGame/mp — сетевая модель 17a

Сюда по шагам R1–R6 (doc/refactor_mp.md §2) переезжает код модели «мир на
сервере, клиент — вид»: `core/` (роли, id, сессия, контекст игрока),
`protocol/` (сообщения и кодек), `server/`, `client/`, `diag/`.

Правила каталога (проверяются):

* Строгие предупреждения: `/W4 /permissive- /we4062 /we4700 /we4701` для
  `mp/**/*.cpp` (xrGame.vcxproj, `Update="mp\**\*.cpp"`; CMake — свойства
  исходников в xrGame/CMakeLists.txt). Заголовки `mp/` те же флаги получают в
  `xrTests`.
* Ворота `tools/ci/gates.py`: здесь нет `IsPuppetClient`, `IsGameTypeSingle`
  (роль спрашивают у `mp/core`) и `VERIFY(` (в Release пуст — `XR_EXPECT` из
  `core/expect.h`).
* Код без зависимостей от мира (`core/`, `protocol/`) покрывается тестами в
  `src/xrTests`.

## Как добавить сообщение игрока (`protocol/`, R1)

1. Событие `GE_PLAYER_*` в `xrServerEntities/xrMessages.h`.
2. Структура нагрузки с `template <class Ar> void serialize(Ar& ar)` и
   `operator==` (для тестов); перечисления в ней — с `wire_valid(E)`.
3. `PlayerMsg::x` и `msg_traits<PlayerMsg::x>` в `protocol/messages.h`:
   событие, имя, `to_server` / `to_client` (`none` — в эту сторону не ходит).
4. Отправка: `player_msg::to_server(actor_id, payload)` или
   `player_msg::to_client(client_id, actor_id, payload)`.
5. Обработчик: перегрузка `operator()` в `IntentHandlers`
   (`mp/server/intents.cpp`, намерение) или `ViewHandlers`
   (`mp/client/views.cpp`, вид). Забыли — не соберётся. Проверки намерения —
   `mp/server/intent_guard.h`, решения — `mp/server/rules.h` (с тестами).
6. Round-trip в `src/xrTests/test_protocol.cpp`.

Белый список сервера и имена для логов берутся из реестра сами.
