# net418 (B4, DG фаза 1): DG = R4 под своим именем (те же исходники, RENDER_NAMESPACE=render_dg)
add_library(xrRender)

target_sources(xrRender PRIVATE
    packages.config
    ../pipeline/r2_test_hw.cpp
    ../pipeline/r4_rendertarget.h
    ../pipeline/r4_rendertarget_accum_direct.cpp
    ../pipeline/r4_rendertarget_build_textures.cpp
    ../pipeline/r4_rendertarget_phase_combine.cpp
    ../pipeline/r4_rendertarget_phase_hdao.cpp
    ../pipeline/r4_rendertarget_u_set_rt.cpp
    ../pipeline/r4_shaders.cpp
    ../pipeline/R_Backend_LOD.cpp
    ../pipeline/R_Backend_LOD.h
    stdafx.cpp
    stdafx.h
    xrRender_DG.cpp
    dg_diligent.cpp # net421: Diligent поверх устройства D3D11
    dg_diligent.h
    dg_buffers.cpp # net422: буферы движка через Diligent
    dg_buffers.h
    dg_library.cpp # mm5 (LW3c): мир библиотеки мувимейкера - команды lw_*, кадр потока данных
    dg_library.h
    dg_library_gpu.cpp # mm8 (LW3d): буферы мира библиотеки на видеокарте
    dg_library_gpu.h
    dg_library_rt.cpp # mm19 (LW12b): мир библиотеки для лучей - общая сцена, проверочный вид
    dg_library_rt.h
    ../../../../../Externals/zstd/zstddeclib.c # mm5: распаковщик Zstandard для архивов библиотеки
    dg_textures.cpp # net424: текстуры в обёртках Diligent
    dg_textures.h
    dg_pso.cpp # net805: теневой кэш PSO (A3.5.2.1)
    dg_bindless.cpp # net888: bindless-материалы (GD2.3)
    dg_imgui.cpp # net830: ImGui через Diligent (A3.5.3.4)
    dg_passes.cpp # net434: проходы DG на Diligent
    dg_passes.h
    dg_gi.cpp # net1098: GI - ресурсы SDF-каскадов (Brixelizer)
    dg_gi.h
    dg_dlss.cpp # net443: DLSS через NGX (Externals/DLSS)
    dg_dlss.h
    dg_internal.h
)

target_include_directories(xrRender
    PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/src/Engine/Render/xrRender/pipeline"
    "${CMAKE_SOURCE_DIR}/sdk/include"
    "${CMAKE_SOURCE_DIR}/Externals/DLSS/include" # net443
)

target_link_libraries(xrRender
    PRIVATE
    xrDiligent # net421
    xrAnimation # net231
    xrCore
    # net443: DLSS (NGX) - статическая под /MD
    "${CMAKE_SOURCE_DIR}/Externals/DLSS/lib/x64/$<IF:$<CONFIG:Debug>,nvsdk_ngx_d_dbg.lib,nvsdk_ngx_d.lib>"
    Version
)

target_compile_definitions(xrRender
    PRIVATE
    XRRENDER_DG_EXPORTS
    USE_DX11
    RENDER_NAMESPACE=render_dg
)

set_target_properties(xrRender PROPERTIES
    PREFIX ""
)

target_precompile_headers(xrRender
    PRIVATE
    stdafx.h
)

if (BUILD_SHARED_LIBS)
    install(TARGETS xrRender LIBRARY
        DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    )
endif()

# net421: dg_diligent.cpp - без PCH, с определениями Diligent (их даёт xrDiligent PUBLIC)
set_source_files_properties(dg_diligent.cpp dg_buffers.cpp dg_textures.cpp dg_pso.cpp dg_bindless.cpp dg_imgui.cpp dg_passes.cpp dg_gi.cpp dg_dlss.cpp dg_library_gpu.cpp dg_library_rt.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

# net443: nvngx_dlss.dll - рядом с модулем
add_custom_command(TARGET xrRender POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/Externals/DLSS/redist/nvngx_dlss.dll" "$<TARGET_FILE_DIR:xrRender>"
)

# mm5: сторонний файл на C - без предупреждений (как в xrTests)
set_source_files_properties(../../../../../Externals/zstd/zstddeclib.c PROPERTIES
    COMPILE_OPTIONS "/W0;/WX-"
    SKIP_PRECOMPILE_HEADERS ON
)
