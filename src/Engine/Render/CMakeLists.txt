
if (WIN32)
    add_subdirectory(xrRender/pipeline)
    add_subdirectory(xrRender/dg) # net418 (B4): DG
endif()
add_subdirectory(xrRenderNull) # net359 (B2.5): null-рендер для сервера
