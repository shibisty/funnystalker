@echo off
rem ---------------------------------------------------------------------------
rem Стенд шага 7: два процесса, 30 Гц по loopback, RTT и потери.
rem Требует, чтобы tools\deps\build_net2.cmd уже отработал.
rem
rem После сборки:
rem   build\net2_probe\Release\net2_probe.exe server
rem   build\net2_probe\Release\net2_probe.exe client 127.0.0.1 27015 15
rem ---------------------------------------------------------------------------
setlocal
set ROOT=%~dp0..\..
pushd "%ROOT%"

cmake -S "%ROOT%\src\xrNet2" -B "%ROOT%\build\net2_probe" -A x64 || goto :fail
cmake --build "%ROOT%\build\net2_probe" --config Release || goto :fail

echo.
echo === готово: %ROOT%\build\net2_probe\Release\net2_probe.exe
popd
exit /b 0

:fail
echo [!] сборка стенда не прошла
popd
exit /b 1
