# Зов Припяти

Копировать содержимое `fixes/` в корень установки игры с заменой.

## `gamedata/shaders/r3/depth_downs.ps`

```hlsl
#ifdef MSAA_OPTIMIZATION
float4 main ( _input I, uint iSample : SV_SAMPLEINDEX ) : SV_Target0
#else
float4 main ( _input I ) : SV_Target0
#endif
```

Под MSAA `common_policies.h` переопределяет `ISAMPLE` в голое имя `iSample`, и
шейдер обязан объявить его сам. Из 398 шейдеров папки восемнадцать объявляют
`uint iSample : SV_SAMPLEINDEX`, а `depth_downs.ps` использует `ISAMPLE` и не
объявляет — единственный такой файл в наборе. В `rawdata` он лежит в том же
виде, то есть это дефект самих шейдеров игры, а не нашей сборки.

Результат без правки: `undeclared identifier 'iSample'`, подмена на
`stub_default.ps` и смерть процесса на следующем кадре. Правка сделана по
идиоме соседнего `accum_base.ps` из того же набора.

Второй симптом того же `r3_msaa 8x` — 16–20 fps и фризы: восемь сэмплов на
каждый пиксель G-буфера. В нашем `defaults/_appdata_/user.ltx` он выключен
(`r3_msaa st_opt_off`), и это стоит сохранить при переносе настроек.

## `gamedata/shaders/r3/rain_patch_normal.ps` (net300)

Мокрые поверхности (`r3_dynamic_wet_surfaces`): в дождь стены покрываются
вертикальными серыми и тёмными полосами — известный дефект ЧН и ЗП. Причин две,
обе в выборке тени дождя (карта глубины сверху, `r3_dynamic_wet_surfaces_sm_res`
текселей):

* точка выборки — сама стена, а в карте сверху стена — край крыши: часть
  выборок попадает «под крышу» (сухо), часть — рядом (мокро);
* сдвиги выборок (джиттер, 4 текселя) брались по мировым X и Z, а на стене они
  по вертикали не меняются — каждая вертикаль стены получала свой постоянный
  набор сдвигов, отсюда полосы.

Правка: точка выборки выносится из стены по горизонтальной части нормали на
2.5 текселя карты дождя (на склоне — меньше, на полу — почти 0), джиттер —
экранный и в 1.5 текселя. Заодно убран неиспользуемый `normalize` нулевого
вектора (NaN на полу). Под навесом шире 2.5 текселя стена по-прежнему сухая;
чем больше `r3_dynamic_wet_surfaces_sm_res`, тем тоньше край.

## `gamedata/scripts/xr_reach_task.script` (net756)

```lua
local commander = level.object_by_id(self.npc_list[self.commander_id].soldier)
if commander == nil then
    return npc:level_vertex_id(), npc:direction(), self.current_state
end
```

`PatrolManager:get_npc_command`: командир отряда ещё в списке патруля, но его объекта на уровне уже нет (ушёл в
офлайн). Скрипт проверял `nil`, но вызывал `abort()`, а в `_g.script` ЗП `abort` пустой — следующей строкой
`commander:direction()` и FATAL `attempt to index local 'commander' (a nil value)` (сервер `-headless`, 10.10).
Теперь — как без командира: солдат стоит на своём месте до следующего обновления.

## `gamedata/scripts/xr_conditions.script` (net757)

`target_squad_name`: `if obj.group_id == 65535 or alife():object(obj.group_id) == nil then return false`.
65535 (0xFFFF) — `ALife::INVALID_OBJECT_ID`, «нет отряда», а не переполнение. Условие проверялось у каждого сталкера
каждого смарта каждый кадр работ, и `alife():object(65535)` писал в лог ошибку со стеком Lua: 582 тыс. раз за прогон
10.10 (700 МБ лога). Результат тот же (`false`), просто без лишнего вызова.

