# План рефакторинга сетевого слоя (шаг 17R)

Цель — навести порядок в том, что наросло за net153–net173, прежде чем
продолжать 17.6: одна структура для модели 17a, тесты, и чтобы типовые
ошибки ловил компилятор, а не лог сервера.

Правила на весь рефакторинг:

* **Поведение не меняется** ни на одном этапе. Каждый этап собирается,
  проходит тесты и дымовой прогон «сервер + 2 клиента»; только потом
  следующий.
* **История — в `doc/roadmap.md`, в коде — механизм.** Комментарий объясняет,
  как и почему работает код сейчас; тег `netNNN` остаётся короткой ссылкой на
  запись в roadmap, без пересказа «раньше было так».
* **Новый код — в `src/xrGame/mp/`** со строгими настройками компилятора;
  старый код движка трогаем только там, где он вызывает `mp/`.

---

## Решения 24.09

* Старые режимы мультиплеера OpenXRay (DM/TDM/AHunt/CTA, вкладка «Сетевая
  игра») удаляются вместе с GameSpy (этап I3).
* CMake остаётся: ночная сборка Ubuntu в CI, в CMake подключается настоящий
  транспорт GNS (этап I2).
* Тесты — doctest. Формат пакетов менять можно. Поддерживаются оба пути сборки
  (`engine.sln` и CMake). luacheck — ставим. Теги `netNNN` в коде остаются.

## 0. Инфраструктура репозитория (идёт первой)

Сетевой рефакторинг опирается на CI и на чистое дерево модулей, поэтому сначала —
то, что решено раньше и не сделано, плюс починка `.github`.

### 0.1 `.github`: что делает сейчас и почему красное

Весь каталог унаследован от апстрима OpenXRay и рассчитан на их репозиторий:

| Файл | Что делает | В этом форке |
|---|---|---|
| `workflows/cibuild.yml` | msbuild `engine.sln` 4 конфигурации × x64/x86; CMake на Ubuntu (gcc, clang, arm64), Alpine ×2, Fedora, macOS × 4 конфигурации; FreeBSD/OpenBSD/NetBSD; Flatpak ×2 | ~50 заданий на каждый push; красное (см. ниже) |
| `workflows/stylecheck.yml` | пробелы/табы, хвостовые пробелы, перевод строки в конце; UTF-8 без BOM и LF; `git clang-format` по последнему коммиту | красное по всему дереву |
| `workflows/mirror.yml` | зеркала на Bitbucket/gitflic/abf | условие `github.repository == 'OpenXRay/xray-16'` — у нас всегда пропуск |
| `workflows/labeler.yml` + 4 конфига `labeler*.yml` | метки PR по путям | метки и владельцы апстрима |
| `dependabot.yml` | еженедельные PR: подмодули и версии actions | отсюда три открытых PR |
| `CODEOWNERS`, `FUNDING.yml`, `ISSUE_TEMPLATE` | люди и спонсоры апстрима | к форку не относятся |

**Почему красная сборка Windows** (по конфигурации; лог задания подтвердит):
`xrNetServer.vcxproj` линкует `GameNetworkingSockets_s.lib` и `libprotobuf.lib`
из `build\deps\stage`, которые собирает `tools\deps\build_net2.cmd` локально. В
CI этого шага нет → заголовки/библиотеки GNS не найдены. x86 не соберётся в
принципе (зависимости собраны только под x64). Вторая возможная причина —
`windows-latest` с другой студией: `build_net2.cmd` требует ровно VS 2022
(v143), иначе те же неразрешённые символы, что уже ловили локально.

**Почему красный StyleCheck** — не последний коммит, а всё дерево (проверки
пробелов и кодировки идут по всем файлам): по 4646 файлам `src`, изменённым в
этой истории, — 346 с хвостовыми пробелами, 67 без перевода строки в конце,
6 не в UTF-8 (`alife_update_manager.cpp`, `map_manager.cpp`,
`visual_memory_manager.h`, `xrServer_Objects_ALife.h`, `Sound.cpp`, `Sound.h`).

**Сборки CMake** (Linux/macOS/BSD/Flatpak): `xrNetServer` там собран на
заглушках `xrNetServer/empty`, в коде есть Windows-only места (сторож
зависаний — `SuspendThread`); эти задания либо падают, либо собирают не ту
игру.

