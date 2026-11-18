@echo off
chcp 65001 >nul
rem net1405: все тесты одной командой - C++ (xrTests), статические ворота и Python (sdk-python).
rem   stand_tests.bat                  - всё
rem   stand_tests.bat cpp [ключи]      - только xrTests; ключи doctest: stand_tests.bat cpp -tc="sdk preview*"
rem   stand_tests.bat py               - только Python: selfcheck и unittest из sdk-python\tests
rem   stand_tests.bat checks           - только ворота: gates.py, sdk_abi_gate.py (+ luacheck, если есть в PATH)
rem Переменные (необязательно): STAND_CFG - конфигурация xrTests.exe (по умолчанию ищется Mixed, Release, Debug).
rem Код возврата - число упавших шагов; сводка - в конце и в tools\bench\last_tests.txt.
setlocal EnableExtensions EnableDelayedExpansion
set "ROOT=%~dp0"
set "WHAT=%~1"
if "%WHAT%"=="" set "WHAT=all"
if /i not "%WHAT%"=="all" if /i not "%WHAT%"=="cpp" if /i not "%WHAT%"=="py" if /i not "%WHAT%"=="checks" (
    echo Использование: stand_tests.bat [all^|cpp^|py^|checks] [ключи doctest]
    exit /b 1
)
set "EXTRA="
shift
:args
if "%~1"=="" goto args_done
set "EXTRA=%EXTRA% %1"
shift
goto args
:args_done

set "REPORT=%ROOT%tools\bench\last_tests.txt"
echo stand_tests %DATE% %TIME% ^(%WHAT%^)> "%REPORT%"
set /a FAILED=0
set /a SKIPPED=0

rem --- Python: окружение SDK (в нём PyQt6), иначе py -3, иначе python -------------------
set "PY="
if exist "%ROOT%sdk-python\venv\Scripts\python.exe" set "PY="%ROOT%sdk-python\venv\Scripts\python.exe""
if not defined PY (
    where py >nul 2>nul && set "PY=py -3"
)
if not defined PY (
    where python >nul 2>nul && set "PY=python"
)

if /i "%WHAT%"=="py" goto python_tests
if /i "%WHAT%"=="checks" goto checks

rem --- C++: xrTests ------------------------------------------------------------------
set "EXE="
if not "%STAND_CFG%"=="" if exist "%ROOT%bin\x64\%STAND_CFG%\xrTests.exe" set "EXE=%ROOT%bin\x64\%STAND_CFG%\xrTests.exe"
if not defined EXE for %%C in (Mixed Release Debug) do if not defined EXE if exist "%ROOT%bin\x64\%%C\xrTests.exe" set "EXE=%ROOT%bin\x64\%%C\xrTests.exe"
if not defined EXE (
    call :skip "xrTests" "не собран - проект xrTests в src\engine.sln"
    goto cpp_done
)
echo.
echo == xrTests: %EXE%%EXTRA%
pushd "%ROOT%"
"%EXE%" --no-colors --duration=false%EXTRA%
set "CODE=!ERRORLEVEL!"
popd
call :result "xrTests" !CODE!
:cpp_done
if /i "%WHAT%"=="cpp" goto summary

:checks
if not defined PY (
    call :skip "gates" "нет Python"
    call :skip "sdk_abi" "нет Python"
    goto checks_done
)
call :run "gates" "%ROOT%" %PY% tools\ci\gates.py
call :run "sdk_abi" "%ROOT%" %PY% tools\ci\sdk_abi_gate.py
where luacheck >nul 2>nul
if errorlevel 1 (
    call :skip "luacheck" "нет в PATH"
) else (
    call :run "luacheck" "%ROOT%" %PY% tools\ci\luacheck_gate.py
)
:checks_done
if /i "%WHAT%"=="checks" goto summary

:python_tests
if not defined PY (
    call :skip "sdk selfcheck" "нет Python"
    call :skip "sdk unittest" "нет Python"
    goto summary
)
call :run "sdk selfcheck" "%ROOT%sdk-python" %PY% selfcheck.py
call :run "sdk unittest" "%ROOT%sdk-python" %PY% -m unittest discover -s tests -t .

:summary
echo.
echo ---------------------------------------------------------------
type "%REPORT%"
if %FAILED%==0 (
    echo ИТОГО: все шаги прошли ^(пропущено: %SKIPPED%^)
    echo ИТОГО: все шаги прошли ^(пропущено: %SKIPPED%^)>> "%REPORT%"
) else (
    echo ИТОГО: упало шагов: %FAILED% ^(пропущено: %SKIPPED%^)
    echo ИТОГО: упало шагов: %FAILED% ^(пропущено: %SKIPPED%^)>> "%REPORT%"
)
exit /b %FAILED%

rem --- :run "имя" "каталог" команда... -------------------------------------------------
:run
set "NAME=%~1"
set "DIR=%~2"
shift
shift
set "CMD="
:run_args
if "%~1"=="" goto run_go
set "CMD=!CMD! %1"
shift
goto run_args
:run_go
echo.
echo == %NAME%:%CMD%
pushd "%DIR%"
call %CMD%
set "CODE=!ERRORLEVEL!"
popd
call :result "%NAME%" !CODE!
exit /b 0

:result
if "%~2"=="0" (
    echo   %~1: ok>> "%REPORT%"
) else (
    echo   %~1: УПАЛ ^(код %~2^)>> "%REPORT%"
    set /a FAILED+=1
)
exit /b 0

:skip
echo.
echo == %~1: пропуск - %~2
echo   %~1: пропуск - %~2>> "%REPORT%"
set /a SKIPPED+=1
exit /b 0
