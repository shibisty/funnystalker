#pragma once
// net1255 (G1b.22): экспорт механизмов xrGame из будущей xrGameplay.dll.
// Сейчас xrGameplay - статическая библиотека внутри xrGame.dll (net1252), макрос пуст. Когда xrGameplay станет DLL,
// её проект определит XRGAMEPLAY_DLL + XRGAMEPLAY_EXPORTS (dllexport), xrGame - только XRGAMEPLAY_DLL (dllimport).
// Размечены классы механизмов, которые видит домен (tools/deps/gameplay_exports.py --annotate); данные (глобалы,
// таблицы хуков) - XRGAMEPLAY_DATA на объявлениях.
#if defined(XRGAMEPLAY_DLL) && !defined(XRAY_STATIC_BUILD)
#    if defined(_WIN32)
#        if defined(XRGAMEPLAY_EXPORTS)
#            define XRGAMEPLAY_API __declspec(dllexport)
#        else
#            define XRGAMEPLAY_API __declspec(dllimport)
#        endif
#    else // net1257: .so - видимость по умолчанию
#        define XRGAMEPLAY_API __attribute__((visibility("default")))
#    endif
#else
#    define XRGAMEPLAY_API
#endif
#define XRGAMEPLAY_DATA XRGAMEPLAY_API
