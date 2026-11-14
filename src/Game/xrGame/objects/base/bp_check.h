#pragma once
// net1301 (bp_check): проверка блюпринтов в самой игре. У блюпринта есть вход (строки `компонент.поле = значение`) и
// выход (поля компонентов - get_fields). Уровень 1: через несколько кадров после спавна объекта с блюпринтом его строки
// сравниваются с полями компонентов - расхождение, нет компонента, нет поля -> лог `! bp_check`. Уровень 2 (net1302):
// ожидаемые следствия (аномалия: живой объект в активной зоне должен получить удар) - `expect_failed` -> лог `! bp_expect`.
// Режим - консоль `bp_check` (0 - выкл, 1 - расхождения, 2 - ещё и непроверяемые ключи); по умолчанию 1.
#include "Game/xrGame/objects/base/gameplay_api.h"

class CGameObject;

namespace gameplay::bp_check
{
extern XRGAMEPLAY_DATA int g_mode;
// поставить объект в очередь проверки (component_list::spawn)
XRGAMEPLAY_API void schedule(CGameObject& owner);
// уровень 2: ожидаемое следствие не наступило (what - что именно)
XRGAMEPLAY_API void expect_failed(const CGameObject& owner, pcstr what);
// сводка в лог (консоль bp_check_report)
XRGAMEPLAY_API void report();
} // namespace gameplay::bp_check
