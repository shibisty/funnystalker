// net185 (R0, doc/refactor_mp.md §6): модульные тесты движка.
//
// doctest (Externals/doctest) - один заголовок; main здесь, тесты - в
// соседних test_*.cpp. Запуск: bin/<платформа>/<конфигурация>/xrTests.exe,
// код возврата 0 - всё прошло (так его и зовёт CI).
#define DOCTEST_CONFIG_IMPLEMENT
#include "tests.h"

int main(int argc, char** argv)
{
    // net186: shared_str (поля сообщений mp/protocol) живут в контейнере
    // строк xrCore; его создаёт xrMemory::_initialize (в игре - из
    // Core._initialize). Не разрушается: строки тестов переживают main.
    Memory._initialize();
    doctest::Context context(argc, argv);
    return context.run();
}
