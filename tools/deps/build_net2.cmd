@echo off
rem ---------------------------------------------------------------------------
rem Шаг 7: сборка зависимостей транспорта.
rem
rem Проект вендорит зависимости подмодулями и собирает движок через engine.sln,
rem поэтому GNS и protobuf собираются здесь один раз в статические библиотеки, а
rem .sln линкует готовое - тем же способом, каким уже подключён OpenSSL
rem (sdk/include/openssl + sdk/libraries/x64/libcrypto.lib).
rem
rem protobuf берётся версии 21.12 сознательно: это последняя перед 22.x, которая
rem тянет за собой abseil и требует C++17 от всех, кто включает её заголовки.
rem GNS работает с protobuf от 2.6.1, так что более старая версия ничего не
rem стоит и убирает целую зависимость.
rem
rem Запускать из корня репозитория:  tools\deps\build_net2.cmd
rem ---------------------------------------------------------------------------
setlocal enabledelayedexpansion

set ROOT=%~dp0..\..
pushd "%ROOT%"

if not exist "Externals\protobuf\CMakeLists.txt" (
    echo [!] Externals\protobuf отсутствует. Сначала: git submodule update --init Externals/protobuf
    goto :fail
)
if not exist "Externals\GameNetworkingSockets\CMakeLists.txt" (
    echo [!] Externals\GameNetworkingSockets отсутствует. Сначала: git submodule update --init Externals/GameNetworkingSockets
    goto :fail
)

set BUILD=%ROOT%\build\deps
set STAGE=%ROOT%\build\deps\stage

rem Генератор задаётся явно, и это не вкус. Без него cmake берёт самую новую
rem студию на машине, а движок собирается VS 2022 (MSVC 14.44). Первый прогон
rem собрал GNS и protobuf под VS 18 2026, и их STL ссылалась на __std_rotate,
rem которого в msvcprt.lib 2022 нет: "неразрешённый внешний символ" при
rem линковке xrNetServer. Тулчейн зависимостей обязан совпадать с движком.
set GEN=-G "Visual Studio 17 2022" -A x64

rem Кэши сносятся оба: смена генератора в существующем кэше - ошибка cmake.
if exist "%BUILD%\protobuf\CMakeCache.txt" del /q "%BUILD%\protobuf\CMakeCache.txt"
if exist "%BUILD%\gns\CMakeCache.txt" del /q "%BUILD%\gns\CMakeCache.txt"

echo === protobuf 21.12 (static, protoc)
rem protobuf_WITH_ZLIB выключен явно: GNS сжатие не использует, а включённый по
rem умолчанию поиск zlib на Windows чаще находит не то, чем ничего.
rem protobuf_MSVC_STATIC_RUNTIME=OFF - движок собран с /MD, рантайм должен
rem совпадать, иначе линковка пройдёт, а падать будет на границе аллокаций.
cmake -S "%ROOT%\Externals\protobuf" -B "%BUILD%\protobuf" %GEN% ^
    -Dprotobuf_BUILD_TESTS=OFF ^
    -Dprotobuf_BUILD_CONFORMANCE=OFF ^
    -Dprotobuf_BUILD_EXAMPLES=OFF ^
    -Dprotobuf_BUILD_SHARED_LIBS=OFF ^
    -Dprotobuf_BUILD_PROTOC_BINARIES=ON ^
    -Dprotobuf_MSVC_STATIC_RUNTIME=OFF ^
    -Dprotobuf_WITH_ZLIB=OFF ^
    -Dprotobuf_INSTALL=ON ^
    -DCMAKE_INSTALL_PREFIX="%STAGE%" || goto :fail
cmake --build "%BUILD%\protobuf" --config Release --target install || goto :fail

echo === GameNetworkingSockets (static, OpenSSL из sdk/)
rem Кэш сносится намеренно: неудачная конфигурация оставляет в CMakeCache
rem OPENSSL_*-NOTFOUND, и повторный запуск с исправленными путями всё равно
rem прочитает старые значения.
if exist "%BUILD%\gns\CMakeCache.txt" del /q "%BUILD%\gns\CMakeCache.txt"
rem Protobuf_USE_STATIC_LIBS=ON обязателен: protobuf собран статически, и без
rem этого GNS расставит dllimport, а линковка развалится на ровном месте.
rem OpenSSL берётся из вендоренного SDK: заголовки 3.3.2 и import lib лежат в
rem репозитории, DLL уже рядом с движком в bin\x64\Release.
rem
rem LIB_EAY_* задаются вместо OPENSSL_CRYPTO_LIBRARY не по вкусу: на MSVC
rem FindOpenSSL вычисляет OPENSSL_CRYPTO_LIBRARY из LIB_EAY_DEBUG/RELEASE через
rem select_library_configurations и затирает всё, что передали снаружи. Поэтому
rem первая версия скрипта падала с "missing: OPENSSL_CRYPTO_LIBRARY" при том,
rem что версия 3.3.2 определялась - заголовки-то находились.
rem
rem find_library пропускает поиск, если переменная уже в кэше, так что двух
rem строк достаточно и раскладывать SDK под ожидания модуля не нужно.
rem
rem SSL не задаём: GNS пользуется только OpenSSL::Crypto, а libssl.lib в SDK нет
rem и не требуется - в списке обязательных переменных FindOpenSSL его тоже нет.
cmake -S "%ROOT%\Externals\GameNetworkingSockets" -B "%BUILD%\gns" %GEN% ^
    -DBUILD_STATIC_LIB=ON ^
    -DBUILD_SHARED_LIB=OFF ^
    -DBUILD_TESTS=OFF ^
    -DBUILD_EXAMPLES=OFF ^
    -DUSE_CRYPTO=OpenSSL ^
    -DUSE_STEAMWEBRTC=OFF ^
    -DBUILD_TOOLS=OFF ^
    -DProtobuf_USE_STATIC_LIBS=ON ^
    -DOPENSSL_INCLUDE_DIR="%ROOT%\sdk\include" ^
    -DLIB_EAY_RELEASE="%ROOT%\sdk\libraries\x64\libcrypto.lib" ^
    -DLIB_EAY_DEBUG="%ROOT%\sdk\libraries\x64\libcrypto.lib" ^
    -DOPENSSL_USE_STATIC_LIBS=OFF ^
    -DCMAKE_PREFIX_PATH="%STAGE%" ^
    -DCMAKE_INSTALL_PREFIX="%STAGE%" || goto :fail
cmake --build "%BUILD%\gns" --config Release --target install || goto :fail

echo.
echo === готово. Библиотеки и заголовки: %STAGE%
dir /b "%STAGE%\lib" 2>nul
popd
exit /b 0

:fail
echo.
echo [!] сборка зависимостей не прошла, см. вывод выше
popd
exit /b 1