**Три PR dependabot** (checkout 6→7, labeler 6.0.1→7.0.0,
cross-platform-actions 0.32→1.6) красные потому же, что и `main`; после
переписывания workflow они не нужны — закрыть.

### 0.2 Новый `.github`

* `workflows/build.yml` — Windows, `windows-2022` (закреплённая VS 2022 /
  v143), x64 Release на каждый push/PR; Debug — по расписанию раз в сутки.
  Шаги: checkout с подмодулями → кэш `build/deps/stage` (ключ — SHA
  подмодулей GNS/protobuf + хэш `build_net2.cmd`) → `build_net2.cmd` при
  промахе → `nuget restore` → `msbuild` → `xrTests.exe` → артефакт по желанию.
  ~1 задание вместо ~50.
* `workflows/checks.yml` — стиль (те же три проверки, но на чистом дереве) +
  ворота из §5.10 + luacheck.
* `workflows/cmake.yml` — **по решению**: одна сборка Ubuntu gcc Release,
  не блокирующая, раз в сутки, чтобы CMake не сгнил; или убрать совсем.
* `dependabot.yml` — только `github-actions` (раз в месяц); `gitsubmodule`
  убрать: автоподъём LuaJIT/protobuf/GNS ломает зафиксированные версии (protobuf
  21.12 выбран сознательно).
* Удалить: `mirror.yml`, `labeler.yml` и `labeler*.yml`, `CODEOWNERS`,
  `FUNDING.yml`; `ISSUE_TEMPLATE` — по решению.
* Разовый коммит нормализации: хвостовые пробелы, перевод строки в конце,
  6 файлов → UTF-8 (сверить, что строковые литералы в них не cp1251 по смыслу —
  иначе перенести в строковые таблицы). Отдельным коммитом, без правок кода,
  чтобы `git blame` можно было пропустить через `.git-blame-ignore-revs`.

### 0.3 Слияние `xrNet2` → `xrNetServer` (решение 23.09, шаг A2)

* `src/xrNet2/xrNet2.{h,_gns.cpp}` → `src/xrNetServer/transport/`; каталог
  `src/xrNet2` удаляется.
* Удалить стенд: `src/xrNet2/probe/`, `src/xrNet2/CMakeLists.txt` (он собирал
  только стенд), `tools/deps/build_net2_probe.cmd`. Замена — loopback-тест в
  `xrTests` (клиент↔сервер в одном процессе).
* `src/xrNetServer/empty/` — заглушки для CMake: либо CMake получает настоящий
  транспорт (GNS через `find_package` из того же stage), либо остаётся на
  заглушках, но явно (`XRAY_NET_STUB`), — зависит от решения по CMake в 0.2.
* Слои внутри `xrNetServer`: `transport/` (GNS, два канала) и `protocol/`
  (`IPureClient`/`IPureServer`, мультипакет+LZO, статистика, `ip_filter`,
  `AuthCheck`, `PlayersMonitor`, `NET_Log`); `vcxproj`/`.filters`/CMake,
  include-пути у потребителей (xrGame, xrEngine).

### 0.4 Удаление GameSpy

Больше не используется. Удаляется:

* проект `src/xrGameSpy` (из `engine.sln` и CMake) и подмодуль
  `Externals/GameSpy` + `Externals/GameSpy.vcxproj(.filters)`;
* в xrGame — только-GameSpy файлы: `xrGameSpyServer*.{h,cpp}`,
  `xrGameSpy_GameSpyFuncs.cpp`, `Level_GameSpy_Funcs.cpp`,
  `gamespy/GameSpy_QR2_callbacks.cpp`, `account_manager*`, `login_manager*`,
  `ui/ServerList.*`, `ui/UICDkey.*`;
* вызовы в общих файлах: `xrServer.h`, `xrServer_Connect.cpp`,
  `xrServer_CL_connect.cpp`, `Level_start.cpp`, `MainMenu.*`,
  `console_commands*.cpp`, `game_sv_base.cpp`, `game_sv_mp.cpp`,
  `game_cl_mp.cpp`, `ui/UIMMShniaga.cpp`, `ui/UIOptConCom.cpp`,
  `RegistryFuncs.cpp`.

Всего около 30 файлов xrGame. Большая часть этих мест — старые режимы
мультиплеера апстрима (DM/TDM/AHunt/CTA, список серверов, CD-ключ, логин
GameSpy); см. вопрос 6 ниже.

