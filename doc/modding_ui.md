# Интерфейс на HTML/CSS/JS (RmlUi + QuickJS) — для моддеров

Новый интерфейс игры — документы **RML** (HTML-подобная разметка), стили **RCSS** (CSS-подобные) и скрипты **JS**
(модули ES). Файлы — в `gamedata\ui\`. Рисует рендер DG. План и устройство — `ui_plan.md`.

## Быстрый старт

1. Положи `gamedata\ui\mymod\window.rml` (+ `.rcss`, `.js`).
2. В игре: консоль `ui_open mymod/window.rml` — открыть/закрыть; `ui_reload` — перечитать после правки;
   `ui_debugger` — отладчик (дерево элементов, стили, события).
3. Ошибки разметки и стилей — в логе с `[ui]`, ошибки JS — с `[js]` и стеком.

Пример — `gamedata\ui\test\test.rml` (`ui_test`).

## RML и RCSS

RmlUi — не браузер: подмножество HTML/CSS. Есть flexbox, таблицы, позиционирование, анимации и переходы,
`transform`, градиенты, тени, скругления, `filter`, поля ввода, `select`, ползунки, прокрутка. Нет CSS Grid,
медиа-запросов, `fetch`, `localStorage`, `canvas`. Документация RmlUi: https://mikke89.github.io/RmlUiDoc/

* **Подключай первым `/base.rcss`:** у RmlUi нет стилей по умолчанию — `div` и `p` строчные, а полоса прокрутки
  без своих размеров занимает всю ширину блока. `base.rcss` это исправляет:
  `<link type="text/rcss" href="/base.rcss"/>` (ведущий `/` — от корня `gamedata\ui`).
* **Единицы:** `dp` — масштабируется под разрешение (1 dp = 1 пиксель при высоте экрана 1080). Пиши размеры в `dp`.
* **Шрифты:** все `.ttf`/`.otf` из `gamedata\ui\fonts` (по умолчанию — PT Sans; кириллица есть).
* **Картинки — текстуры игры:** `decorator: image(/textures/ui/ui_icon_equipment.dds)` или `@spritesheet`
  (кусок атласа: `имя: x y ширина высота` в пикселях атласа). PNG и картинки из `gamedata\ui` — позже.

### Мышь и клавиатура

* Курсор нового интерфейса — свой (картинка `ui_ani_cursor`), движется по мыши, пока открыт документ.
* **Клавиатура:** Tab — по элементам с `tab-index: auto`; стрелки — по `nav: auto` (или `nav-up/down/left/right`);
  Enter/пробел — клик по элементу в фокусе; `autofocus` на элементе — фокус при открытии; стиль фокуса —
  `:focus-visible`. Esc закрывает интерфейс.

## JS

* `<script>` и `<script src="x.js">` — **только в `<head>`**, каждый — **модуль ES** (`import`/`export`).
* В модуле есть `document` — свой документ. Скрипт выполняется **до разбора `<body>`**: здесь создаются модели данных
  (`ui.model`), а к элементам — по событию загрузки:

  ```js
  document.addEventListener('load', () => {
      document.getElementById('ok').addEventListener('click', () => document.close());
  });
  ```
* `import` — из `gamedata\ui`: `./x.js` и `../lib/y.js` — от текущего модуля; `lib/y.js` — от корня
  `gamedata\ui`. Пакеты npm — собрать в один модуль (`esbuild --bundle --format=esm`) и положить в `gamedata\ui\lib`.
* Обработчик в атрибуте: `onclick="код"` — функция `(event, document)`, `this` — элемент. Видит только глобальные
  имена: из модуля — `window.buy = buy`. Без JS работают `onclick="close"`, `"console:<команда>"`,
  `"toggle:<путь>"`.
* Вызов JS дольше 0,25 с прерывается (`InternalError: interrupted`) — зависший мод не вешает игру. Память JS —
  до 64 МБ.

### Модели данных

```js
const inv = ui.model('inv', {
    items: [{ name: 'Бинт', weight: 0.1 }],
    selected: -1,
    pick(ev, i) { inv.selected = i; },         // функции - обработчики data-event-*
});
inv.items.push({ name: 'Аптечка', weight: 0.5 }); // разметка обновится сама
```
```html
<div data-model="inv">
  <div data-for="it, i : items" data-class-selected="i == selected" data-event-click="pick(i)">{{it.name}}</div>
  <span>Предметов: {{items.size}}</span>
  <input type="text" data-value="items[0].name"/>
