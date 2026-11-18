@echo off
rem net1396: стенд в режиме диагностики зависания GPU (-dg_dred -dg_gpu_serial). stand_diag.bat <шаг> [ключи движка]; уровень STAND_LEVEL (по умолчанию pripyat)
setlocal
set "STAND_DIAG=1"
if "%STAND_LEVEL%"=="" set "STAND_LEVEL=pripyat"
call "%~dp0stand.bat" %*
exit /b %ERRORLEVEL%
