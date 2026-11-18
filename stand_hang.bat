@echo off
chcp 65001 >nul
rem net1396: зависание GPU на Припяти - 5 прогонов подряд: контроль, без захвата кубов, без зондов, без импосторов, всё выключено. Итог - по каждому "device removed" есть или нет.
rem   stand_hang.bat            (рендер -rng; для DG: set STAND_RENDER=-rdg)
setlocal EnableExtensions
set "STAND_LEVEL=pripyat"
if "%STAND_GAME%"=="" set "STAND_GAME=C:\games\stalker\Call of Pripyat"
set "LOGS=%STAND_GAME%\_appdata_\logs"
set "OUT=%~dp0tools\bench\last_hang.txt"
echo hang runs> "%OUT%"
call :run base ""
call :run no_capture "-dg_no_capture"
call :run no_probe "-dg_no_probe"
call :run no_fp4 "-dg_no_fp4"
call :run all_off "-dg_no_capture -dg_no_fp4 -dg_no_probe"
echo.
type "%OUT%"
echo [stand_hang] итог: %OUT%
exit /b 0

:run
set "NAME=%~1"
set "KEYS=%~2"
echo [stand_hang] прогон %NAME% %KEYS%
call "%~dp0stand_diag.bat" hang_base %KEYS% >nul 2>nul
set "LOG="
for /f "delims=" %%L in ('dir /b /o-d "%LOGS%\openxray_*.log" 2^>nul') do if not defined LOG set "LOG=%LOGS%\%%L"
findstr /c:"device removed" "%LOG%" >nul && (echo %NAME%: ЗАВИС ^(device removed^)>>"%OUT%") || (echo %NAME%: ok>>"%OUT%")
findstr /c:"last DG pass entered" "%LOG%">>"%OUT%" 2>nul
copy /y "%LOG%" "%~dp0tools\bench\hang_%NAME%.log" >nul
exit /b 0