</div>
```
* `ui.model` возвращает Proxy: присваивания через него помечают поле грязным — разметка обновится в этом же кадре.
  Меняешь исходный объект напрямую — зови `ui.dirty('inv', 'items')`.
* Набор полей — по объекту при создании (новое поле потом не появится в модели). Тип поля (число/строка, массив,
  объект) — по начальному значению.
* `data-model` ставь на элемент внутри `<body>`, не на сам `<body>`.

### Что есть в JS

| | |
|---|---|
| `document` | `getElementById`, `querySelector(All)`, `getElementsByTagName/ClassName`, `createElement`, `title`, `show()`, `hide()`, `close()` |
| элемент | `id`, `tagName`, `className`, `classList` (`add/remove/toggle/contains`), `textContent`, `innerRML`/`innerHTML`, `value`, `checked`, `style` (`el.style.color = 'red'`, `el.style.marginLeft`), `getAttribute/setAttribute/removeAttribute/hasAttribute`, `parentElement`, `children`, `firstElementChild`, `lastElementChild`, `nextElementSibling`, `previousElementSibling`, `appendChild`, `insertBefore`, `removeChild`, `remove()`, `focus()`, `blur()`, `click()`, `scrollIntoView()`, `offsetWidth/Height/Left/Top`, `clientWidth/Height`, `scrollTop/Left/Width/Height`, `addEventListener(type, fn[, capture])`, `removeEventListener`, `dispatchEvent(type)` |
| событие | `type`, `target`, `currentTarget`, `value`, `key_identifier`, `button`, `mouse_x`, `mouse_y`, `params` (всё), `stopPropagation()`, `stopImmediatePropagation()` |
| время | `setTimeout`, `setInterval`, `clearTimeout`, `clearInterval`, `requestAnimationFrame`, `cancelAnimationFrame`, `performance.now()`; `Promise`, `async/await` |
| `ui` | `ui.open(путь)`, `ui.close(путь)`, `ui.toggle(путь)`, `ui.console(команда)`, `ui.model(имя, объект)`, `ui.dirty(имя[, поле])`, `ui.text(id)` — строка локализации, `ui.cvar.get(имя)` — значение как в консоли, `ui.cvar.info(имя)` — `{type: bool/int/float/token/string, min, max, tokens}` или `null`, `ui.cvar.set(имя, значение)` |
| `console` | `log`, `info`, `warn`, `error` — в лог игры |

Элемент в JS — слабая ссылка: элемент удалён — обращение даёт `TypeError: element is dead`. Две обёртки одного
элемента не равны (`===`) — сравнивай `id`.

## Данные игры

```js
const actor = ui.game.model('actor');            // здоровье, выносливость, радиация, деньги, вес...
const inv = ui.game.model('inventory', {          // + свои поля и обработчики документа
    sel: -1,
    pick(ev, id) { inv.sel = id; },
    drop(ev) { ui.game.act('inventory.drop', { id: inv.sel }); },
});
```
```html
<div data-model="inventory">
  <div data-for="it : items" data-class-selected="it.id == sel" data-event-click="pick(it.id)">
    <img src="/textures/ui/ui_icon_equipment.dds" data-attr-rect="it.icon"/> {{it.name}} {{it.weight | format(2)}} кг
  </div>
