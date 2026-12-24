@echo off
chcp 65001 >nul
rem mm2: сборка одной командой. Всю работу делает tools\bench\stand_build.py - там же полное описание.
rem   stand_build.bat lib                     - быстрая проверка компилятором: тесты, которым движок не нужен
rem                                            (test_library_*.cpp), отдельной программой; собирает и запускает. Секунды
rem   stand_build.bat tests                   - проект xrTests со всем, от чего он зависит (первый раз - долго)
rem   stand_build.bat tests -run "library*"   - то же и запуск xrTests; в кавычках - фильтр doctest по имени случая
rem   stand_build.bat sdk                     - xrSdk; так же frame, game, server, all или проект решения: Core\xrCore
rem Ключи: -cfg Mixed (или Release, Debug), -run [фильтр], -only (без зависимостей), -rebuild, -restore (NuGet), -j N
rem Итог - tools\bench\last_build.txt (сводка с ошибками компилятора), last_build_full.txt, last_build_tests.txt.
rem Код возврата: 0 - собралось (и тесты прошли, если запускались).
setlocal EnableExtensions
set "ROOT=%~dp0"

rem --- Python: окружение SDK, иначе py -3, иначе python (как в stand_tests.bat) ---------
set "PY="
if exist "%ROOT%sdk-python\venv\Scripts\python.exe" set "PY="%ROOT%sdk-python\venv\Scripts\python.exe""
if not defined PY (
    where py >nul 2>nul && set "PY=py -3"
)
if not defined PY (
    where python >nul 2>nul && set "PY=python"
)
if not defined PY (
    echo stand_build: нужен Python 3 ^(py -3 или python в PATH^)
    exit /b 1
)
%PY% "%ROOT%tools\bench\stand_build.py" %*
exit /b %ERRORLEVEL%
