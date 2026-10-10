@echo off
rem net755 (E0, doc/architecture_plan.md): sentry-native + Crashpad, built by CMake from sentry.vcxproj.
rem One RelWithDebInfo (/MD) build serves every engine configuration: sentry has a C API and frees its own memory.
rem   build_sentry.cmd <src> <build> <install> [rebuild]
rem Skipped when <install> has a stamp of the same version.
setlocal EnableExtensions
set "SRC=%~f1"
set "BLD=%~f2"
set "INST=%~f3"
set "STAMP=%INST%\xray_sentry.stamp"
set "WANT=sentry-native 0.17.2 crashpad winhttp"

if /i "%~4"=="rebuild" if exist "%STAMP%" del /q "%STAMP%"
if exist "%STAMP%" (
    set /p HAVE=<"%STAMP%"
    call :check_stamp
    if not errorlevel 1 (
        echo sentry: up to date [%INST%]
        exit /b 0
    )
)

if not exist "%SRC%\external\crashpad\third_party\mini_chromium\mini_chromium\BUILD.gn" (
    echo sentry: error: no Crashpad sources - run: git submodule update --init --recursive Externals/sentry-native
    exit /b 1
)

rem Compiler: a Makefile project usually has the VC environment; if not - vcvars64 via vswhere.
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
where cl >nul 2>nul
if errorlevel 1 (
    for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VSDIR=%%i"
    if not defined VSDIR (
        echo sentry: error: Visual Studio not found
        exit /b 1
    )
    call "%%VSDIR%%\VC\Auxiliary\Build\vcvars64.bat" >nul
)
if not defined VSINSTALLDIR (
    for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VSINSTALLDIR=%%i\"
)

rem CMake and Ninja: from PATH, otherwise the ones Visual Studio ships
set "CMAKE=cmake"
where cmake >nul 2>nul
if errorlevel 1 set "CMAKE=%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
set "GEN=Ninja"
set "NINJA_DIR=%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja"
where ninja >nul 2>nul
if errorlevel 1 (
    if exist "%NINJA_DIR%\ninja.exe" (
        set "PATH=%NINJA_DIR%;%PATH%"
    ) else (
        set "GEN=NMake Makefiles"
    )
)

echo sentry: configure [%GEN%] %SRC%
"%CMAKE%" -S "%SRC%" -B "%BLD%" -G "%GEN%" ^
    -DCMAKE_BUILD_TYPE=RelWithDebInfo ^
    -DCMAKE_INSTALL_PREFIX="%INST%" ^
    -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL ^
    -DSENTRY_BACKEND=crashpad ^
    -DSENTRY_TRANSPORT=winhttp ^
    -DSENTRY_BUILD_SHARED_LIBS=ON ^
    -DSENTRY_BUILD_TESTS=OFF ^
    -DSENTRY_BUILD_EXAMPLES=OFF ^
    -DSENTRY_INTEGRATION_QT=OFF ^
    -DCRASHPAD_ENABLE_INSTALL=ON
if errorlevel 1 exit /b 1

echo sentry: build
"%CMAKE%" --build "%BLD%" --config RelWithDebInfo
if errorlevel 1 exit /b 1
"%CMAKE%" --install "%BLD%" --config RelWithDebInfo
if errorlevel 1 exit /b 1

rem PDBs next to the DLL and the handler (stacks in reports, debugger)
if not exist "%INST%\bin" mkdir "%INST%\bin"
for /r "%BLD%" %%f in (sentry.pdb crashpad_handler.pdb) do if exist "%%f" copy /y "%%f" "%INST%\bin\" >nul
if not exist "%INST%\bin\crashpad_handler.exe" (
    for /r "%BLD%" %%f in (crashpad_handler.exe) do if exist "%%f" copy /y "%%f" "%INST%\bin\" >nul
)
if not exist "%INST%\bin\sentry.dll" (
    echo sentry: error: no sentry.dll after install
    exit /b 1
)
if not exist "%INST%\bin\crashpad_handler.exe" (
    echo sentry: error: no crashpad_handler.exe after install
    exit /b 1
)
>"%STAMP%" echo %WANT%
echo sentry: done [%INST%]
exit /b 0

:check_stamp
if "%HAVE%"=="%WANT%" exit /b 0
exit /b 1