</div>
```
* Модели обновляются сами (10 раз в секунду и сразу после действия).
* `actor`: `present`, `name`, `health`, `power`, `radiation`, `bleeding`, `satiety`, `psy` (0..1), `money`, `weight`,
  `max_weight`, `active_slot`.
* `inventory`: `money`, `weight`, `max_weight`, `items[]`: `id`, `section`, `name`, `icon` («x y w h» в
  `ui_icon_equipment`), `icon_w`, `icon_h` (клеток), `weight`, `cost`, `condition`, `place` (`slot`/`belt`/`ruck`),
  `slot`, `base_slot`, `count`, `usable`.
* Действия `inventory.`: `use`, `drop`, `slot` (`{id, slot?}`), `belt`, `ruck` (`{id}`), `activate` (`{slot}`).
  Пример — `gamedata\ui\inventory\inventory.rml`.

## Меню и настройки

* Главное меню — `gamedata\ui\menu\main.rml`, настройки — `menu\options.rml`. Вкладки и строки настроек —
  данные `menu\options.js`: `{ cvar, label, restart?, min?, max?, step?, choices? }`; мод добавляет свою переменную
  строкой в нужную вкладку. Группы клавиш — `menu\keybinds.js` (`[id подписи, действие]`).
* Модель `keybinds`: `capture` («действие:индекс» во время захвата), `actions[]` — `name`, `k0`, `k1`. Действия
  `keybinds.capture {action, index}`, `cancel`, `clear {action, index}`, `defaults`.
* `data-escape` на `<body>` — что делает Esc: `close`, `console:<команда>`, `toggle:<путь>`, `none` или код JS.
* **Страницы меню** (net996): меню и его страницы — на левой половине (`menu.rcss`: `.halfpane`, `.fade`, шапка
  `.pagehead` с «‹ Назад» и путём `.crumb`). Своя страница меню мода: в `main.rml` — `menu.sub = 'моя'` и
  `ui.open('путь.rml')`, страница при закрытии — `window.menuSub('')` (меню снова видно, подложка одна).
* **«Графика: все»** (net994): строки строятся сами — все включённые переменные консоли с префиксами
  `ADV_PREFIXES` (`menu\options_groups.js`: `dg_`, `r_`, `r2_`…, `rs_`), кроме `ADV_HIDE` (отладка, замеры, служебное);
  группа — по первому совпавшему префиксу `ADV_GROUPS`; вид поля — по типу (`bool` и целое 0/1 — флажок, `token` и
  перечень из документации — список, число — ползунок в пределах переменной). Подписи и описания —
  `menu\options_docs.js`, его создаёт `tools/ui/gen_options_docs.py` из `doc/console_commands.md` (после правки таблиц —
  перезапустить). Мод: свои префиксы и группы — в `options_groups.js`, подписи своих переменных — в `DOCS`.
  JS: `ui.cvar.list(["dg_", "r2_"])` — имена переменных по префиксам.

## HUD

* `gamedata\ui\hud\hud.rml` + `hud.rcss`. `<body data-passive>` — пассивный документ: без фокуса, под окнами, ввод
  не забирает, Esc и `ui_close` его не трогают. Так можно делать свои оверлеи.
* Модель `hud` (каждый кадр): `present`, `visible` (как у старого HUD), `health`, `power`, `radiation`, `bleeding`,
  `satiety`, `psy` (0..1), `cant_sprint`, `armor`, `helmet` (−1 — нет), `weight`, `max_weight`;
  `weapon` — `present`, `name`, `cur`, `total`, `ammo_name`, `fire_mode`, `grenade` (строки), `ammo_icon` («x y w h» в `ui_icon_equipment`), `condition`; `quick[4]` — `key`, `section`, `count`, `icon`;
  `boosters[]` — `type` (номер `EBoostParams`), `time` (сек.); `hint` (подсказка действия); `news[]` — `id`, `caption`, `text`, `icon` (путь текстуры), `icon_rect`, `show_ms`.
* Свои вычисляемые поля — третьим аргументом `ui.game.model('hud', {поля}, (m) => {...})`, как в `hud.rml`.

## Инвентарь

* `gamedata\ui\inventory\inventory.rml` + `inventory.rcss` (режим «инвентарь»). Модели `actor` и `inventory`;
  у `inventory` — `belt_size`, у предметов ещё `desc`, `kind`, `can_slot`, `can_belt`.
* Действия: `inventory.use/drop/slot/belt/ruck/activate` и `inventory.close`.
* Перетаскивание — средствами RmlUi: у предмета `drag: clone` и `data-event-dragstart`, у места —
  `data-event-dragdrop`.

## Торговля и обыск

* `gamedata\ui\trade\trade.rml` + `trade.rcss`. Модель `trade`: `mode` (`trade`/`search`), имена, деньги, суммы
  `offer_price`/`want_price`, `message`, списки `actor_bag`, `actor_offer`, `partner_offer`, `partner_bag` (при обыске —
  только первый и последний): `id`, `name`, `icon`, `icon_w`, `icon_h`, `count`, `price`, `weight`, `condition`,
  `desc`, `blocked`.
* Действия: `trade.move {id, to}` (0 рюкзак, 1 «Продаю», 2 «Покупаю», 3 торговец/тайник), `trade.perform`,
  `trade.take_all`, `trade.store_all`, `trade.close`.

## Окна Lua → JS (мост)

* `gamedata\scripts\rml_bridge.script`: `rml_bridge.init()` зовёт движок один раз на уровень (`ui_rml_lua 1`) —
  подменяет точки входа окон Lua (сон, кодовый замок). Свой мост мода — модуль `rml_<имя>.script` по тому же образцу.
* Из документа: `ui.game.act('lua.call', { fn: 'rml_bridge.sleep_go', arg: '5' })` — только функции модулей `rml_*`,
  аргумент — строка; выполняется в кадре игры. Из Lua документ открывается консолью: `get_console():execute("ui_open путь")`.
* Модель `sleep`: `hour`, `minute`, `bleeding`, `radiation`.

## HUD: старые надписи и картинки (зеркало)

* Модель `statics` (`hud.rml`, слой под HUD): `items[]` — `x`, `y`, `w`, `h` (координаты старого интерфейса 1024×768),
  `src`, `rect` (текстура из `textures_descr` или файл), `trect` (живой прямоугольник текстуры), `tcolor`, `rot` (рад),
  `text`, `color`, `fs` (высота старого шрифта), `align` (`l`/`c`/`r`), `valign` (`t`/`c`/`b`), `tx`, `ty`.
* Источник — `get_hud():AddCustomStatic(id)` со статиком из `ui_custom_msgs.xml` (мод добавляет свой узел — показ без
  правок интерфейса), сетка прицела (`scopes.xml`), рамки целей бинокля.

## HUD: прицел и мини-карта

* `hud.target`: `cross`, `gap`, `len` (px экрана), `color` (`rgba()`), `dist`, `show_dist`, `lines[]` (`text`, `color`);
  `hud.noise` (0..1), `hud.belt[]` (`icon`).
* Модель `minimap` — то же, что `map` (ПДА), у меток ещё `mini`, `mini_rect`, `mw`, `mh` (значок мини-карты).

## Карта ПДА

* Модель `map` (пока ПДА открыт): `level`, `level_name`, `texture`, границы уровня `bx1`, `by1`, `bx2`, `by2` (мир X/Z),
  `actor_x`, `actor_z`, `actor_heading` (рад., 0 — север, по часовой), `spots[]` — `type`, `x`, `z`, `icon`,
  `icon_rect`, `w`, `h`, `hint`, `user`. Мир → доля карты: `u = (x − bx1)/(bx2 − bx1)`, `v = (by2 − z)/(by2 − by1)`.
* Разметка — `pda/pda.rml` (слой `#mappage`): масштаб и сдвиг — в JS, метки — `left/top` в процентах.