---

## 1. Что есть сейчас (замер 24.09)

Модель 17a (мир на сервере, клиент — вид) реализована, но разложена по
случайным местам:

| Часть модели | Где живёт сейчас |
|---|---|
| Контекст игрока | `player_context.h`; `player_db_actor.h/.cpp` (хук `db.actor`) |
| Намерения клиент → сервер (отправка) | `ActorInput.cpp` (use), `trade2.cpp`/`trade.cpp` (торговля), `ui/UITalkWnd.cpp` (разговор), `ui/UIInventoryUpgradeWnd.cpp`, `ui/UIActorMenu_script.cpp`, `ui/UIActorMenuUpgrade.cpp` (апгрейд) |
| Намерения (обработка на сервере) | `switch` в `Actor_Events.cpp` (532 строки), `actor_communication.cpp` (remote_talk, 700), `remote_upgrade.cpp` |
| Вид сервер → клиент | `player_present` внутри `level_script.cpp` (1476), вид разговора в `actor_communication.cpp`, вид апгрейда в `remote_upgrade.cpp`, `pda_projection.cpp` (699 строк, 7 разделов) |
| Маршрутизация и проверка отправителя | белый список в `xrServer_process_event.cpp` |
| Диагностика | перепись событий net153 (`Level.cpp`, `Level_network.cpp`, `xrServer_process_event*.cpp`), перепись биндеров net157 (`script_binder.cpp`), физика net161 (`PhysicObject.cpp`), зонды монстров net148 (`CustomMonster.cpp`, `base_monster.cpp`), сторож зависаний net165 (`Level.cpp`), поток прогрева голоса net168 (`ai_stalker.cpp`), метрика net172 |

Цифры, из которых следует план:

* **8 событий `GE_PLAYER_*`, каждое правится в 4 местах**: `xrMessages.h`,
  белый список в `xrServer_process_event.cpp`, имена в `Level.cpp`, `switch` в
  `Actor_Events.cpp`. Забыли одно место — событие молча не доходит; ошибку
  видно только в игре.
* **Упаковка пакетов вручную, две половины**: запись на одной стороне и чтение
  на другой нигде не связаны. Любая асимметрия — мусор в полях без ошибки.
* `owner_client()` — **3 копии** (`actor_communication.cpp`,
  `pda_projection.cpp`, `remote_upgrade.cpp`).
* Проверки роли разбросаны: `IsPuppetClient()` — 26 вызовов в 16 файлах,
  `OnServer()` — 137, `IsGameTypeSingle()` — 218. Это семейство дефектов №1
  (код спрашивает режим игры вместо роли).
* Маркеры `netNNN` — в ~150 файлах, из них в `Level.cpp` — 63;
  `Level.cpp` вырос до 1657 строк, в основном за счёт диагностики.
* **Тестов нет.** Уровень предупреждений — `Level2` (с `/WX`), стандарт C++20.
  CI (GitHub Actions) собирает, `stylecheck.yml` проверяет стиль;
  `.clang-format` есть.

---

## 2. Целевая структура `src/xrGame/mp/`

```
mp/
  core/
    role.h            роли процесса и «жетоны полномочий» (см. §5.3)
    ids.h             строгие типы id: ObjectId, ActorId, ItemId
    session.h/.cpp    клиент ↔ актёр: owner_client, is_remote_player,
                      send_to_owner(actor, msg), перечисление игроков
    player_context.h  (перенос как есть)
  protocol/           зависит только от xrCore — полностью тестируемый
    codec.h           архивы NET_Packet: Writer / Reader с одним serialize()
    messages.h        enum class PlayerMsg + реестр (см. §5.1)
    use.h talk.h trade.h upgrade.h pda.h present.h   структуры сообщений
  server/
    intents.cpp       диспетчер намерений по реестру + intent_guard
    use.cpp           из Actor_Events.cpp (GE_PLAYER_USE_OBJECT)
    talk.cpp          remote_talk из actor_communication.cpp
    trade.cpp         из Actor_Events.cpp (GE_PLAYER_TRADE)
    upgrade.cpp       из remote_upgrade.cpp
    present.cpp       player_present из level_script.cpp
    pda/              pda_projection по разделам: map, tasks, news,
                      player, trade_prices, stats (+ общий sender)
    db_actor_hook.cpp из player_db_actor.cpp
  client/
    intents.cpp       отправка намерений (сейчас в UI и trade2.cpp)
    talk.cpp upgrade.cpp pda.cpp present.cpp   применение видов
  diag/
    diag.h/.cpp       счётчики, лог с ограничением частоты, флаги -mp_diag
    census.cpp        перепись событий net153 (по умолчанию выключена)
    hang_watchdog.cpp сторож зависаний net165 (из Level.cpp)
```

