#pragma once

// net1435 (пакет 14): может ли скрипт игры менять погоду (правило net1429).
// Вынесено из level_script.cpp, чтобы проверяться тестами без xrGame.dll. Зависимостей нет.
//
// В игре - да. Во встроенном редакторе (без SDK) - нет, погода его. Под SDK редактор открыт всегда, поэтому
// скрипты ведут погоду, пока оператор не выбрал её руками на этом уровне.

namespace script_weather
{
constexpr bool allowed(bool editor_mode, bool sdk_mode, bool sdk_weather_manual)
{
    if (!editor_mode)
        return true;
    return sdk_mode && !sdk_weather_manual;
}
} // namespace script_weather
