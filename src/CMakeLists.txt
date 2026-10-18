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

add_subdirectory(utils)
add_subdirectory(Layers)
add_subdirectory(xr_3da)
add_subdirectory(xrAICore)
add_subdirectory(xrAnimation) # net231: скелет и анимация вне рендера
add_subdirectory(xrUICore)
add_subdirectory(xrCDB)
add_subdirectory(xrCore)
add_subdirectory(xrResources) # net911 (RS1): единая точка доступа к ресурсам
add_subdirectory(xrEngine)
add_subdirectory(xrGame)
add_subdirectory(xrMaterialSystem)
add_subdirectory(xrNetServer)
add_subdirectory(xrParticles)
add_subdirectory(xrPhysics)
add_subdirectory(xrPhysics/jolt) # net242: мир физики на Jolt (P2)
add_subdirectory(xrScriptEngine)
add_subdirectory(xrSound)
add_subdirectory(xrUI) # net747 (U1): RmlUi + QuickJS-ng
add_subdirectory(xrTests) # net185
