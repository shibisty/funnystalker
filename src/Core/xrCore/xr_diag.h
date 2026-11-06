#pragma once
// net750: отладка и диагностика компилируются только в Debug и Mixed (Profile).
//
// XR_DIAG = 1 - Debug и Mixed (оба определяют DEBUG). Здесь живут перепись кадра
// (frame_census, RPHASE_CENSUS), mp diag, ключи -*_diag, r__step, RenderDoc,
// gpu-таймеры, отладочные окна ImGui и диагностические строки лога.
// XR_DIAG = 0 - Release (внутриигровые тесты) и Master Gold (конечная сборка).
// В Release остаются R_ASSERT, BugTrap, минидампы и сторож зависаний.
//
// Mixed после net750 собирается с оптимизациями: это сборка для замеров.
// Задать вручную (например, XR_DIAG=1 в Release для разовой проверки) можно
// определением в командной строке компилятора.
#ifndef XR_DIAG
#   if defined(DEBUG) && !defined(MASTER_GOLD)
#       define XR_DIAG 1
#   else
#       define XR_DIAG 0
#   endif
#endif

// net752: диагностическая строка лога ("~ ..." - замеры, трассы, переписи). В Release и Master Gold
// вызов и его аргументы не компилируются. Предупреждения о данных и настройках - обычным Msg.
#if XR_DIAG
#   define DiagMsg(...) Msg(__VA_ARGS__)
#   define DiagLog(...) Log(__VA_ARGS__)
#else
#   define DiagMsg(...) ((void)0)
#   define DiagLog(...) ((void)0)
#endif