## Разговор

* `gamedata\ui\talk\talk.rml` + `talk.rcss`. Модель `talk`: `our_name`, `others_name`, `our_icon(_rect)`,
  `others_icon(_rect)`, `osoznanie`, `trade`, `mechanic`, `can_exit`; `questions[]` — `value`, `text`, `finalizer`,
  `num` (клавиша 0..9, −1 — нет); `answers[]` (последние 100) — `n`, `name`, `text`, `actor`, `iconed`, `icon`,
  `icon_rect`.
* Действия: `talk.say {value}`, `talk.trade` (торговля или апгрейд у механика), `talk.close`.
* Имена функций модели не должны совпадать с полями из игры (функция перекроет поле).

## ПДА

* `gamedata\ui\pda\pda.rml` + `pda.rcss`. Модель `pda` (пока ПДА открыт): `time`; `tasks[]` — `id`, `title`, `text`,
  `state` (`progress`/`done`/`fail`), `type`, `active`, `received`, `finished`, `hint`, `icon`, `icon_rect`,
  `steps[]` (`title`, `state`); `news[]` — `caption`, `text`, `time`, `icon`, `icon_rect`; `actor` — `name`,
  `community`, `rank`, `reputation`, `money`, `in_zone`, `icon`, `icon_rect`, `stats[]` (`value`; 6 строк `pda.get_stat`),
  `weapon`, `monster`, `monster_rect`.
