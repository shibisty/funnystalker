#pragma once
// net185 (R0, doc/refactor_mp.md §5.8): проверка времени исполнения, которая
// работает в любой конфигурации.
//
// VERIFY в Release пуст - семейство дефектов №2: условие, которое "не может
// нарушиться", нарушается у игрока, и код идёт дальше с мусором. В mp/ вместо
// него XR_EXPECT: условие проверяется всегда, провал пишется в лог одной
// строкой, затем выполняется действие (обычно return):
//
//     XR_EXPECT(actor, return false);
//     XR_EXPECT(item->parent() == actor->ID(), return);
//
// Куда пишется провал - заменяемо (expect_sink): тесты подставляют свой сток.
#include "Core/xrCore/log.h"

namespace mp
{
using expect_sink_fn = void (*)(pcstr condition, pcstr file, int line);

inline void default_expect_sink(pcstr condition, pcstr file, int line)
{
    Msg("! mp expect failed: %s (%s:%d)", condition, file, line);
}

inline expect_sink_fn& expect_sink() noexcept
{
    static expect_sink_fn sink = &default_expect_sink;
    return sink;
}

inline void expect_failed(pcstr condition, pcstr file, int line)
{
    expect_sink()(condition, file, line);
}
} // namespace mp

#define XR_EXPECT(condition, ...)                                \
    do                                                           \
    {                                                            \
        if (!(condition))                                        \
        {                                                        \
            ::mp::expect_failed(#condition, __FILE__, __LINE__); \
            __VA_ARGS__;                                         \
        }                                                        \
    } while (false)
