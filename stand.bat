@echo off
chcp 65001 >nul
rem net1383: стенд xrFrame одной командой.  stand.bat <шаг> [доп. ключи движка]
rem   stand.bat ng3b            - tools\bench\ng3b.bench: прогон, затем таблица bench_report.py
rem   stand.bat                 - список шагов (tools\bench\*.bench)
rem Переменные (необязательно): STAND_GAME (каталог игры, по умолчанию C:\games\stalker\Call of Pripyat),
rem   STAND_CFG (Mixed), STAND_LEVEL (zaton), STAND_RENDER (-rng; пусто - DG: set STAND_RENDER=-rdg), STAND_MODE (-cop)
setlocal EnableExtensions
set "ROOT=%~dp0"
if "%STAND_GAME%"=="" set "STAND_GAME=C:\games\stalker\Call of Pripyat"
if "%STAND_CFG%"=="" set "STAND_CFG=Mixed"
if "%STAND_LEVEL%"=="" set "STAND_LEVEL=zaton"
if "%STAND_RENDER%"=="" set "STAND_RENDER=-rng"
if "%STAND_MODE%"=="" set "STAND_MODE=-cop"

if "%~1"=="" (
    echo Шаги стенда ^(tools\bench\*.bench^):
    for %%F in ("%ROOT%tools\bench\*.bench") do echo   %%~nF
    echo Использование: stand.bat ^<шаг^> [ключи движка]
    exit /b 1
)
set "STEP=%~1"
set "SCRIPT=%ROOT%tools\bench\%STEP%.bench"
if not exist "%SCRIPT%" (
    echo Нет скрипта %SCRIPT%
    exit /b 1
)
set "EXE=%ROOT%bin\x64\%STAND_CFG%\xrFrame.exe"
if not exist "%EXE%" (
    echo Нет %EXE% - соберите xrFrame ^(конфигурация %STAND_CFG%^)
    exit /b 1
)
set "LOGS=%STAND_GAME%\_appdata_\logs"

rem остальные аргументы после шага - движку как есть
shift
set "EXTRA="
:args
if "%~1"=="" goto run
set "EXTRA=%EXTRA% %1"
shift
goto args

:run
echo [stand] шаг %STEP%, рендер %STAND_RENDER%, уровень %STAND_LEVEL%
rem net1388: снимки пар прошлых прогонов (captures\step_*, ~0.25 ГБ на пару) - удалить до запуска: диск заполнялся, и пары не записывались
for /d %%D in ("%STAND_GAME%\_appdata_\captures\step_*") do rd /s /q "%%D"
rem net1396: STAND_DRED=1 - добавить -dg_dred (отчёт DRED при потере устройства; цена несколько %, поэтому по умолчанию выключено)
if "%STAND_DRED%"=="1" set "EXTRA=%EXTRA% -dg_dred"
rem net1396: STAND_DIAG=1 - диагностика зависания GPU: -dg_dred + -dg_gpu_serial (проход, на котором повисло, в строке "last DG pass entered"); замеры времени при этом искажены
if "%STAND_DIAG%"=="1" set "EXTRA=%EXTRA% -dg_dred -dg_gpu_serial"
pushd "%STAND_GAME%"
"%EXE%" %STAND_MODE% %STAND_RENDER% -frame_diag --level %STAND_LEVEL% --bench "%SCRIPT%"%EXTRA%
set "RC=%ERRORLEVEL%"
popd
echo [stand] xrFrame завершился с кодом %RC%

set "LOG="
for /f "delims=" %%L in ('dir /b /o-d "%LOGS%\openxray_*.log" 2^>nul') do (
    if not defined LOG set "LOG=%LOGS%\%%L"
)
if not defined LOG (
    echo [stand] лог не найден в %LOGS%
    exit /b %RC%
)
echo [stand] лог: %LOG%
where python >nul 2>nul
if errorlevel 1 (
    echo [stand] python не найден - отчёт: python tools\bench\bench_report.py "%LOG%"
    exit /b %RC%
)
python "%ROOT%tools\bench\bench_report.py" "%LOG%" > "%ROOT%tools\bench\last_%STEP%.txt"
python "%ROOT%tools\bench\pair_check.py" "%LOG%" >> "%ROOT%tools\bench\last_%STEP%.txt" 2>nul
type "%ROOT%tools\bench\last_%STEP%.txt"
echo [stand] отчёт сохранён: tools\bench\last_%STEP%.txt
exit /b %RC%