Сервер при этом делится на тонкий слой **«собрать из мира»** (обращается к
`CActor`, `CInventoryOwner`, Lua — без тестов) и слой **«решить и
закодировать»**, который работает с простыми структурами и покрывается
тестами.

UI (`UITalkWnd`, `CUIActorMenu`, окна ПДА) вызывает только `mp/client/*`; сам
пакетов не собирает и `IsPuppetClient()` не спрашивает.

---

## 3. Что убрать

| Что | Где | Почему |
|---|---|---|
| Зонды монстров net148 | `CustomMonster.cpp`, `base_monster.cpp` | задача закрыта net152 |
| Перепись биндеров net157 | `script_binder.cpp` | вопрос закрыт; остаётся только ошибка «биндер упал в update» |
| Перепись физики net161 | `PhysicObject.cpp` | репликация остаётся, счётчики — нет |
| Перепись событий net153 по умолчанию | `Level.cpp`, `Level_network.cpp`, `xrServer_process_event*.cpp` | переезжает в `diag/census.cpp`, включается флагом |
| Три копии `owner_client()` | см. §1 | → `session` |
| Ручные `w_*`/`r_*` в 8 сообщениях | `remote_talk`, `remote_upgrade`, `pda_projection`, `player_present`, торговля, use | → `protocol/` |
| `switch` с именами событий | `Level.cpp` (`net153_event_name`) | строится из реестра |
| Мёртвые ветки и закомментированный код, оставшиеся после правок net154–net166 | UI марионетки, `trade.cpp` | чистка по ходу переноса |

---

## 4. Что совместить

* **Отправка владельцу актёра**: вид разговора, вид апгрейда, разделы ПДА,
  команды `present` → одна `session::send_to_owner(actor, msg)`.
* **Проверки намерений**: сейчас белый список в `Process_event` плюс проверки
  внутри каждого обработчика (с тем ли НПС говорит, свой ли предмет,
  дистанция). Станет `intent_guard`: `require_owner`,
  `require_talking_to(actor, npc)`, `require_owns(actor, item)`,
  `require_near(actor, obj, r)`. Каждый отказ логируется одной строкой одного
  формата.
* **Проверки роли** в коде `mp/` → API `role` (§5.3) вместо
  `IsPuppetClient`/`OnServer`/`IsGameTypeSingle`.
* **Диагностика**: семь самодельных зондов → один модуль `diag` с флагами и
  общим форматом строк.

---

## 5. Что ловить на этапе компиляции

1. **Реестр сообщений.** Вводятся `enum class PlayerMsg : u16` и
   `msg_traits<PlayerMsg::X>`: направление, тип полезной нагрузки, обработчик
   или применитель. Реестр — constexpr-таблица, для неё
   `static_assert(size == count)`. Добавили сообщение без маршрута или без
   обработчика — сборка падает. Белый список `Process_event` и имена для
   переписи генерируются из таблицы.
2. **Одна функция `serialize(Ar&)`** на запись и чтение (как `serialize` в
   boost/cereal): асимметрия невозможна по построению. Вводится
   `concept Serializable`; для сообщений с ограниченным размером —
   `static_assert(max_size<M>() <= NET_PacketSizeLimit)`.
3. **Жетоны полномочий.** Серверные функции принимают `const ServerAuthority&`,
   клиентские применители — `const ClientView&`. Жетон создаётся только в
   точках входа (`friend`). Вызвать серверную логику из клиентского пути (или
   наоборот) нельзя: не скомпилируется. Это и есть семейство дефектов №1.
4. **Строгие id**: `enum class ObjectId : u16` без неявных преобразований.
   Перепутанный порядок `this_id`/`partner_id`, как в торговле, становится
   ошибкой типа.
5. **`enum class` для операций** вместо `u8`-констант, `switch` без
   `default`, флаг `/we4062` (необработанный элемент перечисления — ошибка):
   забытый `case` не соберётся.
