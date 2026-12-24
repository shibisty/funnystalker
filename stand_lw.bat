@echo off
chcp 65001 >nul
rem mm5: стенд мира библиотеки мувимейкера одной командой. Всю работу делает tools\bench\stand_lw.py.
rem   stand_lw.bat <проект>          - файл .smm, папка проекта или moviedata_<id>; без него - переменная XR_LW_PROJECT
rem   stand_lw.bat <проект> -at 6350 12 3556 -range 160 -secs 25
rem Нужен собранный xrFrame (stand_build.bat frame) и каталог игры (STAND_GAME, по умолчанию C:\games\stalker\Call of Pripyat).
rem Итог - tools\bench\last_lw.txt (строки [LW] из лога движка), весь лог - tools\bench\last_lw_log.txt.
rem Код возврата: 0 - мир открылся и отчитался; 1 - нет; 2 - стенд не запустился.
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
    echo stand_lw: нужен Python 3 ^(py -3 или python в PATH^)
    exit /b 1
)
%PY% "%ROOT%tools\bench\stand_lw.py" %*
exit /b %ERRORLEVEL%
