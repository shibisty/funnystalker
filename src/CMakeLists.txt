add_compile_definitions(
    $<$<CONFIG:ReleaseMasterGold>:MASTER_GOLD>
    $<$<NOT:$<BOOL:${BUILD_SHARED_LIBS}>>:XRAY_STATIC_BUILD>
    $<$<CONFIG:ReleaseMasterGold>:XRAY_EXCEPTIONS=0>
    $<$<NOT:$<CONFIG:ReleaseMasterGold>>:XRAY_EXCEPTIONS=1>
)

add_compile_options(${XRAY_ENABLE_WARNINGS})

# net185 (R0, doc/refactor_mp.md §5.7): строгие флаги для кода модели 17a
# (xrGame/mp/**) и тестов его заголовков; движок остаётся на своём уровне.
if (MSVC)
    set(XRAY_MP_STRICT_OPTIONS /W4 /permissive- /we4062 /we4700 /we4701)
else()
    set(XRAY_MP_STRICT_OPTIONS -Wall -Wextra -Werror=switch -Werror=uninitialized -Werror=return-type)
endif()

add_subdirectory(Tools)
add_subdirectory(Engine/Render)
add_subdirectory(Apps/xr_3da)
add_subdirectory(Apps/xrServer) # net1172 (F5.1): консольный сервер
if (WIN32)
    add_subdirectory(Apps/xrFrame) # net1173 (F5.2): кадр без экрана (DG)
endif()
add_subdirectory(Game/xrAICore)
add_subdirectory(Engine/xrEngine/animation) # net231: скелет и анимация вне рендера
add_subdirectory(Engine/UI/xrUI)
add_subdirectory(Core/xrCore/cdb)
add_subdirectory(Core/xrCore)
add_subdirectory(Core/xrCore/resources) # net911 (RS1): единая точка доступа к ресурсам
add_subdirectory(Engine/xrEngine)
add_subdirectory(Game/xrGame)
add_subdirectory(Engine/xrEngine/materials)
add_subdirectory(Core/xrCore/net)
add_subdirectory(Engine/xrEngine/particles)
add_subdirectory(Engine/Physics/xrPhysics)
add_subdirectory(Engine/xrEngine/script)
add_subdirectory(Engine/Sound/xrSound)
add_subdirectory(Tests/xrTests) # net185
