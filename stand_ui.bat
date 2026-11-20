@echo off
chcp 65001 >nul
rem net1439: стенд интерфейса одной командой.  stand_ui.bat [доп. ключи движка]
rem Запускает xrFrame с интерфейсом (--hud) по скрипту tools\bench\ui_screens.bench: каждый экран из
rem gamedata\ui\screens.ltx открывается, снимается и закрывается; затем tools\bench\ui_check.py читает лог:
rem экран открылся, ошибок RmlUi и JS нет. Код возврата: 0 - всё прошло, 1 - есть провалы, 2 - стенд не отработал.
rem Перед запуском документы и описания экранов копируются из res\gamedata\ui в gamedata\ui игры
rem (стенд должен проверять то, что в репозитории); отключить: set STAND_NOCOPY=1.
rem Переменные (необязательно): STAND_GAME (C:\games\stalker\Call of Pripyat), STAND_CFG (Mixed),
rem   STAND_LEVEL (zaton), STAND_RENDER (-rng; DG: set STAND_RENDER=-rdg), STAND_MODE (-cop)
setlocal EnableExtensions
set "ROOT=%~dp0"
if "%STAND_GAME%"=="" set "STAND_GAME=C:\games\stalker\Call of Pripyat"
if "%STAND_CFG%"=="" set "STAND_CFG=Mixed"
if "%STAND_LEVEL%"=="" set "STAND_LEVEL=zaton"
if "%STAND_RENDER%"=="" set "STAND_RENDER=-rng"
if "%STAND_MODE%"=="" set "STAND_MODE=-cop"

set "SCRIPT=%ROOT%tools\bench\ui_screens.bench"
set "EXE=%ROOT%bin\x64\%STAND_CFG%\xrFrame.exe"
if not exist "%EXE%" (
    echo Нет %EXE% - соберите xrFrame ^(конфигурация %STAND_CFG%^)
    exit /b 2
)
if not exist "%STAND_GAME%\" (
    echo Нет каталога игры "%STAND_GAME%" - задайте STAND_GAME
    exit /b 2
)
set "LOGS=%STAND_GAME%\_appdata_\logs"

if not "%STAND_NOCOPY%"=="1" (
    echo [stand_ui] res\gamedata\ui -^> "%STAND_GAME%\gamedata\ui"
    xcopy /y /e /i /q "%ROOT%res\gamedata\ui" "%STAND_GAME%\gamedata\ui" >nul
    if errorlevel 1 (
        echo [stand_ui] не удалось скопировать документы интерфейса
        exit /b 2
    )
)

echo [stand_ui] рендер %STAND_RENDER%, уровень %STAND_LEVEL%
pushd "%STAND_GAME%"
"%EXE%" %STAND_MODE% %STAND_RENDER% --hud --level %STAND_LEVEL% --bench "%SCRIPT%" %*
set "RC=%ERRORLEVEL%"
popd
echo [stand_ui] xrFrame завершился с кодом %RC%

set "LOG="
for /f "delims=" %%L in ('dir /b /o-d "%LOGS%\openxray_*.log" 2^>nul') do (
    if not defined LOG set "LOG=%LOGS%\%%L"
)
if not defined LOG (
    echo [stand_ui] лог не найден в %LOGS%
    exit /b 2
)
echo [stand_ui] лог: %LOG%
set "PY="
if exist "%ROOT%sdk-python\venv\Scripts\python.exe" set "PY="%ROOT%sdk-python\venv\Scripts\python.exe""
if not defined PY (
    where py >nul 2>nul && set "PY=py -3"
)
if not defined PY (
    where python >nul 2>nul && set "PY=python"
)
if not defined PY (
    echo [stand_ui] python не найден - проверка: python tools\bench\ui_check.py "%LOG%"
    exit /b 2
)
%PY% "%ROOT%tools\bench\ui_check.py" "%LOG%" > "%ROOT%tools\bench\last_ui_screens.txt"
set "CHECK=%ERRORLEVEL%"
type "%ROOT%tools\bench\last_ui_screens.txt"
echo [stand_ui] отчёт сохранён: tools\bench\last_ui_screens.txt
exit /b %CHECK%