6. **`[[nodiscard]]`** на функциях, возвращающих статус: в `mp/`, а также
   `Manager::upgrade_install`, `verify_upgrade` и подобные.
7. **Строже предупреждения для `mp/`**: `/W4 /permissive- /we4062 /we4700
   /we4701` (плюс неинициализированные переменные); отдельная конфигурация CI
   с `/analyze` для `mp/`. Остальной движок остаётся на `Level2` — поднимать
   его целиком нереально.
8. **`VERIFY` в Release пуст (семейство №2).** В `mp/` вместо `VERIFY` для
   условий времени исполнения — `XR_EXPECT(cond, action)`: лог плюс возврат в
   любой конфигурации. Проверка CI: `VERIFY(` в `mp/` запрещён.
9. **Скрипты**: `luacheck` по `gamedata/scripts` (кодировка cp1251), глобальные
   имена из `lua_help.script`. Ловит необъявленные глобальные вроде `victim`
   и опечатки в именах функций до запуска игры.
10. **Проверки-«ворота» в CI** (grep): в `mp/` нет `IsPuppetClient` /
    `IsGameTypeSingle` / `VERIFY(`; нет `namespace netNNN` вне `mp/diag`;
    число `db.actor` в модулях мира не растёт (скрипт метрики
    `tools/metrics/db_actor.py`, это метрика 17.6).

---

## 6. Тесты

**Инструмент** — doctest: один заголовок, быстрая сборка, дружит с MSVC.
Подключается в `Externals`. Новый проект `src/xrTests` (vcxproj и цель CMake)
линкуется с xrCore, а для Lua-тестов — с LuaJIT. Запускается в CI отдельным
шагом.

**Уровень 1 — модульные тесты (CI).**

* Протокол: запись → чтение → равенство для каждого сообщения на случайных
  данных; предел размера; повреждённый пакет не читается за границу.
* ПДА: раздел → байты → раздел; тот же мир даёт тот же CRC; применение
  разницы (карта, задания).
* Вид апгрейда: кодек; `net_install_upgrade` не ставит апгрейд дважды
  (регрессия net171).
* `player_context`: вложенность, восстановление, `thread_local`.
* Хук `db.actor` в чистом LuaJIT с поддельными `db` и `level`: мир и контекст,
  вход и выход игрока, цепочка `__index` к `_G` (регрессия net172).
* `session` и `intent_guard` на поддельных источниках.

Чтобы серверную логику можно было тестировать, «решающая» часть
обработчиков берёт данные через узкие интерфейсы (например, «источник
заданий» или «цена предмета»), а не через `Level()` и `CActor`.

**Уровень 2 — тесты скриптов (CI).** Запускалка `tools/luatest` на LuaJIT с
заглушками API движка (`game_object`: id, position, alive, talk_partner;
`level.player_*`). Проверяются `xr_meet.meet_actor`, функции
`inventory_upgrades.*` с поддельными деньгами `db.actor` и `db.add_actor` /
`db.del_actor` через хук.

**Уровень 3 — дымовой прогон (локально, нужны игровые данные).**
`tools/mp_smoke.ps1` поднимает `-headless` сервер и 2 клиента с новым ключом
`-autotest <сценарий>`. Сценарий — программируемый ввод: подключиться,
пройти, открыть дверь, поговорить, выбрать фразу, купить, улучшить,
отключиться. Потом прогон проверяет логи: нужные маркеры есть, «stack trace»
и строк `! net` нет. Результат — короткий отчёт.

**Регрессии** из уже исправленных ошибок становятся тестами: курс монстра
(net152), удаление предмета (net160), цена (net167), двойной апгрейд (net171),
двойная награда (net173), затирание `db.actor` (net172).

---

## 7. Порядок работ

Каждый этап — одна-две сессии, поведение не меняется. Критерий готовности
этапа: тесты зелёные, дымовой прогон с двумя клиентами без изменений,
«ворота» CI проходят.