* Действия: `pda.close`, `pda.set_active {id}` (net991: `pda.map` — переход в старый ПДА — снят).
* `pda.achievements[]` (net991): `name`, `desc`, `hint` (как получить), `icon`, `icon_rect`, `done` — из `achievements.ltx`
  (функтор Lua решает, получено ли; логика — окно рейтинга старого ПДА). Своё достижение мода — секция в
  `[achievements]` с `name`, `desc`, `hint`, `icon`, `functor`, как в ЗП.
* `<body data-on-<действие>="...">` — что делает клавиша игрового действия (имя как в `bind`: `active_jobs`, `map`,
  `inventory`...) в этом документе; без атрибута клавиша документу не нужна.

## Экран загрузки

* `gamedata\ui\loading\loading.rml` (пассивный). Модель `loading`: `progress` (0..1), `stage`, `header`, `number`,
  `tip`, `logo` (путь картинки уровня).

## Апгрейд

* `gamedata\ui\upgrade\upgrade.rml` + `upgrade.rcss`. Модель `upgrade`: `partner_name`, `actor_money`, `message`,
  `items[]` (`id`, `name`, `icon`, `icon_w`, `icon_h`, `condition`, `can_upgrade`), `cur` — выбранный предмет
  (`id`, `name`, `condition`, `can_repair`, `desc`, `upgrades[]`: `id`, `name`, `text`, `icon`, `icon_rect`, `col`,
  `row`, `state` — `ok`/`installed`/`parents`/`group`/`money`/`quest`/`cant`/`unknown`, `prereq`).
* Действия: `upgrade.select {id}`, `upgrade.install {upgrade}`, `upgrade.repair`, `upgrade.close`.

## Сохранения

* `gamedata\ui\menu\saves.rml`; режим — `window.savesMode` (`load`/`save`) до `ui.open('menu/saves.rml')`.
* Модель `saves`: `list[]` — `name`, `time`, `shot` (снимок, путь картинки); `info` выбранного — `name`, `level`,
  `game_time`, `health`, `valid`. Действия: `saves.refresh`, `saves.select/load/save/delete {name}`.
* `ui.game.model(имя, поля, onUpdate)` создаёт модель заново при каждом вызове: документ, открытый снова, получает свои
  поля и функции.

## Окна сообщений

* Любое окно сообщения игры (`CUIMessageBoxEx`, в том числе из Lua) рисует `gamedata\ui\dialogs\message_box.rml`.
* Модель `msgbox`: `present`, `id`, `count` (сколько окон открыто), `style` (`ok`, `info`, `yes_no`,
  `yes_no_cancel`, `yes_no_copy`, `direct_ip`, `password`, `ra_login`, `quit_game`, `quit_windows`), `text`,
  `buttons[]` — `id` (0 да/ок, 1 нет, 2 отмена, 3 копировать), `label`; `fields[]` — `id` (0 адрес, 1 пароль,
  2 пароль пользователя, 3 ссылка), `caption`, `value`, `password`.
* Действие `msgbox.press {id, button, f0..f3}` — как клик по кнопке старого окна; поля — новые значения.

## Чего пока нет

Данные игры (инвентарь, торговля, ПДА) — шаг U4: сервер отдаёт модели показа, JS шлёт намерения. Свои элементы
(карта, 3D-превью) — U6.