| Этап | Содержание |
|---|---|
| **I1. CI** | новый `.github` (§0.2), коммит нормализации стиля, закрыть PR dependabot. Первым — чтобы всё остальное проверялось. **Сделано 24.09 (net174)**, ждёт лога первого прогона. |
| **I2. Сеть** | `xrNet2` → `xrNetServer/transport`, удаление стенда и `empty/` (§0.3); GNS и protobuf — проекты решения вместо `build_net2.cmd`. **Сделано 24.09 (net175, net176)**, ждёт сборки. |
| **I3. GameSpy** | удаление проекта, подмодуля и ~30 мест в xrGame (§0.4). **Сделано 24.09 (net181)** вместе со старыми режимами, MP-демо и античитом; ждёт сборки. |
| **R0. Основа** | doctest + `xrTests` + шаг CI; `mp/` со строгими флагами; luacheck + конфиг; скрипт метрики `db.actor`; «ворота» grep. Кода игры не трогаем. **Сделано 24.09 (net185)**; единственная правка контента — синтаксическая ошибка в `zone_no_weapon.script` ТЧ, найденная luacheck. Ждёт сборки `xrTests`. |
| **R1. Протокол** | `protocol/` для всех 8 `GE_PLAYER_*`, реестр, генерация белого списка и имён; тесты round-trip. **Сделано 24.09 (net186)**, формат байт прежний; ждёт сборки и дымового прогона. |
| **R2. Сессия и роли** | `session`, `role` (жетоны), `ids`; три `owner_client` → одна; `player_context` в `mp/core`; в путях `mp` нет `IsPuppetClient`. **Сделано 24.09 (net187)**: жетоны протянуты через все серверные и клиентские функции модели 17a; ждёт сборки и дымового прогона. |
| **R3. Сервер** | диспетчер намерений, `intent_guard`; обработчики переезжают из `Actor_Events.cpp`, `actor_communication.cpp`, `remote_upgrade.cpp`, `level_script.cpp` в `mp/server`. **Сделано 24.09 (net190)**; ждёт сборки и дымового прогона. |
| **R4. Клиент** | применители видов и отправка намерений в `mp/client`; UI вызывает только их. **Сделано 25.09 (net192)** (ПДА — в R5); ждёт сборки и дымового прогона. |
| **R5. ПДА** | `pda_projection` → разделы с чистыми кодировщиками и тестами. **Сделано 25.09 (net193)**: формат разделов — `mp/protocol/pda.h` (сообщения кодека, кодек пишет и в байты), сбор — `mp/server/pda`, применение — `mp/client/pda`, тесты `test_pda.cpp`; ждёт сборки и дымового прогона. |
| **R6. Диагностика** | удаление зондов по §3, перенос сторожа, переписи и потока голоса; единый формат логов, флаги `-mp_diag`. **Сделано 25.09 (net194)**: зонды net148/net150/net157/net161 сняты; перепись событий и сторож — в `mp/diag`; переписи сталкеров, анимаций, камеры, `net_Update` и кадра — за каналами `-mp_diag`, строки `~ diag.<канал>:`; прогрев голосов — `ai/stalker/stalker_voice_warmup`; `namespace netNNN` в коде не осталось. Ждёт сборки и дымового прогона. |
| **R7. Продолжение 17.6** | уже на чистой основе: разрез `actor_binder` на «мир» и «игрока», мировой код с `db.actor` по замеру net172. |

---

## 8. Вопросы, которые нужно решить до R0

1. **Тестовый фреймворк**: doctest (предлагаю), Catch2 или GoogleTest?
2. **Формат пакетов** можно менять? Клиент и сервер всё равно собираются
   вместе. Если да — в R1 заодно уберём лишние поля; если нет — R1 сохраняет
   формат байт в байт.
3. **Сборка**: поддерживаем оба — `engine.sln` (vcxproj) и CMake, как сейчас?
4. **luacheck** нужен на вашей машине и в CI (ставится одним бинарём) — ок?
5. **Теги `netNNN` в коде** — оставляем короткой ссылкой на roadmap (как
   предложено) или убираем совсем?
6. **Старые режимы мультиплеера апстрима** (DM/TDM/AHunt/CTA, вкладка
   «Сетевая игра» в меню, `game_sv_mp`/`game_cl_mp` и их UI) — удалять вместе с
   GameSpy? Это сотни файлов и заметное упрощение `xrServer`; наш режим —
   одиночная игра с несколькими игроками, он от них не зависит.
7. **CMake в CI**: одна неблокирующая ночная сборка Ubuntu или убрать?
   И в CMake — настоящий транспорт GNS или явные заглушки?
8. **Лог упавшего задания Build #22** (первые ошибки) — подтвердить причину
   красной сборки перед тем, как переписывать.
